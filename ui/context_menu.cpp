#include "context_menu.hpp"

#include <algorithm>
#include <utility>
#include <unordered_set>
#include <vector>

#include "imgui/imgui.h"

#include "../editor/actions.hpp"
#include "widgets.hpp"

using dCircuit::Component;
using ui::ContextMenuAction;

// "Library-private" functions
namespace {
    const char* const CONTEXT_MENU = "context_menu";

    // What only exists for one type of component
    void Draw_single_component(const dCircuit::Project& project, editor::ModuleEditor& module_editor, const Component& component, ContextMenuAction& action) {
        if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings); settings != nullptr && project.modules.contains(settings->module_id)) {
            if (ImGui::MenuItem("Open Module", "Double-click")) {
                action.open_module = settings->module_id;
            }
            if (ImGui::MenuItem("Find All Uses")) {
                action.find_uses = settings->module_id;
            }
            ImGui::SetItemTooltip("Where this module is placed in the project, in the Module Uses panel");
            ImGui::Separator();
        } else if (component.type == dCircuit::ComponentType::COMMENT) {
            if (ImGui::MenuItem("Edit Text", "Double-click")) {
                action.edit_comment = true;
            }
            ImGui::Separator();
        } else if (const auto* group = std::get_if<dCircuit::GroupSettings>(&component.settings)) {
            if (const auto color = ui::Color_palette(group->color)) {
                Component new_group = component;
                std::get<dCircuit::GroupSettings>(new_group.settings).color = *color;
                module_editor.Change_component(new_group);
                ImGui::CloseCurrentPopup();
            }
            ImGui::Separator();
        }
    }

    // For example an AND becomes an OR, and keeps its wires
    void Draw_type_changes(editor::ModuleEditor& module_editor) {
        const std::vector<dCircuit::ComponentType> types = editor::Get_type_changes(module_editor.Get_module(), module_editor.Get_selection().components);
        if (types.empty() || !module_editor.Is_advanced() || !ImGui::BeginMenu("Change to")) {
            return;
        }
        for (const dCircuit::ComponentType type : types) {
            if (ImGui::MenuItem(ui::Get_type_name(type))) {
                module_editor.Change_type(type);
            }
        }
        ImGui::EndMenu();
    }

    void Draw_components(editor::Document& document, editor::ModuleEditor& module_editor, ContextMenuAction& action) {
        if (ImGui::MenuItem("Rotate", "R")) {
            module_editor.Rotate();
        }
        if (ImGui::MenuItem("Rotate Back", "Shift+R")) {
            module_editor.Rotate(true);
        }
        Draw_type_changes(module_editor);
        if (module_editor.Is_advanced() && module_editor.Get_selection().components.size() >= 2 && ImGui::BeginMenu("Line Up")) {
            for (int i = 0; i < std::to_underlying(editor::Arrangement::COUNT); i++) {
                const auto arrangement = static_cast<editor::Arrangement>(i);
                if (i == std::to_underlying(editor::Arrangement::TOP) || i == std::to_underlying(editor::Arrangement::SPREAD_ACROSS)) {
                    ImGui::Separator();
                }
                const bool is_possible = static_cast<int>(module_editor.Get_selection().components.size()) >= editor::Get_minimum_count(arrangement);
                if (ImGui::MenuItem(editor::Get_arrangement_name(arrangement), nullptr, false, is_possible)) {
                    module_editor.Arrange(arrangement);
                }
            }
            ImGui::EndMenu();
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
            action.make_module = true;
        }
        if (ImGui::MenuItem("Make Group", "Ctrl+Shift+G")) {
            module_editor.Make_group();
        }
        ImGui::Separator();
    }

    void Draw_empty_canvas(const editor::Document& document, editor::ModuleEditor& module_editor) {
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, !document.clipboard.components.empty())) {
            module_editor.Start_floating(document.clipboard);
        }
        if (ImGui::MenuItem("Select All", "Ctrl+A")) {
            module_editor.Select_all();
        }
    }
}


namespace ui {

    void ContextMenu::Open() {
        ImGui::OpenPopup(CONTEXT_MENU);
    }

    ContextMenuAction ContextMenu::Draw(editor::Document& document, editor::ModuleEditor& module_editor) {
        ContextMenuAction action;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f)); // The window of the canvas has none
        if (ImGui::BeginPopup(CONTEXT_MENU)) {
            const dEditor::Selection selection = module_editor.Get_selection(); // A copy, because the menu can change it
            if (selection.components.size() == 1) {
                Draw_single_component(document.Get_project(), module_editor, module_editor.Get_module().components.at(*selection.components.begin()), action);
            }
            if (!selection.components.empty()) {
                Draw_components(document, module_editor, action);
            }
            if (!module_editor.Get_selection().wires.empty()) { // Not the copy, because "Cut" deletes them
                this->Draw_cables(module_editor);
            }
            if (selection.Is_empty()) {
                Draw_empty_canvas(document, module_editor);
            } else if (ImGui::MenuItem("Delete", "Del")) {
                module_editor.Delete_selected();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
        return action;
    }

    // Their label and their color
    void ContextMenu::Draw_cables(editor::ModuleEditor& module_editor) {
        const std::unordered_set<dCircuit::WireId>& wires = module_editor.Get_selection().wires;
        const dCircuit::Wire wire = module_editor.Get_module().wires.at(*std::min_element(wires.begin(), wires.end()));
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
        if (module_editor.Is_advanced()) {
            if (ImGui::MenuItem(wires.size() == 1 ? "Find a New Way" : "Find New Ways")) { // Forgets the old corners
                module_editor.Find_new_ways();
            }
            ImGui::Separator();
        }
    }

    void ContextMenu::Use_new_label(editor::ModuleEditor& module_editor) {
        if (!this->has_new_label || ImGui::IsPopupOpen(CONTEXT_MENU)) {
            return;
        }
        this->has_new_label = false;
        if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && !module_editor.Get_selection().wires.empty()) {
            module_editor.Set_cable_label(this->cable_label);
        }
    }
}
