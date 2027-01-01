#pragma once

#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"

// The basic functions to change a circuit. The editor uses these too.

namespace circuit {

    dCircuit::ComponentSettings Get_default_settings(dCircuit::ComponentType type);

    // The references stay valid until the module gets deleted
    dCircuit::Module& Add_module(dCircuit::Project& project, const std::string& name);

    dCircuit::ComponentId Add_component(dCircuit::Module& module, dCircuit::ComponentType type, const dCircuit::GridPos& pos,
                                        const dCircuit::ComponentSettings& settings, const std::string& label = "");
    void Remove_component(dCircuit::Module& module, dCircuit::ComponentId id); // Also removes all wires connected to it

    // Throws std::invalid_argument if this connection is not allowed
    dCircuit::WireId Add_wire(const dCircuit::Project& project, dCircuit::Module& module, const dCircuit::PinRef& from, const dCircuit::PinRef& to,
                              const std::vector<dCircuit::GridPos>& bend_points = {});

    // Underground Cables: the entrance with this name, or nullptr if there is none or more than one
    const dCircuit::Component* Find_underground_entrance(const dCircuit::Module& module, const std::string& name);
    // Every exit gets the bit width of its entrance. Returns true if something changed
    bool Sync_underground_widths(dCircuit::Module& module);
    // Cable Nodes, Meters, Null Outputs and Underground Cables get the width of the cable at their input, along whole chains of them.
    // Returns true if something changed
    bool Sync_cable_widths(const dCircuit::Project& project, dCircuit::Module& module);

    dCircuit::PinRef Input_pin(dCircuit::ComponentId component, std::uint32_t pin = 0);
    dCircuit::PinRef Output_pin(dCircuit::ComponentId component, std::uint32_t pin = 0);
}
