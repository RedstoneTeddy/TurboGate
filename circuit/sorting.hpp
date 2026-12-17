#pragma once

#include <algorithm>
#include <unordered_map>
#include <vector>

#include "../data_classes/data_circuit.hpp"

namespace circuit {

    // The components, wires or modules of an unordered_map, sorted by their id. An unordered_map has no useful order itself, and it can be
    // different after every start. So use this wherever the order can be seen: in a list, in a file or in the numbers of the simulation.
    // The pointers are valid as long as the map is not changed.
    template <typename Id, typename Item>
    std::vector<const Item*> Sort_by_id(const std::unordered_map<Id, Item>& items) {
        std::vector<const Item*> sorted;
        sorted.reserve(items.size());
        for (const auto& [id, item] : items) {
            sorted.push_back(&item);
        }
        std::sort(sorted.begin(), sorted.end(), [](const Item* left, const Item* right) { return left->id < right->id; });
        return sorted;
    }

    // All modules how the user wants to see them in a list: sorted by their name. Two modules can have the same one, then the id decides.
    inline std::vector<const dCircuit::Module*> Sort_by_name(const std::unordered_map<dCircuit::ModuleId, dCircuit::Module>& modules) {
        std::vector<const dCircuit::Module*> sorted = Sort_by_id(modules);
        std::stable_sort(sorted.begin(), sorted.end(), [](const dCircuit::Module* left, const dCircuit::Module* right) { return left->name < right->name; });
        return sorted;
    }
}
