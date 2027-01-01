#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../editor/document.hpp"
#include "../engine/window.hpp"
#include "../renderer/canvas_renderer.hpp"
#include "../simulation/simulation.hpp"
#include "canvas_tab.hpp"
#include "keyboard_capture.hpp"
#include "library_panel.hpp"
#include "memory_editor.hpp"
#include "memory_files.hpp"
#include "memory_panel.hpp"
#include "meters_panel.hpp"
#include "module_uses_panel.hpp"
#include "module_popups.hpp"
#include "problems_panel.hpp"
#include "project_files.hpp"
#include "properties_panel.hpp"
#include "quick_place.hpp"
#include "search_popup.hpp"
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
        void Open_last_project(); // Or only shows the start page, if the user wants that
        void Save_automatically() { this->project_files.Save_automatically(this->settings); } // Call this regularly, also if the window is minimized
        bool Request_close() { return this->project_files.Request_close(); }                  // Returns true if the program can be closed now

        void Open_module(dCircuit::ModuleId module_id); // In a new tab, or in the old one if it is already open

        void Draw_frame(); // Draws into the current framebuffer

    private:
        // Parts of the frame
        void Draw_dock_space();
        void Create_default_layout(unsigned int dock_space);
        void Handle_shortcuts();
        void Draw_menu();
        void Draw_file_menu();
        void Draw_edit_menu();
        void Draw_help_menu();
        void Draw_start_page();
        void Draw_panels();
        void Handle_library();
        void Draw_canvas();
        void Draw_tabs();
        bool Can_close_current_tab(); // Not the tab of the main module
        void Close_current_tab();
        void Draw_settings_window();
        void Draw_popups();
        void Draw_breakpoint_popup(); // When a lamp with "pause when on" has paused the simulation
        void Save_picture(bool whole_module); // As a PNG: what the canvas shows, or the whole module
        void Write_picture(const std::filesystem::path& path, const render::Image& picture);
        void Show_lamp(const sim::Breakpoint& breakpoint);
        void Show_file_dialogs();

        CanvasTab* Get_current_tab();                // The last one that was used, or nullptr
        CanvasTab* Find_tab(dCircuit::ModuleId module_id);
        editor::ModuleEditor* Get_current_editor();
        void Show_project(); // After another project was opened
        void Show_problem(const dCircuit::Problem& problem);
        void Show_items(dCircuit::ModuleId module_id, const dEditor::Selection& items); // Opens the module, selects them and moves the camera there
        void Open_instance(sim::InstanceIndex instance, std::optional<sim::InstanceIndex> last_instance); // Shows the inside of a module while the simulation is active
        void Start_floating(const dEditor::Fragment& fragment);
        void Copy(bool delete_original);
        void Delete_module(dCircuit::ModuleId module_id);

        // Back and forward, like in a web browser
        struct Place {
            dCircuit::ModuleId module_id = 0;
            render::Camera camera;
        };
        void Remember_place(dCircuit::ModuleId module_id); // Before the user goes somewhere else
        void Go_to_place(std::vector<Place>& from, std::vector<Place>& to);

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
        MemoryEditor memory_editor;
        ModulePopups module_popups;
        PropertiesPanel properties;
        ProblemsPanel problems;
        TestsPanel tests;
        MemoryPanel memories;
        MetersPanel meters;
        ModuleUsesPanel module_uses;
        SearchPopup search_popup;
        QuickPlace quick_place;
        KeyboardCapture keyboard;

        std::vector<std::unique_ptr<CanvasTab>> tabs;
        dCircuit::ModuleId current_module = 0;
        unsigned int canvas_dock_id = 0;
        bool was_full_window = false;          // In the last frame
        bool is_dragging_from_library = false; // The mouse button is still down

        std::vector<Place> back_places; // The newest one is the last
        std::vector<Place> forward_places;
        bool is_going_to_place = false;

        LibraryState library;
        bool show_settings = false;
        bool show_shortcuts = false;
        float dpi_scale = 1.0f;   // Of the operating system
        int applied_ui_scale = 0; // Settings::ui_scale, as the style has it now
        std::uint64_t seen_breakpoint_hits = 0;
        bool open_breakpoint_popup = false;
        std::function<void()> picture_dialog; // Waits for the end of the frame, like the other file dialogs
    };
}
