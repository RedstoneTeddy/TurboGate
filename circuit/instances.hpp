#pragma once

#include <cstdint>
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

    // How often this module is in the circuit of the main module: the main module itself is there once, a module in 2 instances of it twice.
    // 0 = the main module does not use it. Very big numbers stop at the biggest uint64.
    std::uint64_t Count_copies(const dCircuit::Project& project, dCircuit::ModuleId module_id);

    struct ModuleUse { // One instance of a module, somewhere in the project
        dCircuit::ModuleId module_id = 0; // Where it is placed
        dCircuit::ComponentId component = 0;
        std::string title;         // "Adder #2", like in Get_instance_title
        std::uint64_t copies = 0;  // How often this place is in the circuit, see Count_copies of module_id
    };

    // Every instance of the module, sorted by the name of the module they are in, and then by their number
    std::vector<ModuleUse> Find_uses(const dCircuit::Project& project, dCircuit::ModuleId module_id);

    // All modules that contain this one, also through other modules, without the module itself. Sorted by name
    std::vector<dCircuit::ModuleId> Find_all_users(const dCircuit::Project& project, dCircuit::ModuleId module_id);
}
