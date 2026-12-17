#include "cable_colors.hpp"

#include <array>
#include <utility>

// "Library-private" functions
namespace {
    // This needs (!) to line up with dCircuit::CableColor
    constexpr std::array<render::Color, std::to_underlying(dCircuit::CableColor::COUNT)> cable_colors = {{
        {0, 0, 0, 0},
        {230, 50, 50}, {130, 20, 35}, {245, 130, 25}, {250, 180, 135},
        {245, 205, 30}, {140, 90, 45}, {120, 120, 30}, {180, 220, 40},
        {0, 125, 130}, {60, 215, 210}, {85, 180, 250}, {35, 90, 225},
        {25, 35, 115}, {125, 60, 200}, {250, 135, 195}, {215, 30, 150}
    }};
}


namespace render {

    Color Get_cable_color(dCircuit::CableColor color) {
        return cable_colors[std::to_underlying(color)];
    }
}
