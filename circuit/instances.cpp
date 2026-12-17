#include "instances.hpp"

#include <algorithm>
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
}
