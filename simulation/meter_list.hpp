#pragma once

#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_simulation.hpp"
#include "compiler.hpp"

namespace sim {

    struct MeterInfo { // One signal meter in one instance of its module
        dSim::NodeIndex node = dSim::ZERO_NODE;
        int bit_width = 1;
        std::string name;
        std::string place; // Empty in the main module, "Adder #2 > " in the second adder
    };

    // All meters of the running circuit, in every module from top to bottom
    std::vector<MeterInfo> Find_meters(const dCircuit::Project& project, const std::vector<ModuleInstance>& instances);
}
