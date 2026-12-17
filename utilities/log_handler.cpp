#include "log_handler.hpp"

#include <chrono>
#include <format>
#include <fstream>
#include <iostream>
#include <mutex>

#include "file_handler.hpp"

// "Library-private" functions
namespace {
    std::mutex log_mutex;
    std::ofstream log_file; // Stays open the whole time

    void Write_entry(const std::string& level, const std::string& caller_file_name, const std::string& message) {
        // In UTC. The time zone of the user would need a database, which is not there on every computer.
        const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
        const std::string line = std::format("{:%Y-%m-%d %H:%M:%S} UTC - {} - [{}] - {}", now, level, caller_file_name, message);

        const std::lock_guard lock(log_mutex);
        if (log_file.is_open()) {
            log_file << line << std::endl; // endl also writes it to the disk, so nothing is lost in a crash
        }
        if (level != "info") {
            std::cerr << line << std::endl;
        }
    }
}


namespace util {

    void Open_log(const std::filesystem::path& file_path) {
        bool is_open = false;
        {
            const std::lock_guard lock(log_mutex); // Log_warning needs it too, so it has to be free again before that
            log_file.open(file_path, std::ios::trunc);
            is_open = log_file.is_open();
        }
        if (!is_open) { // Not a reason to stop the whole program
            Log_warning("utilities/log_handler.cpp", "Failed to open the log file: " + Path_to_text(file_path));
        }
    }

    void Log_info(const std::string& caller_file_name, const std::string& message) {
        Write_entry("info", caller_file_name, message);
    }

    void Log_warning(const std::string& caller_file_name, const std::string& message) {
        Write_entry("WARNING", caller_file_name, message);
    }

    void Log_error(const std::string& caller_file_name, const std::string& message) {
        Write_entry("ERROR", caller_file_name, message);
    }
}
