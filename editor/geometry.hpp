#pragma once

#include <optional>

#include "../data_classes/data_editor.hpp"

// Finds out what is where in a module

namespace editor {

    dEditor::Geometry Build_geometry(const dCircuit::Project& project, const dCircuit::Module& module);

    // The nearest one, if it is close enough. The distances are in grid units.
    std::optional<dCircuit::PinInfo> Find_pin_at(const dEditor::Geometry& geometry, const dEditor::Point& point, double max_distance);
    std::optional<dCircuit::ComponentId> Find_component_at(const dEditor::Geometry& geometry, const dEditor::Point& point);
    std::optional<dEditor::WireHit> Find_wire_at(const dEditor::Geometry& geometry, const dEditor::Point& point, double max_distance);

    // All components that touch the rectangle, and all wires that are completely inside
    dEditor::Selection Find_in_rectangle(const dEditor::Geometry& geometry, const dEditor::Point& corner, const dEditor::Point& other_corner);

    dCircuit::GridPos Snap_to_grid(const dEditor::Point& point);
}
