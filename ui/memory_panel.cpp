#include "memory_panel.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "imgui/imgui.h"

#include "../circuit/instances.hpp"
#include "../simulation/memory_file.hpp"
#include "widgets.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    const int MAX_WORDS_PER_ROW = 16;
    const ImU32 CURRENT_WORD_COLOR = IM_COL32(255, 220, 90, 255);
    const ImU32 MARKED_WORD_COLOR = IM_COL32(170, 205, 255, 255);

    // This needs (!) to line up with ui::NumberFormat
    constexpr std::array<const char*, std::to_underlying(ui::NumberFormat::COUNT)> format_names = {"Hex", "Decimal", "Binary"};

    // All words of a memory have the same length
    std::string Format_word(std::uint64_t word, int bit_width, ui::NumberFormat format) {
        switch (format) {
            case ui::NumberFormat::HEXADECIMAL: return std::format("{:0{}X}", word, (bit_width + 3) / 4);
            case ui::NumberFormat::BINARY: return std::format("{:0{}b}", word, bit_width);
            default: return std::format("{:>{}}", word, std::to_string(dSim::Get_bit_mask(bit_width)).size());
        }
    }

    std::string Format_address(std::uint64_t address, int address_bits) {
        return std::format("{:0{}X}", address, (address_bits + 3) / 4);
    }
}


namespace ui {

    void MemoryPanel::Open(const sim::Simulation& simulation, sim::InstanceIndex instance, dCircuit::ComponentId component) {
        std::vector<dCircuit::ComponentId> path = {component};
        for (sim::InstanceIndex index = instance; index != sim::MAIN_INSTANCE; index = simulation.Get_instance(index).parent) {
            path.push_back(simulation.Get_instance(index).component);
        }
        std::reverse(path.begin(), path.end());

        const auto found = std::find_if(this->windows.begin(), this->windows.end(), [&path](const MemoryWindow& window) { return window.path == path; });
        if (found != this->windows.end()) {
            found->focus_next_frame = true;
            return;
        }
        MemoryWindow window;
        window.path = path;
        this->windows.push_back(window);
    }

    void MemoryPanel::Show_in_front() {
        for (MemoryWindow& window : this->windows) {
            window.focus_next_frame = true;
        }
    }

    std::optional<MemoryPanel::FoundMemory> MemoryPanel::Find_memory(sim::Simulation& simulation, const dCircuit::Project& project, const MemoryWindow& window) {
        sim::InstanceIndex instance = sim::MAIN_INSTANCE;
        std::string place = project.modules.at(project.main_module).name;
        for (std::size_t i = 0; i < window.path.size(); i++) {
            const dCircuit::Module& module = project.modules.at(simulation.Get_instance(instance).module_id);
            const auto component = module.components.find(window.path[i]);
            if (component == module.components.end()) {
                return std::nullopt; // It was deleted before the simulation was started again
            }
            if (i + 1 < window.path.size()) {
                const auto child = simulation.Get_child(instance, window.path[i]);
                if (!child) {
                    return std::nullopt;
                }
                const auto numbers = circuit::Get_instance_numbers(module);
                const auto number = numbers.find(window.path[i]);
                place += " > " + circuit::Get_instance_title(project, component->second, number == numbers.end() ? 0 : number->second);
                instance = *child;
                continue;
            }

            const auto node = simulation.Get_memory_node(instance, component->second);
            if (!node) {
                return std::nullopt;
            }
            FoundMemory memory;
            memory.node = *node;
            memory.component = &component->second;
            const std::string type = Get_type_name(component->second.type);
            memory.title = (component->second.label.empty() ? type : component->second.label + " (" + type + ")") + " in " + place;
            dCircuit::PinInfo address_pin;
            address_pin.ref = dCircuit::PinRef{window.path[i], dCircuit::PinDirection::INPUT, 0};
            address_pin.bit_width = std::get<dCircuit::MemorySettings>(component->second.settings).address_bits;
            memory.current_address = simulation.Read(simulation.Get_signal(instance, address_pin));
            return memory;
        }
        return std::nullopt;
    }

