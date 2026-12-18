#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../editor/document.hpp"

namespace ui {

    /**
     * @brief Space on the canvas: type "xor", press Enter, and the gate hangs on the mouse.
     * It knows all types of components and all modules that can be placed in the current module.
     */
    class QuickPlace {
    public:
        void Open() { this->should_open = true; }

        // Returns what the user has chosen, to hang it on the mouse. Call it in every frame
        std::optional<dEditor::Fragment> Draw(const editor::Document& document, dCircuit::ModuleId current_module);

    private:
        struct Option {
            std::string name;
            dCircuit::ComponentType type = dCircuit::ComponentType::AND;
            dCircuit::ModuleId module_id = 0; // Only for an instance of a module
        };

        void Update(const editor::Document& document, dCircuit::ModuleId current_module);
        bool Draw_options(bool has_moved); // Returns true if the user has clicked on one

        bool should_open = false;
        std::string text;
        std::vector<Option> options; // The best first
        std::size_t selected = 0;

        // The options belong to these
        std::string shown_text;
        std::uint64_t shown_revision = 0;
        dCircuit::ModuleId shown_module = 0;
    };
}
