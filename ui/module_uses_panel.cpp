#include "module_uses_panel.hpp"

#include <algorithm>
#include <format>
#include <tuple>
#include <unordered_set>

#include "imgui/imgui.h"

#include "../utilities/text.hpp"
#include "widgets.hpp"

// "Library-private" functions
namespace {
    std::string Times(std::uint64_t count) {
        return count == 1 ? "once" : std::format("{} times", count);
    }

    std::vector<const dCircuit::Module*> Get_sorted_modules(const dCircuit::Project& project) {
        std::vector<const dCircuit::Module*> modules;
        for (const auto& [id, module] : project.modules) {
            modules.push_back(&module);
        }
        std::sort(modules.begin(), modules.end(), [](const dCircuit::Module* left, const dCircuit::Module* right) {
            return std::tie(left->name, left->id) < std::tie(right->name, right->id);
        });
        return modules;
    }

    // A row of names that can be clicked, they open the module
    void Draw_module_links(const dCircuit::Project& project, const std::vector<dCircuit::ModuleId>& modules, bool with_tests, ui::ModuleUsesAction& action) {
        for (std::size_t i = 0; i < modules.size(); i++) {
            const dCircuit::Module& module = project.modules.at(modules[i]);
            std::string text = module.name;
            if (with_tests) {
                text += module.tests.size() == 1 ? " (1 test)" : std::format(" ({} tests)", module.tests.size());
            }
            const float width = ImGui::CalcTextSize(text.c_str()).x + 2.0f * ImGui::GetStyle().FramePadding.x;
            const float right_end = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
            if (i > 0 && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right_end) {
                ImGui::SameLine(); // Otherwise in the next line
            }
            if (ImGui::SmallButton(std::format("{}##link{}", text, modules[i]).c_str())) {
                action.open_module = modules[i];
            }
        }
    }
}


namespace ui {

    void ModuleUsesPanel::Show(dCircuit::ModuleId module_id) {
        this->chosen_module = module_id;
        this->focus_next_frame = true;
    }

    ModuleUsesAction ModuleUsesPanel::Draw(const char* title, const editor::Document& document, dCircuit::ModuleId current_module) {
        const dCircuit::Project& project = document.Get_project();
        if (this->chosen_module != 0 && !project.modules.contains(this->chosen_module)) {
            this->chosen_module = 0; // It was deleted
        }
        if (std::exchange(this->focus_next_frame, false)) {
            ImGui::SetNextWindowFocus();
        }
        ModuleUsesAction action;
        if (!ImGui::Begin(title)) {
            ImGui::End();
            return action;
        }
        this->Draw_chooser(project, current_module);
        const dCircuit::ModuleId module_id = this->chosen_module != 0 ? this->chosen_module : current_module;
        if (!project.modules.contains(module_id)) {
            ImGui::TextDisabled("Open a module, or choose one above");
            ImGui::End();
            return action;
        }
        this->Update(document, module_id);
        ImGui::Separator();
        if (ImGui::BeginChild("##uses")) {
            this->Draw_uses(project, module_id, action);
            this->Draw_more(project, module_id, action);
        }
        ImGui::EndChild();
        if (action.open_module != 0 || action.show_module != 0) {
            this->chosen_module = module_id; // Otherwise it would show the uses of the module that opens now
        }
        ImGui::End();
        return action;
    }

