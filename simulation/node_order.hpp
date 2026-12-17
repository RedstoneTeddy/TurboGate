#pragma once

#include <vector>

#include "../data_classes/data_simulation.hpp"

namespace sim {

    /**
     * @brief Gives the nodes new numbers, so that nodes which change at the same time are close together in the memory.
     *
     * The circuit does exactly the same as before, also while it settles. But big ones run up to 1.8 times faster (make benchmark).
     * @return The new number of every node
     */
    std::vector<dSim::NodeIndex> Improve_node_order(dSim::CompiledCircuit& circuit);
}
