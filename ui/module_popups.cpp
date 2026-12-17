#include "module_popups.hpp"

#include <algorithm>
#include <format>
#include <unordered_set>
#include <vector>

#include "imgui/imgui.h"

#include "../circuit/instances.hpp"
#include "../editor/module_extraction.hpp"
#include "widgets.hpp"

// "Library-private" functions
namespace {
    const char* const MAKE_TITLE = "Make Module";
    const char* const DELETE_TITLE = "Delete Module";
}


namespace ui {

    void ModulePopups::Draw() {
        this->Draw_make_popup();
        this->Draw_delete_popup();
    }

    void ModulePopups::Ask_to_make(editor::ModuleEditor& module_editor) {
        const dCircuit::Module& module = module_editor.Get_module();
        const std::unordered_set<dCircuit::ComponentId> selected = module_editor.Get_selected_with_contents();
        const editor::ExtractedModule preview = editor::Extract_module(this->document.Get_project(), module, selected); // Changes nothing
        if (!preview.error.empty()) {
            this->message.Show(preview.error, true);
            return;
        }
        this->new_module_name = "New Module";
        if (const auto& clicked = module_editor.Get_selection().components; clicked.size() == 1) { // Out of a group: use its name
            const dCircuit::Component& component = module.components.at(*clicked.begin());
            if (component.type == dCircuit::ComponentType::GROUP && !component.label.empty()) {
                this->new_module_name = component.label;
            }
        }
        this->new_module_info = std::format("{} will be replaced by one module with {} and {}.", Format_count(preview.components.size(), "component"),
                                            Format_count(preview.inputs.size(), "input"), Format_count(preview.outputs.size(), "output"));
        if (preview.components.size() < selected.size()) {
            this->new_module_info += "\nSwitches, buttons, lamps, displays and module pins stay outside.";
        }
        this->module_to_change = module.id;
        this->show_make_popup = true;
    }

    void ModulePopups::Draw_make_popup() {
        if (!Begin_popup(MAKE_TITLE, this->show_make_popup)) {
            return;
        }
        ImGui::TextUnformatted(this->new_module_info.c_str());
        ImGui::Spacing();
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f); // Otherwise it is white on white
        const bool pressed_enter = Input_text("Name", this->new_module_name, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        ImGui::PopStyleVar();
        ImGui::BeginDisabled(this->new_module_name.empty());
        const bool is_clicked = ImGui::Button("Make Module");
        ImGui::EndDisabled();
        if (is_clicked || (pressed_enter && !this->new_module_name.empty())) {
            const std::string error = this->document.Make_module(this->module_to_change, this->new_module_name);
            if (error.empty()) {
                this->message.Show("Done. Double-click on the module to look inside", false);
            } else {
                this->message.Show(error, true);
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (Cancel_button()) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void ModulePopups::Draw_delete_popup() {
        if (!Begin_popup(DELETE_TITLE, this->show_delete_popup)) {
            return;
        }
        const dCircuit::Project& project = this->document.Get_project();
        const std::vector<circuit::ModuleUser> users = circuit::Find_users(project, this->module_to_delete);
        ImGui::Text("Do you want to delete the module \"%s\"?", project.modules.at(this->module_to_delete).name.c_str());
        if (users.empty()) {
            ImGui::TextUnformatted("It is not used anywhere. This can not be undone.");
        } else {
            ImGui::TextUnformatted("It will also disappear from the modules that use it:");
            const std::size_t max_lines = 10;
            for (std::size_t i = 0; i < std::min(users.size(), max_lines); i++) {
                ImGui::BulletText("%s (%s)", project.modules.at(users[i].module_id).name.c_str(), Format_count(static_cast<std::size_t>(users[i].instance_count), "time").c_str());
            }
            if (users.size() > max_lines) {
                ImGui::BulletText("and %zu more", users.size() - max_lines);
            }
            ImGui::TextUnformatted(users.size() == 1 ? "To get it back, use Undo in that module." : "To get it back, use Undo in one of them.");
        }
        ImGui::Spacing();
        if (ImGui::Button("Delete")) {
            this->delete_module(this->module_to_delete);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (Cancel_button()) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
