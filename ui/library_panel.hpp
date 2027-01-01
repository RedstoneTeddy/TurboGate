#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_editor.hpp"

namespace ui {

    // What the user did in the library in this frame
    struct LibraryAction {
        std::optional<dEditor::Fragment> new_component; // Should hang on the mouse now
        dCircuit::ModuleId open_module = 0;             // 0 = nothing
        dCircuit::ModuleId delete_module = 0;
        dCircuit::ModuleId find_uses = 0; // Show where it is placed, in the Module Uses panel
        bool create_module = false;
        std::optional<std::vector<dCircuit::ModuleFolder>> new_folders; // The user has changed the folders
    };

    // What the library keeps from one frame to the next
    struct LibraryState {
        std::string search; // The text of the search field. Only what contains it is visible.
        std::optional<std::size_t> renamed_folder;
        std::string folder_name; // While renaming
        bool open_rename_popup = false;
    };

    LibraryAction Draw_library(const char* title, const dCircuit::Project& project, const std::unordered_set<dCircuit::ModuleId>& unused_modules,
                               dCircuit::ModuleId current_module, bool can_edit, LibraryState& state);
}
