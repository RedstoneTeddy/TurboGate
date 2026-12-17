#pragma once

#include <string>
#include <unordered_map>

#include <glad/glad.h>
#include <glm/glm.hpp>

namespace render {

    /**
     * @brief Loads assets/shaders/<name>_vertex.glsl (with common_vertex.glsl in front of it) and <name>_fragment.glsl
     */
    class Shader {
    public:
        explicit Shader(const std::string& name);
        ~Shader();
        Shader(const Shader&) = delete;
        Shader& operator=(const Shader&) = delete;

        void Use() const;

        // Call Use() before these
        void Set_int(const std::string& name, GLint value);
        void Set_float(const std::string& name, GLfloat value);
        void Set_vec2(const std::string& name, const glm::vec2& value);

    private:
        GLint Get_location(const std::string& name);

        std::string shader_name; // For the log
        GLuint program = 0;
        std::unordered_map<std::string, GLint> locations; // Asking OpenGL every time is slow
    };
}
