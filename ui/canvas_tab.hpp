#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include <glm/glm.hpp>

#include "../data_classes/data_circuit.hpp"
#include "../editor/document.hpp"
#include "../renderer/canvas_renderer.hpp"
#include "../simulation/simulation.hpp"
#include "context_menu.hpp"
#include "live_view.hpp"
#include "minimap.hpp"

namespace ui {

    /**
     * @brief One open module in the middle of the window. It shows the module and gives the mouse to its editor,
     * or to the simulation while it is active.
     */
    class CanvasTab {
    public:
        explicit CanvasTab(dCircuit::ModuleId module_id) : module_id(module_id) {}

        void Draw(editor::Document& document, sim::Simulation& simulation, render::CanvasRenderer& renderer, bool show_grid, unsigned int dock_id);
        // Use this one instead of Draw to cover everything below the menu
        void Draw_full_window(editor::Document& document, sim::Simulation& simulation, render::CanvasRenderer& renderer, bool show_grid);
        void Show_instance(const sim::Simulation& simulation, sim::InstanceIndex instance) { this->live_view.Show_instance(simulation, instance); }
        void Show_pressed_keys(const std::vector<PressedKey>& keys) { this->live_view.Show_pressed_keys(keys); }
        void Show_minimap(bool show) { this->show_minimap = show; } // If the module does not fit into the view
        void Set_scene_options(const render::SceneOptions& new_options) { // The circuit is built again, if they are new
            this->options_changed = this->options_changed || new_options != this->scene_options;
            this->scene_options = new_options;
        }
        void Set_camera(const render::Camera& new_camera) { this->camera = new_camera; this->keep_fitted = false; }
        void Fit_to_view() { this->keep_fitted = true; }                  // Show the whole circuit
        void Focus() { this->focus_next_frame = true; }                   // Bring this tab to the front
        void Show_selection() { this->show_selection_next_frame = true; } // Move the camera to what is selected
        void Fit_selection() { this->fit_selection_next_frame = true; }   // Zoom so the selection fills the view (Shift+F)

        dCircuit::ModuleId Get_module_id() const { return this->module_id; }
        dCircuit::ModuleId Get_double_clicked_module() const { return this->double_clicked_module; } // 0 = nothing
        dCircuit::ModuleId Get_uses_request() const { return this->uses_request; } // "Find All Uses" of this module. 0 = nothing
        std::optional<sim::InstanceIndex> Get_instance() const { return this->live_view.Get_instance(); } // Which one is visible. Only valid while the simulation is active
        std::optional<sim::InstanceIndex> Get_requested_instance() const { return this->requested_instance; } // The user wants to look into this one
        std::optional<dCircuit::ComponentId> Get_requested_memory() const { return this->requested_memory; } // The user wants to see the content of this RAM or ROM
        bool Wants_to_edit_comment() const { return this->wants_to_edit_comment; } // The selected one
        bool Wants_to_make_module() const { return this->wants_to_make_module; } // Out of the selection
        bool Wants_focus() const { return this->focus_next_frame; }
        bool Is_open() const { return this->is_open; }
        void Close() { this->is_open = false; } // It is removed at the end of the frame
        bool Is_focused() const { return this->is_focused; }
        bool Is_hovered() const { return this->is_hovered; } // The mouse is on the canvas
        const render::Camera& Get_camera() const { return this->camera; }
        render::Image Get_picture() const { return this->framebuffer.Read_pixels(); } // What the canvas showed in the last frame
        // The whole module at a fixed zoom, without the selection. Empty if the module is empty.
        render::Image Draw_whole_picture(const sim::Simulation& simulation, render::CanvasRenderer& renderer, bool show_grid);

    private:
        void Start_frame();
        void Draw_canvas(editor::Document& document, sim::Simulation& simulation, render::CanvasRenderer& renderer, bool show_grid, bool is_visible);
        dEditor::Point Handle_camera(const glm::dvec2& canvas_pos, const glm::dvec2& canvas_size, double pixel_ratio, bool is_simulating); // Returns where the mouse is
        void Handle_editing(editor::ModuleEditor& module_editor, const dEditor::Point& mouse, double wire_reach);
        bool Handle_double_click(editor::ModuleEditor& module_editor, const dEditor::Point& mouse);
        void Handle_right_click(editor::ModuleEditor& module_editor, const dEditor::Point& mouse, double wire_reach);
        void Draw_pin_tooltip(const editor::ModuleEditor& module_editor);
        void Update_meshes(editor::Document& document, editor::ModuleEditor& module_editor, const render::Font& font);
        void Update_camera(editor::ModuleEditor& module_editor);
        void Update_cable_highlight(editor::ModuleEditor& module_editor, const dEditor::Point& mouse, double wire_reach);
        void Draw_meshes(const editor::ModuleEditor& module_editor, const sim::Simulation& simulation, render::CanvasRenderer& renderer, bool show_grid, bool is_live);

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
        render::CanvasMesh moving_mesh;   // What the user is dragging. Then it is not in the circuit_mesh
        render::CanvasMesh highlight_mesh; // The whole cable below the mouse
        std::uint64_t circuit_revision = 0;
        std::uint64_t moving_revision = 0;
        std::uint64_t drag_number = 0;    // The circuit_mesh belongs to this drag
        std::uint64_t selection_revision = 0;
        std::uint64_t floating_revision = 0;

        // While the simulation is active
        std::vector<render::SceneSignal> scene_signals; // See render::CanvasScene
        LiveView live_view;
        std::optional<sim::InstanceIndex> requested_instance;
        std::optional<dCircuit::ComponentId> requested_memory;

        std::optional<dCircuit::PinRef> highlighted_cable; // Its output
        dEditor::Point highlight_mouse;
        std::uint64_t highlight_revision = 0;

        std::optional<dCircuit::PinRef> tooltip_pin; // The mouse is on this pin...
        float tooltip_time = 0.0f;                   // ...for this many seconds

        Minimap minimap;
        ContextMenu context_menu;
        dCircuit::ModuleId double_clicked_module = 0;
        dCircuit::ModuleId uses_request = 0;
        bool wants_to_make_module = false;
        bool wants_to_edit_comment = false;
        bool is_open = true;
        bool is_focused = false;
        bool is_hovered = false;
        bool is_mouse_down = false; // The left button was pressed on this canvas
        bool is_using_minimap = false; // Then the mouse is not for the canvas
        bool show_minimap = true;
        render::SceneOptions scene_options;
        bool options_changed = false;
        bool keep_fitted = true;    // Until the user moves, zooms or edits. So it also fits after changing the size of the window.
        bool focus_next_frame = true;
        bool show_selection_next_frame = false;
        bool fit_selection_next_frame = false;
    };
}
