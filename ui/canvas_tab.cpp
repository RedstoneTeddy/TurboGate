#include "canvas_tab.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>

#include "imgui/imgui.h"

#include "../renderer/scene_builder.hpp"

namespace ui {

    void CanvasTab::Draw(const dCircuit::Project& project, render::CanvasRenderer& renderer, bool show_grid, unsigned int dock_id) {
        const auto module = project.modules.find(this->module_id);
        if (module == project.modules.end()) {
            this->is_open = false;
            return;
        }

        if (this->focus_next_frame) {
            ImGui::SetNextWindowFocus();
            this->focus_next_frame = false;
        }
        ImGui::SetNextWindowDockID(dock_id, ImGuiCond_Appearing);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        // Everything after ### is the id of the window. So it stays the same window if the module gets a new name.
        const std::string title = std::format("{}###module_{:016x}", module->second.name, this->module_id);
        const bool is_visible = ImGui::Begin(title.c_str(), &this->is_open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();
        this->is_focused = ImGui::IsWindowFocused();

        const ImVec2 size = ImGui::GetContentRegionAvail();
        if (is_visible && size.x >= 1.0f && size.y >= 1.0f) {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const double pixel_ratio = ImGui::GetIO().DisplayFramebufferScale.x; // Not 1 on some displays
            this->framebuffer.Set_size(std::max(static_cast<int>(size.x * pixel_ratio), 1), std::max(static_cast<int>(size.y * pixel_ratio), 1));

            if (this->scene_changed) {
                const render::CanvasScene scene = render::Build_scene(project, module->second, renderer.Get_font());
                this->mesh.Upload(scene);
                this->scene_min = scene.min;
                this->scene_max = scene.max;
                this->scene_changed = false;
            }
            if (this->keep_fitted) {
                const glm::dvec2 scene_size = this->scene_max - this->scene_min + 4.0; // With some space around it
                const double zoom_x = this->framebuffer.Get_width() / scene_size.x;
                const double zoom_y = this->framebuffer.Get_height() / scene_size.y;
                this->camera.center = (this->scene_min + this->scene_max) * 0.5;
                this->camera.zoom = std::clamp(std::min(zoom_x, zoom_y), render::MIN_ZOOM, 40.0);
            }

            ImGui::InvisibleButton("canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
            this->Handle_mouse({pos.x, pos.y}, {size.x, size.y}, pixel_ratio);

            renderer.Draw(this->mesh, this->camera, this->framebuffer, show_grid);
            ImGui::GetWindowDrawList()->AddImage(
                static_cast<ImTextureID>(this->framebuffer.Get_texture()), pos, ImVec2(pos.x + size.x, pos.y + size.y),
                ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f) // In OpenGL the first row of a texture is at the bottom
            );
        }
        ImGui::End();
    }

    void CanvasTab::Handle_mouse(const glm::dvec2& canvas_pos, const glm::dvec2& canvas_size, double pixel_ratio) {
        const ImGuiIO& io = ImGui::GetIO();

        // Move: drag with the right or the middle mouse button
        if (ImGui::IsItemActive() && (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
            this->keep_fitted = false;
            this->camera.center -= glm::dvec2(io.MouseDelta.x, io.MouseDelta.y) * pixel_ratio / this->camera.zoom;
        }

        // Zoom: the position below the mouse stays where it is
        if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f) {
            this->keep_fitted = false;
            const glm::dvec2 from_middle = (glm::dvec2(io.MousePos.x, io.MousePos.y) - canvas_pos - canvas_size * 0.5) * pixel_ratio;
            const glm::dvec2 mouse_before = this->camera.center + from_middle / this->camera.zoom;
            this->camera.zoom = std::clamp(this->camera.zoom * std::pow(1.2, io.MouseWheel), render::MIN_ZOOM, render::MAX_ZOOM);
            this->camera.center = mouse_before - from_middle / this->camera.zoom;
        }
    }
}
