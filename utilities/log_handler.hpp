#pragma once

#include <filesystem>
#include <string>

namespace util {
    void Open_log(const std::filesystem::path& file_path); // Deletes the old log. Before this, messages only go to the console

    // These can be called from every thread. Warnings and errors are also written to the console.
    void Log_info(const std::string& caller_file_name, const std::string& message);
    void Log_warning(const std::string& caller_file_name, const std::string& message);
    void Log_error(const std::string& caller_file_name, const std::string& message);
}
