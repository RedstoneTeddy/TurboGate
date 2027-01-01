#include "module_editor.hpp"

#include <algorithm>
#include <tuple>
#include <utility>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "actions.hpp"
#include "quick_fixes.hpp"
#include "routing.hpp"

using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::PinDirection;
using dEditor::Mode;

// "Library-private" functions
namespace {
    const int GROUP_SPACE = 2;                    // Between a new group and the components in it
    const int MIN_NEW_GROUP_WIDTH = 8;            // So there is enough space for its name
    const std::size_t MAX_UNDO_STEPS = 100;
    const std::size_t MAX_UNDO_ITEMS = 1'000'000; // Components, wires and test steps of all steps together, so huge modules do not fill up the memory

    std::size_t Count_items(const Module& module) {
        std::size_t count = module.components.size() + module.wires.size();
        for (const dCircuit::ModuleTest& test : module.tests) {
            count += test.steps.size();
        }
        return count;
    }
}


// What the mouse does is in module_editor_mouse.cpp
namespace editor {

    // Changes and undo
    void ModuleEditor::Edit(const std::function<void(Module&)>& change) {
        Module before = this->Get_module();
        change(this->Get_editable_module());
        this->Finish_edit(std::move(before));
    }

    void ModuleEditor::Finish_edit(Module before) {
        circuit::Sync_cable_widths(this->project, this->Get_editable_module()); // Cable Nodes and others follow their cable, also after a change somewhere else
        this->Module_changed();
        if (this->Get_module() == before) {
            return;
        }
        this->edit_count++;
        this->redo_steps.clear();
        this->undo_steps.push_back(std::move(before));

        std::size_t item_count = 0;
        for (const Module& step : this->undo_steps) {
            item_count += Count_items(step);
        }
        while (this->undo_steps.size() > 1 && (this->undo_steps.size() > MAX_UNDO_STEPS || item_count > MAX_UNDO_ITEMS)) {
            item_count -= Count_items(this->undo_steps.front());
            this->undo_steps.erase(this->undo_steps.begin());
        }
    }

    void ModuleEditor::Module_changed() {
        this->revision++;
        this->selection_revision++;
        this->geometry_is_old = true;
        this->hovered_pin.reset();
        this->hovered_group.reset();

        const Module& module = this->Get_module();
        std::erase_if(this->selection.components, [&module](dCircuit::ComponentId id) { return !module.components.contains(id); });
        std::erase_if(this->selection.wires, [&module](dCircuit::WireId id) { return !module.wires.contains(id); });
    }

    void ModuleEditor::Restore(std::vector<Module>& from, std::vector<Module>& to) {
        this->Cancel();
        if (from.empty()) {
            return;
        }
        Module& module = this->Get_editable_module();
        // An id is never used twice. Otherwise wires in other modules could suddenly be connected to the wrong pin.
        const std::uint32_t next_id = std::max(module.next_id, from.back().next_id);
        to.push_back(std::move(module));
        module = std::move(from.back());
        module.next_id = next_id;
        from.pop_back();
        this->edit_count++;
        this->Module_changed();
    }

    bool ModuleEditor::Apply_fix(const dCircuit::Problem& problem, const std::filesystem::path& project_folder) {
        this->Cancel();
        bool has_changed = false;
        this->Edit([&](Module& module) { has_changed = editor::Apply_fix(this->project, module, problem, project_folder); });
        return has_changed;
    }

    void ModuleEditor::Undo() {
        this->Restore(this->undo_steps, this->redo_steps);
    }

    void ModuleEditor::Redo() {
        this->Restore(this->redo_steps, this->undo_steps);
    }

    const dEditor::Geometry& ModuleEditor::Get_geometry() {
        if (this->geometry_is_old) {
            this->geometry = Build_geometry(this->project, this->Get_module());
            this->geometry_is_old = false;
        }
        return this->geometry;
    }



    // Actions
    void ModuleEditor::Select(const dEditor::Selection& new_selection) {
        this->Cancel();
        this->selection = new_selection;
        this->selection_revision++;
    }

    void ModuleEditor::Select_all() {
        dEditor::Selection all;
        for (const auto& [id, component] : this->Get_module().components) {
            all.components.insert(id);
        }
        for (const auto& [id, wire] : this->Get_module().wires) {
            all.wires.insert(id);
        }
        this->Select(all);
    }

    void ModuleEditor::Delete_selected() {
        this->Cancel();
        if (!this->selection.Is_empty()) {
            this->Edit([this](Module& module) { Delete_selection(module, this->selection); });
        }
    }

    void ModuleEditor::Rotate(bool is_counterclockwise) {
        const int turns = is_counterclockwise ? 3 : 1; // 4 turns change nothing, so 3 turns are 1 turn the other way
        if (this->mode == Mode::FLOATING) {
            for (int i = 0; i < turns; i++) {
                Rotate_fragment(this->project, this->floating);
            }
            this->floating_middle = Get_fragment_middle(this->project, this->floating);
            this->floating_revision++;
            return;
        }
        this->Cancel();
        if (!this->selection.components.empty()) {
            const std::unordered_set<dCircuit::ComponentId> components = this->Get_selected_with_contents();
            this->Edit([&](Module& module) {
                for (int i = 0; i < turns; i++) {
                    Rotate_components(this->project, module, components);
                }
            });
        }
    }

