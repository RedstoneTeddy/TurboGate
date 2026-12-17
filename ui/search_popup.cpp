#include "search_popup.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "imgui/imgui.h"

#include "widgets.hpp"

// "Library-private" functions
namespace {
    const char* const SEARCH_POPUP = "search";
    const float VISIBLE_ROWS = 12.0f;

    // "Adder #1 - Module in Main"
    std::string Get_text(const dCircuit::Project& project, const editor::SearchResult& result) {
        if (result.items.Is_empty()) {
            return result.name + " - Open this module";
        }
        const std::string kind = result.type ? ui::Get_type_name(*result.type) : "Cable";
        return std::format("{}{} in {}", result.name.empty() ? "" : result.name + " - ", kind, project.modules.at(result.module_id).name);
    }
}


namespace ui {

    std::optional<editor::SearchResult> SearchPopup::Draw(const editor::Document& document, dCircuit::ModuleId current_module) {
        if (std::exchange(this->should_open, false)) {
            ImGui::OpenPopup(SEARCH_POPUP);
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(viewport->GetCenter().x, viewport->WorkPos.y + viewport->WorkSize.y * 0.12f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 34.0f, 0.0f));
        if (!ImGui::BeginPopup(SEARCH_POPUP)) {
            return std::nullopt;
        }

        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f); // Otherwise it is white on white
        const bool pressed_enter = Search_field("Find a component, cable or module", this->text);
        ImGui::PopStyleVar();
        this->Update(document, current_module);

        const std::size_t old_selected = this->selected;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) && this->selected + 1 < this->results.size()) {
            this->selected++;
        } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) && this->selected > 0) {
            this->selected--;
        }
        const bool is_clicked = this->Draw_results(document.Get_project(), this->selected != old_selected || ImGui::IsWindowAppearing());

        std::optional<editor::SearchResult> chosen;
        if ((is_clicked || pressed_enter) && !this->results.empty()) {
            chosen = this->results[this->selected];
        } else if (pressed_enter) {
            ImGui::SetKeyboardFocusHere(-1); // Nothing was found, so let the user try something else
        }
        if (chosen || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return chosen;
    }

    // Only searches again if something is different
    void SearchPopup::Update(const editor::Document& document, dCircuit::ModuleId current_module) {
        if (this->text == this->shown_text && this->shown_revision == document.Get_revision() && this->shown_module == current_module) {
            return;
        }
        this->shown_text = this->text;
        this->shown_revision = document.Get_revision();
        this->shown_module = current_module;
        this->results = editor::Find_in_project(document.Get_project(), this->text, current_module);
        this->selected = 0;
    }

    bool SearchPopup::Draw_results(const dCircuit::Project& project, bool has_moved) {
        if (this->results.empty()) {
            ImGui::TextDisabled("%s", this->text.empty() ? "For example \"RAM\", or the name you gave to something" : "Nothing found");
            return false;
        }
        bool is_clicked = false;
        const float row_height = ImGui::GetTextLineHeightWithSpacing();
        const float height = std::min(static_cast<float>(this->results.size()), VISIBLE_ROWS) * row_height;
        if (ImGui::BeginChild("##results", ImVec2(0.0f, height))) {
            if (has_moved) { // Keep the selected row visible
                const float top = static_cast<float>(this->selected) * row_height;
                ImGui::SetScrollY(std::clamp(ImGui::GetScrollY(), std::max(top + row_height - height, 0.0f), top));
            }
            ImGuiListClipper clipper; // Only draws the visible rows
            clipper.Begin(static_cast<int>(this->results.size()), row_height);
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                    const std::size_t index = static_cast<std::size_t>(i);
                    const std::string row = std::format("{}###{}", Get_text(project, this->results[index]), i);
                    if (ImGui::Selectable(row.c_str(), index == this->selected)) {
                        this->selected = index;
                        is_clicked = true;
                    }
                }
            }
        }
        ImGui::EndChild();
        const bool is_full = this->results.size() == editor::MAX_SEARCH_RESULTS;
        ImGui::TextDisabled("%s%s    Up, Down: choose    Enter: show it", is_full ? "The first " : "", Format_count(this->results.size(), "result").c_str());
        return is_clicked;
    }
}
