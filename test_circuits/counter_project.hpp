#pragma once

#include <cstdint>

#include "../data_classes/data_circuit.hpp"

namespace circuits {

    const std::uint64_t COUNTER_HALF_PERIOD = 50;

    struct CounterProject {
        dCircuit::Project project;

        // Components of the main module
        dCircuit::ComponentId reset_switch = 0;
        dCircuit::ComponentId counter = 0;
        dCircuit::ComponentId display = 0;
    };

    /**
     * @brief An 8-bit counter out of nested modules, like a user would build it in the editor.
     *
     * Main -> Counter -> 8x Counter Bit -> Half Adder and Flip-Flop
     */
    CounterProject Create_counter_project();
}
