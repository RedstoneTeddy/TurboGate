#pragma once

#include <vector>

#include "../editor/module_editor.hpp"

namespace ui {

    /**
     * @brief The order of the pins of a module. The user can change it with the mouse or with small buttons.
     */
    class PortList {
    public:
        void Update(const dCircuit::Module& module); // Call this after every change of the module
        void Draw(editor::ModuleEditor& module_editor, dCircuit::PinDirection direction); // All inputs or all outputs

        // One row of the properties for a single MODULE_INPUT or MODULE_OUTPUT. Returns true if the user has moved it.
        static bool Draw_position(editor::ModuleEditor& module_editor, const dCircuit::Component& port);

    private:
        // Copies, because the module only changes when the user releases the mouse button
        std::vector<dCircuit::ComponentId> input_order;
        std::vector<dCircuit::ComponentId> output_order;
    };
}
