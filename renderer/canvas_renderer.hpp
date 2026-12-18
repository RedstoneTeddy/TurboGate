#pragma once

#include <glad/glad.h>

#include "canvas_mesh.hpp"
#include "canvas_types.hpp"
#include "font.hpp"
#include "image.hpp"
#include "screen_texture.hpp"
#include "shader.hpp"
#include "sprites.hpp"

namespace render {

    /**
     * @brief A texture we can draw into. ImGui shows it inside of a tab.
     */
    class Framebuffer {
    public:
        Framebuffer();
        ~Framebuffer();
        Framebuffer(const Framebuffer&) = delete;
        Framebuffer& operator=(const Framebuffer&) = delete;

        void Set_size(int new_width, int new_height); // In pixels, does nothing if it already has this size
        void Bind() const;                            // Everything is drawn into this texture now
        Image Read_pixels() const;                    // What was drawn last, row by row from the top
        GLuint Get_texture() const { return this->texture; }
        int Get_width() const { return this->width; }
        int Get_height() const { return this->height; }

    private:
        GLuint framebuffer = 0;
        GLuint texture = 0;
        int width = 0;
        int height = 0;
    };

    /**
     * @brief Draws the circuit. Needs only one draw call for every kind of shape.
     */
    class CanvasRenderer {
    public:
        CanvasRenderer();

        // First Begin, then Draw_groups and Draw_mesh as often as you want, then End
        void Begin(const Camera& camera, const Framebuffer& target, bool show_grid);
        void Draw_groups(const CanvasMesh& mesh, const Camera& camera, const Framebuffer& target); // Before all other things, because they are behind them
        // With "signals", wires and pins have the color of their value
        void Draw_mesh(const CanvasMesh& mesh, const Camera& camera, const Framebuffer& target, const SignalColors* signals = nullptr);
        void Draw_screen(const ScreenTexture& screen, const Camera& camera, const Framebuffer& target); // After the mesh with its component
        void End();
        const Font& Get_font() const { return this->font; }

    private:
        void Draw_text(const InstanceBuffer& glyphs, const Camera& camera, const Framebuffer& target);
        void Use_shader(Shader& shader, const Camera& camera, const Framebuffer& target);

        Shader grid_shader;
        Shader line_shader;
        Shader shape_shader;
        Shader sprite_shader;
        Shader text_shader;
        SpriteTexture sprite_texture;
        Font font;
        InstanceBuffer grid_quad; // Just one quad without any data
    };
}
