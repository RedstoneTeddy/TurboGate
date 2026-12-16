#include "properties_panel.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "imgui/imgui.h"

#include "../circuit/pins.hpp"
#include "widgets.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    // Starts a new row with a name on the left. The widget comes into the right column.
    void Begin_row(const char* name) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", name);
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1.0f);
    }

    void Text_row(const char* name, const std::string& value) {
        Begin_row(name);
        ImGui::TextWrapped("%s", value.c_str());
    }

    // These return true when the user is done, and not after every letter
    bool Number_row(const char* name, int& value) {
        Begin_row(name);
        ImGui::InputInt((std::string("##") + name).c_str(), &value);
        return ImGui::IsItemDeactivatedAfterEdit();
    }

    bool Number_row(const char* name, std::uint64_t& value) {
        Begin_row(name);
        const std::uint64_t step = 1;
        ImGui::InputScalar((std::string("##") + name).c_str(), ImGuiDataType_U64, &value, &step);
        return ImGui::IsItemDeactivatedAfterEdit();
    }

    bool Input_row(const char* name, std::string& value) {
        Begin_row(name);
        ui::Input_text((std::string("##") + name).c_str(), value);
        return ImGui::IsItemDeactivatedAfterEdit();
    }

    std::string Part_widths_to_text(const std::vector<int>& widths) {
        std::string text;
        for (const int width : widths) {
            text += (text.empty() ? "" : ", ") + std::to_string(width);
        }
        return text;
    }

    // "4, 4" gives {4, 4}, and "8x1" gives 8 times 1
    std::vector<int> Text_to_part_widths(const std::string& text) {
        std::vector<int> widths;
        const char* position = text.c_str();
        const auto read_number = [&position]() { // -1 = there is no number
            char* end = nullptr;
            const long number = std::strtol(position, &end, 10);
            const bool is_number = end != position;
            position = end;
            return is_number ? static_cast<int>(std::clamp(number, 0L, 1000L)) : -1;
        };
        while (*position != '\0') {
            const int number = read_number();
            if (number == -1) {
                position++; // A comma or something else
            } else if (*position == 'x' || *position == 'X') {
                position++;
                const int width = read_number();
                widths.insert(widths.end(), static_cast<std::size_t>(std::min(number, dCircuit::MAX_BIT_WIDTH + 1)), width);
            } else {
                widths.push_back(number);
            }
        }
        return widths;
    }
}


namespace ui {

