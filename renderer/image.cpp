#include "image.hpp"

#include <memory>
#include <stdexcept>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include "../utilities/file_handler.hpp"

namespace render {

    Image Load_image(const std::string& asset_name) {
        const std::string file = util::Read_file(util::Get_asset_path(asset_name));
        Image image;
        int channels = 0;
        const std::unique_ptr<unsigned char, void (*)(void*)> pixels(
            stbi_load_from_memory(reinterpret_cast<const unsigned char*>(file.data()), static_cast<int>(file.size()), &image.width, &image.height, &channels, STBI_rgb_alpha),
            stbi_image_free
        );
        if (pixels == nullptr) {
            throw std::runtime_error("Failed to load the image " + asset_name + ": " + stbi_failure_reason());
        }
        image.pixels.assign(pixels.get(), pixels.get() + image.width * image.height * 4);
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            for (std::size_t channel = 0; channel < 3; channel++) {
                image.pixels[i + channel] = static_cast<unsigned char>(image.pixels[i + channel] * image.pixels[i + 3] / 255);
            }
        }
        return image;
    }

    Icon::Icon(const std::string& asset_name) {
        const Image image = Load_image(asset_name);
        glGenTextures(1, &this->texture);
        glBindTexture(GL_TEXTURE_2D, this->texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }

    Icon::~Icon() {
        glDeleteTextures(1, &this->texture);
    }
}
