#pragma once

#include <unordered_map>
#include <unordered_set>

#include "../data_classes/data_editor.hpp"

// Lining up components, and spreading them evenly. Groups are left out, they are only a frame around other things.

namespace editor {

    enum class Arrangement {
        LEFT, CENTER, RIGHT,  // Line up the left edges, the middles from left to right, or the right edges
        TOP, MIDDLE, BOTTOM,  // The same from top to bottom
        SPREAD_ACROSS,        // The same space between all of them, from left to right. The first and the last one stay.
        SPREAD_DOWN,          // ... from top to bottom
        COUNT
    };

    const char* Get_arrangement_name(Arrangement arrangement); // For the user, for example "Left Edges"
    int Get_minimum_count(Arrangement arrangement);             // Spreading needs 3 components, lining up 2

    // How far each component has to move. Components that stay where they are, are not in the result.
    std::unordered_map<dCircuit::ComponentId, dCircuit::GridPos> Plan_arrangement(const dEditor::Geometry& geometry,
                                                                                  const std::unordered_set<dCircuit::ComponentId>& ids, Arrangement arrangement);
}
