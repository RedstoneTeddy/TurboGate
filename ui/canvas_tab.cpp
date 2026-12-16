#include "canvas_tab.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

#include "imgui/imgui.h"

#include "../editor/geometry.hpp"
#include "../renderer/scene_builder.hpp"

using dCircuit::GridPos;
using dEditor::Mode;

// "Library-private" functions
namespace {
    const render::Color SELECTION_COLOR = {45, 125, 245}; // Also for new wires
    const render::Color SELECTION_FILL = {45, 125, 245, 45};
    const render::Color SELECTED_WIRE_COLOR = {45, 125, 245, 120};
    const render::Color BOX_FILL = {45, 125, 245, 25};
    const render::Color ERROR_COLOR = {215, 40, 40};
    const render::Color NO_COLOR = {255, 255, 255, 0};

    glm::vec2 To_vec2(const GridPos& pos) {
        return glm::vec2(pos.x, pos.y);
    }

    void Add_path(render::CanvasScene& scene, const std::vector<GridPos>& path, float thickness, const render::Color& color) {
        for (std::size_t i = 0; i + 1 < path.size(); i++) {
            scene.lines.push_back(render::LineInstance{To_vec2(path[i]), To_vec2(path[i + 1]), thickness, color});
        }
    }

    render::CanvasScene Build_selection_scene(const dEditor::Geometry& geometry, const dEditor::Selection& selection) {
        render::CanvasScene scene;
        const float space = 0.35f;
        for (const dEditor::ComponentShape& shape : geometry.components) {
            if (selection.components.contains(shape.id)) {
                const glm::vec2 pos = To_vec2(shape.min) - space;
                const glm::vec2 size = To_vec2(shape.max) + space - pos;
                scene.shapes.push_back(render::ShapeInstance{pos, size, 0.4f, 0.12f, SELECTION_FILL, SELECTION_COLOR});
            }
        }
        for (const dEditor::WireShape& wire : geometry.wires) {
            if (selection.wires.contains(wire.id)) {
                Add_path(scene, wire.path, 0.6f, SELECTED_WIRE_COLOR);
            }
        }
        return scene;
    }

    render::CanvasScene Build_mouse_scene(const editor::ModuleEditor& module_editor, double zoom) {
        render::CanvasScene scene;
        const bool is_drawing_wire = module_editor.Get_mode() == Mode::WIRE;
        const render::Color color = is_drawing_wire && !module_editor.Get_wire_draft().error.empty() ? ERROR_COLOR : SELECTION_COLOR;
        if (is_drawing_wire) {
            Add_path(scene, module_editor.Get_wire_draft_path(), 0.25f, color);
        }
        if (const auto& pin = module_editor.Get_hovered_pin()) { // A ring around the pin
            const float size = 1.0f;
            scene.shapes.push_back(render::ShapeInstance{To_vec2(pin->pos) - size * 0.5f, glm::vec2(size), size * 0.5f, 0.15f, NO_COLOR, color});
        }
        if (module_editor.Get_mode() == Mode::SELECTION_BOX) {
            const glm::vec2 corner(module_editor.Get_press_pos().x, module_editor.Get_press_pos().y);
            const glm::vec2 other_corner(module_editor.Get_mouse().x, module_editor.Get_mouse().y);
            const float border = static_cast<float>(1.5 / zoom); // Always the same size on the screen
            scene.shapes.push_back(render::ShapeInstance{glm::min(corner, other_corner), glm::abs(corner - other_corner), 0.0f, border, BOX_FILL, SELECTION_COLOR});
        }
        return scene;
    }

    // A fragment is not part of a module yet. To draw it, we just put it into a new one.
    render::CanvasScene Build_fragment_scene(const dCircuit::Project& project, const dEditor::Fragment& fragment, const render::Font& font) {
        dCircuit::Module module;
        for (const dCircuit::Component& component : fragment.components) {
            module.components.emplace(component.id, component);
        }
        for (const dCircuit::Wire& wire : fragment.wires) {
            module.wires.emplace(wire.id, wire);
        }
        return render::Build_scene(project, module, font);
    }
}


namespace ui {

