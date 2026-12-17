#include "instances.hpp"

#include <algorithm>
#include <tuple>
#include <vector>

namespace circuit {

    std::unordered_map<dCircuit::ComponentId, int> Get_instance_numbers(const dCircuit::Module& module) {
        std::unordered_map<dCircuit::ModuleId, std::vector<dCircuit::ComponentId>> instances;
        for (const auto& [id, component] : module.components) {
            if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings)) {
                instances[settings->module_id].push_back(id);
            }
        }

        std::unordered_map<dCircuit::ComponentId, int> numbers;
        for (auto& [module_id, ids] : instances) {
            if (ids.size() > 1) {
                std::sort(ids.begin(), ids.end()); // The ids are never reused, so this is the order in which they were placed
                for (std::size_t i = 0; i < ids.size(); i++) {
                    numbers[ids[i]] = static_cast<int>(i) + 1;
                }
            }
        }
        return numbers;
    }

    std::string Get_instance_title(const dCircuit::Project& project, const dCircuit::Component& component, int number) {
        const auto module = project.modules.find(std::get<dCircuit::ModuleSettings>(component.settings).module_id);
        std::string title = module == project.modules.end() ? "Missing module" : module->second.name;
        if (!component.label.empty()) {
            title = component.label + " (" + title + ")";
        }
        return number == 0 ? title : title + " #" + std::to_string(number);
    }

    std::string Get_instance_title(const dCircuit::Project& project, const dCircuit::Module& module, dCircuit::ComponentId id) {
        const std::unordered_map<dCircuit::ComponentId, int> numbers = Get_instance_numbers(module);
        const auto number = numbers.find(id);
        return Get_instance_title(project, module.components.at(id), number == numbers.end() ? 0 : number->second);
    }

    std::vector<ModuleUser> Find_users(const dCircuit::Project& project, dCircuit::ModuleId module_id) {
        std::vector<ModuleUser> users;
        for (const auto& [id, module] : project.modules) {
            const auto count = std::count_if(module.components.begin(), module.components.end(), [module_id](const auto& entry) {
                return dCircuit::Is_instance_of(entry.second, module_id);
            });
            if (count > 0) {
                users.push_back(ModuleUser{id, static_cast<int>(count)});
            }
        }
        std::sort(users.begin(), users.end(), [&project](const ModuleUser& left, const ModuleUser& right) {
            return std::tie(project.modules.at(left.module_id).name, left.module_id) < std::tie(project.modules.at(right.module_id).name, right.module_id);
        });
        return users;
    }
}
