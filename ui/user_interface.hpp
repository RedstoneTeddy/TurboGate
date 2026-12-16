#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "../engine/window.hpp"
#include "../renderer/canvas_renderer.hpp"
#include "canvas_tab.hpp"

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

        bool Open_project(const std::filesystem::path& folder); // Returns false if it failed. The old project stays open then.
        void Open_module(dCircuit::ModuleId module_id);         // In a new tab, or in the old one if it is already open

        void Draw_frame(); // Draws into the current framebuffer

        const std::vector<std::unique_ptr<CanvasTab>>& Get_tabs() const { return this->tabs; }

    private:
        void Create_default_layout(unsigned int dock_space);
        void Draw_menu();
        void Draw_open_popup();
        void Draw_library();
        void Draw_properties();
        void Draw_problems();
        void Draw_status_bar();
        CanvasTab* Get_current_tab(); // The last one that was used, or nullptr

        engine::Window& window;
        std::string layout_path; // ImGui only stores a pointer to this
        render::CanvasRenderer renderer;

        dCircuit::Project project;
        std::filesystem::path project_folder;
        std::vector<dCircuit::Problem> problems;

        std::vector<std::unique_ptr<CanvasTab>> tabs;
        dCircuit::ModuleId current_module = 0;
        unsigned int canvas_dock_id = 0;

        bool show_grid = true;
        bool show_open_popup = false;
        std::string open_path; // What the user typed
        std::string open_error;
    };
}
