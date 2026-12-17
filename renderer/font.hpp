#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include <glad/glad.h>
#include <glm/glm.hpp>

#include "canvas_types.hpp"

namespace render {

    enum class TextAlignment {
        LEFT,
        CENTER,
        RIGHT
    };

    /**
     * @brief The font for the canvas, with all letters in one texture. (The panels use the font of ImGui.)
     */
    class Font {
    public:
        explicit Font(const std::string& asset_name);
        ~Font();
        Font(const Font&) = delete;
        Font& operator=(const Font&) = delete;

        void Bind() const;
        float Get_text_width(const std::string& text, float text_size) const;

        // "pos" is the middle of the text in y direction. If the text is wider than max_width, it gets smaller.
        // "rotation" turns it around "pos", but text is never upside down: "left" is the same as "right".
        void Add_text(std::vector<GlyphInstance>& glyphs, const std::string& text, glm::vec2 pos, float text_size, TextAlignment alignment,
                      const Color& color, float max_width = 1e9f, dCircuit::Rotation rotation = dCircuit::Rotation::right) const;

    private:
        struct Glyph { // Everything for a text size of 1
            glm::vec2 offset; // From the cursor (on the baseline) to the top left corner
            glm::vec2 size;
            glm::vec2 uv_min;
            glm::vec2 uv_max;
            float advance; // How far the cursor moves
        };
        const Glyph& Get_glyph(char32_t letter) const;

        GLuint texture = 0;
        std::unordered_map<char32_t, Glyph> glyphs;
        float middle = 0.35f; // From the baseline up to the middle of a capital letter
    };
}
