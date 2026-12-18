#pragma once

#include <filesystem>
#include <string>
#include <vector>

// Writes PNG pictures without a library. Only for the pictures of the canvas, so it is kept simple:
// 8-bit RGB, and a small compression that is good for large areas with one color.

namespace util {
    // "rgba": 4 bytes per pixel, row by row from the top. The alpha is not saved, the picture is never transparent.
    std::string Encode_png(int width, int height, const std::vector<unsigned char>& rgba);
    void Save_png(const std::filesystem::path& path, int width, int height, const std::vector<unsigned char>& rgba); // Throws std::runtime_error
}
