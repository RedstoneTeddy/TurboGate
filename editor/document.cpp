#include "document.hpp"

#include <algorithm>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "../circuit/editing.hpp"
#include "../circuit/project_file.hpp"
#include "../circuit/validation.hpp"

namespace editor {

    Document::Document() {
        this->New_project();
    }

    void Document::New_project() {
        dCircuit::Project new_project;
        new_project.name = "New Project";
        new_project.main_module = circuit::Add_module(new_project, "Main").id;
        this->Replace_project(std::move(new_project), {});
    }

    void Document::Open(const std::filesystem::path& project_folder, bool is_example) {
        dCircuit::Project new_project = circuit::Load_project(project_folder);
        this->Replace_project(std::move(new_project), is_example ? std::filesystem::path() : project_folder);
    }

    void Document::Replace_project(dCircuit::Project new_project, const std::filesystem::path& new_folder) {
        this->editors.clear();
        this->clipboard = {}; // It could contain modules of the old project
        this->project = std::move(new_project);
        this->folder = new_folder;
        this->own_edits = 0;
        this->saved_edits = 0;
        this->module_problems.clear();
        for (const auto& [id, module] : this->project.modules) {
            this->module_problems[id] = circuit::Find_problems(this->project, module);
        }
        this->Collect_problems();
        this->revision++;
    }

    void Document::Save() {
        if (this->folder.empty()) {
            throw std::runtime_error("The project has no folder yet");
        }
        this->Stop_dragging();
        circuit::Save_project(this->project, this->folder);
        this->saved_edits = this->Count_edits();
    }

    void Document::Save_as(const std::filesystem::path& new_folder) {
        if (!new_folder.is_absolute()) {
            throw std::runtime_error("Please enter the complete path of a folder");
        }
        const std::filesystem::path clean_folder = (new_folder / "").lexically_normal().parent_path(); // Without a slash at the end
        std::error_code ignored;
        const bool is_same = !this->folder.empty() && std::filesystem::equivalent(this->folder, clean_folder, ignored);
        if (!is_same && std::filesystem::exists(clean_folder / "project.json")) {
            throw std::runtime_error("There is already another project in this folder");
        }

        this->Stop_dragging();
        const std::string old_name = this->project.name;
        if (const std::u8string name = clean_folder.filename().u8string(); !name.empty()) {
            this->project.name.assign(name.begin(), name.end());
        }
        try {
            circuit::Save_project(this->project, clean_folder);
        } catch (...) {
            this->project.name = old_name;
            throw;
        }
        this->folder = clean_folder;
        this->saved_edits = this->Count_edits();
    }

    void Document::Stop_dragging() {
        for (auto& [id, open_editor] : this->editors) {
            if (open_editor.editor->Is_dragging()) {
                open_editor.editor->Cancel();
            }
        }
    }

    void Document::Stop_everything() {
        for (auto& [id, open_editor] : this->editors) {
            open_editor.editor->Cancel();
            open_editor.editor->Select({});
        }
    }

    std::uint64_t Document::Count_edits() const {
        std::uint64_t count = this->own_edits;
        for (const auto& [id, open_editor] : this->editors) {
            count += open_editor.editor->Get_edit_count();
        }
        return count;
    }

    void Document::Update() {
        bool has_changed = false;
        for (auto& [id, open_editor] : this->editors) {
            const std::uint64_t new_revision = open_editor.editor->Get_revision();
            if (new_revision == open_editor.seen_revision) {
                continue;
            }
            open_editor.seen_revision = new_revision;
            has_changed = true;
            if (!open_editor.editor->Is_dragging()) { // Moving things around never creates a problem
                this->Find_problems(id);
            }
        }
        if (has_changed) {
            this->revision++;
            for (auto& [id, open_editor] : this->editors) {
                open_editor.editor->Forget_geometry();
            }
        }
    }

    void Document::Find_problems(dCircuit::ModuleId module_id) {
        for (const auto& [id, module] : this->project.modules) {
            const bool has_instance = std::any_of(module.components.begin(), module.components.end(), [module_id](const auto& entry) {
                const auto* settings = std::get_if<dCircuit::ModuleSettings>(&entry.second.settings);
                return settings != nullptr && settings->module_id == module_id;
            });
            if (id == module_id || has_instance) {
                this->module_problems[id] = circuit::Find_problems(this->project, module);
            }
        }
        this->Collect_problems();
    }

    void Document::Collect_problems() {
        std::vector<const dCircuit::Module*> sorted_modules;
        for (const auto& [id, module] : this->project.modules) {
            sorted_modules.push_back(&module);
        }
        std::sort(sorted_modules.begin(), sorted_modules.end(), [](const auto* left, const auto* right) {
            return std::tie(left->name, left->id) < std::tie(right->name, right->id);
        });

        this->problems.clear();
        for (const dCircuit::Module* module : sorted_modules) {
            const std::vector<dCircuit::Problem>& found = this->module_problems[module->id];
            this->problems.insert(this->problems.end(), found.begin(), found.end());
        }
        std::stable_partition(this->problems.begin(), this->problems.end(), [](const dCircuit::Problem& problem) {
            return problem.level == dCircuit::ProblemLevel::CRITICAL; // Real errors first
        });
    }

    ModuleEditor& Document::Get_editor(dCircuit::ModuleId module_id) {
        OpenEditor& open_editor = this->editors[module_id];
        if (!open_editor.editor) {
            open_editor.editor = std::make_unique<ModuleEditor>(this->project, module_id);
            open_editor.seen_revision = open_editor.editor->Get_revision();
        }
        return *open_editor.editor;
    }

    dCircuit::ModuleId Document::Add_module(const std::string& name) {
        const auto is_used = [this](const std::string& other_name) {
            return std::any_of(this->project.modules.begin(), this->project.modules.end(), [&other_name](const auto& entry) {
                return entry.second.name == other_name;
            });
        };
        std::string unique_name = name;
        for (int number = 2; is_used(unique_name); number++) {
            unique_name = name + " " + std::to_string(number);
        }
        const dCircuit::ModuleId id = circuit::Add_module(this->project, unique_name).id;
        this->own_edits++;
        this->revision++;
        return id;
    }
}
