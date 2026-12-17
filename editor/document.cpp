#include "document.hpp"

#include <algorithm>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "../circuit/editing.hpp"
#include "../circuit/hints.hpp"
#include "../circuit/instances.hpp"
#include "../circuit/project_file.hpp"
#include "../circuit/validation.hpp"
#include "../simulation/memory_file.hpp"
#include "../utilities/file_handler.hpp"

// "Library-private" functions
namespace {
    // The files inside of the project folder belong to the project. If one can not be copied, the simulation reports it when it starts.
    void Copy_memory_files(const dCircuit::Project& project, const std::filesystem::path& old_folder, const std::filesystem::path& new_folder) {
        for (const auto& [module_id, module] : project.modules) {
            for (const auto& [id, component] : module.components) {
                const auto* settings = std::get_if<dCircuit::MemorySettings>(&component.settings);
                if (settings == nullptr || settings->file_path.empty()) {
                    continue;
                }
                const std::filesystem::path path = util::Text_to_path(settings->file_path).lexically_normal();
                if (path.is_absolute() || *path.begin() == "..") {
                    continue; // Somewhere else on this computer
                }
                std::error_code ignored;
                std::filesystem::create_directories((new_folder / path).parent_path(), ignored);
                std::filesystem::copy_file(old_folder / path, new_folder / path, std::filesystem::copy_options::skip_existing, ignored);
            }
        }
    }
}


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
        this->deleted_modules.clear();
        this->memories.clear();
        for (const auto& [id, module] : this->project.modules) {
            this->Find_problems_inside(module);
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
            if (!is_same && !this->folder.empty()) {
                Copy_memory_files(this->project, this->folder, clean_folder);
            }
        } catch (...) {
            this->project.name = old_name;
            throw;
        }
        this->folder = clean_folder;
        this->Check_memory_files();
        this->saved_edits = this->Count_edits();
    }

    bool Document::Is_dragging() const {
        return std::any_of(this->editors.begin(), this->editors.end(), [](const auto& entry) { return entry.second.editor->Is_dragging(); });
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

    void Document::Restore_deleted_modules(dCircuit::ModuleId module_id) {
        std::vector<dCircuit::ModuleId> waiting = {module_id}; // A module that comes back can need more of them
        while (!waiting.empty() && !this->deleted_modules.empty()) {
            const dCircuit::Module& module = this->project.modules.at(waiting.back());
            waiting.pop_back();
            for (const auto& [id, component] : module.components) {
                const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings);
                const auto deleted = settings == nullptr ? this->deleted_modules.end() : this->deleted_modules.find(settings->module_id);
                if (deleted == this->deleted_modules.end()) {
                    continue;
                }
                deleted->second.name = this->Get_unique_name(deleted->second.name);
                waiting.push_back(deleted->first);
                this->project.modules.insert(this->deleted_modules.extract(deleted));
                this->own_edits++;
                this->Find_problems(waiting.back());
            }
        }
    }

    void Document::Update() {
        bool has_changed = false;
        for (auto& [id, open_editor] : this->editors) {
            const std::uint64_t new_revision = open_editor.editor->Get_revision();
            if (new_revision == open_editor.seen_revision || open_editor.editor->Is_dragging()) {
                continue; // Dragging something only changes this one module, and never creates a problem
            }
            open_editor.seen_revision = new_revision;
            has_changed = true;
            this->Restore_deleted_modules(id);
            this->Find_problems(id);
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
            if (circuit::Contains_module(this->project, id, module_id)) { // Not only direct instances, because modules could contain each other in a circle
                this->Find_problems_inside(module);
            }
        }
        this->Collect_problems();
    }

    void Document::Find_problems_inside(const dCircuit::Module& module) {
        std::vector<dCircuit::Problem> found = circuit::Find_hints(this->project, module); // First, because there can be a lot of inputs that are not connected
        const std::vector<dCircuit::Problem> problems_inside = circuit::Find_problems(this->project, module);
        found.insert(found.end(), problems_inside.begin(), problems_inside.end());
        this->module_problems[module.id] = std::move(found);

        auto& module_memories = this->memories[module.id];
        module_memories.clear();
        for (const auto& [id, component] : module.components) {
            const auto* settings = std::get_if<dCircuit::MemorySettings>(&component.settings);
            if (settings != nullptr && !settings->file_path.empty() && circuit::Check_settings(component).empty()) {
                module_memories[id] = *settings;
            }
        }
    }

    // The same messages as in the compiler
    std::vector<dCircuit::Problem> Document::Find_file_problems() const {
        std::vector<dCircuit::Problem> found;
        for (const auto& [module_id, module_memories] : this->memories) {
            for (const auto& [id, settings] : module_memories) {
                const std::string error = sim::Check_memory_file(this->folder / util::Text_to_path(settings.file_path), settings.address_bits, settings.data_bits);
                if (!error.empty()) {
                    found.push_back(dCircuit::Problem{dCircuit::ProblemLevel::CRITICAL, error, module_id, id});
                }
            }
        }
        return found;
    }

    void Document::Check_memory_files() {
        const std::vector<dCircuit::Problem> found = this->Find_file_problems();
        const bool is_same = std::equal(found.begin(), found.end(), this->file_problems.begin(), this->file_problems.end(), [](const auto& left, const auto& right) {
            return left.module_id == right.module_id && left.component == right.component && left.message == right.message;
        });
        if (!is_same) {
            this->Collect_problems();
            this->revision++;
        }
    }

    void Document::Collect_problems() {
        std::vector<const dCircuit::Module*> sorted_modules;
        for (const auto& [id, module] : this->project.modules) {
            sorted_modules.push_back(&module);
        }
        std::sort(sorted_modules.begin(), sorted_modules.end(), [](const auto* left, const auto* right) {
            return std::tie(left->name, left->id) < std::tie(right->name, right->id);
        });

        this->unused_modules = circuit::Find_unused_modules(this->project);
        this->file_problems = this->Find_file_problems();
        std::vector<dCircuit::Problem> all = this->file_problems;
        for (const dCircuit::Module* module : sorted_modules) {
            const std::vector<dCircuit::Problem> hints = circuit::Find_usage_hints(this->project, *module, this->unused_modules);
            all.insert(all.end(), hints.begin(), hints.end());
            const bool is_unused = this->unused_modules.contains(module->id);
            for (const dCircuit::Problem& problem : this->module_problems[module->id]) {
                if (!is_unused || problem.level != dCircuit::ProblemLevel::INFO) { // One tip is enough for a module nobody uses
                    all.push_back(problem);
                }
            }
        }
        this->problems = circuit::Merge_problems(all, {});
    }

    ModuleEditor& Document::Get_editor(dCircuit::ModuleId module_id) {
        OpenEditor& open_editor = this->editors[module_id];
        if (!open_editor.editor) {
            open_editor.editor = std::make_unique<ModuleEditor>(this->project, module_id);
            open_editor.seen_revision = open_editor.editor->Get_revision();
        }
        return *open_editor.editor;
    }

    std::string Document::Get_unique_name(const std::string& name) const {
        const auto is_used = [this](const std::string& other_name) {
            return std::any_of(this->project.modules.begin(), this->project.modules.end(), [&other_name](const auto& entry) {
                return entry.second.name == other_name;
            });
        };
        std::string unique_name = name;
        for (int number = 2; is_used(unique_name); number++) {
            unique_name = name + " " + std::to_string(number);
        }
        return unique_name;
    }

    dCircuit::ModuleId Document::Add_module(const std::string& name) {
        const dCircuit::ModuleId id = circuit::Add_module(this->project, this->Get_unique_name(name)).id;
        this->Find_problems(id);
        this->own_edits++;
        this->revision++;
        return id;
    }

    std::string Document::Make_module(dCircuit::ModuleId module_id, const std::string& name) {
        ModuleEditor& module_editor = this->Get_editor(module_id);
        module_editor.Cancel();
        ExtractedModule extracted = Extract_module(this->project, module_editor.Get_module(), module_editor.Get_selected_with_contents());
        if (!extracted.error.empty()) {
            return extracted.error;
        }
        const dCircuit::ModuleId new_id = this->Add_module(name);
        dCircuit::Module& new_module = this->project.modules.at(new_id);
        new_module.components = std::move(extracted.content.components);
        new_module.wires = std::move(extracted.content.wires);
        new_module.next_id = extracted.content.next_id;
        module_editor.Insert_extracted_module(extracted, new_id);
        this->Find_problems(new_id);
        return "";
    }

    void Document::Delete_module(dCircuit::ModuleId module_id) {
        if (module_id == this->project.main_module || !this->project.modules.contains(module_id)) {
            throw std::invalid_argument("This module can not be deleted");
        }
        for (const circuit::ModuleUser& user : circuit::Find_users(this->project, module_id)) {
            this->Get_editor(user.module_id).Delete_instances(module_id);
        }
        if (const auto open_editor = this->editors.find(module_id); open_editor != this->editors.end()) {
            open_editor->second.editor->Cancel();
            this->own_edits += open_editor->second.editor->Get_edit_count(); // So the sum of all edits never gets smaller
            this->editors.erase(open_editor);
        }
        this->deleted_modules.insert_or_assign(module_id, std::move(this->project.modules.at(module_id)));
        this->project.modules.erase(module_id);
        this->module_problems.erase(module_id);
        this->memories.erase(module_id);
        this->Collect_problems();
        this->own_edits++;
        this->revision++;
    }
}
