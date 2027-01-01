#pragma once

#include <string>

#include "../editor/document.hpp"

namespace ui {

    struct ContextMenuAction { // What the menu can not do alone
        dCircuit::ModuleId open_module = 0;
        dCircuit::ModuleId find_uses = 0; // Show where it is placed, in the Module Uses panel
        bool edit_comment = false; // The selected one
        bool make_module = false;  // Out of the selection
    };

    /**
     * @brief The menu of the right mouse button on the canvas. It is always for the selection.
     * All functions have to be called inside of the same window.
     */
    class ContextMenu {
    public:
        void Open();
        ContextMenuAction Draw(editor::Document& document, editor::ModuleEditor& module_editor); // Draws nothing while the menu is closed
        void Use_new_label(editor::ModuleEditor& module_editor); // The label of a cable is only changed after the menu was closed

    private:
        void Draw_cables(editor::ModuleEditor& module_editor);

        std::string cable_label;
        bool has_new_label = false;
    };
}
