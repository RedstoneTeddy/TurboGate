#include "actions.hpp"

#include <algorithm>
#include <functional>
#include <numeric>
#include <optional>
#include <unordered_map>
#include <utility>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/sorting.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"

using dCircuit::Component;
using dCircuit::ComponentId;
using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::Project;
using dCircuit::Wire;
using dEditor::Rectangle;

// "Library-private" functions
namespace {
    GridPos Get_space(const Project& project, const Component& component) { // How much it needs on the canvas
        return circuit::Check_settings(component).empty() ? circuit::Get_rotated_size(project, component) : GridPos{};
    }

    void Add_component_to_area(const Project& project, const Component& component, Rectangle& area) {
        area.Add(component.pos, component.pos + Get_space(project, component));
    }

    // Turns the position clockwise. The top left corner of the rectangle stays at the same place,
    // so after 4 rotations everything is exactly where it was before.
    GridPos Rotate_pos(const GridPos& pos, const Rectangle& area) {
        return GridPos{area.min.x + area.max.y - pos.y, area.min.y + pos.x - area.min.x};
    }

    // A comment is never rotated, so its size stays the same. Only its middle goes around the area.
    GridPos Get_comment_middle(const Project& project, const Component& comment) {
        const GridPos size = circuit::Get_size(project, comment);
        return comment.pos + GridPos{size.x / 2, size.y / 2};
    }

    // What turns. Of the comments, only the middle counts. Otherwise the area changes its shape with every rotation.
    void Add_to_turning_area(const Project& project, const Component& component, Rectangle& area) {
        if (component.type == dCircuit::ComponentType::COMMENT) {
            area.Add(Get_comment_middle(project, component));
        } else {
            Add_component_to_area(project, component, area);
        }
    }

    void Rotate_component(const Project& project, Component& component, const Rectangle& area) {
        if (component.type == dCircuit::ComponentType::COMMENT) {
            const GridPos middle = Get_comment_middle(project, component);
            component.pos = component.pos + Rotate_pos(middle, area) - middle;
            return;
        }
        const int height = Get_space(project, component).y;
        component.pos = Rotate_pos(component.pos + GridPos{0, height}, area); // The bottom left corner is the new top left one
        if (auto* group = std::get_if<dCircuit::GroupSettings>(&component.settings)) { // Its title should always be at the top
            std::swap(group->width, group->height);
            return;
        }
        component.rotation = static_cast<dCircuit::Rotation>((std::to_underlying(component.rotation) + 1) % std::to_underlying(dCircuit::Rotation::COUNT));
    }

    bool Is_on_one_line(const GridPos& a, const GridPos& b, const GridPos& c) {
        return (a.x == b.x && b.x == c.x) || (a.y == b.y && b.y == c.y);
    }

    // Writes the real corners of the path into the bend points, without useless ones
    void Clean_bend_points(Wire& wire, const GridPos& from, const GridPos& to) {
        if (wire.bend_points.empty()) {
            return; // Still finds its way by itself
        }
        std::vector<GridPos> clean;
        for (const GridPos& point : circuit::Get_wire_path(from, to, wire.bend_points)) {
            // If the wire goes forward and back on the same line, or just straight on, the point in the middle is useless
            while (clean.size() >= 2 && Is_on_one_line(clean[clean.size() - 2], clean.back(), point)) {
                clean.pop_back();
            }
            if (clean.empty() || clean.back() != point) {
                clean.push_back(point);
            }
        }
        wire.bend_points.clear();
        if (clean.size() > 2) {
            wire.bend_points.assign(clean.begin() + 1, clean.end() - 1);
        }
    }

    // If a pin moves, the bend point next to it has to follow. Otherwise the wire gets a new corner every time.
    void Follow_pin(GridPos& bend_point, const GridPos& old_pin, const GridPos& new_pin) {
        if (bend_point.y == old_pin.y) {
            bend_point.y = new_pin.y;
        } else if (bend_point.x == old_pin.x) {
            bend_point.x = new_pin.x;
        }
    }

