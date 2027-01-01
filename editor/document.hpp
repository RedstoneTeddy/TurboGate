#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../data_classes/data_editor.hpp"
#include "module_editor.hpp"

namespace editor {

    /**
     * @brief The open project: where it is saved, if it was changed, its problems, and an editor for every module.
     */
    class Document {
    public:
        Document(); // Starts with a new project
        Document(const Document&) = delete;
        Document& operator=(const Document&) = delete;

        // These throw std::runtime_error if something goes wrong. The old project stays open then.
        // An example is opened without a folder, so saving never changes the example itself.
        void New_project(bool advanced_mode = false);
        void Open(const std::filesystem::path& project_folder, bool is_example = false);
        void Save();
        void Save_as(const std::filesystem::path& new_folder); // The project gets the name of the folder

        void Update(); // Call this once per frame. It finds out what has changed.
        void Check_memory_files(); // Call this from time to time. Other programs can create or delete the files of the memories.

        bool Is_dragging() const;
        void Stop_dragging();   // So nothing is saved that is only half moved
        void Stop_everything(); // Nothing is selected, dragged or placed anymore. For the start of the simulation

        ModuleEditor& Get_editor(dCircuit::ModuleId module_id);
        dCircuit::ModuleId Add_module(const std::string& name); // Adds a number if the name is already used

        // Moves the selected gates of this module into a new one. Returns why it is not possible, or an empty string.
        std::string Make_module(dCircuit::ModuleId module_id, const std::string& name);

        // Deletes the module, and all instances of it in other modules. If the user undoes that in one of them, the module comes back.
        void Delete_module(dCircuit::ModuleId module_id); // Not possible for the main module

        // The folders in the library. This is an edit of the project, but it can not be undone.
        void Set_module_folders(const std::vector<dCircuit::ModuleFolder>& folders);
        void Set_advanced_mode(bool is_on); // Also an edit of the project

        const dCircuit::Project& Get_project() const { return this->project; }
        const std::filesystem::path& Get_folder() const { return this->folder; } // Empty = was never saved
        const std::vector<dCircuit::Problem>& Get_problems() const { return this->problems; } // Errors first, then warnings, then tips
        const std::unordered_set<dCircuit::ModuleId>& Get_unused_modules() const { return this->unused_modules; } // Not needed by the main module
        bool Is_modified() const { return this->Count_edits() != this->saved_edits; }
        std::uint64_t Get_revision() const { return this->revision; } // Changes when anything in the project looks different, but only at the end of a drag

        dEditor::Fragment clipboard; // The same one for all modules

    private:
        void Replace_project(dCircuit::Project new_project, const std::filesystem::path& new_folder);
        std::string Get_unique_name(const std::string& name) const;
        void Restore_deleted_modules(dCircuit::ModuleId module_id); // The ones this module needs
        void Find_problems(dCircuit::ModuleId module_id); // Also in all modules that contain it
        void Find_problems_inside(const dCircuit::Module& module); // Only in this one
        std::vector<dCircuit::Problem> Find_file_problems() const;
        void Collect_problems();
        std::uint64_t Count_edits() const;

        struct OpenEditor {
            std::unique_ptr<ModuleEditor> editor;
            std::uint64_t seen_revision = 0;
        };

        dCircuit::Project project;
        std::filesystem::path folder;
        std::unordered_map<dCircuit::ModuleId, OpenEditor> editors;
        std::unordered_map<dCircuit::ModuleId, dCircuit::Module> deleted_modules; // Since the project was opened
        std::map<dCircuit::ModuleId, std::vector<dCircuit::Problem>> module_problems;
        std::map<dCircuit::ModuleId, std::map<dCircuit::ComponentId, dCircuit::Component>> memories; // All with a file
        std::vector<dCircuit::Problem> file_problems;
        std::unordered_set<dCircuit::ModuleId> unused_modules;
        std::vector<dCircuit::Problem> problems;

        std::uint64_t revision = 1;
        std::uint64_t own_edits = 0; // New modules. The editors count everything else.
        std::uint64_t saved_edits = 0;
    };
}
