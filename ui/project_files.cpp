#include "project_files.hpp"

#include <algorithm>
#include <fstream>
#include <utility>

#include "imgui/imgui.h"

#include "../engine/file_dialog.hpp"
#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"
#include "widgets.hpp"

// "Library-private" functions
namespace {
    const char* const LOG_NAME = "ui/project_files.cpp";
    const char* const OPEN_TITLE = "Open Project";
    const char* const SAVE_TITLE = "Save Project As";
    const char* const UNSAVED_TITLE = "Unsaved Changes";
    const char* const MODE_TITLE = "New Project";
    const std::size_t MAX_RECENT_PROJECTS = 8;

    std::filesystem::path Get_recent_projects_path() {
        return util::Get_program_folder() / "recent_projects.txt";
    }

    std::filesystem::path Get_example_path() {
        return util::Get_asset_path("examples") / "Counter";
    }

    // The user selects project.json, but maybe also one of the module files
    std::filesystem::path Get_project_folder(const std::filesystem::path& file) {
        std::error_code ignored;
        const std::filesystem::path folder = file.parent_path();
        const bool is_module = !std::filesystem::exists(folder / "project.json", ignored) && std::filesystem::exists(folder.parent_path() / "project.json", ignored);
        return is_module ? folder.parent_path() : folder;
    }
}


namespace ui {

