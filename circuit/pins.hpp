#pragma once

#include <optional>
#include <vector>

#include "../data_classes/data_circuit.hpp"

namespace circuit {

    // Both work in grid units. The pins include the position and rotation of the component.
    dCircuit::GridPos Get_size(const dCircuit::Project& project, const dCircuit::Component& component); // Without rotation
    std::vector<dCircuit::PinInfo> Get_pins(const dCircuit::Project& project, const dCircuit::Component& component); // Inputs first

    int Get_group_title_height(const dCircuit::GridPos& size); // "size" is the size of the group

    // Returns nothing if the component or the pin does not exist
    std::optional<dCircuit::PinInfo> Find_pin(const dCircuit::Project& project, const dCircuit::Module& module, const dCircuit::PinRef& ref);

    // The MODULE_INPUTs or MODULE_OUTPUTs of a module, from top to bottom
    std::vector<const dCircuit::Component*> Get_ports(const dCircuit::Module& module, dCircuit::PinDirection direction);
}
