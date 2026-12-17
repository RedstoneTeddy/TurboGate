#pragma once

#include <filesystem>

namespace ui {

    const int MIN_MAX_FPS = 10;
    const int MAX_MAX_FPS = 500;
    const int MAX_AUTO_SAVE_MINUTES = 120;

    // What the user can change in the settings window. It belongs to the program and not to a project.
    struct Settings {
        bool vsync = true;
        bool limit_fps = false;
        int max_fps = 60;
        bool show_grid = true;
        bool auto_save = false;
        int auto_save_minutes = 5;
        bool show_errors = true; // In the Problems panel
        bool show_warnings = true;
        bool show_infos = true;
        bool operator==(const Settings& other) const = default;
    };

    Settings Load_settings(const std::filesystem::path& path); // If the file is missing or broken, it gives the default settings
    void Save_settings(const Settings& settings, const std::filesystem::path& path);

    // Draws all settings into the current window
    void Draw_settings(Settings& settings);
}
