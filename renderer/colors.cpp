#include "colors.hpp"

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

    Color Get_screen_color(dCircuit::ScreenColor type, std::uint32_t value) {
        const auto get_byte = [value](int first_bit) { return static_cast<std::uint8_t>((value >> first_bit) & 0xFF); };
        const auto get_4_bits = [value](int first_bit) { return static_cast<std::uint8_t>(((value >> first_bit) & 0xF) * 17); }; // 0xF -> 0xFF
        switch (type) {
            case dCircuit::ScreenColor::BLACK_WHITE: return value == 0 ? Color{0, 0, 0} : Color{255, 255, 255};
            case dCircuit::ScreenColor::GRAYSCALE: return Color{get_byte(0), get_byte(0), get_byte(0)};
            case dCircuit::ScreenColor::SIMPLE_COLOR: return Color{get_4_bits(8), get_4_bits(4), get_4_bits(0)};
            case dCircuit::ScreenColor::TRUE_COLOR: return Color{get_byte(16), get_byte(8), get_byte(0)};
            case dCircuit::ScreenColor::COUNT: break;
        }
        return Color{};
    }
}
