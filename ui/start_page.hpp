#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ui {

    struct StartPageAction { // What the user has clicked
        bool continue_project = false; // The project that is already open
        bool new_project = false;
        bool open_project = false;     // Choose one
        std::optional<std::filesystem::path> open_folder; // A recent project
        std::optional<std::filesystem::path> open_example;
    };

    // Instead of the canvas, when no module is open. "open_folder" is the folder of the project that is open, empty for an example or a new one.
    StartPageAction Draw_start_page(unsigned int dock_id, const std::string& project_name, const std::filesystem::path& open_folder,
                                    const std::vector<std::filesystem::path>& recent_projects, const std::vector<std::filesystem::path>& examples, bool& show_at_start);
}