    // Changes the components, and then all wires connected to them. "connected_wires" has to contain all of these.
    // "change_component" and "change_pos" do the same with a component and with a bend point.
    // "only_moved" means that nothing was rotated, so the wires to other components can keep their shape.
    void Change_positions(const Project& project, Module& module, const std::unordered_set<ComponentId>& ids, const std::unordered_set<dCircuit::WireId>& connected_wires, bool only_moved,
                          const std::function<void(Component&)>& change_component, const std::function<GridPos(const GridPos&)>& change_pos) {
        std::unordered_map<dCircuit::WireId, std::optional<circuit::WirePins>> old_pins; // Wires without bend points find their way by themselves
        for (const dCircuit::WireId id : connected_wires) {
            const Wire& wire = module.wires.at(id);
            if (!wire.bend_points.empty()) {
                old_pins[id] = circuit::Find_wire_pins(project, module, wire);
            }
        }

        for (const ComponentId id : ids) {
            if (const auto component = module.components.find(id); component != module.components.end()) {
                change_component(component->second);
            }
        }

        for (const auto& [id, old] : old_pins) {
            Wire& wire = module.wires.at(id);
            if (ids.contains(wire.from.component) && ids.contains(wire.to.component)) {
                for (GridPos& point : wire.bend_points) {
                    point = change_pos(point);
                }
                continue;
            }
            const auto pins = circuit::Find_wire_pins(project, module, wire);
            if (!old || !pins) {
                continue; // A broken wire
            }
            if (only_moved) {
                Follow_pin(wire.bend_points.front(), old->from.pos, pins->from.pos);
                Follow_pin(wire.bend_points.back(), old->to.pos, pins->to.pos);
            }
            Clean_bend_points(wire, pins->from.pos, pins->to.pos);
        }
    }

    // Types that have the same pins, or nearly. A component can only change to a type of its own family.
    const std::vector<std::vector<dCircuit::ComponentType>> TYPE_FAMILIES = {
        {dCircuit::ComponentType::AND, dCircuit::ComponentType::OR, dCircuit::ComponentType::XOR, dCircuit::ComponentType::NAND,
         dCircuit::ComponentType::NOR, dCircuit::ComponentType::XNOR, dCircuit::ComponentType::NOT, dCircuit::ComponentType::BUFFER},
        {dCircuit::ComponentType::SWITCH, dCircuit::ComponentType::BUTTON},
        {dCircuit::ComponentType::LAMP, dCircuit::ComponentType::NUMBER_DISPLAY, dCircuit::ComponentType::METER, dCircuit::ComponentType::NULL_OUTPUT},
        {dCircuit::ComponentType::RAM, dCircuit::ComponentType::ROM},
    };

    const std::vector<dCircuit::ComponentType>* Find_family(dCircuit::ComponentType type) {
        for (const std::vector<dCircuit::ComponentType>& family : TYPE_FAMILIES) {
            if (std::find(family.begin(), family.end(), type) != family.end()) {
                return &family;
            }
        }
        return nullptr;
    }
}


namespace editor {

    std::unordered_set<dCircuit::WireId> Find_connected_wires(const Module& module, const std::unordered_set<ComponentId>& ids) {
        std::unordered_set<dCircuit::WireId> found;
        for (const auto& [id, wire] : module.wires) {
            if (ids.contains(wire.from.component) || ids.contains(wire.to.component)) {
                found.insert(id);
            }
        }
        return found;
    }

    std::unordered_set<dCircuit::WireId> Find_cables(const Module& module, const std::unordered_set<dCircuit::WireId>& ids) {
        std::unordered_set<std::uint64_t> outputs;
        for (const dCircuit::WireId id : ids) {
            outputs.insert(dCircuit::Get_pin_key(module.wires.at(id).from));
        }
        std::unordered_set<dCircuit::WireId> found;
        for (const auto& [id, wire] : module.wires) {
            if (outputs.contains(dCircuit::Get_pin_key(wire.from))) {
                found.insert(id);
            }
        }
        return found;
    }

    void Move_components(const Project& project, Module& module, const std::unordered_set<ComponentId>& ids, const GridPos& offset) {
        Move_components(project, module, ids, Find_connected_wires(module, ids), offset);
    }

    void Move_components(const Project& project, Module& module, const std::unordered_set<ComponentId>& ids,
                         const std::unordered_set<dCircuit::WireId>& connected_wires, const GridPos& offset) {
        const auto move = [&offset](const GridPos& pos) { return pos + offset; };
        Change_positions(project, module, ids, connected_wires, true, [&move](Component& component) { component.pos = move(component.pos); }, move);
    }

