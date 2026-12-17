#include "module_extraction.hpp"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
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

    // The wires in a module have no order, but the result should always be the same
    std::vector<Wire> Get_sorted_wires(const Module& module) {
        std::vector<Wire> wires;
        for (const auto& [id, wire] : module.wires) {
            wires.push_back(wire);
        }
        std::sort(wires.begin(), wires.end(), [](const Wire& left, const Wire& right) { return left.id < right.id; });
        return wires;
    }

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
        const bool has_pin_names = target.type == ComponentType::MODULE || target.type == ComponentType::RAM || target.type == ComponentType::ROM;
        return has_pin_names ? to.name : "";
    }

    void Add_ports(Module& content, std::vector<Crossing> crossings, bool is_input, int x, std::set<std::string>& used_names, std::vector<editor::PortWire>& result) {
        std::stable_sort(crossings.begin(), crossings.end(), [](const Crossing& left, const Crossing& right) { return Is_lower(left.inner_pos, right.inner_pos); });
        int order = 0;
        GridPos pos{x, 0};
        for (const Crossing& crossing : crossings) {
            const int wanted_y = crossing.inner_pos.y - 1; // The pin of a port is 1 below its corner
            pos.y = order == 0 ? wanted_y : std::max(pos.y + PORT_DISTANCE, wanted_y);

            const std::string first_name = crossing.name.empty() ? (is_input ? "In " : "Out ") + std::to_string(order + 1) : crossing.name;
            std::string name = first_name;
            for (int number = 2; !used_names.insert(name).second; number++) {
                name = first_name + " " + std::to_string(number);
            }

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
                    const GridPos pos{wanted.x + x, wanted.y + y};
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
            case ComponentType::LAMP:
            case ComponentType::NUMBER_DISPLAY:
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
        for (const ComponentId id : ids) {
            const auto component = module.components.find(id);
            if (component == module.components.end() || !Can_extract(component->second.type)) {
                continue;
            }
            if (!circuit::Check_settings(component->second).empty()) {
                result.error = "A selected component has invalid settings, look at the problems";
                return result;
            }
            result.components.insert(id);
            result.content.components.emplace(id, component->second);
        }
        const bool has_gates = std::any_of(result.content.components.begin(), result.content.components.end(), [](const auto& entry) { return !dCircuit::Is_decoration(entry.second.type); });
        if (!has_gates) {
            result.error = "Select the gates for the new module first. Switches, lamps and module pins always stay outside";
            return result;
        }

        // What is completely inside, and what goes through the border?
        std::map<std::pair<ComponentId, std::uint32_t>, Crossing> inputs; // One for every source
        std::map<std::pair<ComponentId, std::uint32_t>, Crossing> outputs;
        for (const Wire& wire : Get_sorted_wires(module)) {
            const bool starts_inside = result.components.contains(wire.from.component);
            const bool ends_inside = result.components.contains(wire.to.component);
            if (starts_inside && ends_inside) {
                result.content.wires.emplace(wire.id, wire);
                continue;
            }
            if (!starts_inside && !ends_inside) {
                continue;
            }
            const ComponentId outer_id = starts_inside ? wire.to.component : wire.from.component;
            const auto outer = module.components.find(outer_id);
            const bool is_valid = outer != module.components.end() && circuit::Check_settings(outer->second).empty();
            const auto from = is_valid ? circuit::Find_pin(project, module, wire.from) : std::nullopt;
            const auto to = is_valid ? circuit::Find_pin(project, module, wire.to) : std::nullopt;
            if (!from || !to) {
                result.error = "A wire of the selection is broken, look at the problems";
                return result;
            }
            const GridPos inner_pos = starts_inside ? from->pos : to->pos;
            auto& crossings = starts_inside ? outputs : inputs;
            const auto [crossing, is_new] = crossings.try_emplace({wire.from.component, wire.from.pin}, Crossing{*from, {}, inner_pos, ""});
            crossing->second.wires.push_back(wire);
            if (Is_lower(inner_pos, crossing->second.inner_pos)) {
                crossing->second.inner_pos = inner_pos;
            }
            if (crossing->second.name.empty()) {
                crossing->second.name = Find_name(module, wire, *from, *to);
            }
        }

        // The pins go to the left and to the right of everything else
        const dEditor::Geometry geometry = Build_geometry(project, result.content);
        int min_x = geometry.components.front().min.x;
        int max_x = geometry.components.front().max.x;
        for (const auto* shapes : {&geometry.components, &geometry.groups}) {
            for (const dEditor::ComponentShape& shape : *shapes) {
                min_x = std::min(min_x, shape.min.x);
                max_x = std::max(max_x, shape.max.x);
            }
        }
        for (const dEditor::WireShape& shape : geometry.wires) {
            for (const GridPos& point : shape.path) {
                min_x = std::min(min_x, point.x);
                max_x = std::max(max_x, point.x);
            }
        }
        const auto get_values = [](const auto& map) {
            std::vector<Crossing> values;
            for (const auto& [key, value] : map) {
                values.push_back(value);
            }
            return values;
        };
        std::set<std::string> used_names;
        Add_ports(result.content, get_values(inputs), true, min_x - PORT_SPACE - PORT_WIDTH, used_names, result.inputs);
        Add_ports(result.content, get_values(outputs), false, max_x + PORT_SPACE, used_names, result.outputs);

        std::unordered_set<ComponentId> ports;
        for (const PortWire& port : result.inputs) {
            ports.insert(port.port);
        }
        for (const PortWire& port : result.outputs) {
            ports.insert(port.port);
        }
        Find_free_ways(project, result.content, ports);
        return result;
    }

    ComponentId Insert_extracted_module(const Project& project, Module& module, const ExtractedModule& extracted, dCircuit::ModuleId new_module) {
        // The middle of the old components
        GridPos min = module.components.at(*extracted.components.begin()).pos;
        GridPos max = min;
        const dEditor::Geometry geometry = Build_geometry(project, module);
        for (const auto* shapes : {&geometry.components, &geometry.groups}) {
            for (const dEditor::ComponentShape& shape : *shapes) {
                if (extracted.components.contains(shape.id)) {
                    min = GridPos{std::min(min.x, shape.min.x), std::min(min.y, shape.min.y)};
                    max = GridPos{std::max(max.x, shape.max.x), std::max(max.y, shape.max.y)};
                }
            }
        }

        std::erase_if(module.wires, [&extracted](const auto& entry) {
            return extracted.components.contains(entry.second.from.component) || extracted.components.contains(entry.second.to.component);
        });
        std::erase_if(module.components, [&extracted](const auto& entry) { return extracted.components.contains(entry.first); });

        Component instance;
        instance.id = module.next_id++;
        instance.type = ComponentType::MODULE;
        instance.settings = dCircuit::ModuleSettings{new_module};
        const GridPos size = circuit::Get_size(project, instance);
        const GridPos wanted_pos{min.x + (max.x - min.x - size.x) / 2, min.y + (max.y - min.y - size.y) / 2};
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
