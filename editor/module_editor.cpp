#include "module_editor.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <tuple>
#include <utility>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"
#include "actions.hpp"
#include "routing.hpp"

using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::PinDirection;
using dEditor::Mode;
using dEditor::Point;

// "Library-private" functions
namespace {
    const double PIN_REACH = 0.6;                 // In grid units. Pins are 1 grid unit apart, so more would be confusing
    const double DRAG_DISTANCE = 0.4;             // If the mouse moves less than this, it is still a click
    const std::size_t MAX_UNDO_STEPS = 100;
    const std::size_t MAX_UNDO_ITEMS = 1'000'000; // Components, wires and test steps of all steps together, so huge modules do not fill up the memory

    std::size_t Count_items(const Module& module) {
        std::size_t count = module.components.size() + module.wires.size();
        for (const dCircuit::ModuleTest& test : module.tests) {
            count += test.steps.size();
        }
        return count;
    }

    double Get_distance(const Point& a, const Point& b) {
        return std::hypot(a.x - b.x, a.y - b.y);
    }

    const dEditor::WireShape* Find_shape(const dEditor::Geometry& geometry, dCircuit::WireId id) {
        const auto found = std::find_if(geometry.wires.begin(), geometry.wires.end(), [id](const dEditor::WireShape& wire) { return wire.id == id; });
        return found == geometry.wires.end() ? nullptr : &*found;
    }

    // A meter fits to every cable, because it gets the width of the cable when it is connected.
    // Returns this width, or nothing if this wire does not go to a meter.
    std::optional<int> Get_meter_width(const dCircuit::Project& project, const Module& module, const dCircuit::PinRef& from, const dCircuit::PinRef& to) {
        const auto target = module.components.find(to.component);
        const auto source = module.components.find(from.component);
        if (target == module.components.end() || target->second.type != dCircuit::ComponentType::METER
            || source == module.components.end() || !circuit::Check_settings(source->second).empty()) {
            return std::nullopt;
        }
        const auto pin = circuit::Find_pin(project, module, from);
        return pin ? std::optional(pin->bit_width) : std::nullopt;
    }
}


namespace editor {

    // Changes and undo
    void ModuleEditor::Edit(const std::function<void(Module&)>& change) {
        Module before = this->Get_module();
        change(this->Get_editable_module());
        this->Finish_edit(std::move(before));
    }

    void ModuleEditor::Finish_edit(Module before) {
        this->Module_changed();
        if (this->Get_module() == before) {
            return;
        }
        this->edit_count++;
        this->redo_steps.clear();
        this->undo_steps.push_back(std::move(before));

        std::size_t item_count = 0;
        for (const Module& step : this->undo_steps) {
            item_count += Count_items(step);
        }
        while (this->undo_steps.size() > 1 && (this->undo_steps.size() > MAX_UNDO_STEPS || item_count > MAX_UNDO_ITEMS)) {
            item_count -= Count_items(this->undo_steps.front());
            this->undo_steps.erase(this->undo_steps.begin());
        }
    }

    void ModuleEditor::Module_changed() {
        this->revision++;
        this->selection_revision++;
        this->geometry_is_old = true;
        this->hovered_pin.reset();
        this->hovered_group.reset();

        const Module& module = this->Get_module();
        std::erase_if(this->selection.components, [&module](dCircuit::ComponentId id) { return !module.components.contains(id); });
        std::erase_if(this->selection.wires, [&module](dCircuit::WireId id) { return !module.wires.contains(id); });
    }

    void ModuleEditor::Restore(std::vector<Module>& from, std::vector<Module>& to) {
        this->Cancel();
        if (from.empty()) {
            return;
        }
        Module& module = this->Get_editable_module();
        // An id is never used twice. Otherwise wires in other modules could suddenly be connected to the wrong pin.
        const std::uint32_t next_id = std::max(module.next_id, from.back().next_id);
        to.push_back(std::move(module));
        module = std::move(from.back());
        module.next_id = next_id;
        from.pop_back();
        this->edit_count++;
        this->Module_changed();
    }

