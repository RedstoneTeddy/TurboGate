#include <exception>
#include <filesystem>
#include <string>
#include <vector>

#include "engine/window.hpp"
#include "ui/user_interface.hpp"
#include "utilities/file_handler.hpp"
#include "utilities/log_handler.hpp"

// Start it with the folder of a project to open that one, or without anything to open the last one

int main(int argc, char** argv) {
    try {
        util::Open_log(util::Get_program_folder() / "log.txt");
        util::Log_info("main.cpp", "Program started");

        engine::Window window("Logic Gate Simulator");
        ui::UserInterface user_interface(window);
        const std::vector<std::string> arguments = util::Get_arguments(argc, argv);
        if (arguments.empty() || !user_interface.Open_project(std::filesystem::absolute(util::Text_to_path(arguments[0])))) {
            user_interface.Open_last_project();
        }

        // Main Loop
        while (!window.Should_close() || !user_interface.Request_close()) {
            glfwPollEvents();
            user_interface.Save_automatically();
            if (window.Is_minimized()) {
                glfwWaitEventsTimeout(0.1); // Nobody can see the window, so do not waste energy
                continue;
            }

            int width = 0;
            int height = 0;
            glfwGetFramebufferSize(window.Get_window(), &width, &height);
            glViewport(0, 0, width, height);
            glClearColor(0.9f, 0.9f, 0.92f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            user_interface.Draw_frame();
            window.Show_frame();
        }
        util::Log_info("main.cpp", "Program closed");
    } catch (const std::exception& e) {
        util::Log_error("main.cpp", e.what());
        return 1;
    }
    return 0;
}
