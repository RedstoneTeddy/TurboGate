#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../data_classes/data_editor.hpp"
#include "arrange.hpp"
#include "geometry.hpp"
#include "many_wires.hpp"
#include "module_extraction.hpp"

namespace editor {

    /**
     * @brief Everything the user can do with one module: selecting, moving, wiring, undo...
     * It knows nothing about the window. The canvas tells it where the mouse is, in grid units.
     */
    class ModuleEditor {
    public:
        ModuleEditor(dCircuit::Project& project, dCircuit::ModuleId module_id) : project(project), module_id(module_id) {}
        ModuleEditor(const ModuleEditor&) = delete;
        ModuleEditor& operator=(const ModuleEditor&) = delete;

        // Left mouse button. "wire_reach" is how far away from a wire you can click to hit it.
        // "keep" (the shift key) adds to the selection, or places the same component again.
        void Mouse_down(const dEditor::Point& new_mouse, double new_wire_reach, bool keep);
        void Mouse_move(const dEditor::Point& new_mouse);
        void Mouse_up(const dEditor::Point& new_mouse, bool keep);
        void Cancel(); // Stops what the mouse is doing, without changing the module
        // While this is on (the Ctrl key), a new wire connects many pins at once, see many_wires.hpp. Only in the Advanced Mode
        void Set_many_wires(bool is_on) { this->many_wires = is_on; }
        WirePlan Get_wire_plan() const; // What a click would connect now. Empty if the mouse is not on a pin, or in the Easy Mode
        bool Is_advanced() const { return this->project.advanced_mode; }

        // Actions
        void Undo();
        void Redo();
        void Select(const dEditor::Selection& new_selection);
        void Select_all();
        void Delete_selected();
        void Rotate(bool is_counterclockwise = false); // What hangs on the mouse, or the selection. Clockwise, or the other way (Shift+R)
        void Move_selected(const dCircuit::GridPos& offset);
        // A selected group stands for everything inside of it, except for Delete_selected
        std::unordered_set<dCircuit::ComponentId> Get_selected_with_contents();
        dEditor::Fragment Copy_selected();
        dEditor::Fragment Cut_selected();
        void Make_group(); // Around the selection
        void Start_floating(const dEditor::Fragment& fragment); // Hangs it on the mouse. The next click places it.
        void Place_floating(bool keep);
        bool Change_component(dCircuit::Component component); // Same id, new settings. Returns false if they are not allowed.
        bool Change_components(const std::vector<dCircuit::Component>& components); // The same for many, in one step. If one is not allowed, nothing changes.
        void Arrange(Arrangement arrangement); // Of the selected components, see arrange.hpp
        void Change_type(dCircuit::ComponentType type);       // Of all selected components, see Get_type_changes. The wires stay.
        void Find_new_ways();                                 // For the selected wires
        void Remove_cable_part(dCircuit::ComponentId id, std::size_t part); // Of a Splitter or Merger
        void Set_cable_label(const std::string& label);       // Of all selected cables
        void Set_cable_color(dCircuit::CableColor color);
        void Rename_module(const std::string& name);
        void Set_port_order(const std::vector<dCircuit::ComponentId>& ports); // All inputs or all outputs of this module, from top to bottom
        void Sort_ports_by_position(dCircuit::PinDirection direction);        // Like they are on the canvas
        void Set_tests(const std::vector<dCircuit::ModuleTest>& tests);
        void Insert_extracted_module(const ExtractedModule& extracted, dCircuit::ModuleId new_module);
        void Delete_instances(dCircuit::ModuleId other_module); // Does nothing if there are none
        bool Apply_fix(const dCircuit::Problem& problem, const std::filesystem::path& project_folder); // See quick_fixes.hpp

        // What the canvas has to show
        const dCircuit::Module& Get_module() const { return this->project.modules.at(this->module_id); }
        const dEditor::Geometry& Get_geometry();
        const dEditor::Selection& Get_selection() const { return this->selection; }
        dEditor::Mode Get_mode() const { return this->mode; }
        const dEditor::Point& Get_mouse() const { return this->mouse; }
        const dEditor::Point& Get_press_pos() const { return this->press_pos; }
        const std::optional<dCircuit::PinInfo>& Get_hovered_pin() const { return this->hovered_pin; }
        const std::optional<dEditor::GroupHit>& Get_hovered_group() const { return this->hovered_group; } // Its title or its edge
        const dEditor::WireDraft& Get_wire_draft() const { return this->wire_draft; }
        std::vector<dCircuit::GridPos> Get_wire_draft_path() const;
        const dEditor::Fragment& Get_floating() const { return this->floating; }
        dCircuit::GridPos Get_floating_offset() const;
        const std::string& Get_message() const { return this->message; } // Why the last action did not work, or empty

