#include "module_editor.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"
#include "actions.hpp"
#include "routing.hpp"

// The part of the ModuleEditor that reacts to the mouse: selecting, dragging and drawing wires

using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::PinDirection;
using dEditor::Mode;
using dEditor::Point;

// "Library-private" functions
namespace {
    const double PIN_REACH = 0.6;     // In grid units. Pins are 1 grid unit apart, so more would be confusing
    const double DRAG_DISTANCE = 0.4; // If the mouse moves less than this, it is still a click

    double Get_distance(const Point& a, const Point& b) {
        return std::hypot(a.x - b.x, a.y - b.y);
    }

    const dEditor::WireShape* Find_shape(const dEditor::Geometry& geometry, dCircuit::WireId id) {
        const auto found = std::find_if(geometry.wires.begin(), geometry.wires.end(), [id](const dEditor::WireShape& wire) { return wire.id == id; });
        return found == geometry.wires.end() ? nullptr : &*found;
    }

    // A meter, a null output, a cable node or an underground entrance fits to every cable, because it gets the width of the cable when it is connected.
    // Returns this width, or nothing if this wire does not go to one of them.
    std::optional<int> Get_meter_width(const dCircuit::Project& project, const Module& module, const dCircuit::PinRef& from, const dCircuit::PinRef& to) {
        const auto target = module.components.find(to.component);
        const auto source = module.components.find(from.component);
        if (target == module.components.end() || (target->second.type != dCircuit::ComponentType::METER && target->second.type != dCircuit::ComponentType::NULL_OUTPUT
                                                     && target->second.type != dCircuit::ComponentType::CABLE_NODE
                                                     && target->second.type != dCircuit::ComponentType::UNDERGROUND_IN)
            || source == module.components.end() || !circuit::Check_settings(source->second).empty()) {
            return std::nullopt;
        }
        const auto pin = circuit::Find_pin(project, module, from);
        return pin ? std::optional(pin->bit_width) : std::nullopt;
    }
}


namespace editor {

    // Selecting and dragging
    void ModuleEditor::Mouse_down(const Point& new_mouse, double new_wire_reach, bool keep) {
        this->message.clear();
        this->wire_reach = new_wire_reach;
        this->Mouse_move(new_mouse);

        if (this->mode == Mode::FLOATING) {
            this->Place_floating(keep);
            return;
        }
        if (this->mode == Mode::WIRE) {
            this->Click_with_wire();
            return;
        }

        this->Cancel(); // In case a "mouse up" got lost
        this->press_pos = new_mouse;
        const dEditor::Geometry& shapes = this->Get_geometry();
        if (const auto pin = Find_pin_at(shapes, new_mouse, PIN_REACH)) {
            this->Start_wire(pin->ref, pin->pos);
            this->is_first_press = true;
        } else if (const auto component = Find_component_at(shapes, new_mouse)) {
            this->Press_component(*component, keep);
        } else if (const auto wire = Find_wire_at(shapes, new_mouse, new_wire_reach)) {
            this->Press_wire(*wire, keep);
        } else if (const auto group = Find_group_at(shapes, new_mouse, new_wire_reach)) {
            this->Press_component(group->id, keep);
            if (group->Is_edge()) {
                this->pressed_edge = group;
            }
        } else {
            this->mode = Mode::SELECTION_BOX;
        }
    }

    void ModuleEditor::Press_component(dCircuit::ComponentId id, bool keep) {
        const bool was_selected = this->selection.components.contains(id);
        if (keep && was_selected) {
            this->selection.components.erase(id);
            this->selection_revision++;
            return;
        }
        if (!was_selected) {
            if (!keep) {
                this->selection = {};
            }
            this->selection.components.insert(id);
            this->selection_revision++;
        }
        this->pressed_component = id;
        this->pressed_wire.reset();
        this->pressed_edge.reset();
        this->mode = Mode::PRESSED;
    }

    void ModuleEditor::Press_wire(const dEditor::WireHit& hit, bool keep) {
        if (keep) {
            if (this->selection.wires.erase(hit.id) == 0) {
                this->selection.wires.insert(hit.id);
            }
            this->selection_revision++;
            return;
        }
        // Dragging a selected wire moves it. Dragging any other wire starts a new one there.
        this->pressed_wire = hit;
        this->mode = Mode::PRESSED;
        if (!this->selection.wires.contains(hit.id)) {
            this->selection = {};
            this->selection_revision++;
        }
    }

