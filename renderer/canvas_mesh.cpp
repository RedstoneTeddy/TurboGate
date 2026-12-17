#include "canvas_mesh.hpp"

#include <stdexcept>

namespace render {

    InstanceBuffer::InstanceBuffer(std::size_t instance_size) : stride(static_cast<GLsizei>(instance_size)) {
        glGenVertexArrays(1, &this->vao);
        glGenBuffers(1, &this->vbo);
    }

    InstanceBuffer::~InstanceBuffer() {
        glDeleteBuffers(1, &this->vbo);
        glDeleteVertexArrays(1, &this->vao);
    }

    GLuint InstanceBuffer::Prepare_attribute() {
        const GLuint location = this->attribute_count++;
        glBindVertexArray(this->vao);
        glBindBuffer(GL_ARRAY_BUFFER, this->vbo);
        glEnableVertexAttribArray(location);
        glVertexAttribDivisor(location, 1); // The next value for every instance, not for every corner
        return location;
    }

    void InstanceBuffer::Add_floats(int count, std::size_t offset) {
        const GLuint location = this->Prepare_attribute();
        glVertexAttribPointer(location, count, GL_FLOAT, GL_FALSE, this->stride, reinterpret_cast<const void*>(offset));
    }

    void InstanceBuffer::Add_uint(std::size_t offset) {
        const GLuint location = this->Prepare_attribute();
        glVertexAttribIPointer(location, 1, GL_UNSIGNED_INT, this->stride, reinterpret_cast<const void*>(offset));
    }

    void InstanceBuffer::Add_color(std::size_t offset) {
        const GLuint location = this->Prepare_attribute();
        glVertexAttribPointer(location, 4, GL_UNSIGNED_BYTE, GL_TRUE, this->stride, reinterpret_cast<const void*>(offset));
    }

    void InstanceBuffer::Upload_bytes(const void* data, std::size_t count, std::size_t size) {
        if (size != static_cast<std::size_t>(this->stride)) {
            throw std::logic_error("InstanceBuffer: wrong type of instance");
        }
        glBindBuffer(GL_ARRAY_BUFFER, this->vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(count * size), data, GL_STATIC_DRAW);
        this->instance_count = static_cast<GLsizei>(count);
    }

    void InstanceBuffer::Draw() const {
        if (this->instance_count == 0) {
            return;
        }
        glBindVertexArray(this->vao);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, this->instance_count);
    }



    void Describe_sprites(InstanceBuffer& buffer) {
        buffer.Add_floats(2, offsetof(SpriteInstance, pos));
        buffer.Add_floats(2, offsetof(SpriteInstance, size));
        buffer.Add_uint(offsetof(SpriteInstance, sprite));
        buffer.Add_uint(offsetof(SpriteInstance, rotation));
    }

    CanvasMesh::CanvasMesh()
        : groups(sizeof(ShapeInstance)), group_titles(sizeof(GlyphInstance)), lines(sizeof(LineInstance)), shapes(sizeof(ShapeInstance)), sprites(sizeof(SpriteInstance)),
          pins(sizeof(ShapeInstance)), glyphs(sizeof(GlyphInstance)) {
        this->lines.Add_floats(2, offsetof(LineInstance, start));
        this->lines.Add_floats(2, offsetof(LineInstance, end));
        this->lines.Add_floats(1, offsetof(LineInstance, thickness));
        this->lines.Add_color(offsetof(LineInstance, color));
        this->lines.Add_uint(offsetof(LineInstance, signal));
        this->lines.Add_color(offsetof(LineInstance, stripe_color));

        for (InstanceBuffer* buffer : {&this->groups, &this->shapes, &this->pins}) {
            buffer->Add_floats(2, offsetof(ShapeInstance, pos));
            buffer->Add_floats(2, offsetof(ShapeInstance, size));
            buffer->Add_floats(1, offsetof(ShapeInstance, corner_radius));
            buffer->Add_floats(1, offsetof(ShapeInstance, border_width));
            buffer->Add_color(offsetof(ShapeInstance, fill_color));
            buffer->Add_color(offsetof(ShapeInstance, border_color));
            buffer->Add_uint(offsetof(ShapeInstance, signal));
        }

        Describe_sprites(this->sprites);

        for (InstanceBuffer* buffer : {&this->group_titles, &this->glyphs}) {
            buffer->Add_floats(2, offsetof(GlyphInstance, pos));
            buffer->Add_floats(2, offsetof(GlyphInstance, size));
            buffer->Add_floats(2, offsetof(GlyphInstance, uv_min));
            buffer->Add_floats(2, offsetof(GlyphInstance, uv_max));
            buffer->Add_color(offsetof(GlyphInstance, color));
            buffer->Add_uint(offsetof(GlyphInstance, rotation));
        }
    }

    void CanvasMesh::Upload(const CanvasScene& scene) {
        this->groups.Upload(scene.groups);
        this->group_titles.Upload(scene.group_titles);
        this->lines.Upload(scene.lines);
        this->shapes.Upload(scene.shapes);
        this->sprites.Upload(scene.sprites);
        this->pins.Upload(scene.pins);
        this->glyphs.Upload(scene.glyphs);
    }



    SignalColors::SignalColors() {
        glGenBuffers(1, &this->buffer);
    }

    SignalColors::~SignalColors() {
        glDeleteBuffers(1, &this->buffer);
    }

    void SignalColors::Upload(const std::vector<Color>& colors) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, this->buffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(colors.size() * sizeof(Color)), colors.data(), GL_STREAM_DRAW);
        this->count = static_cast<GLint>(colors.size());
    }

    void SignalColors::Bind() const {
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, this->buffer); // Same number as in the shaders
    }
}
