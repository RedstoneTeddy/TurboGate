#pragma once

#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "canvas_types.hpp"
#include "font.hpp"

namespace render {

    struct CableLabel {
        std::string text;
        std::vector<std::vector<dCircuit::GridPos>> paths; // All wires of the cable
    };

    // Writes every label once, next to a long straight piece of its cable. It looks for a place where the label covers nothing
    // of the scene, so everything else has to be in there already. Labels that come first get the better places.
    void Add_cable_labels(CanvasScene& scene, const Font& font, const std::vector<CableLabel>& labels);
}