    void ModuleEditor::Mouse_move(const Point& new_mouse) {
        this->mouse = new_mouse;
        if (this->mode == Mode::PRESSED && Get_distance(new_mouse, this->press_pos) > DRAG_DISTANCE) {
            this->Start_dragging();
        }

        if (this->Is_dragging()) {
            const GridPos offset = Snap_to_grid(Point{new_mouse.x - this->press_pos.x, new_mouse.y - this->press_pos.y});
            if (offset == this->drag_offset) {
                return;
            }
            this->drag_offset = offset;
            this->Move_parts(offset);
        } else if (this->mode == Mode::WIRE) {
            this->Update_wire_end();
        } else if (this->mode == Mode::IDLE) {
            const dEditor::Geometry& shapes = this->Get_geometry();
            this->hovered_pin = Find_pin_at(shapes, new_mouse, PIN_REACH);
            this->hovered_group = Find_group_at(shapes, new_mouse, this->wire_reach);
            if (this->hovered_group && (this->hovered_pin || Find_component_at(shapes, new_mouse) || Find_wire_at(shapes, new_mouse, this->wire_reach))) {
                this->hovered_group.reset(); // Something is in front of it
            }
        } else {
            this->hovered_pin.reset();
            this->hovered_group.reset();
        }
    }

    void ModuleEditor::Start_dragging() {
        this->drag_offset = GridPos{};
        if (!this->pressed_wire) {
            if (this->pressed_edge) {
                this->Start_moving(Mode::RESIZE_GROUP, {this->pressed_edge->id}, {});
                return;
            }
            const std::unordered_set<dCircuit::ComponentId> components = this->Get_selected_with_contents();
            this->Start_moving(Mode::MOVE, components, Find_connected_wires(this->Get_module(), components));
            return;
        }

        const dEditor::WireHit hit = *this->pressed_wire;
        if (this->selection.wires.contains(hit.id)) {
            this->Start_moving(Mode::MOVE_LINE, {}, {hit.id});
            return;
        }
        // A new wire from the same output. It copies the path up to this point.
        const std::vector<GridPos> path = Find_shape(this->Get_geometry(), hit.id)->path;
        this->Start_wire(this->Get_module().wires.at(hit.id).from, path.front());
        this->wire_draft.bend_points.assign(path.begin() + 1, path.begin() + static_cast<std::ptrdiff_t>(hit.line) + 1);
        this->wire_draft.bend_points.push_back(hit.pos);
        this->is_first_press = true;
    }

    void ModuleEditor::Start_moving(Mode new_mode, const std::unordered_set<dCircuit::ComponentId>& components, const std::unordered_set<dCircuit::WireId>& wires) {
        const Module& module = this->Get_module();
        this->before_drag = module;
        this->mode = new_mode;
        this->drag_number++;
        this->moving_parts = dEditor::MovingParts{components, wires, Find_cables(module, wires)};
        this->moving_places = Find_places(this->Get_geometry(), this->moving_parts);
    }

    // Only touches what moves. In a huge module, everything else would take too long to do it in every step.
    void ModuleEditor::Move_parts(const GridPos& offset) {
        Module& module = this->Get_editable_module();
        for (const dCircuit::ComponentId id : this->moving_parts.components) {
            module.components.at(id) = this->before_drag.components.at(id);
        }
        for (const dCircuit::WireId id : this->moving_parts.wires) {
            module.wires.at(id) = this->before_drag.wires.at(id);
        }
        if (this->mode == Mode::MOVE) {
            Move_components(this->project, module, this->moving_parts.components, this->moving_parts.wires, offset);
        } else if (this->mode == Mode::RESIZE_GROUP) {
            Resize_group(module.components.at(this->pressed_edge->id), *this->pressed_edge, offset);
        } else {
            Move_wire_line(this->project, module, *this->pressed_wire, offset);
        }

        const bool was_old = this->geometry_is_old;
        this->Module_changed();
        if (was_old) { // Something else was changed too
            this->moving_places = Find_places(this->Get_geometry(), this->moving_parts);
        } else {
            Update_geometry(this->project, module, this->geometry, this->moving_places);
            this->geometry_is_old = false;
        }
    }

