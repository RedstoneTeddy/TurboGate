#include "window.hpp"

#include <stdexcept>
#include <thread>

#include "../utilities/log_handler.hpp"

#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#endif

// "Library-private" functions
namespace {
    // This must not throw, because it is called by GLFW, and C code can not handle exceptions
    void Glfw_error_callback(int error, const char* description) {
        util::Log_error("engine/window.cpp", "GLFW Error: (" + std::to_string(error) + ") " + description);
    }

    void Sleep_until(std::chrono::steady_clock::time_point time) {
        #ifdef _WIN32
            // The normal sleep of Windows often takes up to 15 ms too long, so this needs a special timer (since Windows 10)
            const auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(time - std::chrono::steady_clock::now()).count();
            if (duration <= 0) {
                return;
            }
            if (const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {
                LARGE_INTEGER wait_time;
                wait_time.QuadPart = -(duration / 100); // In steps of 100 ns. Negative = from now on
                if (SetWaitableTimer(timer, &wait_time, 0, nullptr, nullptr, FALSE) != 0) {
                    WaitForSingleObject(timer, INFINITE);
                }
                CloseHandle(timer);
                return;
            }
        #endif
        std::this_thread::sleep_until(time);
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

    void Window::Show_frame() {
        glfwSwapBuffers(this->window);
        if (this->max_fps <= 0) {
            return;
        }
        const auto frame_time = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(1.0 / this->max_fps));
        Sleep_until(this->next_frame);
        this->next_frame += frame_time;
        const auto now = std::chrono::steady_clock::now();
        if (this->next_frame < now) { // After a slow frame, do not hurry to catch up
            this->next_frame = now;
        }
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
