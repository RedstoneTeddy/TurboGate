#pragma once

#include <functional>
#include <string>
#include <vector>

#include "../data_classes/data_editor.hpp"

// Bigger changes of a module. Undo is not handled here, see module_editor.hpp.

namespace editor {

    // Wires between moved components move too. Wires which are connected on only one side get adjusted.
    void Move_components(const dCircuit::Project& project, dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids, const dCircuit::GridPos& offset);
    // The same, if you already know the wires of these components. This is a lot faster in huge modules.
    void Move_components(const dCircuit::Project& project, dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids,
                         const std::unordered_set<dCircuit::WireId>& connected_wires, const dCircuit::GridPos& offset);
    std::unordered_set<dCircuit::WireId> Find_connected_wires(const dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids);
    std::unordered_set<dCircuit::WireId> Find_cables(const dCircuit::Module& module, const std::unordered_set<dCircuit::WireId>& ids); // All wires from the same outputs, including these
    void Rotate_components(const dCircuit::Project& project, dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids); // Clockwise
    void Delete_selection(dCircuit::Module& module, const dEditor::Selection& selection);

    // Moves one straight piece of a wire up and down or left and right
    void Move_wire_line(const dCircuit::Project& project, dCircuit::Module& module, const dEditor::WireHit& hit, const dCircuit::GridPos& offset);

    // Moves the edges of a group. It never gets too small.
    void Resize_group(dCircuit::Component& group, const dEditor::GroupHit& edges, const dCircuit::GridPos& offset);

    // Removes useless bend points, for example in the middle of a straight line
    void Clean_wire(const dCircuit::Project& project, dCircuit::Module& module, dCircuit::WireId id);

    // Removes the wires of pins which do not exist anymore, for example after a gate got fewer inputs
    void Remove_lost_wires(const dCircuit::Project& project, dCircuit::Module& module, dCircuit::ComponentId id);

    // Call it before Remove_lost_wires, when a gate in the module has fewer inputs than "old_component" (the same gate before the change):
    // the free inputs go away first, from the bottom up, and the wires move to the inputs that are left. Only if there are not enough free ones, wires are lost.
    void Keep_connected_inputs(const dCircuit::Project& project, dCircuit::Module& module, const dCircuit::Component& old_component);

    // The types that all these components can change to without losing their wires, for example AND to OR or Lamp to Number Display.
    // Sorted like ComponentType, without the type that all of them already have. Empty if they do not fit together.
    std::vector<dCircuit::ComponentType> Get_type_changes(const dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids);
    // The same component as another type. Settings that only the old type had are reset, for example the delay of a Buffer.
    dCircuit::Component Convert_component(dCircuit::Component component, dCircuit::ComponentType type);

    // Removes one part of a Splitter or Merger. All other wires stay connected to the part they belong to.
    void Remove_cable_part(dCircuit::Module& module, dCircuit::ComponentId id, std::size_t part);

    // Changes these wires, and all others from the same outputs, because together they are one cable
    void Change_cables(dCircuit::Module& module, const std::unordered_set<dCircuit::WireId>& ids, const std::function<void(dCircuit::Wire&)>& change);

    // Sorts the MODULE_INPUTs or MODULE_OUTPUTs of the module. "ports" has to contain all of one kind.
    void Set_port_order(dCircuit::Module& module, const std::vector<dCircuit::ComponentId>& ports);

    const std::string NEW_COMMENT_TEXT = "Comment"; // Until the user writes something

    // One new component, to place it. Without settings, it gets the default ones of its type.
    dEditor::Fragment Create_fragment(const dCircuit::Module& module, dCircuit::ComponentType type);
    dEditor::Fragment Create_fragment(const dCircuit::Module& module, dCircuit::ComponentType type, const dCircuit::ComponentSettings& settings);

    dEditor::Fragment Copy_selection(const dCircuit::Module& module, const dEditor::Selection& selection);
    void Rotate_fragment(const dCircuit::Project& project, dEditor::Fragment& fragment);
    dCircuit::GridPos Get_fragment_middle(const dCircuit::Project& project, const dEditor::Fragment& fragment);

    // Everything gets new ids. Returns an error message if this is not possible, or an empty string.
    std::string Check_fragment(const dCircuit::Project& project, const dCircuit::Module& module, const dEditor::Fragment& fragment);
    dEditor::Selection Insert_fragment(dCircuit::Module& module, const dEditor::Fragment& fragment, const dCircuit::GridPos& offset);

    // "Counter", or "Counter 2", "Counter 3"... if this name is already used
    std::string Find_unique_name(const std::string& name, const std::function<bool(const std::string&)>& is_used);
}
