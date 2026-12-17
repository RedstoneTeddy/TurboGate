#pragma once

#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"

namespace circuit {

    // These return an error message, or an empty string if everything is okay
    std::string Check_settings(const dCircuit::Component& component);
    std::string Check_wire(const dCircuit::Project& project, const dCircuit::Module& module, const dCircuit::PinRef& from, const dCircuit::PinRef& to); // Without looking at other wires

    // Is the module "inner" somewhere inside of "outer"? Also true if they are the same module
    bool Contains_module(const dCircuit::Project& project, dCircuit::ModuleId outer, dCircuit::ModuleId inner);

    // All modules which are needed to run this module, including itself
    std::vector<dCircuit::ModuleId> Get_used_modules(const dCircuit::Project& project, dCircuit::ModuleId module_id);

    std::vector<dCircuit::Problem> Find_problems(const dCircuit::Project& project, const dCircuit::Module& module);

    // Both lists in one, with the real errors first. Problems that are in both of them are only there once.
    // New ones of "more_problems" are the first ones of their level.
    std::vector<dCircuit::Problem> Merge_problems(const std::vector<dCircuit::Problem>& problems, const std::vector<dCircuit::Problem>& more_problems);

    void Sort_by_level(std::vector<dCircuit::Problem>& problems); // The real errors first. Problems of the same level keep their order
}
