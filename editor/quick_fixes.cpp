#include "quick_fixes.hpp"

#include <algorithm>
#include <set>
#include <unordered_set>
#include <vector>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../utilities/file_handler.hpp"
#include "../utilities/text.hpp"
#include "actions.hpp"
#include "routing.hpp"

using dCircuit::Component;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::PinDirection;
using dCircuit::PinInfo;

// "Library-private" functions
namespace {
    const int NEAR_DISTANCE = 2; // Grid units between a pin and the new component
    const int FAR_DISTANCE = 8;  // Every second one is further away, so they do not lie on top of each other

    // The inputs of every component are on its left side, before it is rotated
    GridPos Get_outside(dCircuit::Rotation rotation, PinDirection direction) {
        GridPos input_side{-1, 0};
        switch (rotation) {
            case dCircuit::Rotation::down: input_side = {0, -1}; break;
            case dCircuit::Rotation::left: input_side = {1, 0}; break;
            case dCircuit::Rotation::up: input_side = {0, 1}; break;
            case dCircuit::Rotation::right:
            case dCircuit::Rotation::COUNT:
                break;
        }
        return direction == PinDirection::INPUT ? input_side : GridPos{-input_side.x, -input_side.y};
    }

    // A new component in front of "pin", turned like the component of the pin. Its own first pin points to "pin". Returns its id.
    ComponentId Add_in_front(const dCircuit::Project& project, Module& module, const PinInfo& pin, dCircuit::Rotation rotation,
                             ComponentType type, const dCircuit::ComponentSettings& settings, int distance, const std::string& label = "") {
        Component component;
        component.type = type;
        component.settings = settings;
        component.rotation = rotation;
        const std::vector<PinInfo> own_pins = circuit::Get_pins(project, component); // At (0, 0)
        const GridPos own_pin = own_pins.empty() ? GridPos{} : own_pins.front().pos;
        const GridPos outside = Get_outside(rotation, pin.ref.direction);
        const ComponentId id = circuit::Add_component(module, type, pin.pos + GridPos{outside.x * distance, outside.y * distance} - own_pin, settings, label);
        module.components.at(id).rotation = rotation;
        return id;
    }

    // CONNECT_ZERO and ADD_NULL_OUTPUT: something for every open pin of one side
    bool Fill_open_pins(const dCircuit::Project& project, Module& module, ComponentId id, PinDirection direction) {
        const auto component = module.components.find(id);
        if (component == module.components.end() || !circuit::Check_settings(component->second).empty()) {
            return false; // Then its pins are not known
        }
        std::set<std::pair<std::uint32_t, PinDirection>> used_pins;
        for (const auto& [wire_id, wire] : module.wires) {
            if (wire.to.component == id) {
                used_pins.insert({wire.to.pin, PinDirection::INPUT});
            }
            if (wire.from.component == id) {
                used_pins.insert({wire.from.pin, PinDirection::OUTPUT});
            }
        }
        const dCircuit::Rotation rotation = component->second.rotation;
        std::unordered_set<dCircuit::WireId> new_wires;
        int count = 0;
        for (const PinInfo& pin : circuit::Get_pins(project, component->second)) {
            if (pin.ref.direction != direction || used_pins.contains({pin.ref.pin, direction})) {
                continue;
            }
            const int distance = count++ % 2 == 0 ? NEAR_DISTANCE : FAR_DISTANCE;
            if (direction == PinDirection::INPUT) {
                const ComponentId zero = Add_in_front(project, module, pin, rotation, ComponentType::CONSTANT, dCircuit::ConstantSettings{pin.bit_width, 0}, distance);
                new_wires.insert(circuit::Add_wire(project, module, circuit::Output_pin(zero), pin.ref));
            } else {
                const ComponentId null_output = Add_in_front(project, module, pin, rotation, ComponentType::NULL_OUTPUT, dCircuit::InteractionSettings{pin.bit_width}, distance);
                new_wires.insert(circuit::Add_wire(project, module, pin.ref, circuit::Input_pin(null_output)));
            }
        }
        editor::Find_new_ways(project, module, new_wires);
        return count > 0;
    }

    // Every file of a memory in the project, in lower case, because Windows does not care
    std::set<std::string> Get_memory_files(const dCircuit::Project& project) {
        std::set<std::string> files;
        for (const auto& [module_id, module] : project.modules) {
            for (const auto& [id, component] : module.components) {
                if (const auto* memory = std::get_if<dCircuit::MemorySettings>(&component.settings); memory != nullptr && !memory->file_path.empty()) {
                    files.insert(util::To_lower(util::Path_to_text(util::Text_to_path(memory->file_path).lexically_normal())));
                }
            }
        }
        return files;
    }

