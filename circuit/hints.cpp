#include "hints.hpp"

#include <algorithm>
#include <compare>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <utility>

#include "instances.hpp"
#include "keypad.hpp"
#include "pins.hpp"
#include "sorting.hpp"
#include "validation.hpp"

using dCircuit::Component;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::PinDirection;
using dCircuit::Problem;
using dCircuit::ProblemLevel;

// "Library-private" functions
namespace {
    const int CELL_SIZE = 16; // Grid units. Only components in the same cell are compared with each other

    struct Box {
        ComponentId id = 0;
        GridPos min;
        GridPos max;
    };

    bool Is_blank(const std::string& text) {
        return text.find_first_not_of(" \t") == std::string::npos;
    }

    bool Is_overlapping(const Box& left, const Box& right) { // Touching each other is okay
        return left.min.x < right.max.x && right.min.x < left.max.x && left.min.y < right.max.y && right.min.y < left.max.y;
    }

    // All components that lie on top of each other, directly or with others in between, are one pile
    std::vector<std::vector<ComponentId>> Find_piles(const std::vector<Box>& boxes) {
        struct Cell { // One of the cells that a box touches
            int x = 0;
            int y = 0;
            std::size_t box = 0;
            auto operator<=>(const Cell& other) const = default;
        };
        std::vector<Cell> cells;
        for (std::size_t i = 0; i < boxes.size(); i++) {
            for (int x = boxes[i].min.x / CELL_SIZE - 1; x <= boxes[i].max.x / CELL_SIZE; x++) { // -1, because dividing rounds negative numbers up
                for (int y = boxes[i].min.y / CELL_SIZE - 1; y <= boxes[i].max.y / CELL_SIZE; y++) {
                    cells.push_back(Cell{x, y, i});
                }
            }
        }
        std::sort(cells.begin(), cells.end()); // Now all boxes in the same cell are next to each other

        // Every box knows another one of its pile, and the last one knows itself
        std::vector<std::size_t> next(boxes.size());
        std::iota(next.begin(), next.end(), std::size_t{0});
        const auto find_last = [&next](std::size_t i) {
            while (next[i] != i) {
                next[i] = next[next[i]]; // Makes the way shorter for the next time
                i = next[i];
            }
            return i;
        };
        for (std::size_t i = 0; i < cells.size(); i++) {
            for (std::size_t k = i + 1; k < cells.size() && cells[k].x == cells[i].x && cells[k].y == cells[i].y; k++) {
                if (Is_overlapping(boxes[cells[i].box], boxes[cells[k].box])) {
                    next[find_last(cells[i].box)] = find_last(cells[k].box);
                }
            }
        }

        std::map<std::size_t, std::vector<ComponentId>> piles;
        for (std::size_t i = 0; i < boxes.size(); i++) {
            piles[find_last(i)].push_back(boxes[i].id);
        }
        std::vector<std::vector<ComponentId>> result;
        for (const auto& [last, ids] : piles) {
            if (ids.size() > 1) {
                result.push_back(ids);
            }
        }
        std::sort(result.begin(), result.end());
        return result;
    }



    void Add_hint(std::vector<Problem>& hints, const dCircuit::Module& module, ProblemLevel level, const std::string& message, const std::vector<ComponentId>& ids,
                  dCircuit::QuickFix fix = dCircuit::QuickFix::NONE) {
        hints.push_back(Problem{level, message, module.id, ids.front(), 0, {ids.begin() + 1, ids.end()}, fix});
    }

    // Two keys with the same code still work, but the circuit can not tell them apart
    void Add_keypad_hint(std::vector<Problem>& hints, const dCircuit::Module& module, const Component& keypad, const dCircuit::KeypadSettings& settings) {
        const std::vector<std::string> labels = circuit::Get_key_labels(settings);
        const std::vector<std::optional<std::uint64_t>> codes = circuit::Get_key_codes(settings);
        std::map<std::uint64_t, std::size_t> first_keys; // Code -> the first key with it
        for (std::size_t i = 0; i < codes.size(); i++) {
            if (!codes[i]) {
                continue;
            }
            const auto [first, is_new] = first_keys.try_emplace(*codes[i], i);
            if (!is_new) {
                const std::string message = "The keys \"" + labels[first->second] + "\" and \"" + labels[i] + "\" send the same code " + std::to_string(*codes[i]);
                Add_hint(hints, module, ProblemLevel::WARNING, message, {keypad.id});
                return; // One is enough, the user sees the others after changing this one
            }
        }
    }

    // For a component without any wire at its outputs
    void Add_unused_hint(std::vector<Problem>& hints, const dCircuit::Project& project, const dCircuit::Module& module, const Component& component) {
        const std::vector<dCircuit::PinInfo> pins = circuit::Get_pins(project, component);
        const auto output_count = std::count_if(pins.begin(), pins.end(), [](const dCircuit::PinInfo& pin) { return pin.ref.direction == PinDirection::OUTPUT; });
        if (output_count == 0) {
            return; // A lamp, for example
        }
        if (component.type == ComponentType::MODULE_INPUT) {
            const std::string name = Is_blank(component.label) ? "" : "\"" + component.label + "\" ";
            Add_hint(hints, module, ProblemLevel::INFO, "The module input " + name + "does nothing", {component.id});
        } else {
            Add_hint(hints, module, ProblemLevel::INFO, output_count == 1 ? "The output is not used" : "None of the outputs is used", {component.id}, dCircuit::QuickFix::ADD_NULL_OUTPUT);
        }
    }