    void ModuleEditor::Mouse_up(const Point& new_mouse, bool keep) {
        this->Mouse_move(new_mouse);
        switch (this->mode) {
            case Mode::PRESSED: // Just a click, so only this one is selected now
                if (!keep) {
                    this->selection = {};
                    if (this->pressed_wire) {
                        this->selection.wires.insert(this->pressed_wire->id);
                    } else {
                        this->selection.components.insert(this->pressed_component);
                    }
                    this->selection_revision++;
                }
                this->mode = Mode::IDLE;
                break;
            case Mode::MOVE:
                Find_free_ways(this->project, this->Get_editable_module(), this->moving_parts.components);
                [[fallthrough]];
            case Mode::MOVE_LINE:
            case Mode::RESIZE_GROUP:
                this->mode = Mode::IDLE;
                this->Finish_edit(std::move(this->before_drag));
                break;
            case Mode::SELECTION_BOX: {
                dEditor::Selection found;
                if (Get_distance(new_mouse, this->press_pos) > DRAG_DISTANCE) {
                    found = Find_in_rectangle(this->Get_geometry(), this->press_pos, new_mouse);
                }
                if (keep) {
                    found.components.insert(this->selection.components.begin(), this->selection.components.end());
                    found.wires.insert(this->selection.wires.begin(), this->selection.wires.end());
                }
                this->Select(found);
                break;
            }
            case Mode::WIRE:
                // There are two ways to draw a wire: drag it from pin to pin, or click on both pins
                if (this->is_first_press) {
                    this->is_first_press = false;
                    if (this->wire_draft.end_pos != this->wire_draft.start_pos) {
                        this->Click_with_wire();
                    }
                }
                break;
            case Mode::IDLE:
            case Mode::FLOATING: // The click has already placed it in Mouse_down
                break;
        }
    }

    void ModuleEditor::Cancel() {
        if (this->Is_dragging()) {
            this->Get_editable_module() = std::move(this->before_drag);
            this->Module_changed();
        }
        if (this->mode == Mode::FLOATING) {
            this->floating = {};
            this->floating_revision++;
        }
        this->mode = Mode::IDLE;
        this->is_first_press = false;
    }



    // Drawing a wire
    void ModuleEditor::Start_wire(const dCircuit::PinRef& pin, const GridPos& pos) {
        this->mode = Mode::WIRE;
        this->wire_draft = dEditor::WireDraft{pin, pos, {}, pos, ""};
        this->Update_wire_end();
    }

    void ModuleEditor::Update_wire_end() {
        const dEditor::Geometry& shapes = this->Get_geometry();
        const dCircuit::PinRef start = this->wire_draft.start;
        const bool starts_at_input = start.direction == PinDirection::INPUT;

        this->message.clear();
        this->wire_draft.error.clear();
        this->wire_draft.end_pos = Snap_to_grid(this->mouse);
        this->wire_end_wire.reset();
        this->free_way.clear();
        this->wire_end_pin = Find_pin_at(shapes, this->mouse, PIN_REACH);
        this->hovered_pin = this->wire_end_pin;
        if (this->wire_end_pin && this->wire_end_pin->ref == start) {
            this->wire_end_pin.reset();
            this->wire_draft.end_pos = this->wire_draft.start_pos;
            return;
        }

        dCircuit::PinRef other_pin;
        if (this->wire_end_pin) {
            this->wire_draft.end_pos = this->wire_end_pin->pos;
            other_pin = this->wire_end_pin->ref;
        } else {
            if (starts_at_input) { // It can also end at another wire. Then the input gets the same signal.
                this->wire_end_wire = Find_wire_at(shapes, this->mouse, this->wire_reach);
            }
            if (!this->wire_end_wire) {
                return;
            }
            this->wire_draft.end_pos = this->wire_end_wire->pos;
            other_pin = this->Get_module().wires.at(this->wire_end_wire->id).from;
        }

        if (start.direction == other_pin.direction) {
            this->wire_draft.error = starts_at_input ? "Both pins are inputs" : "Both pins are outputs";
        } else {
            const dCircuit::PinRef& from = starts_at_input ? other_pin : start;
            const dCircuit::PinRef& to = starts_at_input ? start : other_pin;
            const bool fits_to_every_cable = Get_meter_width(this->project, this->Get_module(), from, to).has_value();
            this->wire_draft.error = fits_to_every_cable ? "" : circuit::Check_wire(this->project, this->Get_module(), from, to);
        }
        if (this->wire_end_pin && this->wire_draft.error.empty() && this->wire_draft.bend_points.empty()) {
            const dCircuit::PinInfo start_pin = {start, this->wire_draft.start_pos, this->wire_end_pin->bit_width, ""};
            this->free_way = starts_at_input
                ? Find_free_way(shapes, this->Get_module(), *this->wire_end_pin, start_pin)
                : Find_free_way(shapes, this->Get_module(), start_pin, *this->wire_end_pin);
        }
    }

