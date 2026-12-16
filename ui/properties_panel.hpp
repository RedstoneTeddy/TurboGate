#pragma once

#include <cstdint>
#include <string>

#include "../editor/document.hpp"

namespace ui {

    /**
     * @brief Shows the settings of the selected component, or of the whole module if nothing is selected.
     */
    class PropertiesPanel {
    public:
        void Draw(const char* title, editor::Document& document, dCircuit::ModuleId module_id, bool can_edit);

    private:
        void Draw_module(const dCircuit::Project& project, editor::ModuleEditor& module_editor);
        void Draw_component(const dCircuit::Project& project, editor::ModuleEditor& module_editor);
        bool Draw_settings(const dCircuit::Project& project); // Returns true if the user has finished changing something

        // The user edits these copies. They are put into the module when the user is done, so undo does not go letter by letter.
        dCircuit::Component component;
        std::string part_widths; // Of a Splitter or Merger, as text
        std::string module_name;

        // When these change, the copies are not up to date anymore
        dCircuit::ModuleId shown_module = 0;
        dCircuit::ComponentId shown_component = 0;
        std::uint64_t shown_revision = 0;
    };
}
