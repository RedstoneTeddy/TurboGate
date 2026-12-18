#include "quick_place.hpp"

#include <algorithm>
#include <format>
#include <tuple>
#include <utility>

#include "imgui/imgui.h"

#include "../circuit/sorting.hpp"
#include "../circuit/validation.hpp"
#include "../editor/actions.hpp"
#include "../utilities/text.hpp"
#include "widgets.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    const char* const QUICK_PLACE_POPUP = "quick_place";
    const float VISIBLE_ROWS = 10.0f;
}


namespace ui {

    std::optional<dEditor::Fragment> QuickPlace::Draw(const editor::Document& document, dCircuit::ModuleId current_module) {
        const auto module = document.Get_project().modules.find(current_module);
        if (std::exchange(this->should_open, false) && module != document.Get_project().modules.end()) {
            ImGui::OpenPopup(QUICK_PLACE_POPUP);
            ImGui::SetNextWindowPos(ImGui::GetMousePos(), ImGuiCond_Always, ImVec2(0.0f, 0.0f)); // Where it will be placed
        }
        ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 16.0f, 0.0f));
        if (!ImGui::BeginPopup(QUICK_PLACE_POPUP)) {
            return std::nullopt;
        }
        if (module == document.Get_project().modules.end()) { // Deleted in the meantime
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return std::nullopt;
        }

        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f); // Otherwise it is white on white
        const bool pressed_enter = Search_field("Place a component", this->text);
        ImGui::PopStyleVar();
        this->Update(document, current_module);

        const std::size_t old_selected = this->selected;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) && this->selected + 1 < this->options.size()) {
            this->selected++;
        } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) && this->selected > 0) {
            this->selected--;
        }
        const bool is_clicked = this->Draw_options(this->selected != old_selected || ImGui::IsWindowAppearing());

        std::optional<dEditor::Fragment> chosen;
        if ((is_clicked || pressed_enter) && !this->options.empty()) {
            const Option& option = this->options[this->selected];
            chosen = option.type == ComponentType::MODULE ? editor::Create_fragment(module->second, option.type, dCircuit::ModuleSettings{option.module_id})
                                                          : editor::Create_fragment(module->second, option.type);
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
    void QuickPlace::Update(const editor::Document& document, dCircuit::ModuleId current_module) {
        if (this->text == this->shown_text && this->shown_revision == document.Get_revision() && this->shown_module == current_module) {
            return;
        }
        this->shown_text = this->text;
        this->shown_revision = document.Get_revision();
        this->shown_module = current_module;
        this->options.clear();
        this->selected = 0;

        const dCircuit::Project& project = document.Get_project();
        std::vector<std::tuple<int, std::size_t, Option>> ranked; // The rank, then the normal order
        const auto add = [&](const Option& option) {
            if (const auto rank = util::Get_match_rank(option.name, this->text)) {
                ranked.emplace_back(*rank, ranked.size(), option);
            }
        };
        for (int i = 0; i < std::to_underlying(ComponentType::COUNT); i++) {
            const auto type = static_cast<ComponentType>(i);
            const bool is_allowed = current_module != project.main_module || !dCircuit::Is_module_pin(type);
            if (type != ComponentType::MODULE && is_allowed) {
                add(Option{Get_type_name(type), type, 0});
            }
        }
        for (const dCircuit::Module* other_module : circuit::Sort_by_name(project.modules)) {
            // A module can not contain itself, not even through other modules
            if (other_module->id != current_module && !circuit::Contains_module(project, other_module->id, current_module)) {
                add(Option{other_module->name, ComponentType::MODULE, other_module->id});
            }
        }
        std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return std::get<0>(a) < std::get<0>(b); });
        for (auto& entry : ranked) {
            this->options.push_back(std::move(std::get<2>(entry)));
        }
    }

    bool QuickPlace::Draw_options(bool has_moved) {
        if (this->options.empty()) {
            ImGui::TextDisabled("Nothing found");
            return false;
        }
        bool is_clicked = false;
        const float row_height = ImGui::GetTextLineHeightWithSpacing();
        const float height = std::min(static_cast<float>(this->options.size()), VISIBLE_ROWS) * row_height;
        if (ImGui::BeginChild("##options", ImVec2(0.0f, height))) {
            if (has_moved) { // Keep the selected row visible
                const float top = static_cast<float>(this->selected) * row_height;
                ImGui::SetScrollY(std::clamp(ImGui::GetScrollY(), std::max(top + row_height - height, 0.0f), top));
            }
            for (std::size_t i = 0; i < this->options.size(); i++) {
                const Option& option = this->options[i];
                const std::string row = std::format("{}{}###{}", option.name, option.type == ComponentType::MODULE ? "  (Module)" : "", i);
                if (ImGui::Selectable(row.c_str(), i == this->selected)) {
                    this->selected = i;
                    is_clicked = true;
                }
            }
        }
        ImGui::EndChild();
        ImGui::TextDisabled("Enter: place it");
        return is_clicked;
    }
}