    // A list of all modules, with a search field at the top
    void ModuleUsesPanel::Draw_chooser(const dCircuit::Project& project, dCircuit::ModuleId current_module) {
        const auto current = project.modules.find(current_module);
        const std::string open_tab = current == project.modules.end() ? "The open tab" : std::format("The open tab ({})", current->second.name);
        const std::string preview = this->chosen_module == 0 ? open_tab : project.modules.at(this->chosen_module).name;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Module:");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
        if (ImGui::BeginCombo("##module", preview.c_str(), ImGuiComboFlags_HeightLarge)) {
            if (ImGui::IsWindowAppearing()) {
                this->search.clear();
                ImGui::SetKeyboardFocusHere();
            }
            ImGui::SetNextItemWidth(-1.0f);
            const bool pressed_enter = Search_field("Search a module", this->search);
            if (this->search.empty() && ImGui::Selectable(open_tab.c_str(), this->chosen_module == 0)) {
                this->chosen_module = 0;
            }
            bool is_first = true;
            for (const dCircuit::Module* module : Get_sorted_modules(project)) {
                if (!util::Contains_ignoring_case(module->name, this->search)) {
                    continue;
                }
                const bool picks_first = pressed_enter && std::exchange(is_first, false); // Enter takes the first match
                if (ImGui::Selectable(std::format("{}##{}", module->name, module->id).c_str(), this->chosen_module == module->id) || picks_first) {
                    this->chosen_module = module->id;
                    ImGui::CloseCurrentPopup();
                }
            }
            if (is_first && pressed_enter) {
                ImGui::CloseCurrentPopup(); // Nothing matches
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Which module to look for. Right-click a module on the canvas or in the Library: \"Find All Uses\" chooses it too.");
    }

    void ModuleUsesPanel::Update(const editor::Document& document, dCircuit::ModuleId module_id) {
        if (this->found_revision == document.Get_revision() && this->found_module == module_id) {
            return;
        }
        const dCircuit::Project& project = document.Get_project();
        this->found_revision = document.Get_revision();
        this->found_module = module_id;
        this->uses = circuit::Find_uses(project, module_id);
        this->copies = circuit::Count_copies(project, module_id);

        std::unordered_set<dCircuit::ModuleId> direct_users;
        for (const circuit::ModuleUse& use : this->uses) {
            direct_users.insert(use.module_id);
        }
        this->user_count = direct_users.size();
        const std::vector<dCircuit::ModuleId> all_users = circuit::Find_all_users(project, module_id);
        this->indirect_users.clear();
        std::copy_if(all_users.begin(), all_users.end(), std::back_inserter(this->indirect_users), [&direct_users](dCircuit::ModuleId id) { return !direct_users.contains(id); });

        this->tested_modules.clear();
        if (!project.modules.at(module_id).tests.empty()) {
            this->tested_modules.push_back(module_id);
        }
        std::copy_if(all_users.begin(), all_users.end(), std::back_inserter(this->tested_modules), [&project](dCircuit::ModuleId id) { return !project.modules.at(id).tests.empty(); });
    }

    // The summary and a table with one row per instance
    void ModuleUsesPanel::Draw_uses(const dCircuit::Project& project, dCircuit::ModuleId module_id, ModuleUsesAction& action) const {
        const std::string& name = project.modules.at(module_id).name;
        if (this->uses.empty()) {
            ImGui::TextDisabled("%s", module_id == project.main_module ? std::format("{} is the main module: the simulation starts here, it is not placed anywhere.", name).c_str()
                                                                       : std::format("{} is not placed in any module yet.", name).c_str());
            return;
        }
        const std::string places = std::format("{} is placed {}{}.", name, Times(this->uses.size()), this->user_count == 1 ? "" : std::format(", in {} modules", this->user_count));
        if (this->copies == 0) {
            ImGui::TextWrapped("%s The main module does not use it, so it is not in the simulation.", places.c_str());
        } else {
            ImGui::TextWrapped("%s The whole circuit has it %s.", places.c_str(), Times(this->copies).c_str());
        }

        const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings;
        if (!ImGui::BeginTable("##uses_table", 3, flags)) {
            return;
        }
        ImGui::TableSetupColumn("In module");
        ImGui::TableSetupColumn("Instance");
        ImGui::TableSetupColumn("In the circuit");
        ImGui::TableHeadersRow();
        for (const circuit::ModuleUse& use : this->uses) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const std::string label = std::format("{}##use{}_{}", project.modules.at(use.module_id).name, use.module_id, use.component);
            if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) {
                action.show_module = use.module_id;
                action.show_component = use.component;
            }
            ImGui::SetItemTooltip("Click to show it");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(use.title.c_str());
            ImGui::TableNextColumn();
            if (use.copies == 0) {
                ImGui::TextDisabled("not used"); // The main module does not contain this place
            } else {
                ImGui::TextUnformatted(Times(use.copies).c_str());
            }
        }
        ImGui::EndTable();
    }

    // Modules that contain it deeper inside, and the tests that use it
    void ModuleUsesPanel::Draw_more(const dCircuit::Project& project, dCircuit::ModuleId module_id, ModuleUsesAction& action) const {
        if (!this->indirect_users.empty()) {
            ImGui::Spacing();
            ImGui::TextDisabled("Also inside of these, through other modules:");
            ImGui::SetItemTooltip("A change of %s (for example its timing) can also change how these work", project.modules.at(module_id).name.c_str());
            Draw_module_links(project, this->indirect_users, false, action);
        }
        if (project.advanced_mode && !this->tested_modules.empty()) { // The tests of modules are not for beginners
            ImGui::Spacing();
            ImGui::TextDisabled("Tests to run again after a change:");
            ImGui::SetItemTooltip("Click to open the module, its tests are in the Tests panel");
            Draw_module_links(project, this->tested_modules, true, action);
        }
    }
}
