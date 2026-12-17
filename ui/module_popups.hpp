#pragma once

#include <functional>
#include <string>
#include <utility>

#include "../editor/document.hpp"
#include "status_message.hpp"

namespace ui {

    /**
     * @brief The questions before a module is made out of the selected components, and before a module is deleted.
     */
    class ModulePopups {
    public:
        // "delete_module" is called after the user has confirmed it
        ModulePopups(editor::Document& document, StatusMessage& message, std::function<void(dCircuit::ModuleId)> delete_module)
            : document(document), message(message), delete_module(std::move(delete_module)) {}

        void Ask_to_make(editor::ModuleEditor& module_editor); // Out of its selected components
        void Ask_to_delete(dCircuit::ModuleId module_id) {
            this->module_to_delete = module_id;
            this->show_delete_popup = true;
        }
        void Draw();

    private:
        void Draw_make_popup();
        void Draw_delete_popup();

        editor::Document& document;
        StatusMessage& message;
        std::function<void(dCircuit::ModuleId)> delete_module;

        bool show_make_popup = false;
        dCircuit::ModuleId module_to_change = 0; // The components are in this one
        std::string new_module_name;
        std::string new_module_info; // What the new module will look like

        bool show_delete_popup = false;
        dCircuit::ModuleId module_to_delete = 0;
    };
}
