#include "settings.hpp"

#include <algorithm>
#include <string>

#include "imgui/imgui.h"
#include "json.hpp"

#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"

using Json = nlohmann::ordered_json;

namespace ui {

    Settings Load_settings(const std::filesystem::path& path) {
        Settings settings;
        std::error_code ignored;
        if (!std::filesystem::exists(path, ignored)) {
            return settings; // The first start
        }
        try {
            const Json json = Json::parse(util::Read_file(path));
            settings.vsync = json.value("vsync", settings.vsync);
            settings.limit_fps = json.value("limit_fps", settings.limit_fps);
            settings.max_fps = std::clamp(json.value("max_fps", settings.max_fps), MIN_MAX_FPS, MAX_MAX_FPS);
            settings.show_grid = json.value("show_grid", settings.show_grid);
            settings.auto_save = json.value("auto_save", settings.auto_save);
            settings.auto_save_minutes = std::clamp(json.value("auto_save_minutes", settings.auto_save_minutes), 1, MAX_AUTO_SAVE_MINUTES);
            settings.show_errors = json.value("show_errors", settings.show_errors);
            settings.show_warnings = json.value("show_warnings", settings.show_warnings);
            settings.show_infos = json.value("show_infos", settings.show_infos);
            return settings;
        } catch (const std::exception& e) {
            util::Log_warning("ui/settings.cpp", std::string("The settings are broken, using the default ones: ") + e.what());
            return Settings{};
        }
    }

    void Save_settings(const Settings& settings, const std::filesystem::path& path) {
        Json json;
        json["vsync"] = settings.vsync;
        json["limit_fps"] = settings.limit_fps;
        json["max_fps"] = settings.max_fps;
        json["show_grid"] = settings.show_grid;
        json["auto_save"] = settings.auto_save;
        json["auto_save_minutes"] = settings.auto_save_minutes;
        json["show_errors"] = settings.show_errors;
        json["show_warnings"] = settings.show_warnings;
        json["show_infos"] = settings.show_infos;
        try {
            util::Write_file(path, json.dump(4) + "\n");
        } catch (const std::exception& e) {
            util::Log_warning("ui/settings.cpp", std::string("Failed to save the settings: ") + e.what());
        }
    }

    void Draw_settings(Settings& settings) {
        const float number_width = ImGui::GetFontSize() * 9.0f;
        ImGui::SeparatorText("Display");
        ImGui::Checkbox("V-Sync", &settings.vsync);
        ImGui::SetItemTooltip("Draws exactly as often as your monitor can show it");
        ImGui::Checkbox("Limit the frame rate", &settings.limit_fps);
        ImGui::BeginDisabled(!settings.limit_fps);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(number_width);
        ImGui::SliderInt("##max_fps", &settings.max_fps, MIN_MAX_FPS, MAX_MAX_FPS, "%d fps", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Ctrl+Click to type a number");
        ImGui::Checkbox("Show the grid", &settings.show_grid);

        ImGui::SeparatorText("Files");
        ImGui::Checkbox("Save automatically", &settings.auto_save);
        ImGui::BeginDisabled(!settings.auto_save);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(number_width);
        if (ImGui::InputInt("##auto_save_minutes", &settings.auto_save_minutes)) {
            settings.auto_save_minutes = std::clamp(settings.auto_save_minutes, 1, MAX_AUTO_SAVE_MINUTES);
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(settings.auto_save_minutes == 1 ? "minute after a change" : "minutes after a change");
        ImGui::EndDisabled();
        ImGui::TextDisabled("A new project is only saved automatically after you have saved it once.");
    }
}