    std::vector<std::filesystem::path> Get_examples() {
        std::vector<std::filesystem::path> examples;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(util::Get_asset_path("examples"), error)) {
            std::error_code ignored;
            if (std::filesystem::exists(entry.path() / "project.json", ignored)) {
                examples.push_back(entry.path());
            }
        }
        std::sort(examples.begin(), examples.end());
        return examples;
    }

    ProjectFiles::ProjectFiles(engine::Window& window, editor::Document& document, StatusMessage& message, const std::function<void()>& project_changed)
        : window(window), document(document), message(message), project_changed(project_changed), modified_since(glfwGetTime()) {
        this->Load_recent_projects();
    }



    // Opening
    bool ProjectFiles::Open_project(const std::filesystem::path& project_folder, bool is_example) {
        const std::filesystem::path folder = project_folder.lexically_normal().make_preferred(); // So the same folder always looks the same
        try {
            this->document.Open(folder, is_example);
        } catch (const std::exception& e) {
            util::Log_warning(LOG_NAME, e.what());
            this->Show_error(e.what(), folder);
            return false;
        }
        util::Log_info(LOG_NAME, "Opened the project " + util::Path_to_text(folder));
        this->Finish_open();
        this->Remember_project();
        return true;
    }

    void ProjectFiles::Open_last_project() {
        const std::vector<std::filesystem::path> folders = this->recent_projects; // A copy, because opening one changes the list
        const auto last = std::find_if(folders.begin(), folders.end(), [](const std::filesystem::path& folder) {
            std::error_code ignored; // For example a folder on a USB stick that is not there anymore
            return std::filesystem::exists(folder / "project.json", ignored);
        });
        if (last == folders.end()) {
            this->Open_project(Get_example_path(), true);
            return;
        }
        if (this->Open_project(*last)) {
            return;
        }
        // Open the example, but still show why the last one did not work
        const std::string error = this->path_error;
        this->Open_project(Get_example_path(), true);
        this->Show_error(error, *last);
        this->show_open_popup = true;
    }

    void ProjectFiles::New_project(bool advanced_mode) {
        this->document.New_project(advanced_mode);
        this->Finish_open();
    }

    void ProjectFiles::Finish_open() {
        this->modified_since = glfwGetTime();
        this->Forget_path();
        this->project_changed();
    }

    void ProjectFiles::Ask_for_new_project() {
        this->Ask_to_save([this] { this->show_mode_popup = true; }); // The popup creates it
    }

    void ProjectFiles::Ask_for_example(const std::filesystem::path& example_folder) {
        this->Ask_to_save([this, example_folder] { this->Open_project(example_folder, true); });
    }

    void ProjectFiles::Ask_to_open(const std::filesystem::path& project_folder) {
        this->Ask_to_save([this, project_folder] { this->show_open_popup = !this->Open_project(project_folder); }); // The popup shows the error
    }

    void ProjectFiles::Ask_for_project() {
        this->Ask_to_save([this] { this->Choose_project(); });
    }

    void ProjectFiles::Choose_project() {
        if (!engine::Can_show_file_dialog()) {
            this->show_open_popup = true;
            return;
        }
        this->file_dialog = [this] {
            const std::filesystem::path folder = this->recent_projects.empty() ? std::filesystem::path() : this->recent_projects.front().parent_path();
            const auto path = engine::Ask_for_file(this->window, "Open Project: select its project.json", engine::Get_start_folder(folder), {"TurboGate Projects", "project.json"});
            if (path && !this->Open_project(Get_project_folder(*path))) {
                this->show_open_popup = true; // Shows the error
            }
        };
    }



    // Recent projects
    void ProjectFiles::Load_recent_projects() {
        std::ifstream file(Get_recent_projects_path(), std::ios::binary);
        std::string line;
        while (std::getline(file, line) && this->recent_projects.size() < MAX_RECENT_PROJECTS) {
            if (!line.empty()) {
                this->recent_projects.push_back(util::Text_to_path(line));
            }
        }
    }

    void ProjectFiles::Remember_project() {
        const std::filesystem::path folder = this->document.Get_folder();
        if (folder.empty()) {
            return; // The example
        }
        std::erase(this->recent_projects, folder);
        this->recent_projects.insert(this->recent_projects.begin(), folder);
        this->recent_projects.resize(std::min(this->recent_projects.size(), MAX_RECENT_PROJECTS));

        std::string text;
        for (const std::filesystem::path& recent_folder : this->recent_projects) {
            text += util::Path_to_text(recent_folder) + "\n";
        }
        try {
            util::Write_file(Get_recent_projects_path(), text);
        } catch (const std::exception& e) { // Not important enough to tell the user
            util::Log_warning(LOG_NAME, e.what());
        }
    }

    void ProjectFiles::Draw_recent_menu() {
        const std::vector<std::filesystem::path> folders = this->recent_projects; // A copy, because opening one changes the list
        for (const std::filesystem::path& folder : folders) {
            if (ImGui::MenuItem(util::Path_to_text(folder).c_str())) {
                this->Ask_to_open(folder);
            }
        }
    }



    // Saving
    void ProjectFiles::Save_if_requested() {
        if (std::exchange(this->save_requested, false)) {
            this->Save();
        }
    }

    void ProjectFiles::Save() {
        if (this->document.Get_folder().empty()) {
            this->Choose_save_folder();
            return;
        }
        try {
            this->document.Save();
            this->Finish_save();
        } catch (const std::exception& e) {
            util::Log_error(LOG_NAME, e.what());
            this->Show_error(e.what(), this->document.Get_folder());
            this->show_save_popup = true; // Maybe another folder works
        }
    }

    void ProjectFiles::Choose_save_folder() {
        if (!engine::Can_show_file_dialog()) {
            this->show_save_popup = true;
            return;
        }
        this->file_dialog = [this] {
            const std::filesystem::path old_folder = this->document.Get_folder();
            const std::string name = this->document.Get_project().name + (old_folder.empty() ? "" : " Copy");
            const auto path = engine::Ask_for_new_name(this->window, "Save Project: choose a name for its new folder", engine::Get_start_folder(old_folder.parent_path()), name);
            if (!path) {
                this->after_saving = nullptr;
                return;
            }
            try {
                this->document.Save_as(*path);
                this->Finish_save();
            } catch (const std::exception& e) {
                this->Show_error(e.what(), *path);
                this->show_save_popup = true;
            }
        };
    }

    void ProjectFiles::Finish_save() {
        util::Log_info(LOG_NAME, "Saved the project " + util::Path_to_text(this->document.Get_folder()));
        this->Forget_path();
        this->Remember_project();
        if (const std::function<void()> next_action = std::exchange(this->after_saving, nullptr)) {
            next_action();
        }
    }

    void ProjectFiles::Save_automatically(const Settings& settings) {
        const double now = glfwGetTime(); // The time of ImGui stands still while the window is minimized
        if (!this->document.Is_modified()) {
            this->modified_since = now;
            return;
        }
        const bool is_time = now - this->modified_since >= settings.auto_save_minutes * 60.0;
        if (!settings.auto_save || !is_time || this->document.Get_folder().empty() || this->document.Is_dragging()) {
            return;
        }
        this->modified_since = now; // If it fails, try it again later
        try {
            this->document.Save();
            util::Log_info(LOG_NAME, "Saved automatically");
            this->message.Show("Saved automatically", false);
        } catch (const std::exception& e) {
            util::Log_error(LOG_NAME, e.what());
            this->message.Show(std::string("Could not save automatically: ") + e.what(), true);
        }
    }



    // Unsaved changes
    void ProjectFiles::Ask_to_save(const std::function<void()>& next_action) {
        if (!this->document.Is_modified()) {
            next_action();
            return;
        }
        this->after_saving = next_action;
        this->show_unsaved_popup = true;
    }

    bool ProjectFiles::Request_close() {
        if (!this->document.Is_modified()) {
            return true;
        }
        this->window.Keep_open();
        if (!Is_any_popup_open()) { // Maybe it is already asking something
            this->Ask_to_save([this] {
                this->document.New_project(); // Nothing is left to save
                this->window.Close();
            });
        }
        return false;
    }

    void ProjectFiles::Show_file_dialog() {
        const std::function<void()> action = std::exchange(this->file_dialog, nullptr);
        if (action == nullptr) {
            return;
        }
        try {
            action();
        } catch (...) {
            this->after_saving = nullptr;
            throw;
        }
    }



    // Popups
    void ProjectFiles::Show_error(const std::string& text, const std::filesystem::path& path) {
        this->path_error = text;
        this->path_text = util::Path_to_text(path);
    }

    void ProjectFiles::Forget_path() {
        this->path_error.clear();
        this->path_text.clear();
    }

    void ProjectFiles::Draw_popups() {
        this->Draw_open_popup();
        this->Draw_save_popup();
        this->Draw_unsaved_popup();
        this->Draw_mode_popup();
    }

    void ProjectFiles::Draw_mode_popup() {
        if (!Begin_popup(MODE_TITLE, this->show_mode_popup)) {
            return;
        }
        ImGui::TextUnformatted("Do you want to enable the Advanced Mode for this project?");
        ImGui::Spacing();
        ImGui::TextDisabled("It shows more components and tools, for big projects like a whole computer:\n"
                            "Underground Cables, RAM, ROM, Disks, Screens, Keypads, module tests, module folders and more.\n"
                            "For a first circuit like a D-Latch, you do not need them.\n"
                            "You can switch it at any time in the menu File > Advanced Mode.");
        ImGui::Spacing();
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere(); // Enter takes "No"
        }
        if (ImGui::Button("No, keep it simple")) {
            ImGui::CloseCurrentPopup();
            this->New_project(false);
        }
        ImGui::SameLine();
        if (ImGui::Button("Yes, Advanced Mode")) {
            ImGui::CloseCurrentPopup();
            this->New_project(true);
        }
        ImGui::SameLine();
        if (Cancel_button()) {
            ImGui::CloseCurrentPopup(); // No new project
        }
        ImGui::EndPopup();
    }

    void ProjectFiles::Draw_open_popup() {
        if (this->show_open_popup && this->path_text.empty()) {
            this->path_text = util::Path_to_text(this->document.Get_folder());
        }
        if (!Begin_popup(OPEN_TITLE, this->show_open_popup)) {
            return;
        }
        ImGui::TextUnformatted("Folder of the project (the one with project.json in it):");
        const bool pressed_enter = Path_field(this->path_text, this->path_error);
        if (ImGui::Button("Open") || pressed_enter) {
            if (this->Open_project(util::Text_to_path(this->path_text))) {
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (Cancel_button()) {
            this->Forget_path();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void ProjectFiles::Draw_save_popup() {
        if (this->show_save_popup && this->path_text.empty()) {
            const std::filesystem::path folder = this->document.Get_folder();
            const std::filesystem::path parent = folder.empty() ? util::Get_home_folder() / "TurboGate Projects" : folder.parent_path();
            const std::string name = this->document.Get_project().name;
            this->path_text = util::Path_to_text(parent / util::Text_to_path(folder.empty() ? name : name + " Copy"));
        }
        if (!Begin_popup(SAVE_TITLE, this->show_save_popup)) {
            return;
        }
        ImGui::TextUnformatted("New folder for the project. The project gets the same name:");
        const bool pressed_enter = Path_field(this->path_text, this->path_error);
        if (ImGui::Button("Save") || pressed_enter) {
            try {
                this->document.Save_as(util::Text_to_path(this->path_text));
                this->Finish_save();
                ImGui::CloseCurrentPopup();
            } catch (const std::exception& e) {
                this->path_error = e.what();
            }
        }
        ImGui::SameLine();
        if (Cancel_button()) {
            this->Forget_path();
            this->after_saving = nullptr;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void ProjectFiles::Draw_unsaved_popup() {
        if (!Begin_popup(UNSAVED_TITLE, this->show_unsaved_popup)) {
            return;
        }
        ImGui::Text("Do you want to save the changes of \"%s\"?", this->document.Get_project().name.c_str());
        ImGui::Spacing();
        if (ImGui::Button("Save")) {
            ImGui::CloseCurrentPopup();
            this->save_requested = true; // Continues with "after_saving" when it is done
        }
        ImGui::SameLine();
        if (ImGui::Button("Don't Save")) {
            ImGui::CloseCurrentPopup();
            if (const std::function<void()> next_action = std::exchange(this->after_saving, nullptr)) {
                next_action();
            }
        }
        ImGui::SameLine();
        if (Cancel_button()) {
            this->after_saving = nullptr;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
