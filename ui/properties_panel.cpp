#include "properties_panel.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <numeric>
#include <utility>
#include <vector>

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h" // To select the text of a new comment

#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../editor/actions.hpp"
#include "../engine/file_dialog.hpp"
#include "../simulation/memory_file.hpp"
#include "../utilities/file_handler.hpp"
#include "property_rows.hpp"
#include "widgets.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    // This needs (!) to line up with dCircuit::ScreenColor
    constexpr std::array<const char*, std::to_underlying(dCircuit::ScreenColor::COUNT)> screen_color_texts = {
        "Black and white (1 bit)", "Grayscale (8 bits)", "Simple color (12 bits)", "True color (24 bits)"
    };

    const char* const EQUAL_PARTS_POPUP = "equal_parts";

    // "Bit 3" or "Bits 4-7"
    std::string Get_bits_text(int first_bit, int bit_width) {
        return bit_width <= 1 ? std::format("Bit {}", first_bit) : std::format("Bits {}-{}", first_bit, first_bit + bit_width - 1);
    }
}


namespace ui {

    void PropertiesPanel::Draw(const char* title, editor::Document& document, dCircuit::ModuleId module_id, bool can_edit) {
        this->file_request = 0;
        if (ImGui::Begin(title)) {
            ImGui::BeginDisabled(!can_edit);
            if (document.Get_project().modules.contains(module_id)) {
                this->Draw_content(document, document.Get_editor(module_id));
            } else {
                ImGui::TextDisabled("No module is open");
            }
            ImGui::EndDisabled();
        }
        ImGui::End();
    }

    void PropertiesPanel::Draw_content(const editor::Document& document, editor::ModuleEditor& module_editor) {
        const dEditor::Selection& selection = module_editor.Get_selection();
        const bool is_single_component = selection.components.size() == 1 && selection.wires.empty();
        this->Update_copies(document, module_editor, is_single_component ? *selection.components.begin() : 0);

        if (selection.Is_empty()) {
            this->Draw_module(document.Get_project(), module_editor);
        } else if (is_single_component) {
            if (this->component.type == ComponentType::COMMENT) {
                this->Draw_comment(module_editor);
            } else {
                this->Draw_component(document, module_editor);
            }
            Error_text(module_editor.Get_message());
        } else {
            if (!selection.components.empty()) {
                ImGui::Text("%zu components", selection.components.size());
            }
            if (!selection.wires.empty()) {
                this->Draw_cables(document.Get_project(), module_editor);
            }
        }
    }

    // The user edits copies of the texts and numbers. After every change of the module or the selection, they are copied again.
    void PropertiesPanel::Update_copies(const editor::Document& document, const editor::ModuleEditor& module_editor, dCircuit::ComponentId selected_component) {
        const dCircuit::Module& module = module_editor.Get_module();
        const bool is_old = this->shown_module != module.id || this->shown_component != selected_component || this->shown_revision != document.Get_revision()
            || this->shown_selection_revision != module_editor.Get_selection_revision();
        if (!is_old) {
            return;
        }
        this->shown_module = module.id;
        this->shown_component = selected_component;
        this->shown_revision = document.Get_revision();
        this->shown_selection_revision = module_editor.Get_selection_revision();

        this->module_name = module.name;
        this->ports.Update(module);
        if (selected_component != 0) {
            this->component = module.components.at(selected_component);
        }
        if (const auto& wires = module_editor.Get_selection().wires; !wires.empty()) {
            this->cable_label = module.wires.at(*std::min_element(wires.begin(), wires.end())).label;
        }
    }

    void PropertiesPanel::Draw_module(const dCircuit::Project& project, editor::ModuleEditor& module_editor) {
        const dCircuit::Module& module = module_editor.Get_module();
        const bool is_main = module.id == project.main_module;
        if (Begin_property_table("module")) {
            if (Input_row("Module", this->module_name) && !this->module_name.empty()) {
                module_editor.Rename_module(this->module_name);
            }
            if (is_main) {
                Text_row("", "(main module)");
            }
            Text_row("Components", std::to_string(module.components.size()));
            Text_row("Wires", std::to_string(module.wires.size()));
            ImGui::EndTable();
        }
        if (!is_main) { // The main module has no pins
            this->ports.Draw(module_editor, dCircuit::PinDirection::INPUT);
            this->ports.Draw(module_editor, dCircuit::PinDirection::OUTPUT);
        }
    }

