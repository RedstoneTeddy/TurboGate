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
#include "../renderer/image.hpp"
#include "../simulation/simulation.hpp"
#include "canvas_tab.hpp"
#include "memory_panel.hpp"
#include "meters_panel.hpp"
#include "properties_panel.hpp"
#include "settings.hpp"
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

        bool Open_project(const std::filesystem::path& project_folder, bool is_example = false); // Returns false if it failed. The old project stays open then.
        void Open_last_project();                       // Or the example, if there is no last one
        void Open_module(dCircuit::ModuleId module_id); // In a new tab, or in the old one if it is already open

        void Draw_frame(); // Draws into the current framebuffer

        void Save_automatically(); // Call this regularly, also if the window is minimized. It saves only if the user wants that and it is time.

        // Returns true if the program can be closed now. If something is not saved, it asks the user first.
        bool Request_close();

        const std::vector<std::unique_ptr<CanvasTab>>& Get_tabs() const { return this->tabs; }
        editor::Document& Get_document() { return this->document; }

    private:
        void Create_default_layout(unsigned int dock_space);
        void Handle_shortcuts();
        void Draw_menu();
        void Draw_toolbar();
        void Draw_step_popup();
        void Draw_file_menu();
        void Draw_edit_menu();
        void Handle_library();
        void Draw_tabs();
        void Update_problems();
        void Draw_problems();
        void Show_problem(const dCircuit::Problem& problem);
        void Draw_status_bar();
        void Draw_open_popup();
        void Draw_save_popup();
        void Draw_unsaved_popup();
        void Draw_settings_window();
        void Draw_make_module_popup();
        void Draw_delete_module_popup();
        void Draw_save_memory_popup();

        CanvasTab* Get_current_tab();                // The last one that was used, or nullptr
        editor::ModuleEditor* Get_current_editor();
        void Start_floating(const dEditor::Fragment& fragment);
        void Copy(bool delete_original);
        void Ask_to_make_module(); // Out of the selected components
        void Delete_module(dCircuit::ModuleId module_id);

        // Simulation. Starting waits until the panels were drawn, so text that the user is typing is used first.
        void Start_simulation(); // In the background, Update_simulation notices when it is ready
        void Update_simulation();
        void Draw_start_progress();
        void Toggle_run();
        void Step();
        void Stop();
        void Toggle_full_window();
        bool Handle_simulation_shortcuts();
        void Open_instance(sim::InstanceIndex instance, std::optional<sim::InstanceIndex> last_instance); // Shows the inside of a module while the simulation is active

        // Files
        void Choose_project();     // With the file dialog of the system, or with a popup to type the path
        void Choose_save_folder();
        void Choose_memory_file(dCircuit::ModuleId module_id, dCircuit::ComponentId component);
        void Save_memory(const MemoryPanel::SaveRequest& request);     // The content of a RAM or ROM at this moment
        void Show_message(const std::string& text, bool is_error); // In the status bar for a few seconds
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
        std::uint64_t started_revision = 0;      // The last start was with this one, no matter if it worked
        bool is_full_window = false;             // Only the circuit, without the panels
        bool was_full_window = false;            // In the last frame
        bool full_window_when_ready = false;
        double ready_message_end = 0.0;          // Until then, the status bar says that the simulation is ready
        std::uint64_t step_size = 1;             // Ticks per click on "Step"
        render::Icon start_icon{"icons/start.png"};
        render::Icon pause_icon{"icons/pause.png"};
        render::Icon step_icon{"icons/step.png"};
        render::Icon stop_icon{"icons/stop.png"};

        std::vector<std::unique_ptr<CanvasTab>> tabs;
        dCircuit::ModuleId current_module = 0;
        unsigned int canvas_dock_id = 0;
        unsigned int problems_dock_id = 0;
        std::vector<dCircuit::Problem> problems; // Of the editor and of the last start
        std::uint64_t problems_revision = 0;     // They belong to this revision of the project. 0 = they are old
        double next_file_check = 0.0;
        PropertiesPanel properties;
        TestsPanel tests;
        MemoryPanel memories;
        MetersPanel meters;
        bool is_dragging_from_library = false; // The mouse button is still down

        Settings settings;
        Settings saved_settings;
        bool show_settings = false;
        double modified_since = 0.0; // For saving automatically
        std::string message;
        bool message_is_error = false;
        double message_end = 0.0;

        std::vector<std::filesystem::path> recent_projects; // The newest one is the first
        std::function<void()> after_saving;                 // What to do when the question about unsaved changes is answered
        std::function<void()> file_dialog;                  // Opened at the end of the frame, because the program waits for it
        bool save_requested = false;                        // Saving waits until the panels were drawn
        bool show_open_popup = false;
        bool show_save_popup = false;
        bool show_unsaved_popup = false;
        bool show_make_module_popup = false;
        std::string new_module_name;
        std::string new_module_info;                        // What the new module will look like
        bool show_delete_module_popup = false;
        dCircuit::ModuleId module_to_delete = 0;
        bool show_save_memory_popup = false;                // Only if there is no file dialog
        dSim::MemoryBlock memory_to_save;
        std::string path_text; // What the user typed in a popup
        std::string file_error;
    };
}