    void ModuleEditor::Undo() {
        this->Restore(this->undo_steps, this->redo_steps);
    }

    void ModuleEditor::Redo() {
        this->Restore(this->redo_steps, this->undo_steps);
    }

    const dEditor::Geometry& ModuleEditor::Get_geometry() {
        if (this->geometry_is_old) {
            this->geometry = Build_geometry(this->project, this->Get_module());
            this->geometry_is_old = false;
        }
        return this->geometry;
    }



    // Mouse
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
        this->moving_parts = dEditor::MovingParts{components, wires, {}};

        const auto get_key = [](const dCircuit::PinRef& pin) { return (static_cast<std::uint64_t>(pin.component) << 32) | pin.pin; };
        std::unordered_set<std::uint64_t> outputs;
        for (const dCircuit::WireId id : wires) {
            outputs.insert(get_key(module.wires.at(id).from));
        }
        for (const auto& [id, wire] : module.wires) {
            if (outputs.contains(get_key(wire.from))) {
                this->moving_parts.cables.insert(id);
            }
        }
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
            default:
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

        this->Cancel();
        this->Edit([&](Module& module) {
            dCircuit::Wire same_cable; // Its label and color are for all wires from this output
            for (const auto& [id, wire] : module.wires) {
                if (wire.from == from) {
                    same_cable = wire;
                    break;
                }
            }
            if (const auto meter_width = Get_meter_width(this->project, module, from, to)) {
                module.components.at(to.component).settings = dCircuit::InteractionSettings{*meter_width};
            }
            std::erase_if(module.wires, [&to](const auto& entry) { return entry.second.to == to; }); // The new wire replaces the old one
            const dCircuit::WireId id = circuit::Add_wire(this->project, module, from, to, bend_points);
            module.wires.at(id).label = same_cable.label;
            module.wires.at(id).color = same_cable.color;
            Clean_wire(this->project, module, id);
        });
    }

    std::vector<GridPos> ModuleEditor::Get_wire_draft_path() const {
        const dEditor::WireDraft& draft = this->wire_draft;
        std::vector<GridPos> points = draft.bend_points;
        if (!this->wire_end_pin && !this->wire_end_wire) {
            points.push_back(draft.end_pos); // The next click adds a bend point here, so show how it would look like then
        }
        const bool starts_at_output = draft.start.direction == PinDirection::OUTPUT;
        if (points.empty() && !this->free_way.empty()) {
            return circuit::Get_wire_path(starts_at_output ? draft.start_pos : draft.end_pos, starts_at_output ? draft.end_pos : draft.start_pos, this->free_way);
        }
        if (starts_at_output) {
            return circuit::Get_wire_path(draft.start_pos, draft.end_pos, points);
        }
        std::reverse(points.begin(), points.end());
        return circuit::Get_wire_path(draft.end_pos, draft.start_pos, points);
    }



    // Actions
    void ModuleEditor::Select(const dEditor::Selection& new_selection) {
        this->Cancel();
        this->selection = new_selection;
        this->selection_revision++;
    }

    void ModuleEditor::Select_all() {
        dEditor::Selection all;
        for (const auto& [id, component] : this->Get_module().components) {
            all.components.insert(id);
        }
        for (const auto& [id, wire] : this->Get_module().wires) {
            all.wires.insert(id);
        }
        this->Select(all);
    }

    void ModuleEditor::Delete_selected() {
        this->Cancel();
        if (!this->selection.Is_empty()) {
            this->Edit([this](Module& module) { Delete_selection(module, this->selection); });
        }
    }

    void ModuleEditor::Rotate() {
        if (this->mode == Mode::FLOATING) {
            Rotate_fragment(this->project, this->floating);
            this->floating_middle = Get_fragment_middle(this->project, this->floating);
            this->floating_revision++;
            return;
        }
        this->Cancel();
        if (!this->selection.components.empty()) {
            const std::unordered_set<dCircuit::ComponentId> components = this->Get_selected_with_contents();
            this->Edit([&](Module& module) { Rotate_components(this->project, module, components); });
        }
    }

    void ModuleEditor::Move_selected(const GridPos& offset) {
        this->Cancel();
        if (!this->selection.components.empty()) {
            const std::unordered_set<dCircuit::ComponentId> components = this->Get_selected_with_contents();
            this->Edit([&](Module& module) { Move_components(this->project, module, components, offset); });
        }
    }

    std::unordered_set<dCircuit::ComponentId> ModuleEditor::Get_selected_with_contents() {
        std::unordered_set<dCircuit::ComponentId> components = this->selection.components;
        Add_group_contents(this->Get_geometry(), components);
        return components;
    }

    dEditor::Fragment ModuleEditor::Copy_selected() {
        return Copy_selection(this->Get_module(), dEditor::Selection{this->Get_selected_with_contents(), {}});
    }

    dEditor::Fragment ModuleEditor::Cut_selected() {
        const dEditor::Fragment fragment = this->Copy_selected();
        this->Select(dEditor::Selection{this->Get_selected_with_contents(), this->selection.wires});
        this->Delete_selected();
        return fragment;
    }

    void ModuleEditor::Make_group() {
        this->Cancel();
        const dEditor::Geometry& shapes = this->Get_geometry();
        GridPos min = {std::numeric_limits<int>::max(), std::numeric_limits<int>::max()};
        GridPos max = {std::numeric_limits<int>::lowest(), std::numeric_limits<int>::lowest()};
        const auto add_point = [&min, &max](const GridPos& pos) {
            min = GridPos{std::min(min.x, pos.x), std::min(min.y, pos.y)};
            max = GridPos{std::max(max.x, pos.x), std::max(max.y, pos.y)};
        };
        for (const auto* list : {&shapes.components, &shapes.groups}) {
            for (const dEditor::ComponentShape& shape : *list) {
                if (this->selection.components.contains(shape.id)) {
                    add_point(shape.min);
                    add_point(shape.max);
                }
            }
        }
        if (min.x > max.x) {
            return; // Nothing is selected
        }
        for (const dEditor::WireShape& shape : shapes.wires) { // Wires can also go around the components
            const dCircuit::Wire& wire = this->Get_module().wires.at(shape.id);
            if (this->selection.components.contains(wire.from.component) && this->selection.components.contains(wire.to.component)) {
                std::for_each(shape.path.begin(), shape.path.end(), add_point);
            }
        }

        const int space = 2;
        GridPos size = {max.x - min.x + 2 * space, max.y - min.y + 2 * space};
        int title_height = circuit::Get_group_title_height(size);
        title_height = circuit::Get_group_title_height(GridPos{size.x, size.y + title_height}); // The title makes it higher
        size = GridPos{std::max(size.x, 8), size.y + title_height};
        const GridPos pos = {min.x - space, min.y - space - title_height};
        dCircuit::GroupSettings settings;
        settings.width = size.x;
        settings.height = size.y;
        dCircuit::ComponentId group = 0;
        this->Edit([&](Module& module) { group = circuit::Add_component(module, dCircuit::ComponentType::GROUP, pos, settings, "Group"); });
        this->Select(dEditor::Selection{{group}, {}});
    }

    void ModuleEditor::Start_floating(const dEditor::Fragment& fragment) {
        this->Cancel();
        this->message = Check_fragment(this->project, this->Get_module(), fragment);
        if (fragment.components.empty() || !this->message.empty()) {
            return;
        }
        this->floating = fragment;
        this->floating_middle = Get_fragment_middle(this->project, fragment);
        this->floating_revision++;
        this->mode = Mode::FLOATING;
    }

    GridPos ModuleEditor::Get_floating_offset() const {
        const GridPos pos = Snap_to_grid(this->mouse);
        return GridPos{pos.x - this->floating_middle.x, pos.y - this->floating_middle.y};
    }

    void ModuleEditor::Place_floating(bool keep) {
        if (this->mode != Mode::FLOATING) {
            return;
        }
        this->Edit([this](Module& module) { this->selection = Insert_fragment(module, this->floating, this->Get_floating_offset()); });
        if (!keep) {
            this->Cancel();
        }
    }

    bool ModuleEditor::Change_component(dCircuit::Component component) { // A copy, because Cancel can replace the whole module
        this->Cancel();
        const auto old_component = this->Get_module().components.find(component.id);
        if (old_component == this->Get_module().components.end() || old_component->second.type != component.type) {
            return false;
        }
        this->message = circuit::Check_settings(component);
        if (!this->message.empty()) {
            return false;
        }
        this->Edit([&](Module& module) {
            module.components.at(component.id) = component;
            Remove_lost_wires(this->project, module, component.id);
        });
        return true;
    }

    void ModuleEditor::Remove_cable_part(dCircuit::ComponentId id, std::size_t part) {
        this->Cancel();
        const auto component = this->Get_module().components.find(id);
        const auto* settings = component == this->Get_module().components.end() ? nullptr : std::get_if<dCircuit::CableSettings>(&component->second.settings);
        if (settings != nullptr && part < settings->part_widths.size() && settings->part_widths.size() > 1) {
            this->Edit([&](Module& module) { editor::Remove_cable_part(module, id, part); });
        }
    }

    void ModuleEditor::Set_cable_label(const std::string& label) {
        this->Cancel();
        this->Edit([&](Module& module) { Change_cables(module, this->selection.wires, [&label](dCircuit::Wire& wire) { wire.label = label; }); });
    }

    void ModuleEditor::Set_cable_color(dCircuit::CableColor color) {
        this->Cancel();
        this->Edit([&](Module& module) { Change_cables(module, this->selection.wires, [color](dCircuit::Wire& wire) { wire.color = color; }); });
    }

    void ModuleEditor::Rename_module(const std::string& name) {
        this->Cancel();
        this->Edit([&name](Module& module) { module.name = name; });
    }

    void ModuleEditor::Set_port_order(const std::vector<dCircuit::ComponentId>& ports) {
        this->Cancel();
        this->Edit([&ports](Module& module) { editor::Set_port_order(module, ports); });
    }

    void ModuleEditor::Set_tests(const std::vector<dCircuit::ModuleTest>& tests) {
        this->Cancel();
        this->Edit([&tests](Module& module) { module.tests = tests; });
    }

    void ModuleEditor::Sort_ports_by_position(PinDirection direction) {
        std::vector<const dCircuit::Component*> ports = circuit::Get_ports(this->Get_module(), direction);
        std::stable_sort(ports.begin(), ports.end(), [](const dCircuit::Component* left, const dCircuit::Component* right) {
            return std::tie(left->pos.y, left->pos.x) < std::tie(right->pos.y, right->pos.x);
        });
        std::vector<dCircuit::ComponentId> ids;
        for (const dCircuit::Component* port : ports) {
            ids.push_back(port->id);
        }
        this->Set_port_order(ids);
    }

    void ModuleEditor::Insert_extracted_module(const ExtractedModule& extracted, dCircuit::ModuleId new_module) {
        this->Cancel();
        dCircuit::ComponentId instance = 0;
        this->Edit([&](Module& module) { instance = editor::Insert_extracted_module(this->project, module, extracted, new_module); });
        this->Select(dEditor::Selection{{instance}, {}});
    }

    void ModuleEditor::Delete_instances(dCircuit::ModuleId other_module) {
        dEditor::Selection instances;
        for (const auto& [id, component] : this->Get_module().components) {
            const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings);
            if (settings != nullptr && settings->module_id == other_module) {
                instances.components.insert(id);
            }
        }
        this->Cancel();
        if (!instances.Is_empty()) {
            this->Edit([&instances](Module& module) { Delete_selection(module, instances); });
        }
    }
}