    void Rotate_components(const Project& project, Module& module, const std::unordered_set<ComponentId>& ids) {
        Rectangle area;
        for (const ComponentId id : ids) {
            Add_to_turning_area(project, module.components.at(id), area);
        }
        Change_positions(
            project, module, ids, Find_connected_wires(module, ids), false,
            [&](Component& component) { Rotate_component(project, component, area); },
            [&](const GridPos& pos) { return Rotate_pos(pos, area); }
        );
    }

    void Delete_selection(Module& module, const dEditor::Selection& selection) {
        std::erase_if(module.wires, [&selection](const auto& entry) {
            const Wire& wire = entry.second;
            return selection.wires.contains(wire.id) || selection.components.contains(wire.from.component) || selection.components.contains(wire.to.component);
        });
        std::erase_if(module.components, [&selection](const auto& entry) { return selection.components.contains(entry.first); });
    }

    void Move_wire_line(const Project& project, Module& module, const dEditor::WireHit& hit, const GridPos& offset) {
        Wire& wire = module.wires.at(hit.id);
        const auto pins = circuit::Find_wire_pins(project, module, wire);
        if (!pins) {
            return;
        }
        std::vector<GridPos> path = circuit::Get_wire_path(pins->from.pos, pins->to.pos, wire.bend_points);
        if (hit.line + 1 >= path.size()) {
            return;
        }

        const bool is_horizontal = path[hit.line].y == path[hit.line + 1].y;
        const GridPos line = path[hit.line + 1] - path[hit.line];
        const int direction = (is_horizontal ? line.x : line.y) > 0 ? 1 : -1;
        const GridPos step = is_horizontal ? GridPos{direction, 0} : GridPos{0, direction};

        // The pins do not move. So if the line starts or ends at a pin, a short piece stays there.
        std::size_t start = hit.line;
        if (start + 2 == path.size()) {
            path.insert(path.end() - 1, path.back() - step);
        }
        if (start == 0) {
            path.insert(path.begin() + 1, path.front() + step);
            start = 1;
        }
        for (const std::size_t i : {start, start + 1}) {
            if (is_horizontal) {
                path[i].y += offset.y;
            } else {
                path[i].x += offset.x;
            }
        }
        wire.bend_points.assign(path.begin() + 1, path.end() - 1);
        Clean_bend_points(wire, pins->from.pos, pins->to.pos);
    }

    void Resize_group(Component& group, const dEditor::GroupHit& edges, const GridPos& offset) {
        auto& settings = std::get<dCircuit::GroupSettings>(group.settings);
        const auto resize = [](int& pos, int& size, bool is_start, bool is_end, int change) {
            if (is_start) { // The other edge stays where it is
                const int new_size = std::clamp(size - change, dCircuit::MIN_GROUP_SIZE, dCircuit::MAX_GROUP_SIZE);
                pos += size - new_size;
                size = new_size;
            } else if (is_end) {
                size = std::clamp(size + change, dCircuit::MIN_GROUP_SIZE, dCircuit::MAX_GROUP_SIZE);
            }
        };
        resize(group.pos.x, settings.width, edges.left, edges.right, offset.x);
        resize(group.pos.y, settings.height, edges.top, edges.bottom, offset.y);
    }

    void Clean_wire(const Project& project, Module& module, dCircuit::WireId id) {
        Wire& wire = module.wires.at(id);
        if (const auto pins = circuit::Find_wire_pins(project, module, wire)) {
            Clean_bend_points(wire, pins->from.pos, pins->to.pos);
        }
    }

    void Remove_lost_wires(const Project& project, Module& module, ComponentId id) {
        const std::vector<dCircuit::PinInfo> pins = circuit::Get_pins(project, module.components.at(id));
        const auto is_lost = [&](const dCircuit::PinRef& ref) {
            return ref.component == id && std::none_of(pins.begin(), pins.end(), [&ref](const dCircuit::PinInfo& pin) { return pin.ref == ref; });
        };
        std::erase_if(module.wires, [&](const auto& entry) { return is_lost(entry.second.from) || is_lost(entry.second.to); });
    }

