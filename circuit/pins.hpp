#pragma once

#include <optional>
#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"

namespace circuit {

    // Both work in grid units. The pins include the position and rotation of the component.
    dCircuit::GridPos Get_size(const dCircuit::Project& project, const dCircuit::Component& component); // Without rotation
    std::vector<dCircuit::PinInfo> Get_pins(const dCircuit::Project& project, const dCircuit::Component& component); // Inputs first

    int Get_group_title_height(const dCircuit::GridPos& size); // "size" is the size of the group

    // A comment
    const float COMMENT_TEXT_SIZE = 1.1f;
    const float COMMENT_LINE_HEIGHT = 1.5f;
    const float COMMENT_MARGIN = 0.6f; // Left and right of the text
    std::vector<std::string> Split_lines(const std::string& text); // At least one, it can be empty

    // Returns nothing if the component or the pin does not exist
    std::optional<dCircuit::PinInfo> Find_pin(const dCircuit::Project& project, const dCircuit::Module& module, const dCircuit::PinRef& ref);

    // The MODULE_INPUTs or MODULE_OUTPUTs of a module, from top to bottom
    std::vector<const dCircuit::Component*> Get_ports(const dCircuit::Module& module, dCircuit::PinDirection direction);
}
