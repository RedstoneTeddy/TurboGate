#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace util {
    std::string Read_file(const std::filesystem::path& file_path);                    // Throws std::runtime_error if it can not be opened
    std::optional<std::string> Try_read_file(const std::filesystem::path& file_path); // Returns nothing instead

    // Writes a new file first and then replaces the old one. So a crash while writing never destroys the old file.
    // Throws std::runtime_error if it fails.
    void Write_file(const std::filesystem::path& file_path, const std::string& content);

    // The folder of the executable. The program also works if it is started from another folder.
    std::filesystem::path Get_program_folder();
    std::filesystem::path Get_asset_path(const std::string& name); // For example "shaders/line_vertex.glsl"
    std::filesystem::path Get_home_folder(); // The folder of the user, or the program folder if it is unknown

    // What the program was started with, as UTF-8 and without the program itself. On Windows, argv can not contain every letter.
    std::vector<std::string> Get_arguments(int argc, char** argv);

    // Text in this program is always UTF-8. path.string() would break special letters like umlauts on Windows.
    std::string Path_to_text(const std::filesystem::path& path);
    std::filesystem::path Text_to_path(const std::string& text);
}
