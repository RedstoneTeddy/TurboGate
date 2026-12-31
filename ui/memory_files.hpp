#pragma once

#include <filesystem>
#include <functional>
#include <string>

#include "../editor/document.hpp"
#include "../engine/window.hpp"
#include "../simulation/simulation.hpp"
#include "memory_panel.hpp"
#include "status_message.hpp"

namespace ui {

    // How the file of a RAM or ROM is saved in the project. Files inside of the project get a relative path, so the project also works on another computer.
    std::string Get_saved_path(const std::filesystem::path& path, const std::filesystem::path& project_folder);

    /**
     * @brief Asks the user for the file of a RAM or ROM: to load it when the simulation starts, or to save what is in it right now.
     *
     * Like in ProjectFiles, a file dialog only opens at the end of the frame.
     */
    class MemoryFiles {
    public:
        MemoryFiles(engine::Window& window, editor::Document& document, StatusMessage& message) : window(window), document(document), message(message) {}

        void Ask_for_content(dCircuit::ModuleId module_id, dCircuit::ComponentId component); // Which file this memory should load
        void Save_content(const sim::Simulation& simulation, const MemoryPanel::SaveRequest& request);

        void Draw_popup(); // Only if there is no file dialog

        // At the end of the frame
        bool Wants_file_dialog() const { return this->file_dialog != nullptr; }
        void Show_file_dialog(); // Can throw an exception

    private:
        void Choose_content(dCircuit::ModuleId module_id, dCircuit::ComponentId component_id);
        void Write_content(const std::filesystem::path& path);

        engine::Window& window;
        editor::Document& document;
        StatusMessage& message;
        std::function<void()> file_dialog; // Waits for the end of the frame

        dSim::MemoryBlock memory_to_save; // A copy, so the simulation can continue
        bool show_popup = false;
        std::string path_text; // What the user typed in the popup
        std::string path_error;
    };
}
