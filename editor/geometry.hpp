#pragma once

#include <optional>

#include "../data_classes/data_editor.hpp"

// Finds out what is where in a module

namespace editor {

    dEditor::Geometry Build_geometry(const dCircuit::Project& project, const dCircuit::Module& module);

    // Where the moving parts are in the lists of the geometry. Only valid until it is built again.
    struct MovingPlaces {
        std::vector<std::size_t> components;
        std::vector<std::size_t> groups;
        std::vector<std::size_t> pins;
        std::vector<std::size_t> wires;
    };
    MovingPlaces Find_places(const dEditor::Geometry& geometry, const dEditor::MovingParts& moving);

    // After these parts have moved: the same result as Build_geometry, but a lot faster in huge modules
    void Update_geometry(const dCircuit::Project& project, const dCircuit::Module& module, dEditor::Geometry& geometry, const MovingPlaces& places);

    // The nearest one, if it is close enough. The distances are in grid units.
    std::optional<dCircuit::PinInfo> Find_pin_at(const dEditor::Geometry& geometry, const dEditor::Point& point, double max_distance);
    std::optional<dCircuit::ComponentId> Find_component_at(const dEditor::Geometry& geometry, const dEditor::Point& point);
    std::optional<dEditor::WireHit> Find_wire_at(const dEditor::Geometry& geometry, const dEditor::Point& point, double max_distance);

    std::optional<dEditor::GroupHit> Find_group_at(const dEditor::Geometry& geometry, const dEditor::Point& point, double edge_reach); // Only its title and its edge

    // Also adds everything that is completely inside of these groups. Other components have nothing inside.
    void Add_group_contents(const dEditor::Geometry& geometry, std::unordered_set<dCircuit::ComponentId>& ids);

    // All components that touch the rectangle, and all wires and groups that are completely inside
    dEditor::Selection Find_in_rectangle(const dEditor::Geometry& geometry, const dEditor::Point& corner, const dEditor::Point& other_corner);

    // The smallest rectangle around these components, groups and wires
    dEditor::Rectangle Get_area(const dEditor::Geometry& geometry, const dEditor::Selection& items);

    dCircuit::GridPos Snap_to_grid(const dEditor::Point& point);
}