    void Keep_connected_inputs(const Project& project, Module& module, const Component& old_component) {
        const auto* old_gate = std::get_if<dCircuit::GateSettings>(&old_component.settings);
        const auto* new_gate = std::get_if<dCircuit::GateSettings>(&module.components.at(old_component.id).settings);
        if (old_gate == nullptr || new_gate == nullptr || new_gate->input_count >= old_gate->input_count || new_gate->input_count < 1) {
            return;
        }
        const auto is_input_of_gate = [&old_component](const dCircuit::PinRef& pin) {
            return pin.component == old_component.id && pin.direction == dCircuit::PinDirection::INPUT;
        };
        std::vector<bool> is_connected(static_cast<std::size_t>(old_gate->input_count), false);
        for (const auto& [id, wire] : module.wires) {
            if (is_input_of_gate(wire.to) && wire.to.pin < is_connected.size()) {
                is_connected[wire.to.pin] = true;
            }
        }
        // Which old inputs stay: remove free ones from the bottom, then connected ones from the bottom
        std::vector<std::uint32_t> staying(is_connected.size());
        std::iota(staying.begin(), staying.end(), 0u);
        const std::size_t wanted = static_cast<std::size_t>(new_gate->input_count);
        for (const bool remove_connected : {false, true}) {
            for (std::size_t i = staying.size(); i-- > 0 && staying.size() > wanted;) {
                if (is_connected[staying[i]] == remove_connected) {
                    staying.erase(staying.begin() + static_cast<std::ptrdiff_t>(i));
                }
            }
        }
        std::vector<dCircuit::WireId> moved;
        for (auto& [id, wire] : module.wires) {
            if (!is_input_of_gate(wire.to)) {
                continue;
            }
            const auto found = std::find(staying.begin(), staying.end(), wire.to.pin);
            const std::uint32_t new_pin = found == staying.end() ? static_cast<std::uint32_t>(is_connected.size()) // Does not exist: Remove_lost_wires deletes it
                                                                 : static_cast<std::uint32_t>(found - staying.begin());
            if (new_pin != wire.to.pin) {
                wire.to.pin = new_pin;
                moved.push_back(id);
            }
        }
        for (const dCircuit::WireId id : moved) {
            if (module.wires.contains(id) && module.wires.at(id).to.pin < wanted) {
                Clean_wire(project, module, id); // Its end moved, so some corners may be useless now
            }
        }
    }

    void Remove_cable_part(Module& module, ComponentId id, std::size_t part) {
        Component& component = module.components.at(id);
        std::vector<int>& part_widths = std::get<dCircuit::CableSettings>(component.settings).part_widths;
        part_widths.erase(part_widths.begin() + static_cast<std::ptrdiff_t>(part));

        const bool is_splitter = component.type == dCircuit::ComponentType::SPLITTER;
        const auto get_part_pin = [&](Wire& wire) -> dCircuit::PinRef& { return is_splitter ? wire.from : wire.to; };
        std::erase_if(module.wires, [&](auto& entry) {
            const dCircuit::PinRef& pin = get_part_pin(entry.second);
            return pin.component == id && pin.pin == part;
        });
        for (auto& [wire_id, wire] : module.wires) {
            dCircuit::PinRef& pin = get_part_pin(wire);
            if (pin.component == id && pin.pin > part) {
                pin.pin--;
            }
        }
    }

    void Set_port_order(Module& module, const std::vector<ComponentId>& ports) {
        for (std::size_t i = 0; i < ports.size(); i++) {
            std::get<dCircuit::PortSettings>(module.components.at(ports[i]).settings).order = static_cast<int>(i);
        }
    }

    void Change_cables(Module& module, const std::unordered_set<dCircuit::WireId>& ids, const std::function<void(Wire&)>& change) {
        for (const dCircuit::WireId id : Find_cables(module, ids)) {
            change(module.wires.at(id));
        }
    }

