#pragma once

#include <cstdint>

#include <glm/glm.hpp>

#include "../renderer/canvas_renderer.hpp"

namespace ui {

    /**
     * @brief A small picture of the whole module in the corner of the canvas, if the module does not fit into the view.
     * A rectangle shows the visible part. Clicking or dragging on it moves the camera there.
     */
    class Minimap {
    public:
        // Before the canvas uses the mouse. Returns true if the mouse belongs to the minimap, then the canvas must ignore it.
        bool Handle_mouse(render::Camera& camera, double pixel_ratio, bool is_canvas_hovered);

        // After the canvas is drawn, in the same window. The picture is only drawn again if the revision of the mesh is new.
        void Draw(render::CanvasRenderer& renderer, const render::CanvasMesh& mesh, std::uint64_t mesh_revision, const glm::dvec2& scene_min, const glm::dvec2& scene_max,
                  const render::Camera& camera, const glm::dvec2& canvas_pos, const glm::dvec2& canvas_size, double pixel_ratio);
        void Hide() { this->is_visible = false; }

    private:
        glm::dvec2 To_screen(const glm::dvec2& grid_pos, double pixel_ratio) const;
        glm::dvec2 To_grid(const glm::dvec2& screen_pos, double pixel_ratio) const;

        render::Framebuffer framebuffer;
        render::Camera map_camera; // Shows the whole module in the framebuffer
        std::uint64_t revision = 0; // Of the mesh in the framebuffer
        glm::dvec2 min{0.0, 0.0};   // Where it is on the screen
        glm::dvec2 max{0.0, 0.0};
        bool is_visible = false;
        bool is_dragging = false;
    };
}
