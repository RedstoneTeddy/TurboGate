#include "instances.hpp"

#include <algorithm>
#include <limits>
#include <tuple>
#include <unordered_set>
#include <vector>

// "Library-private" functions
namespace {
    const std::uint64_t MAX_COPIES = std::numeric_limits<std::uint64_t>::max();

    std::uint64_t Add_copies(std::uint64_t left, std::uint64_t right) {
        return left > MAX_COPIES - right ? MAX_COPIES : left + right;
    }

    std::uint64_t Multiply_copies(std::uint64_t left, std::uint64_t right) {
        return right != 0 && left > MAX_COPIES / right ? MAX_COPIES : left * right;
    }

    // Remembers what it has counted, because the same module is asked for again and again
    class CopyCounter {
    public:
        explicit CopyCounter(const dCircuit::Project& project) : project(project) {}

        std::uint64_t Count(dCircuit::ModuleId module_id) {
            if (module_id == this->project.main_module) {
                return 1;
            }
            if (const auto found = this->counted.find(module_id); found != this->counted.end()) {
                return found->second;
            }
            if (!this->counting.insert(module_id).second) {
                return 0; // A module inside of itself. The validation reports it, here it just must not hang.
            }
            std::uint64_t copies = 0;
            for (const circuit::ModuleUser& user : circuit::Find_users(this->project, module_id)) {
                copies = Add_copies(copies, Multiply_copies(this->Count(user.module_id), static_cast<std::uint64_t>(user.instance_count)));
            }
            this->counting.erase(module_id);
            this->counted[module_id] = copies;
            return copies;
        }

    private:
        const dCircuit::Project& project;
        std::unordered_map<dCircuit::ModuleId, std::uint64_t> counted;
        std::unordered_set<dCircuit::ModuleId> counting; // Right now, to find loops
    };
}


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

    std::uint64_t Count_copies(const dCircuit::Project& project, dCircuit::ModuleId module_id) {
        return CopyCounter(project).Count(module_id);
    }

    std::vector<ModuleUse> Find_uses(const dCircuit::Project& project, dCircuit::ModuleId module_id) {
        CopyCounter counter(project);
        std::vector<ModuleUse> uses;
        for (const ModuleUser& user : Find_users(project, module_id)) {
            const dCircuit::Module& module = project.modules.at(user.module_id);
            const std::unordered_map<dCircuit::ComponentId, int> numbers = Get_instance_numbers(module);
            const std::uint64_t copies = counter.Count(user.module_id);
            std::vector<std::pair<int, ModuleUse>> in_module;
            for (const auto& [id, component] : module.components) {
                if (dCircuit::Is_instance_of(component, module_id)) {
                    const auto number = numbers.find(id);
                    const int shown_number = number == numbers.end() ? 0 : number->second;
                    in_module.emplace_back(shown_number, ModuleUse{user.module_id, id, Get_instance_title(project, component, shown_number), copies});
                }
            }
            std::sort(in_module.begin(), in_module.end(), [](const auto& left, const auto& right) {
                return std::tie(left.first, left.second.component) < std::tie(right.first, right.second.component);
            });
            for (auto& [number, use] : in_module) {
                uses.push_back(std::move(use));
            }
        }
        return uses;
    }

    std::vector<dCircuit::ModuleId> Find_all_users(const dCircuit::Project& project, dCircuit::ModuleId module_id) {
        std::unordered_set<dCircuit::ModuleId> found;
        std::vector<dCircuit::ModuleId> next = {module_id};
        while (!next.empty()) {
            const dCircuit::ModuleId inner = next.back();
            next.pop_back();
            for (const ModuleUser& user : Find_users(project, inner)) {
                if (user.module_id != module_id && found.insert(user.module_id).second) {
                    next.push_back(user.module_id);
                }
            }
        }
        std::vector<dCircuit::ModuleId> users(found.begin(), found.end());
        std::sort(users.begin(), users.end(), [&project](dCircuit::ModuleId left, dCircuit::ModuleId right) {
            return std::tie(project.modules.at(left).name, left) < std::tie(project.modules.at(right).name, right);
        });
        return users;
    }
}