    bool Give_own_file(const dCircuit::Project& project, Module& module, ComponentId id, const std::filesystem::path& folder) {
        const auto disk = module.components.find(id);
        if (disk == module.components.end() || disk->second.type != ComponentType::DISK) {
            return false;
        }
        const std::set<std::string> used_files = Get_memory_files(project);
        const std::string start = "disks/" + util::To_file_name(disk->second.label.empty() ? "disk" : disk->second.label);
        const std::string name = editor::Find_unique_name(start, [&](const std::string& other) {
            const std::filesystem::path path = util::Text_to_path(other + ".bin").lexically_normal();
            std::error_code ignored;
            return used_files.contains(util::To_lower(util::Path_to_text(path))) || (!folder.empty() && std::filesystem::exists(folder / path, ignored));
        });
        std::get<dCircuit::MemorySettings>(disk->second.settings).file_path = name + ".bin";
        return true;
    }

    // Module pins without a name get "In 3" or "Out 2", and a name that is already used gets a number
    bool Name_module_pins(Module& module) {
        bool changed = false;
        for (const PinDirection direction : {PinDirection::INPUT, PinDirection::OUTPUT}) {
            const std::vector<const Component*> ports = circuit::Get_ports(module, direction); // In their order
            std::set<std::string> used_names;
            std::vector<ComponentId> to_rename;
            for (const Component* port : ports) {
                const bool is_blank = port->label.find_first_not_of(" \t") == std::string::npos;
                if (is_blank || !used_names.insert(port->label).second) {
                    to_rename.push_back(port->id);
                }
            }
            for (const ComponentId id : to_rename) {
                Component& port = module.components.at(id);
                const bool is_blank = port.label.find_first_not_of(" \t") == std::string::npos;
                const std::size_t index = static_cast<std::size_t>(std::find(ports.begin(), ports.end(), &port) - ports.begin());
                const std::string start = is_blank ? (direction == PinDirection::INPUT ? "In " : "Out ") + std::to_string(index + 1) : port.label;
                port.label = editor::Find_unique_name(start, [&used_names](const std::string& name) { return used_names.contains(name); });
                used_names.insert(port.label);
                changed = true;
            }
        }
        return changed;
    }

    bool Add_underground_exit(const dCircuit::Project& project, Module& module, ComponentId id) {
        const auto entrance = module.components.find(id);
        if (entrance == module.components.end() || entrance->second.type != ComponentType::UNDERGROUND_IN) {
            return false;
        }
        // Like an output of the entrance, a bit to the right of it
        const Component copy = entrance->second;
        const GridPos size = circuit::Get_rotated_size(project, copy);
        const GridPos outside = Get_outside(copy.rotation, PinDirection::OUTPUT);
        const GridPos pos = copy.pos + GridPos{outside.x * (size.x + 4), outside.y * (size.y + 4)};
        const ComponentId exit = circuit::Add_component(module, ComponentType::UNDERGROUND_OUT, pos, copy.settings, copy.label);
        module.components.at(exit).rotation = copy.rotation;
        return true;
    }
}


namespace editor {

    std::string Get_fix_name(dCircuit::QuickFix fix) {
        switch (fix) {
            case dCircuit::QuickFix::DELETE_WIRE: return "Delete the wire";
            case dCircuit::QuickFix::CONNECT_ZERO: return "Connect to 0";
            case dCircuit::QuickFix::ADD_NULL_OUTPUT: return "Add a Null Output";
            case dCircuit::QuickFix::NEW_DISK_FILE: return "Give it its own file";
            case dCircuit::QuickFix::NAME_MODULE_PINS: return "Name the pins";
            case dCircuit::QuickFix::ADD_UNDERGROUND_EXIT: return "Add an exit";
            case dCircuit::QuickFix::NONE:
                break;
        }
        return "";
    }

    bool Apply_fix(const dCircuit::Project& project, Module& module, const dCircuit::Problem& problem, const std::filesystem::path& folder) {
        switch (problem.fix) {
            case dCircuit::QuickFix::DELETE_WIRE:
                return module.wires.erase(problem.wire) > 0;
            case dCircuit::QuickFix::CONNECT_ZERO:
                return Fill_open_pins(project, module, problem.component, PinDirection::INPUT);
            case dCircuit::QuickFix::ADD_NULL_OUTPUT:
                return Fill_open_pins(project, module, problem.component, PinDirection::OUTPUT);
            case dCircuit::QuickFix::NEW_DISK_FILE:
                return Give_own_file(project, module, problem.component, folder);
            case dCircuit::QuickFix::NAME_MODULE_PINS:
                return Name_module_pins(module);
            case dCircuit::QuickFix::ADD_UNDERGROUND_EXIT:
                return Add_underground_exit(project, module, problem.component);
            case dCircuit::QuickFix::NONE:
                break;
        }
        return false;
    }
}
