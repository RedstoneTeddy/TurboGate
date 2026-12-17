#include "file_handler.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <shellapi.h>
#endif

namespace util {

    std::string Read_file(const std::filesystem::path& file_path) {
        std::optional<std::string> content = Try_read_file(file_path);
        if (!content) {
            throw std::runtime_error("Failed to open file: " + Path_to_text(file_path));
        }
        return std::move(*content);
    }

    std::optional<std::string> Try_read_file(const std::filesystem::path& file_path) {
        std::ifstream file(file_path, std::ios::binary);
        if (!file.is_open()) {
            return std::nullopt;
        }
        std::stringstream buffer;
        buffer << file.rdbuf();
        return std::move(buffer).str();
    }

    void Write_file(const std::filesystem::path& file_path, const std::string& content) {
        std::filesystem::path new_path = file_path;
        new_path += ".new";
        std::ofstream file(new_path, std::ios::binary);
        file << content;
        file.close();

        std::error_code error;
        if (file) {
            std::filesystem::rename(new_path, file_path, error);
        }
        if (!file || error) {
            std::error_code ignored;
            std::filesystem::remove(new_path, ignored);
            throw std::runtime_error("Failed to write the file " + Path_to_text(file_path) + (error ? ": " + error.message() : ""));
        }
    }

    std::filesystem::path Get_program_folder() {
        #ifdef _WIN32
            std::wstring path(32768, L'\0'); // The longest path Windows allows
            const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            path.resize(length);
            return std::filesystem::path(path).parent_path();
        #else
            return std::filesystem::read_symlink("/proc/self/exe").parent_path();
        #endif
    }

    std::filesystem::path Get_asset_path(const std::string& name) {
        return Get_program_folder() / "assets" / name;
    }

    std::filesystem::path Get_home_folder() {
        #ifdef _WIN32
            const wchar_t* home = _wgetenv(L"USERPROFILE");
        #else
            const char* home = std::getenv("HOME");
        #endif
        return home == nullptr ? Get_program_folder() : std::filesystem::path(home);
    }

    std::vector<std::string> Get_arguments(int argc, char** argv) {
        std::vector<std::string> arguments;
        #ifdef _WIN32
            (void)argc;
            (void)argv;
            int count = 0;
            if (wchar_t** wide_arguments = CommandLineToArgvW(GetCommandLineW(), &count)) {
                for (int i = 1; i < count; i++) {
                    arguments.push_back(Path_to_text(wide_arguments[i]));
                }
                LocalFree(wide_arguments);
            }
        #else
            arguments.assign(argv + 1, argv + argc);
        #endif
        return arguments;
    }

    std::string Path_to_text(const std::filesystem::path& path) {
        const std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    }

    std::filesystem::path Text_to_path(const std::string& text) {
        return std::filesystem::path(std::u8string(text.begin(), text.end()));
    }
}
