#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "window.hpp"

// The normal "open" and "save" windows of the system. The program waits until the user has decided.
// On Linux this needs the program "zenity" or "kdialog". Nearly every desktop has one of them.

namespace engine {

    struct FileFilter {
        std::string name;    // For example "Memory Files"
        std::string pattern; // For example "*.bin", "*" shows everything
    };

    bool Can_show_file_dialog();
    std::filesystem::path Get_start_folder(const std::filesystem::path& wanted_folder); // Where a dialog should start: here, or in the home folder if this one does not exist

    // These return nothing if the user clicked on "Cancel", and throw std::runtime_error if the window can not be opened
    std::optional<std::filesystem::path> Ask_for_file(const Window& window, const std::string& title, const std::filesystem::path& start_folder, const FileFilter& filter);
    std::optional<std::filesystem::path> Ask_for_new_name(const Window& window, const std::string& title, const std::filesystem::path& start_folder, const std::string& name);
}
