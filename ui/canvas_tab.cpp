#include "canvas_tab.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h" // For BringWindowToDisplayFront

#include "../editor/geometry.hpp"
#include "../renderer/colors.hpp"
#include "../renderer/scene_builder.hpp"
#include "widgets.hpp"

using dCircuit::GridPos;
using dEditor::Mode;
using render::To_vec2;

// "Library-private" functions
namespace {
    const render::Color SELECTION_COLOR = {45, 125, 245}; // Also for new wires
    const render::Color SELECTION_FILL = {45, 125, 245, 45};
    const render::Color SELECTED_WIRE_COLOR = {45, 125, 245, 120};
    const render::Color BOX_FILL = {45, 125, 245, 25};

    const char* const CONTEXT_MENU = "context_menu";

    void Add_path(render::CanvasScene& scene, const std::vector<GridPos>& path, float thickness, const render::Color& color) {
        for (std::size_t i = 0; i + 1 < path.size(); i++) {
            scene.lines.push_back(render::LineInstance{To_vec2(path[i]), To_vec2(path[i + 1]), thickness, color});
        }
    }

    render::CanvasScene Build_selection_scene(const dEditor::Geometry& geometry, const dEditor::Selection& selection) {
        render::CanvasScene scene;
        const float space = 0.35f;
        for (const dEditor::ComponentShape& shape : geometry.groups) { // Not filled, so you still see its color
            if (selection.components.contains(shape.id)) {
                scene.shapes.push_back(render::ShapeInstance{To_vec2(shape.min), To_vec2(shape.max) - To_vec2(shape.min), 0.5f, 0.3f, render::NO_COLOR, SELECTION_COLOR});
            }
        }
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
        const render::Color color = is_drawing_wire && !module_editor.Get_wire_draft().error.empty() ? render::ERROR_COLOR : SELECTION_COLOR;
        if (is_drawing_wire) {
            Add_path(scene, module_editor.Get_wire_draft_path(), 0.25f, color);
        }
        if (const auto& pin = module_editor.Get_hovered_pin()) { // A ring around the pin
            scene.shapes.push_back(render::Make_circle(To_vec2(pin->pos), 1.0f, 0.15f, render::NO_COLOR, color));
        }
        if (module_editor.Get_mode() == Mode::SELECTION_BOX) {
            const glm::vec2 corner(module_editor.Get_press_pos().x, module_editor.Get_press_pos().y);
            const glm::vec2 other_corner(module_editor.Get_mouse().x, module_editor.Get_mouse().y);
            const float border = static_cast<float>(1.5 / zoom); // Always the same size on the screen
            scene.shapes.push_back(render::ShapeInstance{glm::min(corner, other_corner), glm::abs(corner - other_corner), 0.0f, border, BOX_FILL, SELECTION_COLOR});
        }
        return scene;
    }

