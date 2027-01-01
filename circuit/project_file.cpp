#include "project_file.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../utilities/file_handler.hpp"
#include "../utilities/text.hpp"
#include "editing.hpp"
#include "module_folders.hpp"
#include "module_json.hpp"
#include "sorting.hpp"

using dCircuit::ComponentType;
using Json = nlohmann::ordered_json;

// "Library-private" functions
namespace {
    std::string Read_text(const std::filesystem::path& path) {
        const std::optional<std::string> text = util::Try_read_file(path);
        if (!text) {
            throw std::runtime_error("The file does not exist or can not be opened"); // Load_project adds the path
        }
        return *text;
    }

    // Only a name inside of the modules folder, not a path to somewhere else
    void Check_file_name(const std::string& file_name) {
        if (file_name.empty() || file_name.find_first_of("/\\:") != std::string::npos || !file_name.ends_with(".json")) {
            throw std::runtime_error("Invalid name of a module file: " + file_name);
        }
    }

    // Converts the module name to a file name which works on Windows and on Linux
    std::string Create_file_name(const dCircuit::Module& module, std::set<std::string>& used_names) {
        const std::string allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_ ";
        std::string name = module.name.substr(0, 60);
        for (char& c : name) {
            if (allowed.find(c) == std::string::npos) {
                c = '_';
            }
        }

        // Windows does not see a difference between "ALU" and "alu", and does not allow a few names
        static const std::set<std::string> forbidden = {
            "", "con", "prn", "aux", "nul",
            "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
            "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"
        };
        if (forbidden.contains(util::To_lower(name)) || used_names.contains(util::To_lower(name))) {
            name += std::format("_{:016x}", module.id);
        }
        used_names.insert(util::To_lower(name));
        return name + ".json";
    }



    // Which module files did the last save create?
    std::vector<std::string> Read_old_file_names(const std::filesystem::path& project_path) {
        if (!std::filesystem::exists(project_path)) {
            return {};
        }
        try {
            std::vector<std::string> file_names;
            Json::parse(Read_text(project_path)).at("module_files").get_to(file_names);
            std::for_each(file_names.begin(), file_names.end(), Check_file_name);
            return file_names;
        } catch (const std::exception&) {
            return {}; // The old file is broken. Then we just do not clean up.
        }
    }

    // Removes the files of modules which were renamed or deleted, but only files we created ourselves
    void Remove_old_files(const std::filesystem::path& modules_folder, const std::vector<std::string>& old_files, const std::map<std::string, std::string>& new_files) {
        for (const std::string& old_file : old_files) {
            if (new_files.contains(old_file)) {
                continue;
            }
            std::error_code ignored;
            const bool is_same_file = std::any_of(new_files.begin(), new_files.end(), [&](const auto& new_file) { // "ALU.json" and "alu.json" on Windows
                return std::filesystem::equivalent(modules_folder / old_file, modules_folder / new_file.first, ignored);
            });
            if (!is_same_file) {
                std::filesystem::remove(modules_folder / old_file, ignored);
            }
        }
    }

    // Changes a project from an older version of this program, so it works with the current rules
    void Upgrade_project(dCircuit::Project& project, int version) {
        if (version >= 2) {
            return;
        }
        const std::uint32_t old_clock_pin = 3;
        for (auto& [module_id, module] : project.modules) {
            for (auto& [id, component] : module.components) {
                if (component.type == ComponentType::RAM) {
                    std::erase_if(module.wires, [&](const auto& entry) { return entry.second.to == circuit::Input_pin(component.id, old_clock_pin); });
                } else if (component.type == ComponentType::BUTTON) {
                    component.settings = dCircuit::InteractionSettings{1};
                } else if (module_id == project.main_module && dCircuit::Is_module_pin(component.type)) {
                    // In the main module, these worked exactly like a switch and a lamp
                    const int bit_width = std::get<dCircuit::PortSettings>(component.settings).bit_width;
                    const ComponentType output_type = bit_width == 1 ? ComponentType::LAMP : ComponentType::NUMBER_DISPLAY;
                    component.type = component.type == ComponentType::MODULE_INPUT ? ComponentType::SWITCH : output_type;
                    component.settings = dCircuit::InteractionSettings{bit_width};
                }
            }
        }
    }
}


