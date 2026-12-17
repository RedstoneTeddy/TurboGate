#pragma once

#include <optional>
#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_editor.hpp"

namespace editor {

    struct SearchResult {
        dCircuit::ModuleId module_id = 0;
        dEditor::Selection items; // One component, or all wires of one cable. Empty = the module itself
        std::string name;         // How the user calls it. Empty for components without a name
        std::optional<dCircuit::ComponentType> type; // Only for components
    };

    const std::size_t MAX_SEARCH_RESULTS = 500;

    // Finds modules, components (by their name or type) and cables (by their label) in the whole project. Upper and lower case are the same.
    // The results of "first_module" come first, and in every module the names come before the types.
    std::vector<SearchResult> Find_in_project(const dCircuit::Project& project, const std::string& text, dCircuit::ModuleId first_module);
}
