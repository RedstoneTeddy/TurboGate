#pragma once

#include <optional>
#include <unordered_set>

#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_editor.hpp"

namespace ui {

    // What the user did in the library in this frame
    struct LibraryAction {
        std::optional<dEditor::Fragment> new_component; // Should hang on the mouse now
        dCircuit::ModuleId open_module = 0;             // 0 = nothing
        dCircuit::ModuleId delete_module = 0;
        bool create_module = false;
    };

    LibraryAction Draw_library(const char* title, const dCircuit::Project& project, const std::unordered_set<dCircuit::ModuleId>& unused_modules,
                               dCircuit::ModuleId current_module, bool can_edit);
}
