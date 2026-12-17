#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "../data_classes/data_circuit.hpp"

namespace circuit {
    // If the same module is placed several times, its instances are numbered in the order they were placed: 1, 2, 3...
    // Instances of modules that are only placed once have no number, so they are not in the result.
    std::unordered_map<dCircuit::ComponentId, int> Get_instance_numbers(const dCircuit::Module& module);

    // How the user sees an instance: "Adder", "Adder #2" or "Low bits (Adder) #2". Number 0 = no number
    std::string Get_instance_title(const dCircuit::Project& project, const dCircuit::Component& component, int number);
    std::string Get_instance_title(const dCircuit::Project& project, const dCircuit::Module& module, dCircuit::ComponentId id); // Slower, because it has to find the number first

    struct ModuleUser {
        dCircuit::ModuleId module_id = 0;
        int instance_count = 0;
    };

    // Which modules directly contain instances of this one? Sorted by name
    std::vector<ModuleUser> Find_users(const dCircuit::Project& project, dCircuit::ModuleId module_id);
}
