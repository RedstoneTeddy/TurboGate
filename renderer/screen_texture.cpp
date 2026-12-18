#include "screen_texture.hpp"

#include <cstddef>
#include <utility>

#include "colors.hpp"

namespace render {

    ScreenTexture::ScreenTexture(const CanvasArea& area, dCircuit::Rotation rotation, dCircuit::ScreenColor new_color)
        : quad(sizeof(SpriteInstance)), color(new_color) {
        Describe_sprites(this->quad);
        this->quad.Upload(std::vector<SpriteInstance>{{area.pos, area.size, 0, std::to_underlying(rotation)}});

        glGenTextures(1, &this->texture);
        glBindTexture(GL_TEXTURE_2D_ARRAY, this->texture); // An array with one layer, because the shader for sprites needs one
        // Sharp pixels when zoomed in, smooth when zoomed out
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    ScreenTexture::~ScreenTexture() {
        glDeleteTextures(1, &this->texture);
    }

    void ScreenTexture::Update(const dSim::ScreenImage& image) {
        if (image.revision == this->seen_revision) {
            return;
        }
        this->colors.resize(image.pixels.size());
        for (std::size_t i = 0; i < image.pixels.size(); i++) {
            this->colors[i] = Get_screen_color(this->color, image.pixels[i]);
        }
        glBindTexture(GL_TEXTURE_2D_ARRAY, this->texture);
        if (this->seen_revision == 0) {
            glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, image.width, image.height, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, this->colors.data());
        } else {
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, image.width, image.height, 1, GL_RGBA, GL_UNSIGNED_BYTE, this->colors.data());
        }
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        this->seen_revision = image.revision;
    }

    void ScreenTexture::Draw() const {
        glBindTexture(GL_TEXTURE_2D_ARRAY, this->texture);
        this->quad.Draw();
    }
}