    ImGuiMouseCursor Get_group_cursor(const dEditor::GroupHit& hit) { // Shows in which direction this edge can be dragged
        if (!hit.Is_edge()) {
            return ImGuiMouseCursor_ResizeAll; // The title moves the whole group
        }
        if ((hit.left && hit.top) || (hit.right && hit.bottom)) {
            return ImGuiMouseCursor_ResizeNWSE;
        }
        if ((hit.right && hit.top) || (hit.left && hit.bottom)) {
            return ImGuiMouseCursor_ResizeNESW;
        }
        return hit.left || hit.right ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS;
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

    void CanvasTab::Draw(editor::Document& document, sim::Simulation& simulation, render::CanvasRenderer& renderer, bool show_grid, unsigned int dock_id) {
        this->Start_frame();
        const auto module = document.Get_project().modules.find(this->module_id);
        if (module == document.Get_project().modules.end()) {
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
        this->Draw_canvas(document, simulation, renderer, show_grid, is_visible);
        ImGui::End();
    }

    void CanvasTab::Draw_full_window(editor::Document& document, sim::Simulation& simulation, render::CanvasRenderer& renderer, bool show_grid) {
        this->Start_frame();
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::Begin("###full_window", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking
                                                    | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar(3);
        if (ImGui::IsWindowAppearing()) { // Later, a click on it must not hide the windows of the memories
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        }
        this->Draw_canvas(document, simulation, renderer, show_grid, true);
        ImGui::End();
    }

    void CanvasTab::Start_frame() {
        this->double_clicked_module = 0;
        this->wants_to_make_module = false;
        this->wants_to_edit_comment = false;
        this->requested_instance.reset();
        this->requested_memory.reset();
        this->is_hovered = false;
    }

    void CanvasTab::Draw_canvas(editor::Document& document, sim::Simulation& simulation, render::CanvasRenderer& renderer, bool show_grid, bool is_visible) {
        editor::ModuleEditor& module_editor = document.Get_editor(this->module_id);
        const bool can_edit = simulation.Can_edit();
        const bool is_live = this->live_view.Update(simulation, module_editor.Get_module());
        if (is_visible && simulation.Is_active()) {
            this->requested_instance = this->live_view.Draw_path(simulation, document.Get_project());
        }

        const ImVec2 size = ImGui::GetContentRegionAvail();
        if (!is_visible || size.x < 1.0f || size.y < 1.0f) { // Another tab is in front of this one
            this->live_view.Release_button(simulation);
            if (this->is_mouse_down) {
                this->is_mouse_down = false;
                module_editor.Cancel();
            }
            return;
        }
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const double pixel_ratio = ImGui::GetIO().DisplayFramebufferScale.x; // Not 1 on some displays
        this->framebuffer.Set_size(std::max(static_cast<int>(size.x * pixel_ratio), 1), std::max(static_cast<int>(size.y * pixel_ratio), 1));

        // Mouse
        ImGui::InvisibleButton("canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        // Also true while something is dragged here from the library
        this->is_hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        if (ImGui::IsMousePosValid()) {
            const dEditor::Point mouse = this->Handle_camera({pos.x, pos.y}, {size.x, size.y}, pixel_ratio, !can_edit);
            const double wire_reach = std::max(0.3, 5.0 * pixel_ratio / this->camera.zoom); // At least 5 pixels, also if zoomed far out
            if (can_edit) {
                this->Handle_editing(module_editor, mouse, wire_reach);
            } else if (is_live) {
                this->live_view.Handle_mouse(simulation, module_editor.Get_geometry(), mouse, wire_reach, this->is_hovered);
                if (this->is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    module_editor.Select({}); // It was only there to show where an instance is placed
                }
                if (const auto instance = this->live_view.Get_double_clicked_instance()) {
                    this->requested_instance = instance;
                }
                this->requested_memory = this->live_view.Get_double_clicked_memory();
                if (this->live_view.Can_click()) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                }
            }
        }
        if (can_edit) {
            this->Draw_context_menu(document, module_editor);
        }
        this->live_view.Draw_popup(simulation);

        document.Update(); // So the changes of this frame are already visible
        this->Update_meshes(document, module_editor, renderer.Get_font());
        this->Update_camera(module_editor);
        if (is_live) {
            this->live_view.Update_colors(simulation, module_editor.Get_geometry(), this->scene_signals);
        }
        this->Draw_meshes(module_editor, simulation, renderer, show_grid, is_live);

        ImGui::GetWindowDrawList()->AddImage(
            static_cast<ImTextureID>(this->framebuffer.Get_texture()), pos, ImVec2(pos.x + size.x, pos.y + size.y),
            ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f) // In OpenGL the first row of a texture is at the bottom
        );
        if (this->is_hovered && module_editor.Get_mode() == Mode::WIRE && !module_editor.Get_wire_draft().error.empty()) {
            ImGui::SetTooltip("%s", module_editor.Get_wire_draft().error.c_str());
        }
    }

    // Into the framebuffer. What comes later is in front of everything before it
    void CanvasTab::Draw_meshes(const editor::ModuleEditor& module_editor, const sim::Simulation& simulation, render::CanvasRenderer& renderer, bool show_grid, bool is_live) {
        renderer.Begin(this->camera, this->framebuffer, show_grid);
        renderer.Draw_groups(this->circuit_mesh, this->camera, this->framebuffer);
        if (module_editor.Is_dragging()) {
            renderer.Draw_groups(this->moving_mesh, this->camera, this->framebuffer);
        }
        if (is_live) {
            this->live_view.Draw(simulation, renderer, this->circuit_mesh, this->camera, this->framebuffer);
        } else {
            renderer.Draw_mesh(this->circuit_mesh, this->camera, this->framebuffer);
            if (module_editor.Is_dragging()) {
                renderer.Draw_mesh(this->moving_mesh, this->camera, this->framebuffer);
            }
        }
        renderer.Draw_mesh(this->selection_mesh, this->camera, this->framebuffer);
        if (module_editor.Get_mode() == Mode::FLOATING && this->is_hovered) {
            const GridPos offset = module_editor.Get_floating_offset();
            render::Camera floating_camera = this->camera; // Moving the camera is much cheaper than moving all the shapes
            floating_camera.center -= glm::dvec2(offset.x, offset.y);
            renderer.Draw_groups(this->floating_mesh, floating_camera, this->framebuffer);
            renderer.Draw_mesh(this->floating_mesh, floating_camera, this->framebuffer);
        }
        if (simulation.Can_edit()) {
            this->mouse_mesh.Upload(Build_mouse_scene(module_editor, this->camera.zoom));
            renderer.Draw_mesh(this->mouse_mesh, this->camera, this->framebuffer);
        }
        renderer.End();
    }



    // Mouse
    dEditor::Point CanvasTab::Handle_camera(const glm::dvec2& canvas_pos, const glm::dvec2& canvas_size, double pixel_ratio, bool is_simulating) {
        const ImGuiIO& io = ImGui::GetIO();
        const glm::dvec2 from_middle = (glm::dvec2(io.MousePos.x, io.MousePos.y) - canvas_pos - canvas_size * 0.5) * pixel_ratio; // In pixels

        // Move the camera: drag with the right or the middle mouse button. While simulating, the left one is free too.
        const bool is_left_dragging = is_simulating && ImGui::IsMouseDragging(ImGuiMouseButton_Left);
        const bool is_moving_camera = ImGui::IsItemActive() && (is_left_dragging || ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle));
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
        const glm::dvec2 grid_pos = this->camera.center + from_middle / this->camera.zoom;
        return {grid_pos.x, grid_pos.y};
    }

    void CanvasTab::Handle_editing(editor::ModuleEditor& module_editor, const dEditor::Point& mouse, double wire_reach) {
        if (this->has_new_label && !ImGui::IsPopupOpen(CONTEXT_MENU)) { // Before the mouse selects something else
            this->has_new_label = false;
            if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && !module_editor.Get_selection().wires.empty()) {
                module_editor.Set_cable_label(this->cable_label);
            }
        }
        if (this->Handle_double_click(module_editor, mouse)) {
            return;
        }

        // Everything else with the left button is done by the editor
        const ImGuiIO& io = ImGui::GetIO();
        if (this->is_hovered && ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            this->is_mouse_down = true;
            module_editor.Mouse_down(mouse, wire_reach, io.KeyShift);
        } else if (this->is_mouse_down && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            this->is_mouse_down = false;
            module_editor.Mouse_up(mouse, io.KeyShift);
        } else if (this->is_mouse_down || this->is_hovered) {
            module_editor.Mouse_move(mouse);
        }

        if (const auto& group = module_editor.Get_hovered_group(); this->is_hovered && group) {
            ImGui::SetMouseCursor(Get_group_cursor(*group));
        }
        this->Handle_right_click(module_editor, mouse, wire_reach);
    }

