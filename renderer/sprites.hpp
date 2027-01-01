#pragma once

#include <cstdint>
#include <optional>

#include "../data_classes/data_circuit.hpp"

namespace render {

    // Which sprite shows this component? Returns nothing for components which are drawn in other ways.
    // A sprite is a shape of assets/shaders/gate_fragment.glsl, which uses the same numbers.
    std::optional<std::uint32_t> Get_sprite(dCircuit::ComponentType type);
}