    void ModuleEditor::Click_with_wire() {
        if (!this->wire_draft.error.empty()) {
            this->message = this->wire_draft.error;
            return; // The user can still try another pin
        }
        if (this->wire_end_pin) {
            this->Connect(this->wire_end_pin->ref, {});
        } else if (this->wire_end_wire) {
            const dEditor::WireHit hit = *this->wire_end_wire;
            const std::vector<GridPos>& path = Find_shape(this->Get_geometry(), hit.id)->path;
            std::vector<GridPos> way_back = {hit.pos}; // Along the other wire to its output
            for (std::size_t i = hit.line; i > 0; i--) {
                way_back.push_back(path[i]);
            }
            this->Connect(this->Get_module().wires.at(hit.id).from, way_back);
        } else {
            std::vector<GridPos>& points = this->wire_draft.bend_points;
            if (this->wire_draft.end_pos != (points.empty() ? this->wire_draft.start_pos : points.back())) {
                points.push_back(this->wire_draft.end_pos);
            }
        }
    }

    void ModuleEditor::Connect(const dCircuit::PinRef& other_pin, const std::vector<GridPos>& more_points) {
        const bool starts_at_input = this->wire_draft.start.direction == PinDirection::INPUT;
        const dCircuit::PinRef from = starts_at_input ? other_pin : this->wire_draft.start;
        const dCircuit::PinRef to = starts_at_input ? this->wire_draft.start : other_pin;
        std::vector<GridPos> bend_points = this->wire_draft.bend_points;
        bend_points.insert(bend_points.end(), more_points.begin(), more_points.end());
        if (starts_at_input) {
            std::reverse(bend_points.begin(), bend_points.end());
        }
        if (bend_points.empty()) {
            bend_points = this->free_way;
        }
        WirePlan plan;
        if (this->many_wires && this->wire_end_pin && this->wire_end_pin->ref == other_pin) {
            plan = this->Get_wire_plan();
        }
        if (plan.wires.empty() || plan.wires.front() != std::pair(from, to)) {
            plan = WirePlan{{{from, to}}, {}, 0}; // Only the drawn wire
        }

        this->Cancel();
        this->Edit([&](Module& module) {
            std::unordered_set<dCircuit::WireId> more_wires;
            for (const auto& [plan_from, plan_to] : plan.wires) {
                dCircuit::Wire same_cable; // Its label and color are for all wires from this output
                for (const auto& [id, wire] : module.wires) {
                    if (wire.from == plan_from) {
                        same_cable = wire;
                        break;
                    }
                }
                if (const auto meter_width = Get_meter_width(this->project, module, plan_from, plan_to)) {
                    module.components.at(plan_to.component).settings = dCircuit::InteractionSettings{*meter_width};
                }
                const dCircuit::PinRef& target = plan_to;
                std::erase_if(module.wires, [&target](const auto& entry) { return entry.second.to == target; }); // The new wire replaces the old one
                const bool is_drawn = more_wires.empty() && plan_from == from && plan_to == to;
                dCircuit::WireId id = 0;
                try {
                    id = circuit::Add_wire(this->project, module, plan_from, plan_to, is_drawn ? bend_points : std::vector<GridPos>{});
                } catch (const std::invalid_argument&) {
                    plan.skipped++; // The plan only looks at the bit widths
                    continue;
                }
                module.wires.at(id).label = same_cable.label;
                module.wires.at(id).color = same_cable.color;
                if (is_drawn) {
                    Clean_wire(this->project, module, id);
                } else {
                    more_wires.insert(id);
                }
            }
            editor::Find_new_ways(this->project, module, more_wires); // The others find their own way
        });
        if (plan.skipped > 0) {
            this->message = std::to_string(plan.skipped) + (plan.skipped == 1 ? " pin was" : " pins were") + " left out, because the bit widths do not fit";
        }
    }

    WirePlan ModuleEditor::Get_wire_plan() const {
        if (this->mode != Mode::WIRE || !this->wire_end_pin || !this->project.advanced_mode) {
            return {};
        }
        return Plan_many_wires(this->project, this->Get_module(), this->wire_draft.start, this->wire_end_pin->ref, this->selection.components);
    }

    std::vector<GridPos> ModuleEditor::Get_wire_draft_path() const {
        const dEditor::WireDraft& draft = this->wire_draft;
        const bool starts_at_input = draft.start.direction == PinDirection::INPUT;
        std::vector<GridPos> points = draft.bend_points;
        if (!this->wire_end_pin && !this->wire_end_wire) {
            points.push_back(draft.end_pos); // The next click adds a bend point here, so show how it would look like then
        }
        if (points.empty()) {
            points = this->free_way; // Already goes from the output to the input, like every finished wire
        } else if (starts_at_input) {
            std::reverse(points.begin(), points.end());
        }
        return starts_at_input ? circuit::Get_wire_path(draft.end_pos, draft.start_pos, points) : circuit::Get_wire_path(draft.start_pos, draft.end_pos, points);
    }
}
