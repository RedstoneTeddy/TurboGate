#include "properties_panel.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h" // To select the text of a new comment

#include "../circuit/keypad.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../editor/actions.hpp"
#include "../engine/file_dialog.hpp"
#include "../simulation/memory_file.hpp"
#include "../utilities/file_handler.hpp"
#include "../utilities/text.hpp"
#include "property_rows.hpp"
#include "widgets.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    // This needs (!) to line up with dCircuit::ScreenColor
    constexpr std::array<const char*, std::to_underlying(dCircuit::ScreenColor::COUNT)> screen_color_texts = {
        "Black and white (1 bit)", "Grayscale (8 bits)", "Simple color (12 bits)", "True color (24 bits)"
    };

    // This needs (!) to line up with dCircuit::KeyCodes
    constexpr std::array<const char*, std::to_underlying(dCircuit::KeyCodes::COUNT)> key_codes_texts = {
        "Position", "ASCII", "Own values"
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
        this->edit_request = 0;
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
                this->Draw_many(document.Get_project(), module_editor);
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
        const std::unordered_set<dCircuit::ComponentId>& selected = module_editor.Get_selection().components;
        this->shared_values.clear();
        for (const editor::SharedSetting setting : editor::Get_shared_settings(module, selected)) {
            this->shared_values.push_back(SharedValue{setting, editor::Get_shared_value(module, selected, setting)});
        }
        std::map<std::string, int> type_counts;
        for (const dCircuit::ComponentId id : selected) {
            type_counts[Get_type_name(module.components.at(id).type)]++;
        }
        std::vector<std::pair<int, std::string>> sorted_counts; // The most common type first
        for (const auto& [name, count] : type_counts) {
            sorted_counts.emplace_back(-count, name);
        }
        std::sort(sorted_counts.begin(), sorted_counts.end());
        this->selected_types.clear();
        for (const auto& [count, name] : sorted_counts) {
            this->selected_types += std::format("{}{} {}", this->selected_types.empty() ? "" : ", ", -count, name);
        }
        if (const auto& wires = module_editor.Get_selection().wires; !wires.empty()) {
            this->cable_label = module.wires.at(*std::min_element(wires.begin(), wires.end())).label;
        }
    }

    // Several components: the settings they all have can be changed for all of them in one step
    void PropertiesPanel::Draw_many(const dCircuit::Project& project, editor::ModuleEditor& module_editor) {
        const std::size_t count = module_editor.Get_selection().components.size();
        ImGui::Text("%zu components selected", count);
        ImGui::TextDisabled("%s", this->selected_types.c_str());

        if (!project.advanced_mode) { // Changing many at once is not for beginners
            return;
        }
        if (!this->shared_values.empty()) {
            // Very visible, so nobody changes 8 gates when they wanted to change one
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(1.0f, 0.93f, 0.78f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, WARNING_TEXT_COLOR);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 2.0f);
            if (ImGui::BeginChild("##many", ImVec2(-1.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY)) {
                ImGui::PushStyleColor(ImGuiCol_Text, WARNING_TEXT_COLOR);
                ImGui::TextWrapped("Editing ALL %zu components at once. A change here changes every one of them.", count);
                ImGui::PopStyleColor();
                std::optional<std::pair<editor::SharedSetting, std::uint64_t>> change;
                if (Begin_property_table("shared")) {
                    for (SharedValue& shared : this->shared_values) {
                        const std::string name = std::format("{} (all {})", editor::Get_setting_name(shared.setting), count);
                        if (shared.setting == editor::SharedSetting::STARTS_AT_ZERO) {
                            Begin_row(name.c_str());
                            bool is_on = shared.value == std::optional<std::uint64_t>{1};
                            if (ImGui::Checkbox(shared.value ? "##start" : "(different)##start", &is_on)) {
                                change = std::pair(shared.setting, is_on ? 1 : 0);
                            }
                        } else if (Shared_number_row(name.c_str(), shared.value)) {
                            change = std::pair(shared.setting, *shared.value);
                        }
                        if (!shared.value) {
                            ImGui::SetItemTooltip("They have different values now. A new value is used for all of them.");
                        }
                    }
                    ImGui::EndTable();
                }
                if (change) {
                    module_editor.Change_components(editor::Set_shared_value(module_editor.Get_module(), module_editor.Get_selection().components, change->first, change->second));
                }
                Error_text(module_editor.Get_message());
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(2);
        } else {
            ImGui::TextDisabled("They have no setting in common. Select components of one type to change them together.");
        }
        Draw_arrange_buttons(module_editor);
    }

    // Line up and spread evenly, also in the right-click menu
    void PropertiesPanel::Draw_arrange_buttons(editor::ModuleEditor& module_editor) {
        ImGui::Spacing();
        ImGui::TextDisabled("Line up");
        const std::array<std::pair<editor::Arrangement, const char*>, 8> buttons = {{
            {editor::Arrangement::LEFT, "Left"}, {editor::Arrangement::CENTER, "Center"}, {editor::Arrangement::RIGHT, "Right"},
            {editor::Arrangement::TOP, "Top"}, {editor::Arrangement::MIDDLE, "Middle"}, {editor::Arrangement::BOTTOM, "Bottom"},
            {editor::Arrangement::SPREAD_ACROSS, "Spread Across"}, {editor::Arrangement::SPREAD_DOWN, "Spread Down"}
        }};
        for (std::size_t i = 0; i < buttons.size(); i++) {
            const auto& [arrangement, label] = buttons[i];
            if (i == 6) {
                ImGui::TextDisabled("Same space between them");
            } else if (i % 3 != 0) {
                ImGui::SameLine();
            }
            if (i == 7) {
                ImGui::SameLine();
            }
            if (ImGui::Button(label)) {
                module_editor.Arrange(arrangement);
            }
            ImGui::SetItemTooltip("%s: %s", i < 6 ? "Line up" : "Spread", editor::Get_arrangement_name(arrangement));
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
        if (dCircuit::Is_underground(this->component.type)) {
            has_changed |= this->Draw_underground(module_editor);
        }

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
        const bool is_advanced = document.Get_project().advanced_mode; // The Easy Mode hides some options, unless they are already on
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
            has_changed |= this->Draw_parts(cable->part_widths, is_advanced);
        } else if (auto* constant = std::get_if<dCircuit::ConstantSettings>(&this->component.settings)) {
            has_changed |= Number_row("Bit width", constant->bit_width);
            has_changed |= Number_row("Value", constant->value);
            if (!ImGui::IsItemActive()) { // While typing it would cover the error message
                ImGui::SetItemTooltip("You can also type it as 0xABC or 0b101");
            }
            if (is_advanced || constant->is_hex || constant->is_binary) {
                Text_row("Hex", util::Format_hex(constant->value, constant->bit_width));
                if (constant->bit_width <= 16) { // Longer ones do not fit
                    Text_row("Binary", util::Format_binary(constant->value, constant->bit_width));
                }
                Begin_row("Shows");
                const std::array<const char*, 3> formats = {"Decimal", "Hex", "Binary"};
                const std::size_t shown = constant->is_binary ? 2 : (constant->is_hex ? 1 : 0);
                if (ImGui::BeginCombo("##shows", formats[shown])) {
                    for (std::size_t i = 0; i < formats.size(); i++) {
                        if (ImGui::Selectable(formats[i], i == shown)) {
                            constant->is_hex = i == 1;
                            constant->is_binary = i == 2;
                            has_changed = true;
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SetItemTooltip("How the value looks on the canvas.\nHex: 0x..., one digit per 4 bits. Binary: 0b..., one digit per bit, the box gets wider.");
            }
            Begin_row("Start");
            has_changed |= ImGui::Checkbox("Start at 0", &constant->starts_at_zero);
            ImGui::SetItemTooltip("Off: the value was always there, so the circuit starts in a state that fits it.\n"
                                  "On: it is 0 before the start and turns on in tick 0, like a switch.\n"
                                  "   The circuit sees this change, for example to make a pulse when it is switched on.");
        } else if (auto* clock = std::get_if<dCircuit::ClockSettings>(&this->component.settings)) {
            has_changed |= Number_row("Half period", clock->half_period);
            ImGui::SetItemTooltip("Ticks between two flips. Every gate needs 1 tick.");
        } else if (auto* memory = std::get_if<dCircuit::MemorySettings>(&this->component.settings)) {
            has_changed |= this->Draw_memory(*memory, document.Get_folder());
        } else if (auto* interaction = std::get_if<dCircuit::InteractionSettings>(&this->component.settings)) {
            if (this->component.type == ComponentType::LAMP) {
                has_changed |= Draw_lamp(*interaction, is_advanced);
            }
            const dCircuit::Module& module = document.Get_project().modules.at(this->shown_module);
            const bool follows_cable = dCircuit::Takes_cable_width(this->component.type)
                && std::any_of(module.wires.begin(), module.wires.end(), [this](const auto& entry) { return entry.second.to.component == this->component.id; });
            if (this->component.type == ComponentType::UNDERGROUND_OUT) { // Always the same as the entrance
                Text_row("Bit width", std::to_string(interaction->bit_width));
                ImGui::SetItemTooltip("An exit always has the bit width of its entrance");
            } else if (follows_cable) {
                Text_row("Bit width", std::to_string(interaction->bit_width));
                ImGui::SetItemTooltip("Always the bit width of the cable at its input");
            } else if (this->component.type != ComponentType::BUTTON && !interaction->is_color) { // A button is always only on or off
                has_changed |= Number_row("Bit width", interaction->bit_width);
                if (this->component.type == ComponentType::SWITCH) {
                    ImGui::SetItemTooltip("1 = a normal switch, on or off.\nMore = a number for a wide cable. Click on it in the simulation to type the number.");
                }
            }
            if (this->component.type == ComponentType::NUMBER_DISPLAY && (is_advanced || interaction->is_hex)) {
                Begin_row("Shows");
                has_changed |= ImGui::Checkbox("Hex", &interaction->is_hex);
                ImGui::SetItemTooltip("Shows the value as 0x..., with one digit per 4 bits");
            }
        } else if (auto* screen = std::get_if<dCircuit::ScreenSettings>(&this->component.settings)) {
            has_changed |= this->Draw_screen(*screen);
        } else if (auto* keypad = std::get_if<dCircuit::KeypadSettings>(&this->component.settings)) {
            has_changed |= this->Draw_keypad(*keypad);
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

    // UNDERGROUND_IN and UNDERGROUND_OUT: the name connects them
    bool PropertiesPanel::Draw_underground(editor::ModuleEditor& module_editor) {
        const dCircuit::Module& module = module_editor.Get_module();
        bool has_changed = false;
        std::set<std::string> entrance_names;
        dEditor::Selection whole_cable;
        for (const auto& [id, other] : module.components) {
            if (other.type == ComponentType::UNDERGROUND_IN) {
                entrance_names.insert(other.label);
            }
            if (dCircuit::Is_underground(other.type) && other.label == this->component.label) {
                whole_cable.components.insert(id);
            }
        }
        const std::size_t exit_count = static_cast<std::size_t>(std::count_if(whole_cable.components.begin(), whole_cable.components.end(), [&module](dCircuit::ComponentId id) {
            return module.components.at(id).type == ComponentType::UNDERGROUND_OUT;
        }));

        if (this->component.type == ComponentType::UNDERGROUND_OUT) {
            Begin_row("Entrance");
            const bool has_entrance = entrance_names.contains(this->component.label);
            if (ImGui::BeginCombo("##entrance", has_entrance ? this->component.label.c_str() : "(none)")) {
                for (const std::string& name : entrance_names) {
                    if (ImGui::Selectable(name.c_str(), name == this->component.label)) {
                        this->component.label = name;
                        has_changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("The signal of this entrance comes out here. The name of the exit is the name of the entrance.");
        } else {
            Text_row("Exits", std::to_string(exit_count));
            ImGui::SetItemTooltip("Place an Underground Exit and choose this name. Then the signal comes out there, without a wire.");
        }
        Begin_row("Cable");
        if (ImGui::Button("Select entrance and exits")) {
            module_editor.Select(whole_cable);
        }
        return has_changed;
    }

    // LAMP: on or off, or a color. And maybe a breakpoint
    // The Easy Mode only shows the color and the breakpoint if they are already on
    bool PropertiesPanel::Draw_lamp(dCircuit::InteractionSettings& lamp, bool is_advanced) {
        bool has_changed = false;
        if (!is_advanced && !lamp.is_color && !lamp.pauses) {
            return false;
        }
        Begin_row("Shows");
        const std::array<const char*, 2> kinds = {"On or off", "Color 0xRGB"};
        if (ImGui::BeginCombo("##kind", kinds[lamp.is_color ? 1 : 0])) {
            for (std::size_t i = 0; i < kinds.size(); i++) {
                if (ImGui::Selectable(kinds[i], (i == 1) == lamp.is_color)) {
                    lamp.is_color = i == 1;
                    lamp.bit_width = lamp.is_color ? dCircuit::COLOR_LAMP_BITS : 1;
                    has_changed = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("On or off: yellow when the value is not 0.\nColor: 12 bits 0xRGB, 4 bits each for red, green and blue. 0xF00 = red, 0xFFF = white");
        Begin_row("Breakpoint");
        has_changed |= ImGui::Checkbox("Pause when on", &lamp.pauses);
        ImGui::SetItemTooltip("The simulation pauses in the tick in which this lamp turns on (its value is no longer 0).\n"
                              "Run again to continue. This works in every module, also inside other modules.");
        return has_changed;
    }

    // SPLITTER and MERGER: one row for every part, to change its width or to remove it
    bool PropertiesPanel::Draw_parts(std::vector<int>& part_widths, bool is_advanced) {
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
            const int last_width = part_widths.empty() ? 1 : part_widths.back(); // Empty in a broken file
            part_widths.push_back(std::clamp(last_width, 1, std::max(dCircuit::MAX_BIT_WIDTH - total_width, 1)));
            has_changed = true;
        }
        ImGui::EndDisabled();
        if (is_advanced) {
            Begin_row("");
            if (ImGui::Button("Equal Pins...")) {
                this->new_part_count = static_cast<int>(part_widths.size());
                this->new_part_width = part_widths.empty() ? 1 : std::max(part_widths.front(), 1);
                ImGui::OpenPopup(EQUAL_PARTS_POPUP);
            }
            ImGui::SetItemTooltip("For example 8 pins with 1 bit each");
        }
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

    bool PropertiesPanel::Draw_keypad(dCircuit::KeypadSettings& keypad) const {
        bool has_changed = false;
        // A combo instead of buttons, so it also fits into a narrow panel
        Begin_row("Preset");
        if (ImGui::BeginCombo("##preset", "Load a preset")) {
            for (const circuit::KeypadPreset& preset : circuit::KEYPAD_PRESETS) {
                if (ImGui::Selectable(preset.name)) {
                    keypad.keys = preset.keys;
                    circuit::Change_key_codes(keypad, preset.codes);
                    has_changed = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Replaces the keys and their codes");

        Begin_row("Keys");
        Input_text_lines("##keys", keypad.keys, ImVec2(-1.0f, ImGui::GetTextLineHeight() * 5.0f + ImGui::GetStyle().FramePadding.y * 2.0f));
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            circuit::Fit_key_values(keypad);
            has_changed = true;
        }
        ImGui::SetItemTooltip("One line for every row of keys. The keys are separated by spaces, for example: 7 8 9 /");

        Begin_row("Codes");
        if (ImGui::BeginCombo("##codes", key_codes_texts[std::to_underlying(keypad.codes)])) {
            for (std::size_t i = 0; i < key_codes_texts.size(); i++) {
                if (ImGui::Selectable(key_codes_texts[i], i == std::to_underlying(keypad.codes))) {
                    circuit::Change_key_codes(keypad, static_cast<dCircuit::KeyCodes>(i));
                    has_changed = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("What a key sends:\nPosition: 0, 1, 2... row by row from the top left\nASCII: the code of its letter, 7 = 55, A = 65. Also Space, Enter, Back, Tab, Esc and Del.\nShift, Up, Down, Left and Right get 128 and up\nOwn values: a number for every key");
        has_changed |= Number_row("Key size", keypad.key_size);
        Begin_row("Keyboard");
        has_changed |= ImGui::Checkbox("Use the keyboard", &keypad.use_keyboard);
        ImGui::SetItemTooltip("While the simulation runs and the canvas has the focus, the real keyboard presses these keys:\n"
                              "letters, numbers and signs, and Space, Enter, Back, Tab, Esc, Del, Shift, Up, Down, Left and Right.\n"
                              "Keys like \"Start\" can only be clicked. This works in every module, also inside other modules.");

        const bool is_valid = circuit::Check_settings(this->component).empty(); // Not while the user is typing nonsense
        Text_row("Outputs", is_valid ? std::format("code: {}, valid: 1 bit", Format_count(static_cast<std::size_t>(circuit::Get_code_bits(keypad)), "bit")) : "-");
        if (is_valid) {
            has_changed |= this->Draw_key_codes(keypad);
        }
        return has_changed;
    }

    // Own values can be changed, the other ones are only shown
    bool PropertiesPanel::Draw_key_codes(dCircuit::KeypadSettings& keypad) const {
        Begin_row("");
        if (!ImGui::TreeNode("Code of every key")) {
            return false;
        }
        bool has_changed = false;
        const std::vector<std::string> labels = circuit::Get_key_labels(keypad);
        const std::vector<std::optional<std::uint64_t>> codes = circuit::Get_key_codes(keypad);
        for (std::size_t i = 0; i < labels.size(); i++) {
            ImGui::PushID(static_cast<int>(i)); // Two keys can have the same label
            if (keypad.codes == dCircuit::KeyCodes::OWN) {
                has_changed |= Number_row(labels[i].c_str(), keypad.values[i]);
            } else {
                Text_row(labels[i].c_str(), std::to_string(codes[i].value_or(0)));
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
        return has_changed;
    }

    bool PropertiesPanel::Draw_memory(dCircuit::MemorySettings& memory, const std::filesystem::path& project_folder) {
        bool has_changed = Number_row("Address bits", memory.address_bits);
        has_changed |= Number_row("Data bits", memory.data_bits);
        const bool is_valid = circuit::Check_settings(this->component).empty(); // Not while the user is typing nonsense
        Text_row("Size", is_valid ? sim::Get_memory_size_text(memory.address_bits, memory.data_bits) : "-");
        if (this->component.type == ComponentType::DISK) {
            return has_changed | this->Draw_disk(memory, project_folder, is_valid);
        }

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
        Begin_row("");
        if (ImGui::Button("Edit Content...")) {
            this->edit_request = this->component.id;
        }
        ImGui::SetItemTooltip("Write the content as hex numbers and save it as the file of this memory");
        if (memory.file_path.empty()) {
            Text_row("", "No file, starts with 0");
        } else {
            Draw_file_info(memory, project_folder, is_valid);
        }
        return has_changed;
    }

    // The file is typed, because it usually does not exist yet
    bool PropertiesPanel::Draw_disk(dCircuit::MemorySettings& memory, const std::filesystem::path& project_folder, bool is_valid) {
        bool has_changed = Number_row("Seek ticks", memory.seek_ticks);
        ImGui::SetItemTooltip("How long a read or write takes at a new address");
        has_changed |= Number_row("Next ticks", memory.next_ticks);
        ImGui::SetItemTooltip("How long it takes at the same address as the last access, or the one after it");
        has_changed |= Input_row("File", memory.file_path);
        ImGui::SetItemTooltip("Relative to the project folder. Writes are saved there: when the simulation pauses or stops,\n"
                              "and once a second while it runs. Every disk needs its own file.");
        if (engine::Can_show_file_dialog()) {
            Begin_row("");
            if (ImGui::Button("Use File...")) {
                this->file_request = this->component.id;
            }
            ImGui::SetItemTooltip("Choose a file that exists");
            ImGui::SameLine();
        } else {
            Begin_row("");
        }
        if (ImGui::Button("Edit Content...")) {
            this->edit_request = this->component.id;
        }
        ImGui::SetItemTooltip("Write the content as hex numbers and save it as the file of this disk");
        const std::filesystem::path path = project_folder / util::Text_to_path(memory.file_path);
        std::error_code ignored;
        if (!memory.file_path.empty() && !std::filesystem::exists(path, ignored)) {
            Text_row("", "New file, starts with 0");
        } else if (!memory.file_path.empty()) {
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
