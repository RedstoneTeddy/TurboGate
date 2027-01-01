#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "../editor/document.hpp"
#include "../editor/shared_settings.hpp"
#include "port_list.hpp"

namespace ui {

    /**
     * @brief Shows the settings of the selected component or cables, or of the whole module if nothing is selected.
     */
    class PropertiesPanel {
    public:
        void Draw(const char* title, editor::Document& document, dCircuit::ModuleId module_id, bool can_edit);

        // The user wants to select a file for this RAM or ROM. 0 = no. The file dialog itself belongs to the UserInterface.
        dCircuit::ComponentId Get_file_request() const { return this->file_request; }
        // The user wants to write the content of this RAM or ROM in the memory editor. 0 = no.
        dCircuit::ComponentId Get_edit_request() const { return this->edit_request; }

        // The next time a comment is visible here, the cursor goes into its text
        void Edit_comment() { this->focus_comment = true; }

    private:
        void Draw_content(const editor::Document& document, editor::ModuleEditor& module_editor);
        void Update_copies(const editor::Document& document, const editor::ModuleEditor& module_editor, dCircuit::ComponentId selected_component);
        void Draw_module(const dCircuit::Project& project, editor::ModuleEditor& module_editor);
        void Draw_component(const editor::Document& document, editor::ModuleEditor& module_editor);
        void Draw_component_rows(const editor::Document& document, editor::ModuleEditor& module_editor);
        void Draw_comment(editor::ModuleEditor& module_editor);
        void Draw_cables(const dCircuit::Project& project, editor::ModuleEditor& module_editor);
        void Draw_many(const dCircuit::Project& project, editor::ModuleEditor& module_editor); // Several components are selected
        static void Draw_arrange_buttons(editor::ModuleEditor& module_editor);

        // These return true if the user has finished changing something
        bool Draw_settings(const editor::Document& document);
        bool Draw_parts(std::vector<int>& part_widths, bool is_advanced);
        bool Draw_equal_parts_popup(std::vector<int>& part_widths);
        bool Draw_screen(dCircuit::ScreenSettings& screen) const;
        static bool Draw_lamp(dCircuit::InteractionSettings& lamp, bool is_advanced);
        bool Draw_underground(editor::ModuleEditor& module_editor);
        bool Draw_keypad(dCircuit::KeypadSettings& keypad) const;
        bool Draw_key_codes(dCircuit::KeypadSettings& keypad) const;
        bool Draw_memory(dCircuit::MemorySettings& memory, const std::filesystem::path& project_folder);
        bool Draw_disk(dCircuit::MemorySettings& memory, const std::filesystem::path& project_folder, bool is_valid);
        static void Draw_file_info(const dCircuit::MemorySettings& memory, const std::filesystem::path& project_folder, bool is_valid);

        // The user edits these copies. They are put into the module when the user is done, so undo does not go letter by letter.
        dCircuit::Component component;
        std::string module_name;
        std::string cable_label;
        PortList ports;
        struct SharedValue { // Of many selected components. Nothing = they have different values
            editor::SharedSetting setting;
            std::optional<std::uint64_t> value;
        };
        std::vector<SharedValue> shared_values;
        std::string selected_types; // "5 AND, 3 OR"

        std::optional<std::size_t> removed_part; // Of a Splitter or Merger
        int new_part_count = 8;                  // In the popup to create many parts at once
        int new_part_width = 1;
        dCircuit::ComponentId file_request = 0;
        dCircuit::ComponentId edit_request = 0;
        bool focus_comment = false;

        // When these change, the copies are not up to date anymore
        dCircuit::ModuleId shown_module = 0;
        dCircuit::ComponentId shown_component = 0;
        std::uint64_t shown_revision = 0;
        std::uint64_t shown_selection_revision = 0;
    };
}
