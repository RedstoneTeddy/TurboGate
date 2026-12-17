#include "live_view.hpp"

#include <algorithm>
#include <charconv>
#include <format>

#include "imgui/imgui.h"

#include "../circuit/instances.hpp"
#include "../editor/geometry.hpp"
#include "widgets.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    const char* const VALUE_POPUP = "value_of_switch";

    // 12 = 0xC = 0b1100
    std::string Format_value(std::uint64_t value, int bit_width) {
        if (bit_width == 1) {
            return std::to_string(value);
        }
        return std::format("{}\n0x{:0{}X}\n0b{:0{}b}", value, value, (bit_width + 3) / 4, value, bit_width);
    }

    // Understands 12, 0xC and 0b1100
    std::optional<std::uint64_t> Text_to_value(std::string text) {
        std::erase(text, ' ');
        int base = 10;
        if (text.starts_with("0x") || text.starts_with("0X")) {
            base = 16;
        } else if (text.starts_with("0b") || text.starts_with("0B")) {
            base = 2;
        }
        const char* start = text.data() + (base == 10 ? 0 : 2);
        const char* end = text.data() + text.size();
        std::uint64_t value = 0;
        const auto [position, error] = std::from_chars(start, end, value, base);
        return error == std::errc() && position == end ? std::optional(value) : std::nullopt;
    }

    // The pin which has the value of a switch, lamp...
    std::optional<dCircuit::PinInfo> Get_value_pin(const dCircuit::Component& component) {
        if (!render::Is_live(component.type)) {
            return std::nullopt;
        }
        dCircuit::PinInfo pin;
        pin.ref.component = component.id;
        const bool has_input = component.type == ComponentType::LAMP || component.type == ComponentType::NUMBER_DISPLAY || component.type == ComponentType::MODULE_OUTPUT;
        pin.ref.direction = has_input ? dCircuit::PinDirection::INPUT : dCircuit::PinDirection::OUTPUT;
        if (const auto* interaction = std::get_if<dCircuit::InteractionSettings>(&component.settings)) {
            pin.bit_width = interaction->bit_width;
        } else if (const auto* port = std::get_if<dCircuit::PortSettings>(&component.settings)) {
            pin.bit_width = port->bit_width;
        }
        return pin;
    }
}


namespace ui {

    void LiveView::Show_instance(const sim::Simulation& simulation, sim::InstanceIndex new_instance) {
        this->seen_start_count = simulation.Get_start_count();
        this->all_instances = simulation.Find_instances(simulation.Get_instance(new_instance).module_id);
        this->path.clear();
        this->instance = new_instance;
        this->is_prepared = false;
    }

    bool LiveView::Update(const sim::Simulation& simulation, const dCircuit::Module& new_module) {
        this->double_clicked_instance.reset();
        this->can_click = false;
        if (!simulation.Is_active()) {
            this->held_button.reset();
            return false;
        }
        this->module = &new_module;
        if (this->seen_start_count != simulation.Get_start_count()) { // The simulation was started again
            this->seen_start_count = simulation.Get_start_count();
            this->all_instances = simulation.Find_instances(new_module.id);
            this->path.clear();
            this->instance = this->all_instances.empty() ? std::nullopt : std::optional(this->all_instances.front());
            this->held_button.reset();
            this->is_prepared = false;
        }
        return this->instance.has_value();
    }

    // Above the canvas: [Instance 3 of 8] Main > Counter > Counter Bit #3
    std::optional<sim::InstanceIndex> LiveView::Draw_path(const sim::Simulation& simulation, const dCircuit::Project& project) {
        if (!this->instance) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("  \"%s\" does not use this module, so nothing is simulated here", project.modules.at(project.main_module).name.c_str());
            return std::nullopt;
        }
        if (*this->instance == sim::MAIN_INSTANCE) {
            return std::nullopt;
        }
        if (this->path.empty()) {
            this->path = Get_path(simulation, project, *this->instance);
        }

