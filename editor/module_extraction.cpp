#include "module_extraction.hpp"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <tuple>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/sorting.hpp"
#include "../circuit/validation.hpp"
#include "actions.hpp"
#include "geometry.hpp"
#include "routing.hpp"

using dCircuit::Component;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::PinInfo;
using dCircuit::Project;
using dCircuit::Wire;

// "Library-private" functions
namespace {
    const int PORT_SPACE = 8;           // Between the pins and the components, so the wires have enough space
    const int PORT_WIDTH = 4;
    const int PORT_DISTANCE = 3;        // From one pin to the next one
    const int MAX_SEARCH_DISTANCE = 40; // For a free place, in grid units

    struct Crossing { // One signal that goes through the border
        PinInfo source;
        std::vector<Wire> wires;
        GridPos inner_pos; // The highest pin inside, so the new pins are in the same order as the old wires
        std::string name;
    };
    using CrossingMap = std::map<dCircuit::PinRef, Crossing>; // One for every source

    bool Is_lower(const GridPos& left, const GridPos& right) {
        return std::tie(left.y, left.x) < std::tie(right.y, right.x);
    }

    // The best name the user has already given to this signal, or nothing
    std::string Find_name(const Module& module, const Wire& wire, const PinInfo& from, const PinInfo& to) {
        const Component& source = module.components.at(wire.from.component);
        const Component& target = module.components.at(wire.to.component);
        if (!wire.label.empty()) {
            return wire.label;
        }
        if (source.type == ComponentType::MODULE && !from.name.empty()) {
            return from.name;
        }
        if (!editor::Can_extract(target.type) && !target.label.empty()) { // For example a lamp
            return target.label;
        }
        if (source.type != ComponentType::MODULE && !source.label.empty()) {
            return source.label;
        }
        const bool has_pin_names = target.type == ComponentType::MODULE || dCircuit::Is_memory(target.type);
        return has_pin_names ? to.name : "";
    }

    // Creates one module pin for every crossing, in the same order as the old wires
    void Add_ports(Module& content, const CrossingMap& crossing_map, bool is_input, int x, std::set<std::string>& used_names, std::vector<editor::PortWire>& result) {
        std::vector<Crossing> crossings;
        for (const auto& [source, crossing] : crossing_map) {
            crossings.push_back(crossing);
        }
        std::stable_sort(crossings.begin(), crossings.end(), [](const Crossing& left, const Crossing& right) { return Is_lower(left.inner_pos, right.inner_pos); });
        int order = 0;
        GridPos pos{x, 0};
        for (const Crossing& crossing : crossings) {
            const int wanted_y = crossing.inner_pos.y - 1; // The pin of a port is 1 below its corner
            pos.y = order == 0 ? wanted_y : std::max(pos.y + PORT_DISTANCE, wanted_y);

            const std::string first_name = crossing.name.empty() ? (is_input ? "In " : "Out ") + std::to_string(order + 1) : crossing.name;
            const std::string name = editor::Find_unique_name(first_name, [&used_names](const std::string& other_name) { return used_names.contains(other_name); });
            used_names.insert(name);

            const ComponentType type = is_input ? ComponentType::MODULE_INPUT : ComponentType::MODULE_OUTPUT;
            const ComponentId port = circuit::Add_component(content, type, pos, dCircuit::PortSettings{crossing.source.bit_width, order++}, name);
            for (const Wire& old_wire : crossing.wires) {
                Wire wire = old_wire;
                wire.id = content.next_id++;
                wire.bend_points.clear();
                if (is_input) {
                    wire.from = circuit::Output_pin(port);
                } else {
                    wire.to = circuit::Input_pin(port);
                }
                content.wires.emplace(wire.id, wire);
                if (!is_input) {
                    break; // They all have the same source inside, so one wire to the pin is enough
                }
            }
            result.push_back(editor::PortWire{port, crossing.wires});
        }
    }

    // The components for the new module. Returns an error message, or an empty string.
    std::string Copy_components(const Module& module, const std::unordered_set<ComponentId>& ids, editor::ExtractedModule& result) {
        bool has_gates = false;
        for (const ComponentId id : ids) {
            const auto component = module.components.find(id);
            if (component == module.components.end() || !editor::Can_extract(component->second.type)) {
                continue;
            }
            if (!circuit::Check_settings(component->second).empty()) {
                return "A selected component has invalid settings, look at the problems";
            }
            result.components.insert(id);
            result.content.components.emplace(id, component->second);
            has_gates = has_gates || !dCircuit::Is_decoration(component->second.type);
        }
        // An Underground Cable only works inside of one module
        for (const Component* component : circuit::Sort_by_id(module.components)) {
            if (!dCircuit::Is_underground(component->type) || result.components.contains(component->id)) {
                continue;
            }
            const bool has_inner_part = std::any_of(result.components.begin(), result.components.end(), [&](ComponentId id) {
                const Component& inner = module.components.at(id);
                return dCircuit::Is_underground(inner.type) && inner.label == component->label;
            });
            if (has_inner_part) {
                return "This would cut the Underground Cable \"" + component->label + "\" in two. Select its entrance and all its exits, or none of them";
            }
        }
        return has_gates ? "" : "Select the gates for the new module first. Switches, lamps and module pins always stay outside";
    }

