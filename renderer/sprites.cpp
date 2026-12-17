#include "sprites.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <vector>

#include "image.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    struct Sprite {
        ComponentType type;
        const char* file_name;
    };

    const std::array<Sprite, 9> sprites = {{
        {ComponentType::AND, "gates/and.png"},
        {ComponentType::OR, "gates/or.png"},
        {ComponentType::XOR, "gates/xor.png"},
        {ComponentType::NAND, "gates/nand.png"},
        {ComponentType::NOR, "gates/nor.png"},
        {ComponentType::XNOR, "gates/xnor.png"},
        {ComponentType::NOT, "gates/not.png"},
        {ComponentType::BUFFER, "gates/buffer.png"},
        {ComponentType::METER, "gates/meter.png"}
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
            const Image image = Load_image(file_name);
            if (i == 0) {
                texture_width = image.width;
                texture_height = image.height;
                glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, image.width, image.height, static_cast<GLsizei>(sprites.size()), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            } else if (image.width != texture_width || image.height != texture_height) {
                throw std::runtime_error("The sprite " + file_name + " does not have the same size as the others");
            }

            glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, static_cast<GLint>(i), image.width, image.height, 1, GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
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