    // Opens a module or the text of a comment. Returns true if there was one
    bool CanvasTab::Handle_double_click(editor::ModuleEditor& module_editor, const dEditor::Point& mouse) {
        if (!this->is_hovered || !ImGui::IsItemActive() || !ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) || module_editor.Get_mode() != Mode::IDLE) {
            return false;
        }
        const auto id = editor::Find_component_at(module_editor.Get_geometry(), mouse);
        if (!id) {
            return false;
        }
        const dCircuit::Component& component = module_editor.Get_module().components.at(*id);
        if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings)) {
            this->double_clicked_module = settings->module_id;
            return true;
        }
        if (component.type == dCircuit::ComponentType::COMMENT) {
            module_editor.Select(dEditor::Selection{{*id}, {}});
            this->wants_to_edit_comment = true;
            return true;
        }
        return false;
    }

    // A short click with the right button stops what the mouse is doing, or opens the context menu
    void CanvasTab::Handle_right_click(editor::ModuleEditor& module_editor, const dEditor::Point& mouse, double wire_reach) {
        const ImGuiIO& io = ImGui::GetIO();
        const bool was_dragged = io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] > io.MouseDragThreshold * io.MouseDragThreshold;
        if (!this->is_hovered || !ImGui::IsMouseReleased(ImGuiMouseButton_Right) || was_dragged) {
            return;
        }
        if (module_editor.Get_mode() != Mode::IDLE) {
            module_editor.Cancel();
            return;
        }
        dEditor::Selection clicked;
        if (const auto component = editor::Find_component_at(module_editor.Get_geometry(), mouse)) {
            clicked.components.insert(*component);
        } else if (const auto wire = editor::Find_wire_at(module_editor.Get_geometry(), mouse, wire_reach)) {
            clicked.wires.insert(wire->id);
        } else if (const auto group = editor::Find_group_at(module_editor.Get_geometry(), mouse, wire_reach)) {
            clicked.components.insert(group->id);
        }
        const dEditor::Selection& selection = module_editor.Get_selection();
        const bool was_selected = (!clicked.components.empty() && selection.components.contains(*clicked.components.begin()))
            || (!clicked.wires.empty() && selection.wires.contains(*clicked.wires.begin()));
        module_editor.Select(was_selected ? dEditor::Selection(selection) : clicked); // If it was selected, the menu is for the whole selection
        ImGui::OpenPopup(CONTEXT_MENU);
    }

    void CanvasTab::Draw_context_menu(editor::Document& document, editor::ModuleEditor& module_editor) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f)); // The window of the canvas has none
        if (ImGui::BeginPopup(CONTEXT_MENU)) {
            const dEditor::Selection selection = module_editor.Get_selection(); // A copy, because deleting changes it
            if (selection.components.size() == 1) {
                const dCircuit::Component& component = module_editor.Get_module().components.at(*selection.components.begin());
                const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings);
                if (settings != nullptr && document.Get_project().modules.contains(settings->module_id)) {
                    if (ImGui::MenuItem("Open Module", "Double-click")) {
                        this->double_clicked_module = settings->module_id;
                    }
                    ImGui::Separator();
                }
                if (component.type == dCircuit::ComponentType::COMMENT) {
                    if (ImGui::MenuItem("Edit Text", "Double-click")) {
                        this->wants_to_edit_comment = true;
                    }
                    ImGui::Separator();
                }
                if (const auto* group = std::get_if<dCircuit::GroupSettings>(&component.settings)) {
                    if (const auto color = Color_palette(group->color)) {
                        dCircuit::Component new_group = component;
                        std::get<dCircuit::GroupSettings>(new_group.settings).color = *color;
                        module_editor.Change_component(new_group);
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::Separator();
                }
            }
            if (!selection.components.empty()) {
                if (ImGui::MenuItem("Rotate", "R")) {
                    module_editor.Rotate();
                }
                if (ImGui::MenuItem("Duplicate", "Ctrl+D")) {
                    module_editor.Start_floating(module_editor.Copy_selected());
                }
                if (ImGui::MenuItem("Copy", "Ctrl+C")) {
                    document.clipboard = module_editor.Copy_selected();
                }
                if (ImGui::MenuItem("Cut", "Ctrl+X")) {
                    document.clipboard = module_editor.Cut_selected();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Make Module...", "Ctrl+G")) {
                    this->wants_to_make_module = true;
                }
                if (ImGui::MenuItem("Make Group", "Ctrl+Shift+G")) {
                    module_editor.Make_group();
                }
                ImGui::Separator();
            }
            if (!selection.wires.empty()) {
                const dCircuit::Wire wire = module_editor.Get_module().wires.at(*std::min_element(selection.wires.begin(), selection.wires.end()));
                if (ImGui::IsWindowAppearing()) {
                    this->cable_label = wire.label;
                }
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f); // Otherwise it is white on white
                const bool pressed_enter = Input_text("Label", this->cable_label, ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::PopStyleVar();
                this->has_new_label = this->has_new_label || ImGui::IsItemEdited();
                if (pressed_enter) {
                    ImGui::CloseCurrentPopup();
                }
                if (const auto color = Color_palette(wire.color)) {
                    module_editor.Set_cable_color(*color);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::Separator();
            }
            if (!selection.Is_empty()) {
                if (ImGui::MenuItem("Delete", "Del")) {
                    module_editor.Delete_selected();
                }
            } else {
                if (ImGui::MenuItem("Paste", "Ctrl+V", false, !document.clipboard.components.empty())) {
                    module_editor.Start_floating(document.clipboard);
                }
                if (ImGui::MenuItem("Select All", "Ctrl+A")) {
                    module_editor.Select_all();
                }
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }



    // Drawing
    void CanvasTab::Update_meshes(editor::Document& document, editor::ModuleEditor& module_editor, const render::Font& font) {
        const std::uint64_t new_revision = document.Get_revision();
        const bool has_changed = this->circuit_revision != new_revision;
        if (has_changed) {
            if (this->circuit_revision != 0) {
                this->keep_fitted = false; // The circuit must not jump around while editing
            }
            render::CanvasScene scene = render::Build_scene(document.Get_project(), module_editor.Get_module(), font);
            this->circuit_mesh.Upload(scene);
            this->scene_min = scene.min;
            this->scene_max = scene.max;
            this->scene_signals = std::move(scene.signals);
            this->circuit_revision = new_revision;
        }
        // At the end of the drag, the document has a new revision. Then everything is built together again.
        if (module_editor.Is_dragging()) {
            const bool is_new_drag = has_changed || this->drag_number != module_editor.Get_drag_number();
            if (is_new_drag) {
                this->drag_number = module_editor.Get_drag_number();
                this->keep_fitted = false;
                this->circuit_mesh.Upload(render::Build_scene_without(document.Get_project(), module_editor.Get_module(), font, module_editor.Get_moving_parts()));
            }
            if (is_new_drag || this->moving_revision != module_editor.Get_revision()) {
                this->moving_revision = module_editor.Get_revision();
                this->moving_mesh.Upload(render::Build_moving_scene(document.Get_project(), module_editor.Get_module(), font, module_editor.Get_moving_parts()));
            }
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
            dEditor::Rectangle area;
            const dEditor::Selection& selection = module_editor.Get_selection();
            for (const auto* shapes : {&module_editor.Get_geometry().components, &module_editor.Get_geometry().groups}) {
                for (const dEditor::ComponentShape& shape : *shapes) {
                    if (selection.components.contains(shape.id)) {
                        area.Add(shape.min, shape.max);
                    }
                }
            }
            for (const dEditor::WireShape& wire : module_editor.Get_geometry().wires) {
                if (selection.wires.contains(wire.id)) {
                    for (const GridPos& point : wire.path) {
                        area.Add(point);
                    }
                }
            }
            if (!area.Is_empty()) {
                this->keep_fitted = false;
                this->camera.center = glm::dvec2(To_vec2(area.min) + To_vec2(area.max)) * 0.5;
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
