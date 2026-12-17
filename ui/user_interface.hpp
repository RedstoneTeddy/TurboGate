#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../editor/document.hpp"
#include "../engine/window.hpp"
#include "../renderer/canvas_renderer.hpp"
#include "../simulation/simulation.hpp"
#include "canvas_tab.hpp"
#include "memory_files.hpp"
#include "memory_panel.hpp"
#include "meters_panel.hpp"
#include "problems_panel.hpp"
#include "project_files.hpp"
#include "properties_panel.hpp"
#include "settings.hpp"
#include "simulation_controls.hpp"
#include "status_message.hpp"
#include "tests_panel.hpp"

namespace ui {

    /**
     * @brief Everything inside of the window: the menu, the panels and the canvas tabs.
     */
    class UserInterface {
    public:
        explicit UserInterface(engine::Window& window);
        ~UserInterface();
        UserInterface(const UserInterface&) = delete;
        UserInterface& operator=(const UserInterface&) = delete;

        // See ProjectFiles
        bool Open_project(const std::filesystem::path& project_folder) { return this->project_files.Open_project(project_folder); }
        void Open_last_project() { this->project_files.Open_last_project(); }
        void Save_automatically() { this->project_files.Save_automatically(this->settings); } // Call this regularly, also if the window is minimized
        bool Request_close() { return this->project_files.Request_close(); }                  // Returns true if the program can be closed now

        void Open_module(dCircuit::ModuleId module_id); // In a new tab, or in the old one if it is already open

        void Draw_frame(); // Draws into the current framebuffer

        const std::vector<std::unique_ptr<CanvasTab>>& Get_tabs() const { return this->tabs; }
        editor::Document& Get_document() { return this->document; }

    private:
        // Parts of the frame
        void Draw_dock_space();
        void Create_default_layout(unsigned int dock_space);
        void Handle_shortcuts();
        void Draw_menu();
        void Draw_file_menu();
        void Draw_edit_menu();
        void Draw_panels();
        void Handle_library();
        void Draw_canvas();
        void Draw_tabs();
        void Draw_status_bar();
        void Draw_simulation_status();
        void Draw_editor_status();
        void Draw_settings_window();
        void Draw_make_module_popup();
        void Draw_delete_module_popup();
        void Show_file_dialogs();

        CanvasTab* Get_current_tab();                // The last one that was used, or nullptr
        editor::ModuleEditor* Get_current_editor();
        void Show_project(); // After another project was opened
        void Show_problem(const dCircuit::Problem& problem);
        void Open_instance(sim::InstanceIndex instance, std::optional<sim::InstanceIndex> last_instance); // Shows the inside of a module while the simulation is active
        void Start_floating(const dEditor::Fragment& fragment);
        void Copy(bool delete_original);
        void Ask_to_make_module(); // Out of the selected components
        void Delete_module(dCircuit::ModuleId module_id);

        engine::Window& window;
        std::string layout_path; // ImGui only stores a pointer to this
        render::CanvasRenderer renderer;
        editor::Document document;
        sim::Simulation simulation;
        Settings settings;
        Settings saved_settings;
        StatusMessage message;

        // Parts with their own state. Some of them keep references to the objects above, so they have to be below them.
        SimulationControls controls;
        ProjectFiles project_files;
        MemoryFiles memory_files;
        PropertiesPanel properties;
        ProblemsPanel problems;
        TestsPanel tests;
        MemoryPanel memories;
        MetersPanel meters;

        std::vector<std::unique_ptr<CanvasTab>> tabs;
        dCircuit::ModuleId current_module = 0;
        unsigned int canvas_dock_id = 0;
        bool was_full_window = false;          // In the last frame
        bool is_dragging_from_library = false; // The mouse button is still down

        bool show_settings = false;
        bool show_make_module_popup = false;
        std::string new_module_name;
        std::string new_module_info; // What the new module will look like
        bool show_delete_module_popup = false;
        dCircuit::ModuleId module_to_delete = 0;
    };
}