    void PropertiesPanel::Draw(const char* title, editor::Document& document, dCircuit::ModuleId module_id, bool can_edit) {
        if (ImGui::Begin(title)) {
            ImGui::BeginDisabled(!can_edit);
            if (!document.Get_project().modules.contains(module_id)) {
                ImGui::TextDisabled("No module is open");
            } else {
                editor::ModuleEditor& module_editor = document.Get_editor(module_id);
                const dEditor::Selection& selection = module_editor.Get_selection();
                const std::size_t selected_count = selection.components.size() + selection.wires.size();
                const dCircuit::ComponentId selected_component = selected_count == 1 && !selection.components.empty() ? *selection.components.begin() : 0;

                const bool is_old = this->shown_module != module_id || this->shown_component != selected_component || this->shown_revision != document.Get_revision();
                if (is_old) {
                    this->shown_module = module_id;
                    this->shown_component = selected_component;
                    this->shown_revision = document.Get_revision();
                    this->module_name = module_editor.Get_module().name;
                    if (selected_component != 0) {
                        this->component = module_editor.Get_module().components.at(selected_component);
                        if (const auto* cable = std::get_if<dCircuit::CableSettings>(&this->component.settings)) {
                            this->part_widths = Part_widths_to_text(cable->part_widths);
                        }
                    }
                }

                if (selected_count > 0 && selected_component == 0) {
                    ImGui::Text("%zu components", selection.components.size());
                    ImGui::Text("%zu wires", selection.wires.size());
                } else if (ImGui::BeginTable("properties", 2, ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.42f);
                    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.58f);
                    ImGui::PushID(static_cast<int>(selected_component)); // So a text field never continues with another component
                    if (selected_component == 0) {
                        this->Draw_module(document.Get_project(), module_editor);
                    } else {
                        this->Draw_component(document.Get_project(), module_editor);
                    }
                    ImGui::PopID();
                    ImGui::EndTable();
                }
                if (selected_component != 0) {
                    Error_text(module_editor.Get_message());
                }
            }
            ImGui::EndDisabled();
        }
        ImGui::End();
    }

    void PropertiesPanel::Draw_module(const dCircuit::Project& project, editor::ModuleEditor& module_editor) {
        const dCircuit::Module& module = module_editor.Get_module();
        if (Input_row("Module", this->module_name) && !this->module_name.empty()) {
            module_editor.Rename_module(this->module_name);
        }
        if (module.id == project.main_module) {
            Text_row("", "(main module)");
        }
        Text_row("Components", std::to_string(module.components.size()));
        Text_row("Wires", std::to_string(module.wires.size()));

        const auto get_port_names = [&module](dCircuit::PinDirection direction) {
            std::string names;
            for (const dCircuit::Component* port : circuit::Get_ports(module, direction)) {
                const int bit_width = std::get<dCircuit::PortSettings>(port->settings).bit_width;
                names += (names.empty() ? "" : "\n") + port->label + (bit_width == 1 ? "" : " [" + std::to_string(bit_width) + "]");
            }
            return names.empty() ? std::string("-") : names;
        };
        Text_row("Inputs", get_port_names(dCircuit::PinDirection::INPUT));
        Text_row("Outputs", get_port_names(dCircuit::PinDirection::OUTPUT));
    }

    void PropertiesPanel::Draw_component(const dCircuit::Project& project, editor::ModuleEditor& module_editor) {
        Text_row("Type", Get_type_name(this->component.type));
        bool has_changed = Input_row("Name", this->component.label);
        has_changed |= this->Draw_settings(project);

        Begin_row("Direction");
        if (ImGui::Button("Rotate (R)")) {
            module_editor.Rotate();
        } else if (has_changed) {
            module_editor.Change_component(this->component);
        }
    }

    bool PropertiesPanel::Draw_settings(const dCircuit::Project& project) {
        bool has_changed = false;
        if (auto* gate = std::get_if<dCircuit::GateSettings>(&this->component.settings)) {
            has_changed |= Number_row("Bit width", gate->bit_width);
            if (this->component.type != ComponentType::NOT && this->component.type != ComponentType::BUFFER) {
                has_changed |= Number_row("Inputs", gate->input_count);
            }
        } else if (auto* cable = std::get_if<dCircuit::CableSettings>(&this->component.settings)) {
            if (Input_row("Parts", this->part_widths)) {
                cable->part_widths = Text_to_part_widths(this->part_widths);
                has_changed = true;
            }
            ImGui::SetItemTooltip("The bits of every part, lowest bits first.\n\"4, 4\" = two parts with 4 bits, \"8x1\" = eight parts with 1 bit");
        } else if (auto* constant = std::get_if<dCircuit::ConstantSettings>(&this->component.settings)) {
            has_changed |= Number_row("Bit width", constant->bit_width);
            has_changed |= Number_row("Value", constant->value);
        } else if (auto* clock = std::get_if<dCircuit::ClockSettings>(&this->component.settings)) {
            has_changed |= Number_row("Half period", clock->half_period);
            ImGui::SetItemTooltip("Ticks between two flips. Every gate needs 1 tick.");
        } else if (auto* memory = std::get_if<dCircuit::MemorySettings>(&this->component.settings)) {
            has_changed |= Number_row("Address bits", memory->address_bits);
            has_changed |= Number_row("Data bits", memory->data_bits);
            has_changed |= Input_row("File", memory->file_path);
            ImGui::SetItemTooltip("Loaded when the simulation starts, for example memory/program.bin. Empty = all 0");
        } else if (auto* interaction = std::get_if<dCircuit::InteractionSettings>(&this->component.settings)) {
            has_changed |= Number_row("Bit width", interaction->bit_width);
        } else if (auto* port = std::get_if<dCircuit::PortSettings>(&this->component.settings)) {
            has_changed |= Number_row("Bit width", port->bit_width);
            has_changed |= Number_row("Order", port->order);
            ImGui::SetItemTooltip("The pins of the module are sorted by this number, from top to bottom");
        } else if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&this->component.settings)) {
            const auto module = project.modules.find(settings->module_id);
            Text_row("Module", module == project.modules.end() ? "does not exist anymore" : module->second.name);
        }
        return has_changed;
    }
}
