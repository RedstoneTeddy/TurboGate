#include "sprites.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include "../utilities/file_handler.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    struct Sprite {
        ComponentType type;
        const char* file_name;
    };

    const std::array<Sprite, 8> sprites = {{
        {ComponentType::AND, "gates/and.png"},
        {ComponentType::OR, "gates/or.png"},
        {ComponentType::XOR, "gates/xor.png"},
        {ComponentType::NAND, "gates/nand.png"},
        {ComponentType::NOR, "gates/nor.png"},
        {ComponentType::XNOR, "gates/xnor.png"},
        {ComponentType::NOT, "gates/not.png"},
        {ComponentType::BUFFER, "gates/buffer.png"}
    }};
}


namespace render {

    std::optional<std::uint32_t> Get_sprite(ComponentType type) {
        const auto found = std::find_if(sprites.begin(), sprites.end(), [type](const Sprite& sprite) { return sprite.type == type; });
        if (found == sprites.end()) {
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(found - sprites.begin());
    }

    SpriteTexture::SpriteTexture() {
        glGenTextures(1, &this->texture);
        glBindTexture(GL_TEXTURE_2D_ARRAY, this->texture);

        int texture_width = 0;
        int texture_height = 0;
        for (std::size_t i = 0; i < sprites.size(); i++) {
            const std::string file_name = sprites[i].file_name;
            const std::string file = util::Read_file(util::Get_asset_path(file_name));
            int width = 0;
            int height = 0;
            int channels = 0;
            const std::unique_ptr<unsigned char, void (*)(void*)> pixels(
                stbi_load_from_memory(reinterpret_cast<const unsigned char*>(file.data()), static_cast<int>(file.size()), &width, &height, &channels, STBI_rgb_alpha),
                stbi_image_free
            );
            if (pixels == nullptr) {
                throw std::runtime_error("Failed to load the sprite " + file_name + ": " + stbi_failure_reason());
            }

            if (i == 0) {
                texture_width = width;
                texture_height = height;
                glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, width, height, static_cast<GLsizei>(sprites.size()), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            } else if (width != texture_width || height != texture_height) {
                throw std::runtime_error("The sprite " + file_name + " does not have the same size as the others");
            }

            // Multiply the color with the alpha value. Without this, the sprites get dark edges when zoomed out.
            for (int pixel = 0; pixel < width * height; pixel++) {
                unsigned char* color = pixels.get() + pixel * 4;
                for (int channel = 0; channel < 3; channel++) {
                    color[channel] = static_cast<unsigned char>(color[channel] * color[3] / 255);
                }
            }
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, static_cast<GLint>(i), width, height, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
        }

        // Sharp pixels when zoomed in, smooth when zoomed out
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    SpriteTexture::~SpriteTexture() {
        glDeleteTextures(1, &this->texture);
    }

    void SpriteTexture::Bind() const {
        glBindTexture(GL_TEXTURE_2D_ARRAY, this->texture);
    }
}
