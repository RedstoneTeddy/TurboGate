#pragma once

#include <unordered_set>
#include <utility>
#include <vector>

#include "../data_classes/data_circuit.hpp"

// Connecting many pins with one wire: the user draws the first wire with Ctrl, and the others follow in the same order.

namespace editor {

    struct WirePlan {
        std::vector<std::pair<dCircuit::PinRef, dCircuit::PinRef>> wires; // From an output to an input. The first one is the drawn wire
        std::vector<std::pair<dCircuit::GridPos, dCircuit::GridPos>> lines; // Where the pins of each wire are, for a preview
        std::size_t skipped = 0; // Pairs that do not fit, for example because of different bit widths
    };

    // "start" and "end" are the pins of the drawn wire, in any direction. Each end is one of these:
    //   - a column: the same pin of all selected components, from top to bottom. If its component is selected with others, and the other one is not.
    //   - a row: this pin and the next ones of the same component.
    // Both start at the pin of the drawn wire, everything before it is left out.
    WirePlan Plan_many_wires(const dCircuit::Project& project, const dCircuit::Module& module, const dCircuit::PinRef& start, const dCircuit::PinRef& end,
                             const std::unordered_set<dCircuit::ComponentId>& selected);
}
