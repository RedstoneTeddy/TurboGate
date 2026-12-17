#pragma once

#include <string>
#include <unordered_set>
#include <vector>

#include "../data_classes/data_editor.hpp"

// Turns a part of a module into a new module. This happens in two steps, because the new module has to be
// in the project before an instance of it can be connected.

namespace editor {

    struct PortWire { // How one pin of the new module is connected on the outside
        dCircuit::ComponentId port = 0;
        std::vector<dCircuit::Wire> wires; // The old ones. An input needs only one, because they all have the same source.
    };

    struct ExtractedModule {
        std::string error;                                     // Why it is not possible, or empty
        dCircuit::Module content;                              // Id and name are still missing
        std::unordered_set<dCircuit::ComponentId> components;  // What was moved into it
        std::vector<PortWire> inputs;
        std::vector<PortWire> outputs;
    };

    // Switches, buttons, lamps, displays and module pins only make sense where they are now, so they stay outside
    bool Can_extract(dCircuit::ComponentType type);

    // Step 1: copies the components and the wires between them. Every signal that crosses the border gets a pin.
    ExtractedModule Extract_module(const dCircuit::Project& project, const dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids);

    // Step 2: replaces the components by one instance of the new module. Returns its id.
    dCircuit::ComponentId Insert_extracted_module(const dCircuit::Project& project, dCircuit::Module& module, const ExtractedModule& extracted, dCircuit::ModuleId new_module);
}
