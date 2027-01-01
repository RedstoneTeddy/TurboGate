#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../circuit/instances.hpp"
#include "../editor/document.hpp"

namespace ui {

    struct ModuleUsesAction { // What the user clicked
        dCircuit::ModuleId open_module = 0;
        dCircuit::ModuleId show_module = 0; // Open it and select show_component
        dCircuit::ComponentId show_component = 0;
    };

    /**
     * @brief Where a module is placed in the project. After changing a module (for example its timing), these are the places to check.
     *
     * It shows the module of the open tab, until the user chooses another one.
     */
    class ModuleUsesPanel {
    public:
        ModuleUsesAction Draw(const char* title, const editor::Document& document, dCircuit::ModuleId current_module);
        void Show(dCircuit::ModuleId module_id); // From a menu: choose it, and bring the window to the front
        void Reset() { *this = ModuleUsesPanel(); } // For another project

    private:
        void Draw_chooser(const dCircuit::Project& project, dCircuit::ModuleId current_module);
        void Update(const editor::Document& document, dCircuit::ModuleId module_id); // Only if something has changed
        void Draw_uses(const dCircuit::Project& project, dCircuit::ModuleId module_id, ModuleUsesAction& action) const;
        void Draw_more(const dCircuit::Project& project, dCircuit::ModuleId module_id, ModuleUsesAction& action) const;

        dCircuit::ModuleId chosen_module = 0; // 0 = the one of the open tab
        std::string search;
        bool focus_next_frame = false;

        // What was found, for this revision of the project and this module
        std::uint64_t found_revision = 0;
        dCircuit::ModuleId found_module = 0;
        std::vector<circuit::ModuleUse> uses;
        std::vector<dCircuit::ModuleId> indirect_users; // Contain it through other modules
        std::vector<dCircuit::ModuleId> tested_modules; // The module itself or one of its users, if they have tests
        std::uint64_t copies = 0;
        std::size_t user_count = 0; // Modules that directly contain it
    };
}
