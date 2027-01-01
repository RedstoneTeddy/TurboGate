#include "module_folders.hpp"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace circuit {

    std::vector<dCircuit::ModuleFolder> Clean_folders(const dCircuit::Project& project) {
        std::vector<dCircuit::ModuleFolder> folders = project.module_folders;
        std::unordered_set<dCircuit::ModuleId> seen;
        for (dCircuit::ModuleFolder& folder : folders) {
            std::erase_if(folder.modules, [&](dCircuit::ModuleId id) { return !project.modules.contains(id) || !seen.insert(id).second; });
        }
        return folders;
    }

    std::optional<std::size_t> Find_folder(const std::vector<dCircuit::ModuleFolder>& folders, dCircuit::ModuleId module_id) {
        for (std::size_t i = 0; i < folders.size(); i++) {
            if (std::find(folders[i].modules.begin(), folders[i].modules.end(), module_id) != folders[i].modules.end()) {
                return i;
            }
        }
        return std::nullopt;
    }

    void Move_to_folder(std::vector<dCircuit::ModuleFolder>& folders, dCircuit::ModuleId module_id, std::optional<std::size_t> folder) {
        if (Find_folder(folders, module_id) == folder) {
            return; // Already there, so it keeps its place
        }
        for (dCircuit::ModuleFolder& other : folders) {
            std::erase(other.modules, module_id);
        }
        if (folder && *folder < folders.size()) {
            folders[*folder].modules.push_back(module_id);
        }
    }

    bool Move_in_folder(std::vector<dCircuit::ModuleFolder>& folders, dCircuit::ModuleId module_id, int step) {
        const auto folder = Find_folder(folders, module_id);
        if (!folder) {
            return false;
        }
        std::vector<dCircuit::ModuleId>& modules = folders[*folder].modules;
        const auto index = std::find(modules.begin(), modules.end(), module_id) - modules.begin();
        const auto other = index + step;
        if (other < 0 || other >= std::ssize(modules)) {
            return false;
        }
        std::swap(modules[static_cast<std::size_t>(index)], modules[static_cast<std::size_t>(other)]);
        return true;
    }

    bool Move_folder(std::vector<dCircuit::ModuleFolder>& folders, std::size_t folder, int step) {
        const auto other = static_cast<std::ptrdiff_t>(folder) + step;
        if (folder >= folders.size() || other < 0 || other >= std::ssize(folders)) {
            return false;
        }
        std::swap(folders[folder], folders[static_cast<std::size_t>(other)]);
        return true;
    }
}
