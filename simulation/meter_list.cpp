#include "meter_list.hpp"

#include <algorithm>
#include <string>
#include <tuple>
#include <unordered_map>

#include "../circuit/instances.hpp"

using dCircuit::Component;

// "Library-private" functions
namespace {
    // The meters of one module, from top to bottom
    std::vector<const Component*> Get_sorted_meters(const dCircuit::Module& module) {
        std::vector<const Component*> meters;
        for (const auto& [id, component] : module.components) {
            if (component.type == dCircuit::ComponentType::METER) {
                meters.push_back(&component);
            }
        }
        std::sort(meters.begin(), meters.end(), [](const Component* left, const Component* right) {
            return std::tie(left->pos.y, left->pos.x, left->id) < std::tie(right->pos.y, right->pos.x, right->id);
        });
        return meters;
    }

    std::string Get_meter_name(const dCircuit::Module& module, const Component& meter) {
        if (!meter.label.empty()) {
            return meter.label;
        }
        for (const auto& [id, wire] : module.wires) { // Maybe at least the cable has a name
            if (wire.to.component == meter.id && !wire.label.empty()) {
                return wire.label;
            }
        }
        return "Meter";
    }

    /**
     * @brief Finds out where an instance is: "Adder #2 > Full Adder #1 > ". Remembers all results, because many meters are in the same place.
     */
    class PlaceNames {
    public:
        PlaceNames(const dCircuit::Project& project, const std::vector<sim::ModuleInstance>& instances) : project(project), instances(instances) {}

        const std::string& Get(sim::InstanceIndex index) {
            if (const auto known = this->places.find(index); known != this->places.end()) {
                return known->second;
            }
            if (index == sim::MAIN_INSTANCE) {
                return this->places[index]; // Empty
            }
            const sim::ModuleInstance& instance = this->instances[index];
            const dCircuit::Module& parent = this->project.modules.at(this->instances[instance.parent].module_id);
            const std::string place = this->Get(instance.parent) + this->Get_title(parent, instance.component) + " > ";
            return this->places[index] = place;
        }

    private:
        std::string Get_title(const dCircuit::Module& parent, dCircuit::ComponentId id) {
            auto numbers = this->instance_numbers.find(parent.id);
            if (numbers == this->instance_numbers.end()) {
                numbers = this->instance_numbers.emplace(parent.id, circuit::Get_instance_numbers(parent)).first;
            }
            const auto number = numbers->second.find(id);
            return circuit::Get_instance_title(this->project, parent.components.at(id), number == numbers->second.end() ? 0 : number->second);
        }

        const dCircuit::Project& project;
        const std::vector<sim::ModuleInstance>& instances;
        std::unordered_map<sim::InstanceIndex, std::string> places;
        std::unordered_map<dCircuit::ModuleId, std::unordered_map<dCircuit::ComponentId, int>> instance_numbers; // Of all modules that were needed so far
    };
}


namespace sim {

    std::vector<MeterInfo> Find_meters(const dCircuit::Project& project, const std::vector<ModuleInstance>& instances) {
        struct ModuleMeter {
            const Component* component = nullptr;
            std::string name;
        };
        std::unordered_map<dCircuit::ModuleId, std::vector<ModuleMeter>> module_meters; // A module can have thousands of instances, so look only once
        for (const auto& [id, module] : project.modules) {
            for (const Component* meter : Get_sorted_meters(module)) {
                module_meters[id].push_back(ModuleMeter{meter, Get_meter_name(module, *meter)});
            }
        }

        std::vector<MeterInfo> meters;
        PlaceNames places(project, instances);
        for (InstanceIndex i = 0; i < instances.size(); i++) {
            const auto found = module_meters.find(instances[i].module_id);
            if (found == module_meters.end()) {
                continue; // No meters in this module
            }
            for (const ModuleMeter& meter : found->second) {
                const int bit_width = std::get<dCircuit::InteractionSettings>(meter.component->settings).bit_width;
                meters.push_back(MeterInfo{instances[i].nodes.at(meter.component->id), bit_width, meter.name, places.Get(i)});
            }
        }
        return meters;
    }
}