    void ModuleEditor::Move_selected(const GridPos& offset) {
        this->Cancel();
        if (!this->selection.components.empty()) {
            const std::unordered_set<dCircuit::ComponentId> components = this->Get_selected_with_contents();
            this->Edit([&](Module& module) { Move_components(this->project, module, components, offset); });
        }
    }

    std::unordered_set<dCircuit::ComponentId> ModuleEditor::Get_selected_with_contents() {
        std::unordered_set<dCircuit::ComponentId> components = this->selection.components;
        Add_group_contents(this->Get_geometry(), components);
        return components;
    }

    dEditor::Fragment ModuleEditor::Copy_selected() {
        return Copy_selection(this->Get_module(), dEditor::Selection{this->Get_selected_with_contents(), {}});
    }

    dEditor::Fragment ModuleEditor::Cut_selected() {
        const dEditor::Fragment fragment = this->Copy_selected();
        this->Select(dEditor::Selection{this->Get_selected_with_contents(), this->selection.wires});
        this->Delete_selected();
        return fragment;
    }

    void ModuleEditor::Make_group() {
        this->Cancel();
        dEditor::Selection content = {this->selection.components, {}};
        for (const auto& [id, wire] : this->Get_module().wires) { // Wires can also go around the components
            if (content.components.contains(wire.from.component) && content.components.contains(wire.to.component)) {
                content.wires.insert(id);
            }
        }
        const dEditor::Rectangle area = Get_area(this->Get_geometry(), content);
        if (area.Is_empty()) {
            return; // Nothing is selected
        }

        const GridPos space = {GROUP_SPACE, GROUP_SPACE};
        const GridPos size = area.Get_size() + space + space;
        int title_height = circuit::Get_group_title_height(size);
        title_height = circuit::Get_group_title_height(size + GridPos{0, title_height}); // The title makes the group higher, and a higher group can have a bigger title
        const GridPos pos = area.min - space - GridPos{0, title_height};
        dCircuit::GroupSettings settings;
        settings.width = std::max(size.x, MIN_NEW_GROUP_WIDTH);
        settings.height = size.y + title_height;
        dCircuit::ComponentId group = 0;
        this->Edit([&](Module& module) { group = circuit::Add_component(module, dCircuit::ComponentType::GROUP, pos, settings, "Group"); });
        this->Select(dEditor::Selection{{group}, {}});
    }

    void ModuleEditor::Start_floating(const dEditor::Fragment& fragment) {
        this->Cancel();
        this->message = Check_fragment(this->project, this->Get_module(), fragment);
        if (fragment.components.empty() || !this->message.empty()) {
            return;
        }
        this->floating = fragment;
        this->floating_middle = Get_fragment_middle(this->project, fragment);
        this->floating_revision++;
        this->mode = Mode::FLOATING;
    }

    GridPos ModuleEditor::Get_floating_offset() const {
        return Snap_to_grid(this->mouse) - this->floating_middle;
    }

    void ModuleEditor::Place_floating(bool keep) {
        if (this->mode != Mode::FLOATING) {
            return;
        }
        this->Edit([this](Module& module) { this->selection = Insert_fragment(module, this->floating, this->Get_floating_offset()); });
        if (!keep) {
            this->Cancel();
        }
    }

    bool ModuleEditor::Change_component(dCircuit::Component component) { // A copy, because Cancel can replace the whole module
        this->Cancel();
        const auto old_component = this->Get_module().components.find(component.id);
        if (old_component == this->Get_module().components.end() || old_component->second.type != component.type) {
            return false;
        }
        this->message = circuit::Check_settings(component);
        if (!this->message.empty()) {
            return false;
        }
        const std::string old_label = old_component->second.label;
        const bool renames_cable = component.type == dCircuit::ComponentType::UNDERGROUND_IN && component.label != old_label
            && circuit::Find_underground_entrance(this->Get_module(), old_label) == &old_component->second;
        const dCircuit::Component before = old_component->second;
        this->Edit([&](Module& module) {
            module.components.at(component.id) = component;
            Keep_connected_inputs(this->project, module, before);
            Remove_lost_wires(this->project, module, component.id);
            if (renames_cable) { // The exits keep their entrance
                for (auto& [id, exit] : module.components) {
                    if (exit.type == dCircuit::ComponentType::UNDERGROUND_OUT && exit.label == old_label) {
                        exit.label = component.label;
                    }
                }
            }
        });
        return true;
    }

