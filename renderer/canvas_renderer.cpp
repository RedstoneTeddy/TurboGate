#include "canvas_renderer.hpp"

#include <stdexcept>

// "Library-private" functions
namespace {
    // If one grid unit is smaller than this (in pixels), the details are too small to see
    const double MIN_ZOOM_FOR_PINS = 3.0;
    const double MIN_ZOOM_FOR_TEXT = 5.0;

    void Use_normal_blending() {
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // The canvas itself always stays opaque
    }
}


namespace render {

    Framebuffer::Framebuffer() {
        glGenFramebuffers(1, &this->framebuffer);
        glGenTextures(1, &this->texture);
    }

    Framebuffer::~Framebuffer() {
        glDeleteTextures(1, &this->texture);
        glDeleteFramebuffers(1, &this->framebuffer);
    }

    void Framebuffer::Set_size(int new_width, int new_height) {
        if (new_width == this->width && new_height == this->height) {
            return;
        }
        this->width = new_width;
        this->height = new_height;

        glBindTexture(GL_TEXTURE_2D, this->texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, new_width, new_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

        glBindFramebuffer(GL_FRAMEBUFFER, this->framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, this->texture, 0);
        const bool is_complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!is_complete) {
            throw std::runtime_error("Failed to create the framebuffer");
        }
    }

    Image Framebuffer::Read_pixels() const {
        Image image;
        image.width = this->width;
        image.height = this->height;
        const std::size_t row_size = static_cast<std::size_t>(this->width) * 4;
        std::vector<unsigned char> upside_down(row_size * static_cast<std::size_t>(this->height));
        if (upside_down.empty()) {
            return image;
        }
        glBindTexture(GL_TEXTURE_2D, this->texture);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, upside_down.data());
        image.pixels.resize(upside_down.size());
        for (std::size_t y = 0; y < static_cast<std::size_t>(this->height); y++) { // OpenGL starts at the bottom
            const auto row = upside_down.begin() + static_cast<std::ptrdiff_t>((static_cast<std::size_t>(this->height) - 1 - y) * row_size);
            std::copy(row, row + static_cast<std::ptrdiff_t>(row_size), image.pixels.begin() + static_cast<std::ptrdiff_t>(y * row_size));
        }
        return image;
    }

    void Framebuffer::Bind() const {
        glBindFramebuffer(GL_FRAMEBUFFER, this->framebuffer);
        glViewport(0, 0, this->width, this->height);
    }



    CanvasRenderer::CanvasRenderer()
        : grid_shader("grid"), line_shader("line"), shape_shader("shape"), sprite_shader("sprite"), text_shader("text"),
          font("fonts/Roboto-Medium.ttf"), grid_quad(sizeof(float)) {
        this->grid_quad.Upload(std::vector<float>{0.0f});
    }

    void CanvasRenderer::Use_shader(Shader& shader, const Camera& camera, const Framebuffer& target) {
        shader.Use();
        shader.Set_vec2("uCenter", glm::vec2(camera.center));
        shader.Set_float("uZoom", static_cast<float>(camera.zoom));
        shader.Set_vec2("uCanvasSize", glm::vec2(target.Get_width(), target.Get_height()));
    }

    void CanvasRenderer::Begin(const Camera& camera, const Framebuffer& target, bool show_grid) {
        target.Bind();
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_BLEND);
        Use_normal_blending();
        glActiveTexture(GL_TEXTURE0);

        if (show_grid) {
            this->Use_shader(this->grid_shader, camera, target);
            this->grid_quad.Draw();
        }
    }

    void CanvasRenderer::Draw_groups(const CanvasMesh& mesh, const Camera& camera, const Framebuffer& target) {
        this->Use_shader(this->shape_shader, camera, target);
        this->shape_shader.Set_int("uSignalCount", 0);
        mesh.groups.Draw();
        this->Draw_text(mesh.group_titles, camera, target); // At every zoom, because the titles of big groups are big
    }

    void CanvasRenderer::Draw_mesh(const CanvasMesh& mesh, const Camera& camera, const Framebuffer& target, const SignalColors* signals) {
        const GLint signal_count = signals == nullptr ? 0 : signals->Get_count(); // 0 = the shaders use the normal colors
        if (signal_count > 0) {
            signals->Bind();
        }
        this->Use_shader(this->line_shader, camera, target);
        this->line_shader.Set_int("uSignalCount", signal_count);
        mesh.lines.Draw();

        this->Use_shader(this->shape_shader, camera, target);
        this->shape_shader.Set_int("uSignalCount", signal_count);
        mesh.shapes.Draw();

        this->Use_shader(this->sprite_shader, camera, target);
        this->sprite_shader.Set_int("uSprites", 0);
        this->sprite_texture.Bind();
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // The colors of the sprites are already multiplied with alpha
        mesh.sprites.Draw();
        Use_normal_blending();

        if (camera.zoom >= MIN_ZOOM_FOR_PINS) {
            this->Use_shader(this->shape_shader, camera, target);
            mesh.pins.Draw();
        }
        if (camera.zoom >= MIN_ZOOM_FOR_TEXT) {
            this->Draw_text(mesh.glyphs, camera, target);
        }
    }

    void CanvasRenderer::Draw_screen(const ScreenTexture& screen, const Camera& camera, const Framebuffer& target) {
        this->Use_shader(this->sprite_shader, camera, target);
        this->sprite_shader.Set_int("uSprites", 0);
        screen.Draw();
    }

    void CanvasRenderer::Draw_text(const InstanceBuffer& glyphs, const Camera& camera, const Framebuffer& target) {
        this->Use_shader(this->text_shader, camera, target);
        this->text_shader.Set_int("uFont", 0);
        this->font.Bind();
        glyphs.Draw();
    }

    void CanvasRenderer::End() {
        glBindVertexArray(0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
}
