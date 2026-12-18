#include "start_page.hpp"

#include <algorithm>
#include <format>

#include "imgui/imgui.h"

#include "../utilities/file_handler.hpp"

// "Library-private" functions
namespace {
    const float PAGE_WIDTH = 30.0f;    // In font sizes
    const float BUTTON_HEIGHT = 2.6f;
    const float TITLE_SIZE = 2.0f;     // Times the normal font size
    const std::size_t MAX_SHOWN_RECENT = 8;

    bool Big_button(const std::string& text, float width) {
        return ImGui::Button(text.c_str(), ImVec2(width, ImGui::GetFontSize() * BUTTON_HEIGHT));
    }

    // The name of the folder big, the whole path small below it
    bool Project_button(const std::filesystem::path& folder, float width) {
        const std::string name = util::Path_to_text(folder.filename());
        const std::string path = util::Path_to_text(folder.parent_path());
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));
        const bool clicked = Big_button(std::format("  {}###{}", name, util::Path_to_text(folder)), width);
        ImGui::PopStyleVar();
        ImGui::SetItemTooltip("%s", util::Path_to_text(folder).c_str());
        const ImVec2 corner = ImGui::GetItemRectMax();
        const ImVec2 text_size = ImGui::CalcTextSize(path.c_str());
        const float padding = ImGui::GetStyle().FramePadding.x * 2.0f;
        if (text_size.x + padding < width * 0.55f) { // Only if it fits next to the name
            const ImVec2 text_pos(corner.x - text_size.x - padding, corner.y - ImGui::GetItemRectSize().y * 0.5f - text_size.y * 0.5f);
            ImGui::GetWindowDrawList()->AddText(text_pos, ImGui::GetColorU32(ImGuiCol_TextDisabled), path.c_str());
        }
        return clicked;
    }
}


namespace ui {

    StartPageAction Draw_start_page(unsigned int dock_id, const std::string& project_name, const std::filesystem::path& open_folder,
                                    const std::vector<std::filesystem::path>& recent_projects, const std::vector<std::filesystem::path>& examples, bool& show_at_start) {
        StartPageAction action;
        ImGui::SetNextWindowDockID(dock_id, ImGuiCond_Always);
        if (!ImGui::Begin("Start", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
            ImGui::End();
            return action;
        }
        const float font_size = ImGui::GetFontSize();
        const float width = std::min(font_size * PAGE_WIDTH, ImGui::GetContentRegionAvail().x - font_size);
        const float left = std::max((ImGui::GetContentRegionAvail().x - width) * 0.5f, 0.0f);
        const float half_width = (width - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + left);
        if (!ImGui::BeginChild("##page", ImVec2(width, 0.0f))) { // So the separators are not wider than the buttons
            ImGui::EndChild();
            ImGui::End();
            return action;
        }

        ImGui::Dummy(ImVec2(0.0f, font_size * 2.0f));
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * TITLE_SIZE);
        ImGui::TextUnformatted("TurboGate");
        ImGui::PopFont();
        ImGui::TextDisabled("Build anything from gates, up to a whole computer.");
        ImGui::Dummy(ImVec2(0.0f, font_size));

        action.continue_project = Big_button("Continue with \"" + project_name + "\"", width);
        action.new_project = Big_button("New Project", half_width);
        ImGui::SameLine();
        action.open_project = Big_button("Open Project...", half_width);

        if (!examples.empty()) {
            ImGui::Dummy(ImVec2(0.0f, font_size * 0.5f));
            ImGui::SeparatorText("Examples");
            for (const std::filesystem::path& example : examples) {
                if (Big_button(util::Path_to_text(example.filename()), width)) {
                    action.open_example = example;
                }
            }
        }

        std::vector<std::filesystem::path> others = recent_projects;
        std::erase(others, open_folder); // That one is the "Continue" button
        others.resize(std::min(others.size(), MAX_SHOWN_RECENT));
        if (!others.empty()) {
            ImGui::Dummy(ImVec2(0.0f, font_size * 0.5f));
            ImGui::SeparatorText("Recent Projects");
            for (const std::filesystem::path& folder : others) {
                if (Project_button(folder, width)) {
                    action.open_folder = folder;
                }
            }
        }

        ImGui::Dummy(ImVec2(0.0f, font_size));
        ImGui::Checkbox("Show this page when the program starts", &show_at_start);
        ImGui::TextDisabled("F1 shows all keyboard shortcuts.");
        ImGui::EndChild();
        ImGui::End();
        return action;
    }
}