    std::vector<dCircuit::ComponentType> Get_type_changes(const Module& module, const std::unordered_set<ComponentId>& ids) {
        std::vector<const Component*> components;
        for (const ComponentId id : ids) {
            if (const auto component = module.components.find(id); component != module.components.end()) {
                components.push_back(&component->second);
            }
        }
        if (components.empty() || components.size() != ids.size()) {
            return {};
        }
        const std::vector<dCircuit::ComponentType>* family = Find_family(components.front()->type);
        const auto is_in_family = [family](const Component* component) { return Find_family(component->type) == family; };
        if (family == nullptr || !std::all_of(components.begin(), components.end(), is_in_family)) {
            return {};
        }
        std::vector<dCircuit::ComponentType> types;
        for (const dCircuit::ComponentType type : *family) {
            const auto fits = [type](const Component* component) {
                return circuit::Check_settings(*component).empty() && circuit::Check_settings(Convert_component(*component, type)).empty();
            };
            const auto has_type = [type](const Component* component) { return component->type == type; };
            const bool is_new = !std::all_of(components.begin(), components.end(), has_type);
            if (is_new && std::all_of(components.begin(), components.end(), fits)) {
                types.push_back(type);
            }
        }
        std::sort(types.begin(), types.end());
        return types;
    }

    Component Convert_component(Component component, dCircuit::ComponentType type) {
        if (Find_family(component.type) != Find_family(type) || Find_family(type) == nullptr) {
            component.type = type;
            component.settings = circuit::Get_default_settings(type);
            return component;
        }
        component.type = type;
        if (auto* gate = std::get_if<dCircuit::GateSettings>(&component.settings)) {
            const bool has_one_input = type == dCircuit::ComponentType::NOT || type == dCircuit::ComponentType::BUFFER;
            gate->input_count = has_one_input ? 1 : std::max(gate->input_count, 2);
            gate->delay = type == dCircuit::ComponentType::BUFFER ? gate->delay : 1;
        }
        if (auto* interaction = std::get_if<dCircuit::InteractionSettings>(&component.settings)) {
            if (type != dCircuit::ComponentType::LAMP) {
                interaction->is_color = false;
                interaction->pauses = false;
            }
            interaction->is_hex = type == dCircuit::ComponentType::NUMBER_DISPLAY && interaction->is_hex;
        }
        return component;
    }

    dEditor::Fragment Create_fragment(const Module& module, dCircuit::ComponentType type) {
        return Create_fragment(module, type, circuit::Get_default_settings(type));
    }

    dEditor::Fragment Create_fragment(const Module& module, dCircuit::ComponentType type, const dCircuit::ComponentSettings& settings) {
        Component component;
        component.id = 1; // Gets a new one when it is placed
        component.type = type;
        component.settings = settings;
        if (dCircuit::Is_module_pin(type)) { // These need a name
            const bool is_input = type == dCircuit::ComponentType::MODULE_INPUT;
            const std::size_t count = circuit::Get_ports(module, is_input ? dCircuit::PinDirection::INPUT : dCircuit::PinDirection::OUTPUT).size();
            component.label = (is_input ? "In " : "Out ") + std::to_string(count + 1);
        } else if (type == dCircuit::ComponentType::COMMENT) {
            component.label = NEW_COMMENT_TEXT;
        } else if (type == dCircuit::ComponentType::UNDERGROUND_IN) {
            std::size_t count = 0;
            for (const auto& [id, other] : module.components) {
                count += other.type == dCircuit::ComponentType::UNDERGROUND_IN ? 1 : 0;
            }
            component.label = Find_unique_name("Cable " + std::to_string(count + 1), [&module](const std::string& name) {
                return std::any_of(module.components.begin(), module.components.end(), [&name](const auto& entry) {
                    return entry.second.type == dCircuit::ComponentType::UNDERGROUND_IN && entry.second.label == name;
                });
            });
        } else if (type == dCircuit::ComponentType::UNDERGROUND_OUT) {
            // Most of the time the user wants an exit for the entrance that was placed last
            const Component* newest = nullptr;
            for (const auto& [id, other] : module.components) {
                if (other.type == dCircuit::ComponentType::UNDERGROUND_IN && (newest == nullptr || id > newest->id)) {
                    newest = &other;
                }
            }
            if (newest != nullptr) {
                component.label = newest->label;
                component.settings = newest->settings;
            }
        }
        return dEditor::Fragment{{component}, {}};
    }

    dEditor::Fragment Copy_selection(const Module& module, const dEditor::Selection& selection) {
        dEditor::Fragment fragment;
        // Sorted, so the copies are numbered in the same order as the originals
        for (const Component* component : circuit::Sort_by_id(module.components)) {
            if (selection.components.contains(component->id)) {
                fragment.components.push_back(*component);
            }
        }
        // All wires between the components, even if only the components are selected
        for (const Wire* wire : circuit::Sort_by_id(module.wires)) {
            if (selection.components.contains(wire->from.component) && selection.components.contains(wire->to.component)) {
                fragment.wires.push_back(*wire);
            }
        }
        return fragment;
    }

