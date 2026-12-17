#pragma once

#include <unordered_set>
#include <vector>

#include "../data_classes/data_circuit.hpp"

// Tips for the user. The circuit can always run with them, so only the editor looks for them and not the compiler.

namespace circuit {

    // Things inside of this module: not used, without a name, on top of each other...
    std::vector<dCircuit::Problem> Find_hints(const dCircuit::Project& project, const dCircuit::Module& module);

    // All modules which are not needed to run the main module
    std::unordered_set<dCircuit::ModuleId> Find_unused_modules(const dCircuit::Project& project);

    // About the module itself: never used, or used but empty
    std::vector<dCircuit::Problem> Find_usage_hints(const dCircuit::Project& project, const dCircuit::Module& module, const std::unordered_set<dCircuit::ModuleId>& unused_modules);
}