        ImGui::Dummy(ImVec2(2.0f, 0.0f));
        std::optional<sim::InstanceIndex> clicked;
        if (this->all_instances.size() > 1) {
            ImGui::SameLine();
            clicked = this->Draw_instance_list(simulation, project);
        }
        for (const PathPart& part : this->path) {
            ImGui::SameLine();
            if (part.instance == *this->instance) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(part.title.c_str());
            } else {
                if (ImGui::Button(std::format("{}###path_{}", part.title, part.instance).c_str())) {
                    clicked = part.instance;
                }
                ImGui::SetItemTooltip("Go back, and show where this is placed");
                ImGui::SameLine();
                ImGui::TextDisabled(">");
            }
        }
        return clicked;
    }

    // "Instance 3 of 8", to switch to another one directly
    std::optional<sim::InstanceIndex> LiveView::Draw_instance_list(const sim::Simulation& simulation, const dCircuit::Project& project) {
        std::optional<sim::InstanceIndex> clicked;
        const auto current = std::find(this->all_instances.begin(), this->all_instances.end(), *this->instance);
        const std::string preview = std::format("Instance {} of {}", current - this->all_instances.begin() + 1, this->all_instances.size());
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 11.0f);
        ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 25.0f, 0.0f), ImVec2(ImGui::GetFontSize() * 50.0f, ImGui::GetFontSize() * 20.0f));
        if (ImGui::BeginCombo("##instances", preview.c_str())) {
            ImGuiListClipper clipper; // Only the visible lines, because a memory can have thousands of flip-flops
            clipper.Begin(static_cast<int>(this->all_instances.size()));
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                    const sim::InstanceIndex index = this->all_instances[static_cast<std::size_t>(i)];
                    std::string text;
                    for (const PathPart& part : Get_path(simulation, project, index)) {
                        text += (text.empty() ? "" : " > ") + part.title;
                    }
                    if (ImGui::Selectable(std::format("{}###instance_{}", text, index).c_str(), index == *this->instance)) {
                        clicked = index;
                    }
                }
            }
            ImGui::EndCombo();
        }
        return clicked;
    }

    std::vector<LiveView::PathPart> LiveView::Get_path(const sim::Simulation& simulation, const dCircuit::Project& project, sim::InstanceIndex last) {
        std::vector<PathPart> path;
        sim::InstanceIndex index = last;
        while (index != sim::MAIN_INSTANCE) {
            const sim::ModuleInstance& current = simulation.Get_instance(index);
            const dCircuit::Module& parent = project.modules.at(simulation.Get_instance(current.parent).module_id);
            const auto numbers = circuit::Get_instance_numbers(parent);
            const auto number = numbers.find(current.component);
            path.push_back({index, circuit::Get_instance_title(project, parent.components.at(current.component), number == numbers.end() ? 0 : number->second)});
            index = current.parent;
        }
        path.push_back({sim::MAIN_INSTANCE, project.modules.at(project.main_module).name});
        std::reverse(path.begin(), path.end());
        return path;
    }



    // Mouse
    void LiveView::Handle_mouse(sim::Simulation& simulation, const dEditor::Geometry& geometry, const dEditor::Point& mouse, double reach, bool is_hovered) {
        if (this->held_button && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            this->Release_button(simulation);
        }
        if (!this->instance || !is_hovered) {
            return;
        }
        this->Draw_tooltip(simulation, geometry, mouse, reach);
        const auto id = editor::Find_component_at(geometry, mouse);
        if (!id) {
            return;
        }
        const dCircuit::Component& component = this->module->components.at(*id);
        const bool is_active = ImGui::IsItemActive(); // The button went down on the canvas

        if (const auto child = simulation.Get_child(*this->instance, *id)) {
            this->can_click = true;
            if (is_active && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                this->double_clicked_instance = child;
            }
        } else if (const auto node = simulation.Get_source(*this->instance, component)) {
            this->can_click = true;
            if (!is_active || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                return;
            }
            const int bit_width = Get_value_pin(component)->bit_width;
            if (component.type == ComponentType::BUTTON) {
                simulation.Set_source(*node, dSim::Get_bit_mask(bit_width));
                this->held_button = node;
            } else if (bit_width == 1) {
                simulation.Set_source(*node, simulation.Get_source_value(*node) ^ 1);
            } else {
                this->open_popup = true;
                this->edited_node = *node;
                this->edited_width = bit_width;
                this->value_text = std::to_string(simulation.Get_source_value(*node));
                this->value_error.clear();
            }
        }
    }

    void LiveView::Release_button(sim::Simulation& simulation) {
        if (this->held_button) {
            simulation.Set_source(*this->held_button, 0, true);
            this->held_button.reset();
        }
    }

    void LiveView::Draw_tooltip(sim::Simulation& simulation, const dEditor::Geometry& geometry, const dEditor::Point& mouse, double reach) {
        std::optional<dCircuit::PinInfo> pin = editor::Find_pin_at(geometry, mouse, 0.5);
        if (!pin && !editor::Find_component_at(geometry, mouse)) {
            if (const auto wire = editor::Find_wire_at(geometry, mouse, reach)) {
                const dCircuit::PinRef source = this->module->wires.at(wire->id).from;
                const auto found = std::find_if(geometry.pins.begin(), geometry.pins.end(), [&source](const dCircuit::PinInfo& other) { return other.ref == source; });
                pin = found == geometry.pins.end() ? std::nullopt : std::optional(*found);
            }
        }
        if (pin) {
            const std::string value = Format_value(simulation.Read(simulation.Get_signal(*this->instance, *pin)), pin->bit_width);
            ImGui::SetTooltip("%s%s%s", pin->name.c_str(), pin->name.empty() ? "" : ":\n", value.c_str());
        }
    }

    void LiveView::Draw_popup(sim::Simulation& simulation) {
        if (this->open_popup) {
            this->open_popup = false;
            ImGui::OpenPopup(VALUE_POPUP);
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f)); // The window of the canvas has none
        if (ImGui::BeginPopup(VALUE_POPUP)) {
            if (!simulation.Is_active()) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::Text("New value (%d bit):", this->edited_width);
            if (ImGui::IsWindowAppearing()) {
                ImGui::SetKeyboardFocusHere();
            }
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
            const bool pressed_enter = Input_text("##value", this->value_text, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            ImGui::SameLine();
            if (ImGui::Button("OK") || pressed_enter) {
                const std::optional<std::uint64_t> value = Text_to_value(this->value_text);
                if (!value) {
                    this->value_error = "Write a number like 12, 0xC or 0b1100";
                } else if (*value > dSim::Get_bit_mask(this->edited_width)) {
                    this->value_error = std::format("The biggest value is {}", dSim::Get_bit_mask(this->edited_width));
                } else {
                    simulation.Set_source(this->edited_node, *value);
                    ImGui::CloseCurrentPopup();
                }
            }
            Error_text(this->value_error);
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }



    // Drawing
    void LiveView::Update_colors(sim::Simulation& simulation, const dEditor::Geometry& geometry, const std::vector<render::SceneSignal>& scene_signals) {
        if (!this->is_prepared) { // Following all cables takes a moment, so it is only done once
            this->is_prepared = true;
            this->seen_values_revision = 0;
            this->signals.clear();
            for (const render::SceneSignal& signal : scene_signals) {
                this->signals.push_back(LiveSignal{simulation.Get_signal(*this->instance, signal.pin), signal.pin.bit_width > 1 && !signal.has_cable_color});
            }
            this->items.clear();
            for (const dEditor::ComponentShape& shape : geometry.components) {
                const dCircuit::Component& component = this->module->components.at(shape.id);
                if (const auto pin = Get_value_pin(component)) {
                    const glm::vec2 pos(shape.min.x, shape.min.y);
                    const glm::vec2 size = glm::vec2(shape.max.x, shape.max.y) - pos;
                    this->items.push_back(LiveItem{{&component, pos, size, 0, pin->bit_width}, simulation.Get_signal(*this->instance, *pin)});
                }
            }
        }
        if (this->seen_values_revision != simulation.Get_values_revision()) {
            this->seen_values_revision = simulation.Get_values_revision();
            this->colors.clear();
            for (const LiveSignal& signal : this->signals) {
                this->colors.push_back(render::Get_signal_color(simulation.Read(signal.signal), signal.is_blue));
            }
            this->signal_colors.Upload(this->colors);
        }
    }

    void LiveView::Draw(const sim::Simulation& simulation, render::CanvasRenderer& renderer, const render::CanvasMesh& circuit_mesh,
                        const render::Camera& camera, const render::Framebuffer& target) {
        renderer.Draw_mesh(circuit_mesh, camera, target, &this->signal_colors);

        // These change their shape and text, so they are built again in every frame. But only the visible ones.
        const glm::vec2 half_size = glm::vec2(target.Get_width(), target.Get_height()) * static_cast<float>(0.5 / camera.zoom);
        const glm::vec2 min = glm::vec2(camera.center) - half_size;
        const glm::vec2 max = glm::vec2(camera.center) + half_size;
        std::vector<render::LiveComponent> visible_components;
        for (const LiveItem& item : this->items) {
            render::LiveComponent component = item.component;
            const glm::vec2 end = component.pos + component.size;
            if (end.x > min.x && end.y > min.y && component.pos.x < max.x && component.pos.y < max.y) {
                component.value = simulation.Read(item.signal);
                visible_components.push_back(component);
            }
        }
        this->items_mesh.Upload(render::Build_live_scene(visible_components, renderer.Get_font()));
        renderer.Draw_mesh(this->items_mesh, camera, target);
    }
}