    void Rotate_fragment(const Project& project, dEditor::Fragment& fragment) {
        Rectangle area;
        for (const Component& component : fragment.components) {
            Add_to_turning_area(project, component, area);
        }
        for (Component& component : fragment.components) {
            Rotate_component(project, component, area);
        }
        for (Wire& wire : fragment.wires) {
            for (GridPos& point : wire.bend_points) {
                point = Rotate_pos(point, area);
            }
        }
    }

    GridPos Get_fragment_middle(const Project& project, const dEditor::Fragment& fragment) {
        if (fragment.components.empty()) {
            return GridPos{};
        }
        Rectangle area;
        for (const Component& component : fragment.components) {
            Add_component_to_area(project, component, area);
        }
        return area.min + GridPos{area.Get_size().x / 2, area.Get_size().y / 2};
    }

    std::string Check_fragment(const Project& project, const Module& module, const dEditor::Fragment& fragment) {
        for (const Component& component : fragment.components) {
            if (module.id == project.main_module && dCircuit::Is_module_pin(component.type)) {
                return "The main module can not have module pins. Use a Switch or a Lamp, or open another module";
            }
            if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings)) {
                if (!project.modules.contains(settings->module_id)) {
                    return "This module does not exist anymore";
                }
                if (circuit::Contains_module(project, settings->module_id, module.id)) {
                    return "A module can not contain itself";
                }
            }
        }
        return "";
    }

    dEditor::Selection Insert_fragment(Module& module, const dEditor::Fragment& fragment, const GridPos& offset) {
        // New pins of the module come after the existing ones
        std::unordered_map<dCircuit::ComponentType, int> next_order;
        for (const auto& [id, component] : module.components) {
            if (const auto* port = std::get_if<dCircuit::PortSettings>(&component.settings)) {
                next_order[component.type] = std::max(next_order[component.type], port->order + 1);
            }
        }

        // A copied Underground Cable gets a new name, so it does not take the exits of the original one. Pasted exits without
        // their entrance keep the name, so they are more exits of the existing cable.
        std::unordered_map<std::string, std::string> new_names;
        for (const Component& component : fragment.components) {
            if (component.type == dCircuit::ComponentType::UNDERGROUND_IN && !component.label.empty() && !new_names.contains(component.label)) {
                new_names[component.label] = Find_unique_name(component.label, [&](const std::string& name) {
                    const bool in_module = std::any_of(module.components.begin(), module.components.end(), [&name](const auto& entry) {
                        return entry.second.type == dCircuit::ComponentType::UNDERGROUND_IN && entry.second.label == name;
                    });
                    const bool is_taken = std::any_of(new_names.begin(), new_names.end(), [&name](const auto& entry) { return entry.second == name; });
                    return in_module || is_taken;
                });
            }
        }

        dEditor::Selection inserted;
        std::unordered_map<ComponentId, ComponentId> new_ids;
        for (Component component : fragment.components) {
            if (const auto new_name = new_names.find(component.label); new_name != new_names.end() && dCircuit::Is_underground(component.type)) {
                component.label = new_name->second;
            }
            const ComponentId old_id = component.id;
            component.id = module.next_id++;
            component.pos = component.pos + offset;
            if (auto* port = std::get_if<dCircuit::PortSettings>(&component.settings)) {
                port->order = next_order[component.type]++;
            }
            new_ids[old_id] = component.id;
            inserted.components.insert(component.id);
            module.components.emplace(component.id, std::move(component));
        }
        for (Wire wire : fragment.wires) {
            wire.id = module.next_id++;
            wire.from.component = new_ids.at(wire.from.component);
            wire.to.component = new_ids.at(wire.to.component);
            for (GridPos& point : wire.bend_points) {
                point = point + offset;
            }
            module.wires.emplace(wire.id, std::move(wire));
        }
        return inserted;
    }

    std::string Find_unique_name(const std::string& name, const std::function<bool(const std::string&)>& is_used) {
        std::string unique_name = name;
        for (int number = 2; is_used(unique_name); number++) {
            unique_name = name + " " + std::to_string(number);
        }
        return unique_name;
    }
}
