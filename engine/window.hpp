#pragma once

#include <chrono>
#include <string>

#include <glad/glad.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace engine {

    const int DEFAULT_WINDOW_WIDTH = 1600;
    const int DEFAULT_WINDOW_HEIGHT = 900;

    /**
     * @brief The window with its OpenGL context. Create it before everything that uses OpenGL.
     */
    class Window {
    public:
        explicit Window(const std::string& title, bool visible = true);
        ~Window();
        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;

        void Set_vsync(bool enable);
        bool Get_vsync() const { return this->vsync; }
        void Set_max_fps(int new_max_fps) { this->max_fps = new_max_fps; } // 0 = no limit
        bool Is_minimized() const;
        bool Should_close() const { return glfwWindowShouldClose(this->window) != 0; }
        void Close() { glfwSetWindowShouldClose(this->window, GLFW_TRUE); }
        void Keep_open();                         // The user wanted to close it, but there is still something to ask
        void Set_title(const std::string& new_title); // Does nothing if it already has this title
        void Show_frame(); // Also waits, if there is a limit

        GLFWwindow* Get_window() const { return this->window; }

    private:
        GLFWwindow* window = nullptr;
        bool vsync = true;
        int max_fps = 0;
        std::chrono::steady_clock::time_point next_frame;
        std::string title;
    };
}
