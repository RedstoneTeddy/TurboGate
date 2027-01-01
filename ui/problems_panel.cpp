#include "problems_panel.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <utility>

#include "imgui/imgui.h"

#include "../circuit/validation.hpp"
#include "../editor/quick_fixes.hpp"
#include "widgets.hpp"

// "Library-private" functions
namespace {
    struct Level {
        dCircuit::ProblemLevel level;
        const char* name;
        const char* plural;
        ImVec4 color;
        bool& is_visible; // In the settings
    };
}


namespace ui {

    void ProblemsPanel::Update(editor::Document& document, const std::vector<dCircuit::Problem>& start_problems) {
        if (ImGui::GetTime() >= this->next_file_check && !document.Is_dragging()) { // Maybe somebody has created a missing file
            this->next_file_check = ImGui::GetTime() + 1.0;
            document.Check_memory_files();
        }
        if (this->shown_revision != document.Get_revision()) {
            this->shown_revision = document.Get_revision();
            // The start of the simulation finds a few more problems than the editor, for example a cable that is a loop
            this->problems = circuit::Merge_problems(document.Get_problems(), start_problems);
            std::erase_if(this->problems, [this](const dCircuit::Problem& problem) {
                return std::any_of(this->fixed_problems.begin(), this->fixed_problems.end(), [&problem](const dCircuit::Problem& fixed) {
                    return fixed.module_id == problem.module_id && fixed.component == problem.component && fixed.wire == problem.wire && fixed.message == problem.message;
                });
            });
        }
    }

    void ProblemsPanel::Apply_fix(editor::Document& document, const dCircuit::Problem& problem) {
        if (!document.Get_project().modules.contains(problem.module_id)) {
            return;
        }
        if (document.Get_editor(problem.module_id).Apply_fix(problem, document.Get_folder())) {
            this->fixed_problems.push_back(problem);
            this->shown_revision = 0;
        }
    }

    std::optional<dCircuit::Problem> ProblemsPanel::Draw(editor::Document& document, const std::vector<dCircuit::Problem>& start_problems, Settings& settings, bool can_edit) {
        this->Update(document, start_problems);
        using enum dCircuit::ProblemLevel;
        const std::array<Level, 3> levels = {{
            {CRITICAL, "Error", "Errors", ERROR_TEXT_COLOR, settings.show_errors},
            {WARNING, "Warning", "Warnings", WARNING_TEXT_COLOR, settings.show_warnings},
            {INFO, "Info", "Infos", INFO_TEXT_COLOR, settings.show_infos}
        }};
        const auto get_count = [this](dCircuit::ProblemLevel level) {
            return std::count_if(this->problems.begin(), this->problems.end(), [level](const dCircuit::Problem& problem) { return problem.level == level; });
        };

        const auto serious_count = get_count(CRITICAL) + get_count(WARNING); // Infos are normal, so the title does not count them
        const std::string title = serious_count == 0 ? "Problems" : std::format("Problems ({})", serious_count);
        const bool is_visible = ImGui::Begin((title + PROBLEMS_WINDOW).c_str());
        this->dock_id = ImGui::GetWindowDockID();
        if (!is_visible) {
            ImGui::End();
            return std::nullopt;
        }

        for (const Level& level : levels) {
            ImGui::PushStyleColor(ImGuiCol_Text, level.color);
            ImGui::Checkbox(std::format("{} ({})###{}", level.plural, get_count(level.level), level.name).c_str(), &level.is_visible);
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("Show or hide them in this list");
            ImGui::SameLine(0.0f, ImGui::GetFontSize());
        }
        ImGui::NewLine();
        ImGui::Separator();

        std::vector<std::pair<const dCircuit::Problem*, const Level*>> visible;
        for (const dCircuit::Problem& problem : this->problems) {
            const Level& level = *std::find_if(levels.begin(), levels.end(), [&problem](const Level& other) { return other.level == problem.level; });
            if (level.is_visible) {
                visible.emplace_back(&problem, &level);
            }
        }
        std::optional<dCircuit::Problem> clicked;
        std::optional<dCircuit::Problem> to_fix; // After the list, because fixing changes the list
        if (ImGui::BeginChild("##list")) { // So the checkboxes stay at the top
            if (visible.empty()) {
                ImGui::TextDisabled("%s", this->problems.empty() ? "No problems" : "Everything is hidden or okay");
            }
            ImGuiListClipper clipper; // Only draws the visible lines, in case there are thousands of problems
            clipper.Begin(static_cast<int>(visible.size()));
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                    const auto& [problem, level] = visible[static_cast<std::size_t>(i)];
                    const auto module = document.Get_project().modules.find(problem->module_id);
                    const bool has_module = module != document.Get_project().modules.end();
                    const std::string text = std::format("{}: {} (in {})###{}", level->name, problem->message, has_module ? module->second.name : "the project", i);
                    const bool hides_fix = problem->fix == dCircuit::QuickFix::ADD_NULL_OUTPUT && !document.Get_project().advanced_mode; // Null Outputs are advanced
                    if (const std::string fix = editor::Get_fix_name(problem->fix); !fix.empty() && has_module && !hides_fix) {
                        ImGui::BeginDisabled(!can_edit);
                        if (ImGui::SmallButton(std::format("{}##fix{}", fix, i).c_str())) {
                            to_fix = *problem;
                        }
                        ImGui::EndDisabled();
                        ImGui::SetItemTooltip(can_edit ? "Quick fix. You can undo it in the module." : "Stop the simulation first");
                        ImGui::SameLine();
                    }
                    ImGui::PushStyleColor(ImGuiCol_Text, level->color);
                    if (ImGui::Selectable(text.c_str()) && has_module) {
                        clicked = *problem;
                    }
                    ImGui::PopStyleColor();
                }
            }
        }
        ImGui::EndChild();
        ImGui::End();
        if (to_fix) {
            this->Apply_fix(document, *to_fix);
        }
        return clicked;
    }
}