namespace circuit {

    void Save_project(const dCircuit::Project& project, const std::filesystem::path& folder) {
        // Convert everything first. If something goes wrong here, no file was touched yet.
        std::set<std::string> used_names;
        std::map<std::string, std::string> module_files; // File name -> content
        for (const dCircuit::Module* module : Sort_by_id(project.modules)) { // Sorted, so two modules with the same name always get the same files
            const std::string file_name = Create_file_name(*module, used_names);
            module_files[file_name] = Module_to_text(*module);
        }
        Json project_json;
        project_json["format_version"] = FORMAT_VERSION;
        project_json["name"] = project.name;
        project_json["main_module"] = Module_id_to_text(project.main_module);
        project_json["advanced_mode"] = project.advanced_mode;
        project_json["module_files"] = Json::array();
        for (const auto& [file_name, text] : module_files) {
            project_json["module_files"].push_back(file_name);
        }
        if (const std::vector<dCircuit::ModuleFolder> folders = Clean_folders(project); !folders.empty()) {
            Json& folders_json = project_json["module_folders"] = Json::array();
            for (const dCircuit::ModuleFolder& module_folder : folders) {
                Json modules_json = Json::array();
                for (const dCircuit::ModuleId id : module_folder.modules) {
                    modules_json.push_back(Module_id_to_text(id));
                }
                folders_json.push_back(Json{{"name", module_folder.name}, {"modules", modules_json}});
            }
        }
        const std::string project_text = project_json.dump(4) + "\n";

        const std::filesystem::path project_path = folder / "project.json";
        const std::vector<std::string> old_files = Read_old_file_names(project_path);

        std::filesystem::create_directories(folder / "modules");
        for (const auto& [file_name, text] : module_files) {
            util::Write_file(folder / "modules" / file_name, text);
        }
        util::Write_file(project_path, project_text);

        Remove_old_files(folder / "modules", old_files, module_files);
    }

    dCircuit::Project Load_project(const std::filesystem::path& folder) {
        std::filesystem::path current_path = folder / "project.json"; // For the error message
        try {
            const Json json = Json::parse(Read_text(current_path));
            const int version = Check_version(json);
            dCircuit::Project project;
            json.at("name").get_to(project.name);
            project.main_module = Text_to_module_id(json.at("main_module").get<std::string>());
            project.advanced_mode = json.value("advanced_mode", true); // Older projects were made with everything

            for (const std::string file_name : json.at("module_files")) {
                Check_file_name(file_name);
                current_path = folder / "modules" / file_name;
                const dCircuit::Module module = Text_to_module(Read_text(current_path));
                if (!project.modules.emplace(module.id, module).second) {
                    throw std::runtime_error("There are two modules with the same id");
                }
            }

            current_path = folder / "project.json";
            if (!project.modules.contains(project.main_module)) {
                throw std::runtime_error("The main module does not exist");
            }
            if (json.contains("module_folders")) {
                for (const Json& folder_json : json.at("module_folders")) {
                    dCircuit::ModuleFolder module_folder;
                    folder_json.at("name").get_to(module_folder.name);
                    for (const Json& id : folder_json.at("modules")) {
                        module_folder.modules.push_back(Text_to_module_id(id.get<std::string>()));
                    }
                    project.module_folders.push_back(std::move(module_folder));
                }
                project.module_folders = Clean_folders(project);
            }
            Upgrade_project(project, version);
            return project;
        } catch (const std::exception& e) {
            throw std::runtime_error("Failed to load " + util::Path_to_text(current_path) + ": " + e.what());
        }
    }
}