    void CanvasTab::Draw(editor::Document& document, render::CanvasRenderer& renderer, bool show_grid, unsigned int dock_id) {
        this->double_clicked_module = 0;
        this->is_hovered = false;
        const auto module = document.Get_project().modules.find(this->module_id);
        if (module == document.Get_project().modules.end()) {
            this->is_open = false;
            return;
        }
        editor::ModuleEditor& module_editor = document.Get_editor(this->module_id);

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

            ImGui::InvisibleButton("canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
            // Also true while something is dragged here from the library
            this->is_hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
            this->Handle_mouse(module_editor, {pos.x, pos.y}, {size.x, size.y}, pixel_ratio);
            document.Update(); // So the changes of this frame are already visible
            this->Update_meshes(document, module_editor, renderer.Get_font());
            this->Update_camera(module_editor);

            renderer.Begin(this->camera, this->framebuffer, show_grid);
            renderer.Draw_mesh(this->circuit_mesh, this->camera, this->framebuffer);
            renderer.Draw_mesh(this->selection_mesh, this->camera, this->framebuffer);
            if (module_editor.Get_mode() == Mode::FLOATING && this->is_hovered) {
                const GridPos offset = module_editor.Get_floating_offset();
                render::Camera floating_camera = this->camera; // Moving the camera is much cheaper than moving all the shapes
                floating_camera.center -= glm::dvec2(offset.x, offset.y);
                renderer.Draw_mesh(this->floating_mesh, floating_camera, this->framebuffer);
            }
            this->mouse_mesh.Upload(Build_mouse_scene(module_editor, this->camera.zoom));
            renderer.Draw_mesh(this->mouse_mesh, this->camera, this->framebuffer);
            renderer.End();

            ImGui::GetWindowDrawList()->AddImage(
                static_cast<ImTextureID>(this->framebuffer.Get_texture()), pos, ImVec2(pos.x + size.x, pos.y + size.y),
                ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f) // In OpenGL the first row of a texture is at the bottom
            );
            if (this->is_hovered && module_editor.Get_mode() == Mode::WIRE && !module_editor.Get_wire_draft().error.empty()) {
                ImGui::SetTooltip("%s", module_editor.Get_wire_draft().error.c_str());
            }
        } else if (this->is_mouse_down) { // Another tab came to the front
            this->is_mouse_down = false;
            module_editor.Cancel();
        }
        ImGui::End();
    }

    void CanvasTab::Handle_mouse(editor::ModuleEditor& module_editor, const glm::dvec2& canvas_pos, const glm::dvec2& canvas_size, double pixel_ratio) {
        const ImGuiIO& io = ImGui::GetIO();
        if (!ImGui::IsMousePosValid()) {
            return;
        }
        const glm::dvec2 from_middle = (glm::dvec2(io.MousePos.x, io.MousePos.y) - canvas_pos - canvas_size * 0.5) * pixel_ratio; // In pixels

        // Move the camera: drag with the right or the middle mouse button
        const bool is_moving_camera = ImGui::IsItemActive() && (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle));
        if (is_moving_camera && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
            this->keep_fitted = false;
            this->camera.center -= glm::dvec2(io.MouseDelta.x, io.MouseDelta.y) * pixel_ratio / this->camera.zoom;
        }

        // Zoom: the position below the mouse stays where it is
        if (this->is_hovered && io.MouseWheel != 0.0f) {
            this->keep_fitted = false;
            const glm::dvec2 mouse_before = this->camera.center + from_middle / this->camera.zoom;
            this->camera.zoom = std::clamp(this->camera.zoom * std::pow(1.2, io.MouseWheel), render::MIN_ZOOM, render::MAX_ZOOM);
            this->camera.center = mouse_before - from_middle / this->camera.zoom;
        }

        // Everything with the left button is done by the editor
        const glm::dvec2 grid_pos = this->camera.center + from_middle / this->camera.zoom;
        const dEditor::Point mouse = {grid_pos.x, grid_pos.y};
        if (this->is_hovered && ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && module_editor.Get_mode() == Mode::IDLE) {
                const auto component = editor::Find_component_at(module_editor.Get_geometry(), mouse);
                const auto* settings = component ? std::get_if<dCircuit::ModuleSettings>(&module_editor.Get_module().components.at(*component).settings) : nullptr;
                if (settings != nullptr) {
                    this->double_clicked_module = settings->module_id;
                    return;
                }
            }
            this->is_mouse_down = true;
            const double wire_reach = std::max(0.3, 5.0 * pixel_ratio / this->camera.zoom); // At least 5 pixels, also if zoomed far out
            module_editor.Mouse_down(mouse, wire_reach, io.KeyShift);
        } else if (this->is_mouse_down && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            this->is_mouse_down = false;
            module_editor.Mouse_up(mouse, io.KeyShift);
        } else if (this->is_mouse_down || this->is_hovered) {
            module_editor.Mouse_move(mouse);
        }

        // A short click with the right button stops everything
        const bool was_dragged = io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] > io.MouseDragThreshold * io.MouseDragThreshold;
        if (this->is_hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !was_dragged) {
            module_editor.Cancel();
        }
    }

    void CanvasTab::Update_meshes(editor::Document& document, editor::ModuleEditor& module_editor, const render::Font& font) {
        const std::uint64_t new_revision = document.Get_revision();
        const bool has_changed = this->circuit_revision != new_revision;
        if (has_changed) {
            if (this->circuit_revision != 0) {
                this->keep_fitted = false; // The circuit must not jump around while editing
            }
            const render::CanvasScene scene = render::Build_scene(document.Get_project(), module_editor.Get_module(), font);
            this->circuit_mesh.Upload(scene);
            this->scene_min = scene.min;
            this->scene_max = scene.max;
            this->circuit_revision = new_revision;
        }
        if (has_changed || this->selection_revision != module_editor.Get_selection_revision()) {
            this->selection_mesh.Upload(Build_selection_scene(module_editor.Get_geometry(), module_editor.Get_selection()));
            this->selection_revision = module_editor.Get_selection_revision();
        }
        if (this->floating_revision != module_editor.Get_floating_revision()) {
            this->floating_mesh.Upload(Build_fragment_scene(document.Get_project(), module_editor.Get_floating(), font));
            this->floating_revision = module_editor.Get_floating_revision();
        }
    }

    void CanvasTab::Update_camera(editor::ModuleEditor& module_editor) {
        if (this->show_selection_next_frame) {
            this->show_selection_next_frame = false;
            glm::dvec2 min(std::numeric_limits<double>::max());
            glm::dvec2 max(std::numeric_limits<double>::lowest());
            const auto add_point = [&min, &max](const GridPos& pos) {
                min = glm::min(min, glm::dvec2(pos.x, pos.y));
                max = glm::max(max, glm::dvec2(pos.x, pos.y));
            };
            const dEditor::Selection& selection = module_editor.Get_selection();
            for (const dEditor::ComponentShape& shape : module_editor.Get_geometry().components) {
                if (selection.components.contains(shape.id)) {
                    add_point(shape.min);
                    add_point(shape.max);
                }
            }
            for (const dEditor::WireShape& wire : module_editor.Get_geometry().wires) {
                if (selection.wires.contains(wire.id)) {
                    std::for_each(wire.path.begin(), wire.path.end(), add_point);
                }
            }
            if (min.x <= max.x) {
                this->keep_fitted = false;
                this->camera.center = (min + max) * 0.5;
                this->camera.zoom = std::max(this->camera.zoom, render::Camera{}.zoom);
            }
        }
        if (this->keep_fitted) {
            const glm::dvec2 scene_size = this->scene_max - this->scene_min + 4.0; // With some space around it
            const double zoom_x = this->framebuffer.Get_width() / scene_size.x;
            const double zoom_y = this->framebuffer.Get_height() / scene_size.y;
            this->camera.center = (this->scene_min + this->scene_max) * 0.5;
            const bool is_empty = this->scene_min == this->scene_max;
            this->camera.zoom = is_empty ? render::Camera{}.zoom : std::clamp(std::min(zoom_x, zoom_y), render::MIN_ZOOM, 40.0);
        }
    }
}