    void PropertiesPanel::Draw_comment(editor::ModuleEditor& module_editor) {
        ImGui::PushID(static_cast<int>(this->component.id));
        ImGui::TextDisabled("Comment");
        if (this->focus_comment && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) { // The canvas needs the mouse until the button is released
            this->focus_comment = false;
            ImGui::SetKeyboardFocusHere();
        }
        const ImVec2 size(-1.0f, ImGui::GetTextLineHeight() * 10.0f + ImGui::GetStyle().FramePadding.y * 2.0f);
        Input_text_lines("##text", this->component.label, size);
        if (ImGui::IsItemActivated() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) { // Not by a click into the text
            if (ImGuiInputTextState* state = ImGui::GetInputTextState(ImGui::GetID("##text"))) {
                const int length = static_cast<int>(this->component.label.size());
                const bool is_new = this->component.label == editor::NEW_COMMENT_TEXT; // Then the first letter replaces everything
                state->SetSelection(is_new ? 0 : length, length);
            }
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            module_editor.Change_component(this->component);
        }
        ImGui::TextDisabled("Enter: new line\nCtrl+Enter: done");
        ImGui::PopID();
    }

    void PropertiesPanel::Draw_component(const editor::Document& document, editor::ModuleEditor& module_editor) {
        if (!Begin_property_table("component")) {
            return;
        }
        ImGui::PushID(static_cast<int>(this->component.id)); // So a text field never continues with another component
        this->Draw_component_rows(document, module_editor);
        ImGui::PopID();
        ImGui::EndTable();
    }

    void PropertiesPanel::Draw_component_rows(const editor::Document& document, editor::ModuleEditor& module_editor) {
        Text_row("Type", Get_type_name(this->component.type));
        bool has_changed = Input_row("Name", this->component.label);
        this->removed_part.reset();
        has_changed |= this->Draw_settings(document);

        if (std::holds_alternative<dCircuit::PortSettings>(this->component.settings) && PortList::Draw_position(module_editor, this->component)) {
            return; // Everything else has to wait, because the module is different now
        }
        Begin_row("Direction");
        if (ImGui::Button("Rotate (R)")) {
            module_editor.Rotate();
        } else if (this->removed_part) {
            module_editor.Remove_cable_part(this->component.id, *this->removed_part);
        } else if (has_changed) {
            module_editor.Change_component(this->component);
        }
    }

