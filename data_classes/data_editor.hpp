#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <unordered_set>
#include <vector>

#include "data_circuit.hpp"

// What the editor remembers while the user works on a module. Nothing of this is saved.

namespace dEditor {

    struct Point { // A position on the canvas in grid units, but not snapped to the grid
        double x = 0.0;
        double y = 0.0;
    };

    struct Rectangle { // The smallest one around everything that was added to it
        dCircuit::GridPos min = {std::numeric_limits<int>::max(), std::numeric_limits<int>::max()};
        dCircuit::GridPos max = {std::numeric_limits<int>::lowest(), std::numeric_limits<int>::lowest()};

        bool Is_empty() const { return this->min.x > this->max.x; } // Nothing was added yet
        dCircuit::GridPos Get_size() const { return this->max - this->min; }
        void Add(const dCircuit::GridPos& pos) {
            this->min = {std::min(this->min.x, pos.x), std::min(this->min.y, pos.y)};
            this->max = {std::max(this->max.x, pos.x), std::max(this->max.y, pos.y)};
        }
        void Add(const dCircuit::GridPos& other_min, const dCircuit::GridPos& other_max) {
            this->Add(other_min);
            this->Add(other_max);
        }
    };

    // What the left mouse button is doing
    enum class Mode : std::uint8_t {
        IDLE,
        PRESSED,        // On a component or wire, but the mouse did not move yet
        MOVE,           // Dragging the selected components
        MOVE_LINE,      // Dragging one straight piece of a wire
        RESIZE_GROUP,   // Dragging the edge of a group
        SELECTION_BOX,
        WIRE,           // Drawing a new wire
        FLOATING        // New or pasted components hang on the mouse
    };

    struct Selection {
        std::unordered_set<dCircuit::ComponentId> components;
        std::unordered_set<dCircuit::WireId> wires;
        bool Is_empty() const { return this->components.empty() && this->wires.empty(); }
        bool operator==(const Selection& other) const = default;
    };

    struct Fragment { // Components and the wires between them, for the clipboard and for placing
        std::vector<dCircuit::Component> components;
        std::vector<dCircuit::Wire> wires;
    };

    struct WireDraft { // The wire the user is drawing. It starts at an output or at an input
        dCircuit::PinRef start;
        dCircuit::GridPos start_pos;
        std::vector<dCircuit::GridPos> bend_points; // In the order the user clicked them
        dCircuit::GridPos end_pos;                  // At the mouse
        std::string error;                          // Why it can not be connected here, or empty
    };



    // Positions of everything in a module. Calculated once after every change, so searching below the mouse is fast.
    struct ComponentShape {
        dCircuit::ComponentId id = 0;
        dCircuit::GridPos min;
        dCircuit::GridPos max;
    };

    struct WireShape {
        dCircuit::WireId id = 0;
        std::vector<dCircuit::GridPos> path;
    };

    struct Geometry {
        std::vector<ComponentShape> components; // Without the groups
        std::vector<ComponentShape> groups;
        std::vector<dCircuit::PinInfo> pins;
        std::vector<WireShape> wires;
    };

    struct MovingParts { // What changes while the user drags something. Everything else stays as it is.
        std::unordered_set<dCircuit::ComponentId> components;
        std::unordered_set<dCircuit::WireId> wires;
        std::unordered_set<dCircuit::WireId> cables; // All wires from the same outputs. They share their label and the dots where they split up
    };

    struct GroupHit { // A position on the title or on the edge of a group
        dCircuit::ComponentId id = 0;
        bool left = false; // Two of them can be true, then it is a corner
        bool right = false;
        bool top = false;
        bool bottom = false;
        bool Is_edge() const { return this->left || this->right || this->top || this->bottom; } // Otherwise it is the title
    };

    struct WireHit { // A position on a wire
        dCircuit::WireId id = 0;
        std::size_t line = 0; // Between point number "line" and "line + 1" of the path
        dCircuit::GridPos pos;
    };
}
