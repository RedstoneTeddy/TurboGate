#pragma once

#include "../data_classes/data_editor.hpp"

namespace editor {

    // Finds a way for a new wire that does not lie on top of other signals, because that would look like they are connected.
    // Returns the bend points. They are empty if the normal way of a wire is already fine.
    std::vector<dCircuit::GridPos> Find_free_way(const dEditor::Geometry& geometry, const dCircuit::Module& module,
                                                 const dCircuit::PinInfo& from, const dCircuit::PinInfo& to);

    // Does this for all wires of these components which have no bend points yet
    void Find_free_ways(const dCircuit::Project& project, dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids);

    // Forgets the corners of these wires and finds new ways for them, for example after a lot of moving
    void Find_new_ways(const dCircuit::Project& project, dCircuit::Module& module, const std::unordered_set<dCircuit::WireId>& ids);
}
