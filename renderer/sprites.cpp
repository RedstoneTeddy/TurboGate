#include "sprites.hpp"

#include <algorithm>
#include <array>

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    // The place in this list is the number of the shape in gate_fragment.glsl
    const std::array<ComponentType, 9> sprites = {
        ComponentType::AND, ComponentType::OR, ComponentType::XOR, ComponentType::NAND, ComponentType::NOR,
        ComponentType::XNOR, ComponentType::NOT, ComponentType::BUFFER, ComponentType::METER
    };
}


namespace render {

    std::optional<std::uint32_t> Get_sprite(ComponentType type) {
        const auto found = std::find(sprites.begin(), sprites.end(), type);
        if (found == sprites.end()) {
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(found - sprites.begin());
    }
}
