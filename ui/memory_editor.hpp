#pragma once

#include <filesystem>
#include <string>

#include "../editor/document.hpp"
#include "../simulation/memory_file.hpp"
#include "status_message.hpp"

namespace ui {

    /**
     * @brief A window to write the file of a RAM or ROM as hex text, opened with "Edit Content..." in the properties.
     *
     * Saving writes the raw bytes (see sim::Save_memory_words) and makes the memory use this file.
     */
    class MemoryEditor {
    public:
        MemoryEditor(editor::Document& document, StatusMessage& message) : document(document), message(message) {}

        void Open(dCircuit::ModuleId new_module_id, dCircuit::ComponentId new_component_id); // Loads the file of this memory, if it has one
        void Draw(bool can_edit);

    private:
        const dCircuit::Component* Find_memory() const; // nullptr if it does not exist anymore
        std::filesystem::path Get_full_path() const;     // Empty if a relative path is typed in a project without a folder
        void Load(const dCircuit::Component& memory);
        void Save(const dCircuit::Component& memory, bool can_edit);
        void Parse() { this->parsed = sim::Parse_memory_text(this->text, this->address_bits, this->data_bits); }

        editor::Document& document;
        StatusMessage& message;

        bool is_open = false;
        bool should_focus = false;
        dCircuit::ModuleId module_id = 0;
        dCircuit::ComponentId component_id = 0;
        int address_bits = 1; // The text was checked with these. They change if the user changes the memory in the properties.
        int data_bits = 1;

        std::string path_text; // As it is saved in the project: relative to the project folder, or complete
        std::string text;
        sim::MemoryText parsed;
        std::string file_error; // Of loading or saving
        std::string text_note;  // Why the saved text with the comments is not shown
    };
}
