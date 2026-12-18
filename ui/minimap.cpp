#include "minimap.hpp"

#include <algorithm>

#include "imgui/imgui.h"

// "Library-private" functions
namespace {
    const float SIDE = 11.0f;     // The longer side, in font sizes. So it grows with the size of the user interface
    const float MIN_SIDE = 3.0f;  // The shorter side, if the module is very long and thin
    const float MARGIN = 0.6f;    // To the corner of the canvas
    const ImU32 BORDER_COLOR = IM_COL32(150, 150, 160, 255);
    const ImU32 VIEW_COLOR = IM_COL32(45, 125, 245, 255);
    const ImU32 VIEW_FILL = IM_COL32(45, 125, 245, 35);

    ImVec2 To_imvec(const glm::dvec2& value) {
        return ImVec2(static_cast<float>(value.x), static_cast<float>(value.y));
    }
}


namespace ui {

    bool Minimap::Handle_mouse(render::Camera& camera, double pixel_ratio, bool is_canvas_hovered) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const glm::dvec2 mouse_pos(mouse.x, mouse.y);
        const bool is_inside = this->is_visible && is_canvas_hovered && mouse_pos.x >= this->min.x && mouse_pos.y >= this->min.y
                               && mouse_pos.x <= this->max.x && mouse_pos.y <= this->max.y;
        if (is_inside && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            this->is_dragging = true;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || !this->is_visible) {
            this->is_dragging = false;
        }
        if (this->is_dragging) {
            camera.center = this->To_grid(glm::clamp(mouse_pos, this->min, this->max), pixel_ratio);
        }
        return is_inside || this->is_dragging;
    }

    void Minimap::Draw(render::CanvasRenderer& renderer, const render::CanvasMesh& mesh, std::uint64_t mesh_revision, const glm::dvec2& scene_min, const glm::dvec2& scene_max,
                       const render::Camera& camera, const glm::dvec2& canvas_pos, const glm::dvec2& canvas_size, double pixel_ratio) {
        // Only if a part of the module is outside of the view
        const glm::dvec2 view_half = canvas_size * pixel_ratio * 0.5 / camera.zoom; // In grid units
        const glm::dvec2 view_min = camera.center - view_half;
        const glm::dvec2 view_max = camera.center + view_half;
        const bool fits = scene_min.x >= view_min.x && scene_min.y >= view_min.y && scene_max.x <= view_max.x && scene_max.y <= view_max.y;
        const double font_size = ImGui::GetFontSize();
        const bool is_canvas_big = canvas_size.x > font_size * SIDE * 2.5 && canvas_size.y > font_size * SIDE * 1.5;
        this->is_visible = !fits && scene_min != scene_max && is_canvas_big;
        if (!this->is_visible) {
            return;
        }

        // As big as possible within SIDE, with the shape of the module
        const glm::dvec2 scene_size = scene_max - scene_min + 4.0; // With some space around it
        const double side = font_size * SIDE;
        const double min_side = font_size * MIN_SIDE;
        const glm::dvec2 size = scene_size.x >= scene_size.y ? glm::dvec2(side, std::max(side * scene_size.y / scene_size.x, min_side))
                                                             : glm::dvec2(std::max(side * scene_size.x / scene_size.y, min_side), side);
        this->map_camera = render::Camera{(scene_min + scene_max) * 0.5, std::min(size.x / scene_size.x, size.y / scene_size.y) * pixel_ratio};
        const int width = std::max(static_cast<int>(size.x * pixel_ratio), 1);
        const int height = std::max(static_cast<int>(size.y * pixel_ratio), 1);
        if (this->revision != mesh_revision || this->framebuffer.Get_width() != width || this->framebuffer.Get_height() != height) {
            this->framebuffer.Set_size(width, height);
            renderer.Begin(this->map_camera, this->framebuffer, false);
            renderer.Draw_groups(mesh, this->map_camera, this->framebuffer);
            renderer.Draw_mesh(mesh, this->map_camera, this->framebuffer);
            renderer.End();
            this->revision = mesh_revision;
        }

        const double margin = font_size * MARGIN;
        this->max = canvas_pos + canvas_size - margin;
        this->min = this->max - size;
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        draw_list->AddRect(To_imvec(this->min - 1.0), To_imvec(this->max + 1.0), BORDER_COLOR);
        draw_list->AddImage(static_cast<ImTextureID>(this->framebuffer.Get_texture()), To_imvec(this->min), To_imvec(this->max),
                            ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f)); // In OpenGL the first row of a texture is at the bottom
        draw_list->PushClipRect(To_imvec(this->min), To_imvec(this->max), true);
        const ImVec2 view_corner = To_imvec(this->To_screen(view_min, pixel_ratio));
        const ImVec2 other_corner = To_imvec(this->To_screen(view_max, pixel_ratio));
        draw_list->AddRectFilled(view_corner, other_corner, VIEW_FILL);
        draw_list->AddRect(view_corner, other_corner, VIEW_COLOR, 0.0f, 0, 1.5f);
        draw_list->PopClipRect();
    }

    glm::dvec2 Minimap::To_screen(const glm::dvec2& grid_pos, double pixel_ratio) const {
        return (this->min + this->max) * 0.5 + (grid_pos - this->map_camera.center) * this->map_camera.zoom / pixel_ratio;
    }

    glm::dvec2 Minimap::To_grid(const glm::dvec2& screen_pos, double pixel_ratio) const {
        return this->map_camera.center + (screen_pos - (this->min + this->max) * 0.5) * pixel_ratio / this->map_camera.zoom;
    }
}
