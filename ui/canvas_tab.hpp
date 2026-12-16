#pragma once

#include <glm/glm.hpp>

#include "../data_classes/data_circuit.hpp"
#include "../renderer/canvas_renderer.hpp"

namespace ui {

    /**
     * @brief One open module in the middle of the window.
     */
    class CanvasTab {
    public:
        explicit CanvasTab(dCircuit::ModuleId module_id) : module_id(module_id) {}

        void Draw(const dCircuit::Project& project, render::CanvasRenderer& renderer, bool show_grid, unsigned int dock_id);
        void Fit_to_view() { this->keep_fitted = true; } // Show the whole circuit
        void Focus() { this->focus_next_frame = true; }  // Bring this tab to the front

        dCircuit::ModuleId Get_module_id() const { return this->module_id; }
        bool Is_open() const { return this->is_open; }
        bool Is_focused() const { return this->is_focused; }
        const render::Camera& Get_camera() const { return this->camera; }

    private:
        void Handle_mouse(const glm::dvec2& canvas_pos, const glm::dvec2& canvas_size, double pixel_ratio);

        dCircuit::ModuleId module_id;
        render::Camera camera;
        render::CanvasMesh mesh;
        render::Framebuffer framebuffer;
        glm::dvec2 scene_min{0.0, 0.0};
        glm::dvec2 scene_max{0.0, 0.0};

        bool is_open = true;
        bool is_focused = false;
        bool scene_changed = true; // The shapes have to be uploaded again
        bool keep_fitted = true; // Until the user moves or zooms, so it also fits after changing the size of the window
        bool focus_next_frame = true;
    };
}