    void MemoryPanel::Draw(sim::Simulation& simulation, const dCircuit::Project& project) {
        this->save_request.reset();
        if (!simulation.Is_active()) {
            return;
        }
        this->visible_ranges.clear();
        for (MemoryWindow& window : this->windows) {
            const std::optional<FoundMemory> memory = Find_memory(simulation, project, window);
            if (memory) {
                this->Draw_window(simulation, window, *memory);
            } else {
                window.is_open = false;
            }
        }
        std::erase_if(this->windows, [](const MemoryWindow& window) { return !window.is_open; });
        simulation.Watch_memories(this->visible_ranges);
    }

    void MemoryPanel::Draw_window(const sim::Simulation& simulation, MemoryWindow& window, const FoundMemory& memory) {
        std::string id = "###memory";
        for (const dCircuit::ComponentId component : window.path) {
            id += "_" + std::to_string(component);
        }
        if (window.focus_next_frame) {
            ImGui::SetNextWindowFocus();
            window.focus_next_frame = false;
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport(); // Bottom right, so the circuit is still visible
        const float space = ImGui::GetFontSize() * 3.0f;
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - space, viewport->WorkPos.y + viewport->WorkSize.y - space), ImGuiCond_FirstUseEver, ImVec2(1.0f, 1.0f));
        ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 45.0f, ImGui::GetFontSize() * 24.0f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin((memory.title + id).c_str(), &window.is_open)) {
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f); // Otherwise it is white on white
            this->Draw_toolbar(window, memory);
            ImGui::PopStyleVar();
            this->Draw_words(simulation, window, memory);
        }
        ImGui::End();
    }

    void MemoryPanel::Draw_toolbar(MemoryWindow& window, const FoundMemory& memory) {
        const auto& settings = std::get<dCircuit::MemorySettings>(memory.component->settings);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        if (ImGui::BeginCombo("##format", format_names[std::to_underlying(window.format)])) {
            for (std::size_t i = 0; i < format_names.size(); i++) {
                const NumberFormat format = static_cast<NumberFormat>(i);
                if (ImGui::Selectable(format_names[i], format == window.format)) {
                    window.format = format;
                }
            }
            ImGui::EndCombo();
        }

        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        const bool pressed_enter = Input_text("##address", window.address_text, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        ImGui::SetItemTooltip("The address to look for, for example 12, 0xC or 0b1100");
        ImGui::SameLine();
        const std::optional<std::uint64_t> address = Text_to_value(window.address_text);
        const bool is_valid = address && *address <= dSim::Get_bit_mask(settings.address_bits);
        ImGui::BeginDisabled(!is_valid);
        const bool is_clicked = ImGui::Button("Go to Address");
        ImGui::EndDisabled();
        if ((is_clicked || pressed_enter) && is_valid) {
            window.follow_address = false;
            window.wanted_address = address;
            window.marked_address = *address;
            window.is_marked = true;
        }

        ImGui::SameLine();
        ImGui::Checkbox("Follow", &window.follow_address);
        ImGui::SetItemTooltip("Always show the word at the address input of this memory (yellow)");
        ImGui::SameLine();
        if (ImGui::Button("Save to File...")) {
            const std::string& label = memory.component->label;
            this->save_request = SaveRequest{memory.node, (label.empty() ? Get_type_name(memory.component->type) : label) + std::string(".bin")};
        }
        ImGui::SetItemTooltip("Saves the content it has right now. The file can be loaded in the properties of a RAM or ROM.");
        ImGui::SameLine();
        ImGui::TextDisabled("%s", sim::Get_memory_size_text(settings.address_bits, settings.data_bits).c_str());
    }

    void MemoryPanel::Draw_words(const sim::Simulation& simulation, MemoryWindow& window, const FoundMemory& memory) {
        const auto& settings = std::get<dCircuit::MemorySettings>(memory.component->settings);
        const std::uint64_t word_count = std::uint64_t{1} << settings.address_bits;

        // As many words per row as there is space for, but always 1, 2, 4, 8 or 16
        const ImVec2 padding = ImGui::GetStyle().CellPadding;
        const float word_width = ImGui::CalcTextSize(Format_word(dSim::Get_bit_mask(settings.data_bits), settings.data_bits, window.format).c_str()).x + 2.0f * padding.x + 1.0f;
        const float address_width = ImGui::CalcTextSize(Format_address(word_count - 1, settings.address_bits).c_str()).x + 2.0f * padding.x + 1.0f;
        const float free_width = ImGui::GetContentRegionAvail().x - address_width - ImGui::GetStyle().ScrollbarSize;
        int words_per_row = MAX_WORDS_PER_ROW;
        while (words_per_row > 1 && (static_cast<float>(words_per_row) * word_width > free_width || static_cast<std::uint64_t>(words_per_row) > word_count)) {
            words_per_row /= 2;
        }
        const std::uint64_t row_words = static_cast<std::uint64_t>(words_per_row);
        const int row_count = static_cast<int>(word_count / row_words);
        const float row_height = ImGui::GetTextLineHeight() + 2.0f * padding.y;

        const ImGuiTableFlags flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings;
        if (!ImGui::BeginTable(std::format("words_{}", words_per_row).c_str(), words_per_row + 1, flags)) {
            return;
        }
        ImGui::TableSetupScrollFreeze(1, 1);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, address_width);
        for (int i = 0; i < words_per_row; i++) { // The last digit of the address
            ImGui::TableSetupColumn(std::format("+{:X}", i).c_str(), ImGuiTableColumnFlags_WidthFixed, word_width - 2.0f * padding.x);
        }
        ImGui::TableHeadersRow();

        if (window.follow_address) {
            window.wanted_address = memory.current_address;
        }
        if (window.wanted_address) { // Only if it is not visible yet, so it does not jump around all the time
            const float top = static_cast<float>(*window.wanted_address / row_words) * row_height;
            const float visible_height = ImGui::GetWindowHeight() - 2.0f * row_height; // Without the names of the columns
            if (top < ImGui::GetScrollY() || top + row_height > ImGui::GetScrollY() + visible_height) {
                ImGui::SetScrollY(std::max(top - visible_height * 0.5f, 0.0f));
            }
            window.wanted_address.reset();
        }

        const dSim::MemoryView* view = simulation.Get_memory_view(memory.node);
        int first_row = row_count;
        int last_row = 0;
        ImGuiListClipper clipper; // Only the visible rows, because a memory can have millions of words
        clipper.Begin(row_count, row_height);
        while (clipper.Step()) {
            first_row = std::min(first_row, clipper.DisplayStart);
            last_row = std::max(last_row, clipper.DisplayEnd);
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++) {
                const std::uint64_t row_address = static_cast<std::uint64_t>(row) * row_words;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", Format_address(row_address, settings.address_bits).c_str());
                for (std::uint64_t address = row_address; address < row_address + row_words; address++) {
                    ImGui::TableNextColumn();
                    if (address == memory.current_address) {
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, CURRENT_WORD_COLOR);
                    } else if (window.is_marked && address == window.marked_address) {
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, MARKED_WORD_COLOR);
                    }
                    if (view == nullptr || address < view->first_address || address >= view->first_address + view->words.size()) {
                        ImGui::TextDisabled(".."); // The simulation sends it in a moment
                        continue;
                    }
                    const std::uint64_t word = view->words[address - view->first_address];
                    const std::string text = Format_word(word, settings.data_bits, window.format);
                    if (word == 0) {
                        ImGui::TextDisabled("%s", text.c_str()); // So everything else is easier to see
                    } else {
                        ImGui::TextUnformatted(text.c_str());
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("Address %llu (0x%s):\n%s", static_cast<unsigned long long>(address), Format_address(address, settings.address_bits).c_str(),
                                          Format_value(word, settings.data_bits).c_str());
                    }
                }
            }
        }
        ImGui::EndTable();

        // Also a few rows above and below, so they are already there when the user scrolls
        if (first_row < last_row) {
            const int more_rows = last_row - first_row;
            const std::uint64_t start = static_cast<std::uint64_t>(std::max(first_row - more_rows, 0)) * row_words;
            const std::uint64_t end = static_cast<std::uint64_t>(std::min(last_row + more_rows, row_count)) * row_words;
            this->visible_ranges.push_back(dSim::MemoryRange{memory.node, start, end - start});
        }
    }
}