        // Counters, to find out if something is new
        std::uint64_t Get_revision() const { return this->revision; }                     // The module looks different
        std::uint64_t Get_selection_revision() const { return this->selection_revision; } // Other things are selected, or they moved
        std::uint64_t Get_floating_revision() const { return this->floating_revision; }
        std::uint64_t Get_edit_count() const { return this->edit_count; }                 // Finished edits, including undo and redo

        bool Is_dragging() const { return this->mode == dEditor::Mode::MOVE || this->mode == dEditor::Mode::MOVE_LINE || this->mode == dEditor::Mode::RESIZE_GROUP; }
        const dEditor::MovingParts& Get_moving_parts() const { return this->moving_parts; } // Only valid while dragging
        std::uint64_t Get_drag_number() const { return this->drag_number; }                 // Changes with every new drag
        bool Can_undo() const { return !this->undo_steps.empty(); }
        bool Can_redo() const { return !this->redo_steps.empty(); }
        void Forget_geometry() { this->geometry_is_old = true; } // Another module was changed, maybe there is an instance of it here

    private:
        dCircuit::Module& Get_editable_module() { return this->project.modules.at(this->module_id); }
        void Edit(const std::function<void(dCircuit::Module&)>& change); // Does one change that can be undone
        void Finish_edit(dCircuit::Module before);
        void Restore(std::vector<dCircuit::Module>& from, std::vector<dCircuit::Module>& to);
        void Module_changed();

        // Mouse, see module_editor_mouse.cpp
        void Press_component(dCircuit::ComponentId id, bool keep);
        void Press_wire(const dEditor::WireHit& hit, bool keep);
        void Start_dragging();
        void Start_moving(dEditor::Mode new_mode, const std::unordered_set<dCircuit::ComponentId>& components, const std::unordered_set<dCircuit::WireId>& wires);
        void Move_parts(const dCircuit::GridPos& offset);
        void Start_wire(const dCircuit::PinRef& pin, const dCircuit::GridPos& pos);
        void Update_wire_end();
        void Click_with_wire(); // Connects the wire or adds a bend point
        void Connect(const dCircuit::PinRef& other_pin, const std::vector<dCircuit::GridPos>& more_points);

        dCircuit::Project& project;
        dCircuit::ModuleId module_id;
        dEditor::Geometry geometry;
        bool geometry_is_old = true;

        dEditor::Mode mode = dEditor::Mode::IDLE;
        dEditor::Selection selection;
        dEditor::Point mouse;
        dEditor::Point press_pos; // Where the mouse button went down
        double wire_reach = 0.3;
        std::optional<dCircuit::PinInfo> hovered_pin;
        std::optional<dEditor::GroupHit> hovered_group;

        // While dragging
        dCircuit::ComponentId pressed_component = 0;
        std::optional<dEditor::WireHit> pressed_wire;
        std::optional<dEditor::GroupHit> pressed_edge; // Of a group
        dCircuit::GridPos drag_offset;
        dCircuit::Module before_drag; // To calculate every step from the start, and to cancel
        dEditor::MovingParts moving_parts;
        MovingPlaces moving_places;
        std::uint64_t drag_number = 0;

        // While drawing a wire
        dEditor::WireDraft wire_draft;
        std::optional<dCircuit::PinInfo> wire_end_pin;
        std::optional<dEditor::WireHit> wire_end_wire;
        std::vector<dCircuit::GridPos> free_way; // Bend points found by the editor, if the user did not add any
        bool is_first_press = false; // The button is still down since the wire was started
        bool many_wires = false;

        // While placing
        dEditor::Fragment floating;
        dCircuit::GridPos floating_middle;

        std::vector<dCircuit::Module> undo_steps; // Copies of the whole module
        std::vector<dCircuit::Module> redo_steps;
        std::string message;

        std::uint64_t revision = 1;
        std::uint64_t selection_revision = 1;
        std::uint64_t floating_revision = 1;
        std::uint64_t edit_count = 0;
    };
}
