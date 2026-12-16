#pragma once

#include <cstdint>
#include <string>

#include <glm/glm.hpp>

#include "../data_classes/data_circuit.hpp"
#include "../editor/document.hpp"
#include "../renderer/canvas_renderer.hpp"

namespace ui {

    /**
     * @brief One open module in the middle of the window. It shows the module and gives the mouse to its editor.
     */
    class CanvasTab {
    public:
        explicit CanvasTab(dCircuit::ModuleId module_id) : module_id(module_id) {}

        void Draw(editor::Document& document, render::CanvasRenderer& renderer, bool show_grid, unsigned int dock_id);
        void Fit_to_view() { this->keep_fitted = true; }                  // Show the whole circuit
        void Focus() { this->focus_next_frame = true; }                   // Bring this tab to the front
        void Show_selection() { this->show_selection_next_frame = true; } // Move the camera to what is selected

        dCircuit::ModuleId Get_module_id() const { return this->module_id; }
        dCircuit::ModuleId Get_double_clicked_module() const { return this->double_clicked_module; } // 0 = nothing
        bool Is_open() const { return this->is_open; }
        bool Is_focused() const { return this->is_focused; }
        bool Is_hovered() const { return this->is_hovered; } // The mouse is on the canvas
        const render::Camera& Get_camera() const { return this->camera; }

    private:
        void Handle_mouse(editor::ModuleEditor& module_editor, const glm::dvec2& canvas_pos, const glm::dvec2& canvas_size, double pixel_ratio);
        void Update_meshes(editor::Document& document, editor::ModuleEditor& module_editor, const render::Font& font);
        void Update_camera(editor::ModuleEditor& module_editor);

        dCircuit::ModuleId module_id;
        render::Camera camera;
        render::Framebuffer framebuffer;
        glm::dvec2 scene_min{0.0, 0.0};
        glm::dvec2 scene_max{0.0, 0.0};

        // Every mesh is only uploaded again if something has changed
        render::CanvasMesh circuit_mesh;
        render::CanvasMesh selection_mesh;
        render::CanvasMesh floating_mesh; // What hangs on the mouse
        render::CanvasMesh mouse_mesh;    // New wire, selection box and the pin below the mouse. This one changes every frame.
        std::uint64_t circuit_revision = 0;
        std::uint64_t selection_revision = 0;
        std::uint64_t floating_revision = 0;

        dCircuit::ModuleId double_clicked_module = 0;
        bool is_open = true;
        bool is_focused = false;
        bool is_hovered = false;
        bool is_mouse_down = false; // The left button was pressed on this canvas
        bool keep_fitted = true;    // Until the user moves, zooms or edits. So it also fits after changing the size of the window.
        bool focus_next_frame = true;
        bool show_selection_next_frame = false;
    };
}