    // Module pins should have a name, and every name only once on each side
    void Add_name_hints(std::vector<Problem>& hints, const dCircuit::Module& module, const std::vector<const Component*>& ports) {
        std::vector<ComponentId> ports_without_name;
        std::map<std::pair<PinDirection, std::string>, std::vector<ComponentId>> port_names;
        for (const Component* port : ports) {
            if (Is_blank(port->label)) {
                ports_without_name.push_back(port->id);
            } else {
                const PinDirection direction = port->type == ComponentType::MODULE_INPUT ? PinDirection::INPUT : PinDirection::OUTPUT;
                port_names[{direction, port->label}].push_back(port->id);
            }
        }
        for (const auto& [key, ids] : port_names) {
            if (ids.size() > 1) {
                const std::string kind = key.first == PinDirection::INPUT ? " inputs" : " outputs";
                Add_hint(hints, module, ProblemLevel::WARNING, std::to_string(ids.size()) + kind + " have the same name \"" + key.second + "\"", ids, dCircuit::QuickFix::NAME_MODULE_PINS);
            }
        }
        if (!ports_without_name.empty()) {
            const std::size_t count = ports_without_name.size();
            Add_hint(hints, module, ProblemLevel::INFO, count == 1 ? "A module pin has no name" : std::to_string(count) + " module pins have no name", ports_without_name,
                     dCircuit::QuickFix::NAME_MODULE_PINS);
        }
    }
}


namespace circuit {

    std::vector<dCircuit::Problem> Find_hints(const dCircuit::Project& project, const dCircuit::Module& module) {
        std::vector<dCircuit::Problem> hints;
        std::unordered_set<ComponentId> used_components; // At least one of their outputs is connected
        for (const auto& [id, wire] : module.wires) {
            used_components.insert(wire.from.component);
        }

        std::vector<Box> boxes;
        std::vector<const Component*> ports;
        std::set<std::string> exit_names;
        std::vector<const Component*> entrances;
        for (const Component* component : Sort_by_id(module.components)) {
            if (dCircuit::Is_decoration(component->type) || !Check_settings(*component).empty()) { // Wrong settings are already an error
                continue;
            }
            boxes.push_back(Box{component->id, component->pos, component->pos + Get_rotated_size(project, *component)});
            if (const auto* keypad = std::get_if<dCircuit::KeypadSettings>(&component->settings)) {
                Add_keypad_hint(hints, module, *component, *keypad);
            }
            if (component->type == ComponentType::ROM && std::get<dCircuit::MemorySettings>(component->settings).file_path.empty()) {
                Add_hint(hints, module, ProblemLevel::WARNING, "This ROM has no file, so it is always 0", {component->id});
            }
            if (dCircuit::Is_module_pin(component->type)) {
                if (module.id == project.main_module) {
                    continue; // Not allowed there at all, and this is already an error
                }
                ports.push_back(component);
            }
            if (component->type == ComponentType::UNDERGROUND_OUT) {
                exit_names.insert(component->label);
            } else if (component->type == ComponentType::UNDERGROUND_IN) {
                entrances.push_back(component);
            }
            if (!used_components.contains(component->id)) {
                Add_unused_hint(hints, project, module, *component);
            }
        }

        for (const std::vector<ComponentId>& pile : Find_piles(boxes)) {
            Add_hint(hints, module, ProblemLevel::WARNING, std::to_string(pile.size()) + " components are on top of each other", pile);
        }
        Add_name_hints(hints, module, ports);
        for (const Component* entrance : entrances) {
            if (!Is_blank(entrance->label) && !exit_names.contains(entrance->label)) {
                Add_hint(hints, module, ProblemLevel::INFO, "The Underground Cable \"" + entrance->label + "\" has no exit yet", {entrance->id}, dCircuit::QuickFix::ADD_UNDERGROUND_EXIT);
            }
        }
        return hints;
    }

    std::unordered_set<dCircuit::ModuleId> Find_unused_modules(const dCircuit::Project& project) {
        std::unordered_set<dCircuit::ModuleId> unused;
        for (const auto& [id, module] : project.modules) {
            unused.insert(id);
        }
        for (const dCircuit::ModuleId id : Get_used_modules(project, project.main_module)) {
            unused.erase(id);
        }
        return unused;
    }

    std::vector<dCircuit::Problem> Find_usage_hints(const dCircuit::Project& project, const dCircuit::Module& module, const std::unordered_set<dCircuit::ModuleId>& unused_modules) {
        if (unused_modules.contains(module.id)) {
            const bool is_placed = !Find_users(project, module.id).empty();
            return {dCircuit::Problem{ProblemLevel::INFO, is_placed ? "This module is only used inside of modules that are never used" : "This module is never used", module.id}};
        }
        const bool is_empty = std::all_of(module.components.begin(), module.components.end(), [](const auto& entry) { return dCircuit::Is_decoration(entry.second.type); });
        if (is_empty && module.id != project.main_module) {
            return {dCircuit::Problem{ProblemLevel::WARNING, "This module is used, but it is empty", module.id}};
        }
        return {};
    }
}
