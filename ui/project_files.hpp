#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "../editor/document.hpp"
#include "../engine/window.hpp"
#include "settings.hpp"
#include "status_message.hpp"

namespace ui {

    /**
     * @brief Opens and saves projects, and asks the user everything that is needed for it.
     *
     * If the system has a file dialog, that one is used. Otherwise there is a popup to type the path.
     * The program waits for a file dialog, so it is only opened at the end of the frame, see Show_file_dialog.
     */
    std::vector<std::filesystem::path> Get_examples(); // The folders in assets/examples, sorted by name

    class ProjectFiles {
    public:
        // "project_changed" is called after another project was opened
        ProjectFiles(engine::Window& window, editor::Document& document, StatusMessage& message, const std::function<void()>& project_changed);

        // Opening. The ones without a folder first ask what should happen with unsaved changes.
        bool Open_project(const std::filesystem::path& project_folder, bool is_example = false); // Returns false if it failed. The old project stays open then.
        void Open_last_project(); // Or the example, if there is no last one
        void Ask_for_new_project();
        void Ask_for_project();
        void Draw_recent_menu(); // The entries of the menu "Open Recent"
        void Ask_to_open(const std::filesystem::path& project_folder);
        void Ask_for_example(const std::filesystem::path& example_folder);
        const std::vector<std::filesystem::path>& Get_recent_projects() const { return this->recent_projects; } // The newest one is the first
        bool Has_recent_projects() const { return !this->recent_projects.empty(); }

        // Saving
        void Request_save() { this->save_requested = true; } // At the end of this frame, so the text that the user is typing is used first
        void Choose_save_folder();                           // "Save As"
        void Save_if_requested();
        void Save_automatically(const Settings& settings);   // Only if the user wants that and it is time
        bool Request_close(); // Returns true if the program can be closed now. If something is not saved, it asks the user first.

        void Draw_popups();

        // At the end of the frame
        bool Wants_file_dialog() const { return this->file_dialog != nullptr; }
        void Show_file_dialog(); // Can throw an exception

    private:
        void Ask_to_save(const std::function<void()>& next_action); // Does the action now, or after the user has decided
        void New_project(bool advanced_mode);
        void Choose_project();
        void Finish_open();
        void Save();        // Asks for a folder if there is none
        void Finish_save(); // Continues with what the user wanted to do before
        void Load_recent_projects();
        void Remember_project();

        void Draw_open_popup();
        void Draw_save_popup();
        void Draw_unsaved_popup();
        void Draw_mode_popup(); // For a new project: Easy or Advanced Mode?
        void Show_error(const std::string& text, const std::filesystem::path& path); // For the next popup
        void Forget_path(); // What was typed in the last popup, and its error

        engine::Window& window;
        editor::Document& document;
        StatusMessage& message;
        std::function<void()> project_changed;

        std::vector<std::filesystem::path> recent_projects; // The newest one is the first
        std::function<void()> after_saving;                 // What to do when the question about unsaved changes is answered
        std::function<void()> file_dialog;                  // Waits for the end of the frame
        bool save_requested = false;
        double modified_since = 0.0; // For saving automatically

        bool show_open_popup = false;
        bool show_save_popup = false;
        bool show_unsaved_popup = false;
        bool show_mode_popup = false;
        std::string path_text; // What the user typed in a popup
        std::string path_error;
    };
}