    bool PropertiesPanel::Draw_settings(const editor::Document& document) {
        bool has_changed = false;
        if (auto* gate = std::get_if<dCircuit::GateSettings>(&this->component.settings)) {
            has_changed |= Number_row("Bit width", gate->bit_width);
            if (this->component.type != ComponentType::NOT && this->component.type != ComponentType::BUFFER) {
                has_changed |= Number_row("Inputs", gate->input_count);
            }
            if (this->component.type == ComponentType::BUFFER) {
                has_changed |= Number_row("Delay (ticks)", gate->delay);
                ImGui::SetItemTooltip("How many ticks the signal needs.\n10 = the same as 10 normal buffers in a row.");
            }
        } else if (auto* cable = std::get_if<dCircuit::CableSettings>(&this->component.settings)) {
            has_changed |= this->Draw_parts(cable->part_widths);
        } else if (auto* constant = std::get_if<dCircuit::ConstantSettings>(&this->component.settings)) {
            has_changed |= Number_row("Bit width", constant->bit_width);
            has_changed |= Number_row("Value", constant->value);
            if (!ImGui::IsItemActive()) { // While typing it would cover the error message
                ImGui::SetItemTooltip("You can also type it as 0xABC or 0b101");
            }
            Text_row("Hex", std::format("0x{:X}", constant->value));
        } else if (auto* clock = std::get_if<dCircuit::ClockSettings>(&this->component.settings)) {
            has_changed |= Number_row("Half period", clock->half_period);
            ImGui::SetItemTooltip("Ticks between two flips. Every gate needs 1 tick.");
        } else if (auto* memory = std::get_if<dCircuit::MemorySettings>(&this->component.settings)) {
            has_changed |= this->Draw_memory(*memory, document.Get_folder());
        } else if (auto* interaction = std::get_if<dCircuit::InteractionSettings>(&this->component.settings)) {
            if (this->component.type != ComponentType::BUTTON) { // A button is always only on or off
                has_changed |= Number_row("Bit width", interaction->bit_width);
                if (this->component.type == ComponentType::SWITCH) {
                    ImGui::SetItemTooltip("1 = a normal switch, on or off.\nMore = a number for a wide cable. Click on it in the simulation to type the number.");
                }
            }
        } else if (auto* screen = std::get_if<dCircuit::ScreenSettings>(&this->component.settings)) {
            has_changed |= this->Draw_screen(*screen);
        } else if (auto* port = std::get_if<dCircuit::PortSettings>(&this->component.settings)) {
            has_changed |= Number_row("Bit width", port->bit_width);
        } else if (auto* group = std::get_if<dCircuit::GroupSettings>(&this->component.settings)) {
            has_changed |= Number_row("Width", group->width);
            has_changed |= Number_row("Height", group->height);
            Begin_row("Color");
            ImGui::BeginGroup();
            if (const auto color = Color_palette(group->color)) {
                group->color = *color;
                has_changed = true;
            }
            ImGui::EndGroup();
        } else if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&this->component.settings)) {
            const auto module = document.Get_project().modules.find(settings->module_id);
            Text_row("Module", module == document.Get_project().modules.end() ? "does not exist anymore" : module->second.name);
        }
        return has_changed;
    }

    // SPLITTER and MERGER: one row for every part, to change its width or to remove it
    bool PropertiesPanel::Draw_parts(std::vector<int>& part_widths) {
        bool has_changed = false;
        const float remove_width = ImGui::GetFrameHeight();
        const int total_width = std::accumulate(part_widths.begin(), part_widths.end(), 0);
        Text_row("Whole cable", Format_count(static_cast<std::size_t>(std::max(total_width, 0)), "bit"));

        int first_bit = 0;
        for (std::size_t i = 0; i < part_widths.size(); i++) {
            ImGui::PushID(static_cast<int>(i));
            Begin_row(Get_bits_text(first_bit, part_widths[i]).c_str());
            first_bit += std::max(part_widths[i], 0);
            ImGui::SetNextItemWidth(-remove_width - ImGui::GetStyle().ItemSpacing.x);
            ImGui::InputInt("##width", &part_widths[i]);
            has_changed |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SetItemTooltip("How many bits go through this pin");
            ImGui::SameLine();
            ImGui::BeginDisabled(part_widths.size() == 1);
            if (ImGui::Button("x", ImVec2(remove_width, 0.0f))) {
                this->removed_part = i;
            }
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Remove this pin");
            ImGui::PopID();
        }

        Begin_row("");
        ImGui::BeginDisabled(total_width >= dCircuit::MAX_BIT_WIDTH);
        if (ImGui::Button("+ Add Pin")) { // With the same width as the last one, if there is enough space
            part_widths.push_back(std::clamp(part_widths.back(), 1, std::max(dCircuit::MAX_BIT_WIDTH - total_width, 1)));
            has_changed = true;
        }
        ImGui::EndDisabled();
        Begin_row("");
        if (ImGui::Button("Equal Pins...")) {
            this->new_part_count = static_cast<int>(part_widths.size());
            this->new_part_width = std::max(part_widths.front(), 1);
            ImGui::OpenPopup(EQUAL_PARTS_POPUP);
        }
        ImGui::SetItemTooltip("For example 8 pins with 1 bit each");
        has_changed |= this->Draw_equal_parts_popup(part_widths);
        return has_changed;
    }

    bool PropertiesPanel::Draw_equal_parts_popup(std::vector<int>& part_widths) {
        if (!ImGui::BeginPopup(EQUAL_PARTS_POPUP)) {
            return false;
        }
        bool has_changed = false;
        const float number_width = ImGui::GetFontSize() * 8.0f;
        ImGui::SetNextItemWidth(number_width);
        ImGui::InputInt("pins", &this->new_part_count);
        ImGui::SetNextItemWidth(number_width);
        ImGui::InputInt("bits each", &this->new_part_width);
        this->new_part_width = std::clamp(this->new_part_width, 1, dCircuit::MAX_BIT_WIDTH);
        this->new_part_count = std::clamp(this->new_part_count, 1, dCircuit::MAX_BIT_WIDTH);
        const int new_total = this->new_part_count * this->new_part_width;
        ImGui::BeginDisabled(new_total > dCircuit::MAX_BIT_WIDTH);
        if (ImGui::Button("OK")) {
            part_widths.assign(static_cast<std::size_t>(this->new_part_count), this->new_part_width);
            has_changed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("= %s%s", Format_count(static_cast<std::size_t>(new_total), "bit").c_str(), new_total > dCircuit::MAX_BIT_WIDTH ? ", too many" : "");
        ImGui::EndPopup();
        return has_changed;
    }

    bool PropertiesPanel::Draw_screen(dCircuit::ScreenSettings& screen) const {
        bool has_changed = Number_row("x bits", screen.x_bits);
        ImGui::SetItemTooltip("6 = 64 pixels from left to right, 8 = 256 pixels...");
        has_changed |= Number_row("y bits", screen.y_bits);
        ImGui::SetItemTooltip("6 = 64 pixels from top to bottom, 8 = 256 pixels...");
        const bool is_valid = circuit::Check_settings(this->component).empty(); // Not while the user is typing nonsense
        Text_row("Pixels", is_valid ? std::format("{} x {}", screen.Get_width(), screen.Get_height()) : "-");

        Begin_row("Colors");
        if (ImGui::BeginCombo("##colors", screen_color_texts[std::to_underlying(screen.color)])) {
            for (std::size_t i = 0; i < screen_color_texts.size(); i++) {
                if (ImGui::Selectable(screen_color_texts[i], i == std::to_underlying(screen.color))) {
                    screen.color = static_cast<dCircuit::ScreenColor>(i);
                    has_changed = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Black and white: 0 = black, 1 = white\nGrayscale: 0 = black, 255 = white\nSimple color: 0xRGB\nTrue color: 0xRRGGBB");
        has_changed |= Number_row("Size", screen.size);
        ImGui::SetItemTooltip("How big the picture is on the canvas: the length of its longer side, in small squares of the grid");
        return has_changed;
    }

    bool PropertiesPanel::Draw_memory(dCircuit::MemorySettings& memory, const std::filesystem::path& project_folder) {
        bool has_changed = Number_row("Address bits", memory.address_bits);
        has_changed |= Number_row("Data bits", memory.data_bits);
        const bool is_valid = circuit::Check_settings(this->component).empty(); // Not while the user is typing nonsense
        Text_row("Size", is_valid ? sim::Get_memory_size_text(memory.address_bits, memory.data_bits) : "-");

        if (engine::Can_show_file_dialog()) {
            Begin_row("Content");
            if (ImGui::Button(memory.file_path.empty() ? "Load File..." : "Other File...")) {
                this->file_request = this->component.id;
            }
            ImGui::SetItemTooltip("The bytes of this file are the content when the simulation starts.\nEvery entry uses full bytes (12 bits = 2 bytes), lowest byte first.");
            if (!memory.file_path.empty()) {
                ImGui::SameLine();
                if (ImGui::Button("x", ImVec2(ImGui::GetFrameHeight(), 0.0f))) {
                    memory.file_path.clear();
                    has_changed = true;
                }
                ImGui::SetItemTooltip("Use no file");
            }
        } else {
            has_changed |= Input_row("File", memory.file_path);
        }
        if (memory.file_path.empty()) {
            Text_row("", "No file, starts with 0");
        } else {
            Draw_file_info(memory, project_folder, is_valid);
        }
        return has_changed;
    }

    // If the file exists, and how much of the memory it fills
    void PropertiesPanel::Draw_file_info(const dCircuit::MemorySettings& memory, const std::filesystem::path& project_folder, bool is_valid) {
        const std::filesystem::path path = project_folder / util::Text_to_path(memory.file_path);
        Text_row("", util::Path_to_text(path.filename()));
        ImGui::SetItemTooltip("%s", util::Path_to_text(path).c_str());
        std::error_code error;
        const std::uint64_t file_size = std::filesystem::file_size(path, error);
        Begin_row("");
        if (error) {
            Error_text("This file does not exist");
        } else if (is_valid) {
            const std::uint64_t biggest_size = sim::Get_memory_file_size(memory.address_bits, memory.data_bits);
            const std::uint64_t word_size = sim::Get_memory_file_size(0, memory.data_bits);
            if (file_size > biggest_size) {
                Error_text(std::format("The file has {} bytes, but only {} fit", file_size, biggest_size));
            } else {
                ImGui::TextWrapped("%s", std::format("fills {} of {} entries", (file_size + word_size - 1) / word_size, biggest_size / word_size).c_str());
            }
        }
    }

    void PropertiesPanel::Draw_cables(const dCircuit::Project& project, editor::ModuleEditor& module_editor) {
        const std::unordered_set<dCircuit::WireId>& wires = module_editor.Get_selection().wires;
        const dCircuit::Module& module = module_editor.Get_module();
        const dCircuit::WireId first_id = *std::min_element(wires.begin(), wires.end());
        const dCircuit::Wire& wire = module.wires.at(first_id);
        const bool same_color = std::all_of(wires.begin(), wires.end(), [&](dCircuit::WireId id) { return module.wires.at(id).color == wire.color; });

        if (!Begin_property_table("cable")) {
            return;
        }
        ImGui::PushID(static_cast<int>(first_id));
        if (wires.size() == 1) {
            Text_row("Type", "Cable");
            const bool can_check = module.components.contains(wire.from.component) && circuit::Check_settings(module.components.at(wire.from.component)).empty();
            const auto pin = can_check ? circuit::Find_pin(project, module, wire.from) : std::nullopt;
            Text_row("Bit width", pin ? std::to_string(pin->bit_width) : "?");
        } else {
            Text_row("Wires", std::to_string(wires.size()));
        }
        const std::optional<dCircuit::CableColor> color = wire.color;
        const bool has_new_label = Input_row("Label", this->cable_label);
        Begin_row("Color");
        const std::optional<dCircuit::CableColor> new_color = Color_palette(same_color ? color : std::nullopt);
        ImGui::PopID();
        ImGui::EndTable();
        ImGui::TextWrapped("All wires from the same output are one cable, so they look the same.");

        if (has_new_label) { // At the end, because this changes the wires
            module_editor.Set_cable_label(this->cable_label);
        } else if (new_color) {
            module_editor.Set_cable_color(*new_color);
        }
    }
}
