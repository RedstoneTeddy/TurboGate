#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../editor/document.hpp"
#include "../engine/window.hpp"
#include "../renderer/canvas_renderer.hpp"
#include "../renderer/image.hpp"
#include "../simulation/simulation.hpp"
#include "canvas_tab.hpp"
#include "properties_panel.hpp"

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

        bool Open_project(const std::filesystem::path& project_folder, bool is_example = false); // Returns false if it failed. The old project stays open then.
        void Open_last_project();                       // Or the example, if there is no last one
        void Open_module(dCircuit::ModuleId module_id); // In a new tab, or in the old one if it is already open

        void Draw_frame(); // Draws into the current framebuffer

        // Returns true if the program can be closed now. If something is not saved, it asks the user first.
        bool Request_close();

        const std::vector<std::unique_ptr<CanvasTab>>& Get_tabs() const { return this->tabs; }
        editor::Document& Get_document() { return this->document; }

    private:
        void Create_default_layout(unsigned int dock_space);
        void Handle_shortcuts();
        void Draw_menu();
        void Draw_toolbar();
        void Draw_file_menu();
        void Draw_edit_menu();
        void Handle_library();
        void Draw_tabs();
        void Draw_problems();
        void Draw_status_bar();
        void Draw_open_popup();
        void Draw_save_popup();
        void Draw_unsaved_popup();

        CanvasTab* Get_current_tab();                // The last one that was used, or nullptr
        editor::ModuleEditor* Get_current_editor();
        void Start_floating(const dEditor::Fragment& fragment);
        void Copy(bool delete_original);

        // Simulation. Starting waits until the panels were drawn, so text that the user is typing is used first.
        bool Start_simulation(); // Returns true if it is active now
        void Toggle_run();
        void Step();
        void Stop();
        void Toggle_full_window();
        bool Handle_simulation_shortcuts();
        void Open_instance(sim::InstanceIndex instance); // Shows the inside of a module while the simulation is active

        // Files
        void Show_project();                                           // After another project was opened
        void Ask_to_save(const std::function<void()>& next_action);    // Does the action now, or after the user has decided
        void Save();                                                   // Asks for a folder if there is none
        void Finish_save();                                            // Continues with what the user wanted to do before
        void Remember_project();
        void Load_recent_projects();

        engine::Window& window;
        std::string layout_path; // ImGui only stores a pointer to this
        render::CanvasRenderer renderer;
        editor::Document document;

        sim::Simulation simulation;
        std::function<void()> simulation_action; // What to do with the simulation at the end of this frame
        std::uint64_t failed_revision = 0;       // The simulation could not start with this revision of the project
        bool is_full_window = false;             // Only the circuit, without the panels
        render::Icon start_icon{"icons/start.png"};
        render::Icon pause_icon{"icons/pause.png"};
        render::Icon step_icon{"icons/step.png"};
        render::Icon stop_icon{"icons/stop.png"};

        std::vector<std::unique_ptr<CanvasTab>> tabs;
        dCircuit::ModuleId current_module = 0;
        unsigned int canvas_dock_id = 0;
        PropertiesPanel properties;
        bool is_dragging_from_library = false; // The mouse button is still down
        bool show_grid = true;

        std::vector<std::filesystem::path> recent_projects; // The newest one is the first
        std::function<void()> after_saving;                 // What to do when the question about unsaved changes is answered
        bool save_requested = false;                        // Saving waits until the panels were drawn
        bool show_open_popup = false;
        bool show_save_popup = false;
        bool show_unsaved_popup = false;
        std::string path_text; // What the user typed in a popup
        std::string file_error;
    };
}