    bool ModuleEditor::Change_components(const std::vector<dCircuit::Component>& components) {
        this->Cancel();
        for (const dCircuit::Component& component : components) {
            const auto old_component = this->Get_module().components.find(component.id);
            if (old_component == this->Get_module().components.end() || old_component->second.type != component.type) {
                return false;
            }
            if (const std::string problem = circuit::Check_settings(component); !problem.empty()) {
                this->message = problem;
                return false;
            }
        }
        this->message.clear();
        if (components.empty()) {
            return true;
        }
        this->Edit([&](Module& module) {
            for (const dCircuit::Component& component : components) {
                const dCircuit::Component before = module.components.at(component.id);
                module.components.at(component.id) = component;
                Keep_connected_inputs(this->project, module, before);
                Remove_lost_wires(this->project, module, component.id);
            }
        });
        return true;
    }

    void ModuleEditor::Arrange(Arrangement arrangement) {
        this->Cancel();
        const std::unordered_map<dCircuit::ComponentId, GridPos> offsets = Plan_arrangement(this->Get_geometry(), this->selection.components, arrangement);
        if (offsets.empty()) {
            return; // Everything is already in place
        }
        this->Edit([&](Module& module) {
            for (const auto& [id, offset] : offsets) { // One after the other, so the wires between them are adjusted each time
                Move_components(this->project, module, {id}, offset);
            }
        });
    }

    void ModuleEditor::Change_type(dCircuit::ComponentType type) {
        this->Cancel();
        const std::vector<dCircuit::ComponentType> types = Get_type_changes(this->Get_module(), this->selection.components);
        if (std::find(types.begin(), types.end(), type) == types.end()) {
            return;
        }
        const std::unordered_set<dCircuit::ComponentId> ids = this->selection.components;
        this->Edit([&](Module& module) {
            for (const dCircuit::ComponentId id : ids) {
                dCircuit::Component& component = module.components.at(id);
                const dCircuit::Component before = component;
                component = Convert_component(component, type);
                Keep_connected_inputs(this->project, module, before);
                Remove_lost_wires(this->project, module, id);
            }
        });
    }

    void ModuleEditor::Find_new_ways() {
        this->Cancel();
        if (!this->selection.wires.empty()) {
            const std::unordered_set<dCircuit::WireId> ids = this->selection.wires;
            this->Edit([&](Module& module) { editor::Find_new_ways(this->project, module, ids); });
        }
    }

    void ModuleEditor::Remove_cable_part(dCircuit::ComponentId id, std::size_t part) {
        this->Cancel();
        const auto component = this->Get_module().components.find(id);
        const auto* settings = component == this->Get_module().components.end() ? nullptr : std::get_if<dCircuit::CableSettings>(&component->second.settings);
        if (settings != nullptr && part < settings->part_widths.size() && settings->part_widths.size() > 1) {
            this->Edit([&](Module& module) { editor::Remove_cable_part(module, id, part); });
        }
    }

    void ModuleEditor::Set_cable_label(const std::string& label) {
        this->Cancel();
        this->Edit([&](Module& module) { Change_cables(module, this->selection.wires, [&label](dCircuit::Wire& wire) { wire.label = label; }); });
    }

    void ModuleEditor::Set_cable_color(dCircuit::CableColor color) {
        this->Cancel();
        this->Edit([&](Module& module) { Change_cables(module, this->selection.wires, [color](dCircuit::Wire& wire) { wire.color = color; }); });
    }

    void ModuleEditor::Rename_module(const std::string& name) {
        this->Cancel();
        this->Edit([&name](Module& module) { module.name = name; });
    }

    void ModuleEditor::Set_port_order(const std::vector<dCircuit::ComponentId>& ports) {
        this->Cancel();
        this->Edit([&ports](Module& module) { editor::Set_port_order(module, ports); });
    }

    void ModuleEditor::Set_tests(const std::vector<dCircuit::ModuleTest>& tests) {
        this->Cancel();
        this->Edit([&tests](Module& module) { module.tests = tests; });
    }

    void ModuleEditor::Sort_ports_by_position(PinDirection direction) {
        std::vector<const dCircuit::Component*> ports = circuit::Get_ports(this->Get_module(), direction);
        std::stable_sort(ports.begin(), ports.end(), [](const dCircuit::Component* left, const dCircuit::Component* right) {
            return std::tie(left->pos.y, left->pos.x) < std::tie(right->pos.y, right->pos.x);
        });
        std::vector<dCircuit::ComponentId> ids;
        for (const dCircuit::Component* port : ports) {
            ids.push_back(port->id);
        }
        this->Set_port_order(ids);
    }

    void ModuleEditor::Insert_extracted_module(const ExtractedModule& extracted, dCircuit::ModuleId new_module) {
        this->Cancel();
        dCircuit::ComponentId instance = 0;
        this->Edit([&](Module& module) { instance = editor::Insert_extracted_module(this->project, module, extracted, new_module); });
        this->Select(dEditor::Selection{{instance}, {}});
    }

    void ModuleEditor::Delete_instances(dCircuit::ModuleId other_module) {
        dEditor::Selection instances;
        for (const auto& [id, component] : this->Get_module().components) {
            if (dCircuit::Is_instance_of(component, other_module)) {
                instances.components.insert(id);
            }
        }
        this->Cancel();
        if (!instances.Is_empty()) {
            this->Edit([&instances](Module& module) { Delete_selection(module, instances); });
        }
    }
}