    // What is completely inside, and what goes through the border? Returns an error message, or an empty string.
    std::string Copy_wires(const Project& project, const Module& module, editor::ExtractedModule& result, CrossingMap& inputs, CrossingMap& outputs) {
        for (const Wire* sorted_wire : circuit::Sort_by_id(module.wires)) { // Sorted, so the result is always the same
            const Wire& wire = *sorted_wire;
            const bool starts_inside = result.components.contains(wire.from.component);
            const bool ends_inside = result.components.contains(wire.to.component);
            if (starts_inside && ends_inside) {
                result.content.wires.emplace(wire.id, wire);
                continue;
            }
            if (!starts_inside && !ends_inside) {
                continue;
            }
            const auto outer = module.components.find(starts_inside ? wire.to.component : wire.from.component);
            const bool is_valid = outer != module.components.end() && circuit::Check_settings(outer->second).empty();
            const auto pins = is_valid ? circuit::Find_wire_pins(project, module, wire) : std::nullopt;
            if (!pins) {
                return "A wire of the selection is broken, look at the problems";
            }
            const GridPos inner_pos = starts_inside ? pins->from.pos : pins->to.pos;
            Crossing& crossing = (starts_inside ? outputs : inputs).try_emplace(wire.from, Crossing{pins->from, {}, inner_pos, ""}).first->second;
            crossing.wires.push_back(wire);
            if (Is_lower(inner_pos, crossing.inner_pos)) {
                crossing.inner_pos = inner_pos;
            }
            if (crossing.name.empty()) {
                crossing.name = Find_name(module, wire, pins->from, pins->to);
            }
        }
        return "";
    }

    // As near as possible to the wanted position, but not on top of another component
    GridPos Find_free_place(const dEditor::Geometry& geometry, const GridPos& wanted, const GridPos& size) {
        const auto is_free = [&](const GridPos& pos) {
            return std::none_of(geometry.components.begin(), geometry.components.end(), [&](const dEditor::ComponentShape& shape) {
                return pos.x <= shape.max.x && pos.x + size.x >= shape.min.x && pos.y <= shape.max.y && pos.y + size.y >= shape.min.y;
            });
        };
        for (int distance = 0; distance <= MAX_SEARCH_DISTANCE; distance++) {
            for (int y = -distance; y <= distance; y++) {
                const bool is_edge = std::abs(y) == distance; // Only the border of the square, the inside was already checked
                for (int x = -distance; x <= distance; x += is_edge ? 1 : std::max(2 * distance, 1)) {
                    const GridPos pos = wanted + GridPos{x, y};
                    if (is_free(pos)) {
                        return pos;
                    }
                }
            }
        }
        return wanted;
    }
}


namespace editor {

    bool Can_extract(ComponentType type) {
        switch (type) {
            case ComponentType::SWITCH:
            case ComponentType::BUTTON:
            case ComponentType::KEYPAD:
            case ComponentType::LAMP:
            case ComponentType::NUMBER_DISPLAY:
            case ComponentType::SCREEN:
            case ComponentType::MODULE_INPUT:
            case ComponentType::MODULE_OUTPUT:
                return false;
            default:
                return true;
        }
    }

    ExtractedModule Extract_module(const Project& project, const Module& module, const std::unordered_set<ComponentId>& ids) {
        ExtractedModule result;
        result.content.next_id = module.next_id; // Everything keeps its id
        result.error = Copy_components(module, ids, result);
        if (!result.error.empty()) {
            return result;
        }
        CrossingMap inputs;
        CrossingMap outputs;
        result.error = Copy_wires(project, module, result, inputs, outputs);
        if (!result.error.empty()) {
            return result;
        }

        // The pins go to the left and to the right of everything else
        dEditor::Selection everything = {result.components, {}};
        for (const auto& [id, wire] : result.content.wires) {
            everything.wires.insert(id);
        }
        const dEditor::Rectangle area = Get_area(Build_geometry(project, result.content), everything);
        std::set<std::string> used_names;
        Add_ports(result.content, inputs, true, area.min.x - PORT_SPACE - PORT_WIDTH, used_names, result.inputs);
        Add_ports(result.content, outputs, false, area.max.x + PORT_SPACE, used_names, result.outputs);

        std::unordered_set<ComponentId> ports;
        for (const auto* port_wires : {&result.inputs, &result.outputs}) {
            for (const PortWire& port : *port_wires) {
                ports.insert(port.port);
            }
        }
        Find_free_ways(project, result.content, ports);
        return result;
    }

    ComponentId Insert_extracted_module(const Project& project, Module& module, const ExtractedModule& extracted, dCircuit::ModuleId new_module) {
        // The middle of the old components
        const dEditor::Rectangle area = Get_area(Build_geometry(project, module), dEditor::Selection{extracted.components, {}});
        Delete_selection(module, dEditor::Selection{extracted.components, {}});

        Component instance;
        instance.id = module.next_id++;
        instance.type = ComponentType::MODULE;
        instance.settings = dCircuit::ModuleSettings{new_module};
        const GridPos size = circuit::Get_size(project, instance);
        const GridPos free_space = area.Get_size() - size;
        const GridPos wanted_pos = area.min + GridPos{free_space.x / 2, free_space.y / 2};
        instance.pos = Find_free_place(Build_geometry(project, module), wanted_pos, size);
        module.components.emplace(instance.id, instance);

        const auto add_wire = [&module](Wire wire) {
            wire.id = module.next_id++;
            wire.bend_points.clear();
            module.wires.emplace(wire.id, wire);
        };
        for (const PortWire& input : extracted.inputs) {
            Wire wire = input.wires.front();
            wire.to = circuit::Input_pin(instance.id, input.port);
            add_wire(wire);
        }
        for (const PortWire& output : extracted.outputs) {
            for (Wire wire : output.wires) {
                wire.from = circuit::Output_pin(instance.id, output.port);
                add_wire(wire);
            }
        }
        Find_free_ways(project, module, {instance.id});
        return instance.id;
    }
}
