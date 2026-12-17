#include "hints.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <utility>

#include "instances.hpp"
#include "pins.hpp"
#include "validation.hpp"

using dCircuit::Component;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::PinDirection;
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

    // All components that lie on top of each other, directly or with others in between, are one pile
    std::vector<std::vector<ComponentId>> Find_piles(const std::vector<Box>& boxes) {
        std::vector<std::tuple<int, int, std::size_t>> cells; // x, y, box
        for (std::size_t i = 0; i < boxes.size(); i++) {
            for (int x = boxes[i].min.x / CELL_SIZE - 1; x <= boxes[i].max.x / CELL_SIZE; x++) { // -1, because dividing rounds negative numbers up
                for (int y = boxes[i].min.y / CELL_SIZE - 1; y <= boxes[i].max.y / CELL_SIZE; y++) {
                    cells.emplace_back(x, y, i);
                }
            }
        }
        std::sort(cells.begin(), cells.end());

        // Every box knows another one of its pile, and the last one knows itself
        std::vector<std::size_t> next(boxes.size());
        for (std::size_t i = 0; i < next.size(); i++) {
            next[i] = i;
        }
        const auto find_last = [&next](std::size_t i) {
            while (next[i] != i) {
                next[i] = next[next[i]]; // Makes the way shorter for the next time
                i = next[i];
            }
            return i;
        };
        for (std::size_t i = 0; i < cells.size(); i++) {
            const auto& [x, y, index] = cells[i];
            const Box& box = boxes[index];
            for (std::size_t k = i + 1; k < cells.size() && std::get<0>(cells[k]) == x && std::get<1>(cells[k]) == y; k++) {
                const Box& other = boxes[std::get<2>(cells[k])];
                // Touching each other is okay
                if (box.min.x < other.max.x && other.min.x < box.max.x && box.min.y < other.max.y && other.min.y < box.max.y) {
                    next[find_last(index)] = find_last(std::get<2>(cells[k]));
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
}


namespace circuit {

    std::vector<dCircuit::Problem> Find_hints(const dCircuit::Project& project, const dCircuit::Module& module) {
        std::vector<dCircuit::Problem> hints;
        const auto add_hint = [&](ProblemLevel level, const std::string& message, const std::vector<ComponentId>& ids) {
            hints.push_back(dCircuit::Problem{level, message, module.id, ids.front(), 0, {ids.begin() + 1, ids.end()}});
        };

        std::unordered_set<ComponentId> used_components; // At least one of their outputs is connected
        for (const auto& [id, wire] : module.wires) {
            used_components.insert(wire.from.component);
        }
        std::vector<const Component*> components; // Sorted, so the list does not jump around in the Problems panel
        for (const auto& [id, component] : module.components) {
            if (!dCircuit::Is_decoration(component.type) && Check_settings(component).empty()) { // Everything else is already an error
                components.push_back(&component);
            }
        }
        std::sort(components.begin(), components.end(), [](const Component* left, const Component* right) { return left->id < right->id; });

        std::vector<Box> boxes;
        std::vector<ComponentId> ports_without_name;
        std::map<std::pair<PinDirection, std::string>, std::vector<ComponentId>> port_names;
        for (const Component* component : components) {
            GridPos size = Get_size(project, *component);
            if (component->rotation == dCircuit::Rotation::down || component->rotation == dCircuit::Rotation::up) {
                std::swap(size.x, size.y);
            }
            boxes.push_back(Box{component->id, component->pos, {component->pos.x + size.x, component->pos.y + size.y}});

            if (component->type == ComponentType::ROM && std::get<dCircuit::MemorySettings>(component->settings).file_path.empty()) {
                add_hint(ProblemLevel::WARNING, "This ROM has no file, so it is always 0", {component->id});
            }
            if (Is_module_pin(component->type)) {
                if (module.id == project.main_module) {
                    continue; // Not allowed there at all
                }
                if (Is_blank(component->label)) {
                    ports_without_name.push_back(component->id);
                } else {
                    const PinDirection direction = component->type == ComponentType::MODULE_INPUT ? PinDirection::INPUT : PinDirection::OUTPUT;
                    port_names[{direction, component->label}].push_back(component->id);
                }
            }
            if (used_components.contains(component->id)) {
                continue;
            }
            const std::vector<dCircuit::PinInfo> pins = Get_pins(project, *component);
            const auto output_count = std::count_if(pins.begin(), pins.end(), [](const dCircuit::PinInfo& pin) { return pin.ref.direction == PinDirection::OUTPUT; });
            if (output_count == 0) {
                continue; // A lamp, for example
            }
            if (component->type == ComponentType::MODULE_INPUT) {
                const std::string name = Is_blank(component->label) ? "" : "\"" + component->label + "\" ";
                add_hint(ProblemLevel::INFO, "The module input " + name + "does nothing", {component->id});
            } else {
                add_hint(ProblemLevel::INFO, output_count == 1 ? "The output is not used" : "None of the outputs is used", {component->id});
            }
        }

        for (const std::vector<ComponentId>& pile : Find_piles(boxes)) {
            add_hint(ProblemLevel::WARNING, std::to_string(pile.size()) + " components are on top of each other", pile);
        }
        for (const auto& [key, ids] : port_names) {
            if (ids.size() > 1) {
                const std::string kind = key.first == PinDirection::INPUT ? " inputs" : " outputs";
                add_hint(ProblemLevel::WARNING, std::to_string(ids.size()) + kind + " have the same name \"" + key.second + "\"", ids);
            }
        }
        if (!ports_without_name.empty()) {
            const std::size_t count = ports_without_name.size();
            add_hint(ProblemLevel::INFO, count == 1 ? "A module pin has no name" : std::to_string(count) + " module pins have no name", ports_without_name);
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
