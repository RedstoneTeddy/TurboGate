#pragma once

#include "canvas_types.hpp"

namespace render {
    // How the 16 colors look that the user can give to a cable. None of them is the green of a signal that is on.
    Color Get_cable_color(dCircuit::CableColor color); // NONE is completely transparent
}
