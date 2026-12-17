#pragma once

#include "canvas_types.hpp"

namespace render {
    // The colors that more than one file needs
    const Color WIRE_COLOR = {110, 112, 122}; // Without a signal, or if it is off
    const Color BUS_COLOR = {62, 98, 168};    // Cables with more than 1 bit
    const Color TEXT_COLOR = {35, 35, 45};
    const Color ERROR_COLOR = {215, 40, 40};
    const Color NO_COLOR = {255, 255, 255, 0}; // Completely transparent

    // How the 16 colors look that the user can give to a cable. None of them is the green of a signal that is on.
    Color Get_cable_color(dCircuit::CableColor color); // NONE is completely transparent

    // "value" is what comes into the color input of a screen
    Color Get_screen_color(dCircuit::ScreenColor type, std::uint32_t value);
}
