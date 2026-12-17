#include "shader.hpp"

#include <array>
#include <stdexcept>

#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"

// "Library-private" functions
namespace {
    std::string Read_code(const std::string& file_name) {
        return util::Read_file(util::Get_asset_path("shaders/" + file_name));
    }

    // OpenGL puts the two parts together. "start" can be empty.
    GLuint Compile_shader(GLenum type, const std::string& file_name, const std::string& start) {
        const std::string code = Read_code(file_name);
        const std::array<const char*, 2> parts = {start.c_str(), code.c_str()};
        const GLuint shader = glCreateShader(type);
        glShaderSource(shader, static_cast<GLsizei>(parts.size()), parts.data(), nullptr);
        glCompileShader(shader);

        GLint success = GL_FALSE;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
        if (success == GL_FALSE) {
            GLint length = 0;
            glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
            std::string message(static_cast<std::size_t>(length) + 1, '\0');
            glGetShaderInfoLog(shader, length, nullptr, message.data());
            glDeleteShader(shader);
            throw std::runtime_error("Failed to compile " + file_name + ": " + message.c_str());
        }
        return shader;
    }
}


namespace render {

    Shader::Shader(const std::string& name) : shader_name(name) {
        const GLuint vertex_shader = Compile_shader(GL_VERTEX_SHADER, name + "_vertex.glsl", Read_code("common_vertex.glsl"));
        const GLuint fragment_shader = Compile_shader(GL_FRAGMENT_SHADER, name + "_fragment.glsl", "");
        this->program = glCreateProgram();
        glAttachShader(this->program, vertex_shader);
        glAttachShader(this->program, fragment_shader);
        glLinkProgram(this->program);
        glDeleteShader(vertex_shader); // They are part of the program now
        glDeleteShader(fragment_shader);

        GLint success = GL_FALSE;
        glGetProgramiv(this->program, GL_LINK_STATUS, &success);
        if (success == GL_FALSE) {
            glDeleteProgram(this->program);
            throw std::runtime_error("Failed to link the shader " + name);
        }
    }

    Shader::~Shader() {
        glDeleteProgram(this->program);
    }

    void Shader::Use() const {
        glUseProgram(this->program);
    }

    void Shader::Set_int(const std::string& name, GLint value) {
        glUniform1i(this->Get_location(name), value);
    }

    void Shader::Set_float(const std::string& name, GLfloat value) {
        glUniform1f(this->Get_location(name), value);
    }

    void Shader::Set_vec2(const std::string& name, const glm::vec2& value) {
        glUniform2f(this->Get_location(name), value.x, value.y);
    }

    GLint Shader::Get_location(const std::string& name) {
        const auto found = this->locations.find(name);
        if (found != this->locations.end()) {
            return found->second;
        }
        const GLint location = glGetUniformLocation(this->program, name.c_str());
        if (location == -1) {
            util::Log_warning("renderer/shader.cpp", "The shader " + this->shader_name + " has no variable " + name);
        }
        this->locations[name] = location;
        return location;
    }
}
