#pragma once

#include "../data_classes/data_circuit.hpp"
#include "canvas_types.hpp"
#include "font.hpp"

namespace render {
    // Converts a module into shapes. This is only needed after the module was changed, not every frame.
    CanvasScene Build_scene(const dCircuit::Project& project, const dCircuit::Module& module, const Font& font);
}
