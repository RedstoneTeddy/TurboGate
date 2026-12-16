#pragma once

#include <vector>

#include "../data_classes/data_circuit.hpp"

namespace circuit {
    // All points of a wire from pin to pin. It only goes horizontally and vertically.
    // Without bend points, it finds a simple way by itself.
    std::vector<dCircuit::GridPos> Get_wire_path(const dCircuit::GridPos& from, const dCircuit::GridPos& to, const std::vector<dCircuit::GridPos>& bend_points);
}
