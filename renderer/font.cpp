#include "font.hpp"

#include <algorithm>
#include <stdexcept>

#include <ft2build.h>
#include FT_FREETYPE_H

#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"

// "Library-private" functions
namespace {
    const int RENDER_SIZE = 48;     // Size of the letters in the texture in pixels
    const int TEXTURE_WIDTH = 1024;
    const char32_t FIRST_LETTER = 0x20;
    const char32_t LAST_LETTER = 0x17F; // Contains all letters for most European languages

    // Decodes UTF-8 strings into Unicode code points, and skips invalid bytes
    std::vector<char32_t> Decode_utf8(const std::string& text) {
        std::vector<char32_t> letters;
        for (std::size_t i = 0; i < text.size();) {
            const unsigned char first = static_cast<unsigned char>(text[i]);
            char32_t letter = 0;
            std::size_t length = 0;
            if (first < 0x80)                { letter = first;        length = 1; }
            else if ((first >> 5) == 0x06)   { letter = first & 0x1F; length = 2; }
            else if ((first >> 4) == 0x0E)   { letter = first & 0x0F; length = 3; }
            else if ((first >> 3) == 0x1E)   { letter = first & 0x07; length = 4; }
            else { i++; continue; }
            if (i + length > text.size()) {
                break;
            }
            for (std::size_t k = 1; k < length; k++) {
                letter = (letter << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
            }
            letters.push_back(letter);
            i += length;
        }
        return letters;
    }
}


namespace render {

    Font::Font(const std::string& asset_name) {
        const std::string file = util::Read_file(util::Get_asset_path(asset_name));
        FT_Library library = nullptr;
        if (FT_Init_FreeType(&library) != 0) {
            throw std::runtime_error("Failed to initialize FreeType");
        }
        FT_Face face = nullptr;
        if (FT_New_Memory_Face(library, reinterpret_cast<const FT_Byte*>(file.data()), static_cast<FT_Long>(file.size()), 0, &face) != 0) {
            FT_Done_FreeType(library);
            throw std::runtime_error("Failed to load the font " + asset_name);
        }
        FT_Set_Pixel_Sizes(face, 0, RENDER_SIZE);

        // Put the letters next to each other, row by row
        std::vector<unsigned char> pixels;
        int texture_height = 0;
        int x = 0;
        int y = 0;
        int row_height = 0;
        for (char32_t letter = FIRST_LETTER; letter <= LAST_LETTER; letter++) {
            const bool was_rendered = FT_Load_Char(face, letter, FT_LOAD_DEFAULT | FT_LOAD_NO_HINTING) == 0
                && (face->glyph->outline.n_points == 0 || FT_Render_Glyph(face->glyph, FT_RENDER_MODE_SDF) == 0);
            if (!was_rendered) {
                util::Log_warning("renderer/font.cpp", "The letter " + std::to_string(letter) + " is missing in the font");
                continue;
            }
            const FT_GlyphSlot slot = face->glyph;
            const bool is_empty = slot->outline.n_points == 0; // Space
            const int width = is_empty ? 0 : static_cast<int>(slot->bitmap.width);
            const int height = is_empty ? 0 : static_cast<int>(slot->bitmap.rows);
            if (x + width + 1 > TEXTURE_WIDTH) {
                x = 0;
                y += row_height + 1;
                row_height = 0;
            }
            row_height = std::max(row_height, height);
            if (y + height > texture_height) {
                texture_height = y + height;
                pixels.resize(static_cast<std::size_t>(texture_height) * TEXTURE_WIDTH, 0);
            }
            for (int row = 0; row < height; row++) {
                const unsigned char* source = slot->bitmap.buffer + row * slot->bitmap.pitch;
                std::copy(source, source + width, pixels.begin() + (y + row) * TEXTURE_WIDTH + x);
            }

            const float size = static_cast<float>(RENDER_SIZE);
            this->glyphs[letter] = Glyph{
                glm::vec2(slot->bitmap_left, -slot->bitmap_top) / size,
                glm::vec2(width, height) / size,
                glm::vec2(x, y), // The height of the texture is not known yet, see below
                glm::vec2(x + width, y + height),
                static_cast<float>(slot->advance.x) / 64.0f / size
            };
            x += width + 1;
        }
        FT_Done_Face(face);
        FT_Done_FreeType(library);
        if (!this->glyphs.contains(U'?')) {
            throw std::runtime_error("The font " + asset_name + " has no letters");
        }
        for (auto& [letter, glyph] : this->glyphs) {
            glyph.uv_min /= glm::vec2(TEXTURE_WIDTH, texture_height);
            glyph.uv_max /= glm::vec2(TEXTURE_WIDTH, texture_height);
        }

        glGenTextures(1, &this->texture);
        glBindTexture(GL_TEXTURE_2D, this->texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1); // The rows are not aligned to 4 bytes
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, TEXTURE_WIDTH, texture_height, 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    Font::~Font() {
        glDeleteTextures(1, &this->texture);
    }

    void Font::Bind() const {
        glBindTexture(GL_TEXTURE_2D, this->texture);
    }

    const Font::Glyph& Font::Get_glyph(char32_t letter) const {
        const auto found = this->glyphs.find(letter);
        return found != this->glyphs.end() ? found->second : this->glyphs.at(U'?');
    }

    float Font::Get_text_width(const std::string& text, float text_size) const {
        float width = 0.0f;
        for (const char32_t letter : Decode_utf8(text)) {
            width += this->Get_glyph(letter).advance * text_size;
        }
        return width;
    }

    void Font::Add_text(std::vector<GlyphInstance>& output, const std::string& text, glm::vec2 pos, float text_size, TextAlignment alignment,
                        const Color& color, float max_width, dCircuit::Rotation rotation) const {
        float width = this->Get_text_width(text, text_size);
        if (width > max_width) {
            text_size *= max_width / width;
            width = max_width;
        }

        glm::vec2 cursor(0.0f, this->middle * text_size); // Relative to "pos", without the rotation
        if (alignment == TextAlignment::CENTER) {
            cursor.x -= width * 0.5f;
        } else if (alignment == TextAlignment::RIGHT) {
            cursor.x -= width;
        }
        for (const char32_t letter : Decode_utf8(text)) {
            const Glyph& glyph = this->Get_glyph(letter);
            if (glyph.size.x > 0.0f) {
                const glm::vec2 corner = cursor + glyph.offset * text_size;
                const glm::vec2 size = glyph.size * text_size;
                GlyphInstance instance{pos + corner, size, glyph.uv_min, glyph.uv_max, color};
                if (dCircuit::Is_turned(rotation)) { // Upside down would be hard to read, so "left" looks like "right"
                    instance.pos = pos + (rotation == dCircuit::Rotation::down ? glm::vec2(-corner.y - size.y, corner.x) : glm::vec2(corner.y, -corner.x - size.x));
                    instance.size = glm::vec2(size.y, size.x);
                    instance.rotation = static_cast<std::uint32_t>(rotation);
                }
                output.push_back(instance);
            }
            cursor.x += glyph.advance * text_size;
        }
    }
}
