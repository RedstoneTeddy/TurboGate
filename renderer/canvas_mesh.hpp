#pragma once

#include <cstddef>

#include <glad/glad.h>

#include "canvas_types.hpp"

namespace render {

    /**
     * @brief A list of instances on the GPU. The GPU draws one quad for each of them.
     */
    class InstanceBuffer {
    public:
        explicit InstanceBuffer(std::size_t instance_size);
        ~InstanceBuffer();
        InstanceBuffer(const InstanceBuffer&) = delete;
        InstanceBuffer& operator=(const InstanceBuffer&) = delete;

        // Describe the struct, in the same order as in the shader
        void Add_floats(int count, std::size_t offset);
        void Add_uint(std::size_t offset);
        void Add_color(std::size_t offset);

        template <typename Instance>
        void Upload(const std::vector<Instance>& instances) {
            this->Upload_bytes(instances.data(), instances.size(), sizeof(Instance));
        }
        void Draw() const;

    private:
        void Upload_bytes(const void* data, std::size_t count, std::size_t size);
        GLuint Prepare_attribute();

        GLuint vao = 0;
        GLuint vbo = 0;
        GLsizei stride;
        GLuint attribute_count = 0;
        GLsizei instance_count = 0;
    };

    /**
     * @brief A CanvasScene on the GPU.
     */
    class CanvasMesh {
    public:
        CanvasMesh();
        void Upload(const CanvasScene& scene);

        InstanceBuffer lines;
        InstanceBuffer shapes;
        InstanceBuffer sprites;
        InstanceBuffer pins;
        InstanceBuffer glyphs;
    };
}
