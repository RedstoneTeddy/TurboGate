#include "window.hpp"

#include <stdexcept>

#include "../utilities/log_handler.hpp"

// "Library-private" functions
namespace {
    // This must not throw, because it is called by GLFW, and C code can not handle exceptions
    void Glfw_error_callback(int error, const char* description) {
        util::Log_error("engine/window.cpp", "GLFW Error: (" + std::to_string(error) + ") " + description);
    }

    std::string Get_opengl_text(GLenum name) {
        const GLubyte* text = glGetString(name);
        return text == nullptr ? "unknown" : reinterpret_cast<const char*>(text);
    }
}


namespace engine {

    Window::Window(const std::string& title, bool visible) : title(title) {
        glfwSetErrorCallback(Glfw_error_callback);
        #if defined(__linux__) && defined(GLFW_PLATFORM) // Since GLFW 3.4
            glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
        #endif
        if (!glfwInit()) {
            throw std::runtime_error("Failed to initialize GLFW");
        }

        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
        glfwWindowHint(GLFW_VISIBLE, visible ? GLFW_TRUE : GLFW_FALSE);
        this->window = glfwCreateWindow(DEFAULT_WINDOW_WIDTH, DEFAULT_WINDOW_HEIGHT, title.c_str(), nullptr, nullptr);
        if (this->window == nullptr) {
            glfwTerminate();
            throw std::runtime_error("Failed to create the window. Does your graphics card support OpenGL 4.3?");
        }

        glfwMakeContextCurrent(this->window);
        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
            glfwDestroyWindow(this->window);
            glfwTerminate();
            throw std::runtime_error("Failed to initialize GLAD");
        }
        this->Set_vsync(true);
        util::Log_info("engine/window.cpp", "OpenGL " + Get_opengl_text(GL_VERSION) + " on " + Get_opengl_text(GL_RENDERER));
    }

    Window::~Window() {
        glfwDestroyWindow(this->window);
        glfwTerminate();
    }

    void Window::Set_vsync(bool enable) {
        this->vsync = enable;
        glfwSwapInterval(enable ? 1 : 0);
    }

    void Window::Keep_open() {
        glfwSetWindowShouldClose(this->window, GLFW_FALSE);
        if (this->Is_minimized()) {
            glfwRestoreWindow(this->window); // So the user can see the question
        }
    }

    void Window::Set_title(const std::string& new_title) {
        if (new_title != this->title) {
            this->title = new_title;
            glfwSetWindowTitle(this->window, new_title.c_str());
        }
    }

    bool Window::Is_minimized() const {
        return glfwGetWindowAttrib(this->window, GLFW_ICONIFIED) != 0;
    }
}
