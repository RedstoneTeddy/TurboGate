#include "memory_files.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

#include "imgui/imgui.h"

#include "../engine/file_dialog.hpp"
#include "../simulation/memory_file.hpp"
#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"
#include "widgets.hpp"

// "Library-private" functions
namespace {
    const char* const SAVE_TITLE = "Save Memory";

    // Files inside of the project get a relative path, so the project also works on another computer
    std::string Get_saved_path(const std::filesystem::path& path, const std::filesystem::path& project_folder) {
        const std::filesystem::path relative = project_folder.empty() ? std::filesystem::path() : path.lexically_relative(project_folder);
        const bool is_inside = !relative.empty() && *relative.begin() != "..";
        const std::u8string text = is_inside ? relative.generic_u8string() : path.u8string();
        return std::string(text.begin(), text.end());
    }
}


namespace ui {

    // Loading
    void MemoryFiles::Ask_for_content(dCircuit::ModuleId module_id, dCircuit::ComponentId component) {
        this->file_dialog = [this, module_id, component] { this->Choose_content(module_id, component); };
    }

    void MemoryFiles::Choose_content(dCircuit::ModuleId module_id, dCircuit::ComponentId component_id) {
        editor::ModuleEditor& module_editor = this->document.Get_editor(module_id);
        dCircuit::Component component = module_editor.Get_module().components.at(component_id);
        auto& settings = std::get<dCircuit::MemorySettings>(component.settings);
        const std::filesystem::path project_folder = this->document.Get_folder();
        const std::filesystem::path old_path = settings.file_path.empty() ? std::filesystem::path() : project_folder / util::Text_to_path(settings.file_path);
        const std::filesystem::path start_folder = engine::Get_start_folder(old_path.empty() ? project_folder : old_path.parent_path());
        if (const auto path = engine::Ask_for_file(this->window, "Load Memory Content", start_folder, {"Memory Files (*.bin)", "*.bin"})) {
            settings.file_path = Get_saved_path(*path, project_folder);
            module_editor.Change_component(component);
        }
    }



    // Saving
    void MemoryFiles::Save_content(const sim::Simulation& simulation, const MemoryPanel::SaveRequest& request) {
        try {
            this->memory_to_save = simulation.Copy_memory(request.node);
        } catch (const std::exception& e) {
            util::Log_error("ui/memory_files.cpp", e.what());
            this->message.Show(e.what(), true);
            return;
        }
        const std::filesystem::path project_folder = this->document.Get_folder();
        std::error_code ignored;
        const bool has_memory_folder = !project_folder.empty() && std::filesystem::is_directory(project_folder / "memory", ignored);
        const std::filesystem::path start_folder = engine::Get_start_folder(has_memory_folder ? project_folder / "memory" : project_folder);
        std::string name = request.name;
        std::replace_if(name.begin(), name.end(), [](char c) { return std::string_view("/\\:*?\"<>|").contains(c); }, '_'); // Not allowed in a file name
        if (!engine::Can_show_file_dialog()) {
            this->path_error.clear();
            this->path_text = util::Path_to_text(start_folder / util::Text_to_path(name));
            this->show_popup = true;
            return;
        }
        this->file_dialog = [this, start_folder, name] {
            if (const auto path = engine::Ask_for_new_name(this->window, "Save Memory Content", start_folder, name)) {
                this->Write_content(*path);
            }
            this->memory_to_save = {}; // It can be big
        };
    }

    void MemoryFiles::Write_content(const std::filesystem::path& path) {
        sim::Save_memory_file(path, this->memory_to_save);
        this->message.Show("Saved the memory content", false);
    }

    void MemoryFiles::Show_file_dialog() {
        if (const std::function<void()> action = std::exchange(this->file_dialog, nullptr)) {
            action();
        }
    }

    void MemoryFiles::Draw_popup() {
        if (!Begin_popup(SAVE_TITLE, this->show_popup)) {
            return;
        }
        ImGui::TextUnformatted("Save the content of this memory in the file:");
        const bool pressed_enter = Path_field(this->path_text, this->path_error);
        bool is_finished = false;
        if (ImGui::Button("Save") || pressed_enter) {
            const std::filesystem::path path = util::Text_to_path(this->path_text);
            std::error_code ignored;
            if (!path.is_absolute()) {
                this->path_error = "Please enter the complete path of a file";
            } else if (std::filesystem::exists(path, ignored)) { // The normal file dialog would ask
                this->path_error = "This file already exists";
            } else {
                try {
                    this->Write_content(path);
                    is_finished = true;
                } catch (const std::exception& e) {
                    this->path_error = e.what();
                }
            }
        }
        ImGui::SameLine();
        if (Cancel_button() || is_finished) {
            this->memory_to_save = {}; // It can be big
            this->path_error.clear();
            this->path_text.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
