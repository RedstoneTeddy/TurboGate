#include "port_list.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <utility>

#include "imgui/imgui.h"

#include "../circuit/pins.hpp"
#include "property_rows.hpp"

// "Library-private" functions
namespace {
    std::vector<dCircuit::ComponentId> Get_port_ids(const dCircuit::Module& module, dCircuit::PinDirection direction) {
        std::vector<dCircuit::ComponentId> ids;
        for (const dCircuit::Component* port : circuit::Get_ports(module, direction)) {
            ids.push_back(port->id);
        }
        return ids;
    }

    // Two small buttons. Returns -1 (up), 1 (down) or 0 (nothing)
    int Order_buttons(std::size_t index, std::size_t count) {
        int step = 0;
        ImGui::BeginDisabled(index == 0);
        if (ImGui::ArrowButton("up", ImGuiDir_Up)) {
            step = -1;
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::BeginDisabled(index + 1 >= count);
        if (ImGui::ArrowButton("down", ImGuiDir_Down)) {
            step = 1;
        }
        ImGui::EndDisabled();
        return step;
    }
}


namespace ui {

    void PortList::Update(const dCircuit::Module& module) {
        this->input_order = Get_port_ids(module, dCircuit::PinDirection::INPUT);
        this->output_order = Get_port_ids(module, dCircuit::PinDirection::OUTPUT);
    }

    void PortList::Draw(editor::ModuleEditor& module_editor, dCircuit::PinDirection direction) {
        const bool is_input = direction == dCircuit::PinDirection::INPUT;
        std::vector<dCircuit::ComponentId>& order = is_input ? this->input_order : this->output_order;
        ImGui::PushID(is_input ? "inputs" : "outputs");
        ImGui::SeparatorText(is_input ? "Inputs" : "Outputs");
        if (order.empty()) {
            ImGui::TextDisabled("None. They are under \"Module Pins\" in the library.");
        }

        const dCircuit::Module& module = module_editor.Get_module();
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float name_width = std::max(ImGui::GetContentRegionAvail().x - 2.0f * (ImGui::GetFrameHeight() + spacing), 1.0f);
        std::optional<std::size_t> moved; // This one changes its place with the next one
        bool is_finished = false;
        dCircuit::ComponentId clicked = 0;
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.0f, 0.5f));
        for (std::size_t i = 0; i < order.size(); i++) {
            const auto port = module.components.find(order[i]);
            if (port == module.components.end()) {
                continue; // It was deleted in this frame
            }
            const int bit_width = std::get<dCircuit::PortSettings>(port->second.settings).bit_width;
            const std::string name = std::format("{}{}###name", port->second.label, bit_width == 1 ? "" : std::format(" [{}]", bit_width));
            ImGui::PushID(static_cast<int>(order[i]));
            if (ImGui::Selectable(name.c_str(), false, 0, ImVec2(name_width, ImGui::GetFrameHeight()))) {
                clicked = order[i];
            }
            if (ImGui::IsItemActive()) { // Dragging: it follows the mouse, but the module only changes when the button is released
                if (ImGui::GetMousePos().y < ImGui::GetItemRectMin().y && i > 0) {
                    moved = i - 1;
                } else if (ImGui::GetMousePos().y > ImGui::GetItemRectMax().y && i + 1 < order.size()) {
                    moved = i;
                }
            }
            is_finished |= ImGui::IsItemDeactivated();
            ImGui::SetItemTooltip("Drag it up or down to sort the pins of the module.\nClick to select it.");
            ImGui::SameLine(0.0f, spacing);
            const int step = Order_buttons(i, order.size());
            if (step != 0) {
                moved = step < 0 ? i - 1 : i;
                is_finished = true;
            }
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        if (moved) {
            std::swap(order[*moved], order[*moved + 1]);
        }

        if (is_finished && order != Get_port_ids(module, direction)) {
            module_editor.Set_port_order(order);
        } else if (clicked != 0) {
            module_editor.Select(dEditor::Selection{{clicked}, {}});
        } else if (order.size() > 1) {
            if (ImGui::Button("Sort by Position")) {
                module_editor.Sort_ports_by_position(direction);
            }
            ImGui::SetItemTooltip("From top to bottom, like they are on the canvas");
        }
        ImGui::PopID();
    }

    bool PortList::Draw_position(editor::ModuleEditor& module_editor, const dCircuit::Component& port) {
        const dCircuit::PinDirection direction = port.type == dCircuit::ComponentType::MODULE_INPUT ? dCircuit::PinDirection::INPUT : dCircuit::PinDirection::OUTPUT;
        std::vector<dCircuit::ComponentId> order = Get_port_ids(module_editor.Get_module(), direction);
        const auto place = std::find(order.begin(), order.end(), port.id);
        const std::size_t index = static_cast<std::size_t>(place - order.begin());
        Begin_row("Position");
        const int step = Order_buttons(index, order.size());
        ImGui::SameLine();
        ImGui::Text("%zu of %zu", index + 1, order.size());
        ImGui::SetItemTooltip("Where this pin is on the module, from top to bottom");
        if (step == 0) {
            return false;
        }
        std::iter_swap(place, place + step);
        module_editor.Set_port_order(order);
        return true;
    }
}
