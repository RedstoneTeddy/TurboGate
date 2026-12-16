#pragma once

#include <filesystem>
#include <string>

namespace util {
    std::string Read_file(const std::filesystem::path& file_path);

    // The folder of the executable. The program also works if it is started from another folder.
    std::filesystem::path Get_program_folder();
    std::filesystem::path Get_asset_path(const std::string& name); // For example "shaders/line_vertex.glsl"
}
