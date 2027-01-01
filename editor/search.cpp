#include "search.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <unordered_map>
#include <utility>

#include "../circuit/instances.hpp"
#include "../circuit/sorting.hpp"
#include "../utilities/text.hpp"

using dCircuit::Component;
using dCircuit::Module;
using dCircuit::Project;
using editor::SearchResult;

// "Library-private" functions
namespace {
    std::string Get_type_text(dCircuit::ComponentType type) { // "NUMBER DISPLAY"
        std::string text(dCircuit::component_type_names[std::to_underlying(type)]);
        std::replace(text.begin(), text.end(), '_', ' ');
        return text;
    }

    // "lower_text" is already in lower case, so it is not converted again for every component
    void Find_in_module(const Project& project, const Module& module, const std::string& lower_text, std::vector<SearchResult>& results) {
        const auto fits = [&lower_text](const std::string& name) { return util::To_lower(name).contains(lower_text); };
        if (fits(module.name)) {
            results.push_back(SearchResult{module.id, {}, module.name, std::nullopt});
        }

        const std::unordered_map<dCircuit::ComponentId, int> numbers = circuit::Get_instance_numbers(module);
        std::vector<SearchResult> only_types; // The name does not fit, but the type does
        for (const Component* component : circuit::Sort_by_id(module.components)) {
            std::string name = component->label;
            if (component->type == dCircuit::ComponentType::MODULE) {
                const auto number = numbers.find(component->id);
                name = circuit::Get_instance_title(project, *component, number == numbers.end() ? 0 : number->second);
            }
            std::replace(name.begin(), name.end(), '\n', ' '); // Comments can have several lines
            const bool has_name = fits(name);
            if (has_name || fits(Get_type_text(component->type))) {
                (has_name ? results : only_types).push_back(SearchResult{module.id, {{component->id}, {}}, name, component->type});
            }
        }

        std::map<dCircuit::PinRef, SearchResult> cables; // All wires from the same output are one cable
        for (const auto& [id, wire] : module.wires) {
            if (!wire.label.empty() && fits(wire.label)) {
                SearchResult& cable = cables.try_emplace(wire.from, SearchResult{module.id, {}, wire.label, std::nullopt}).first->second;
                cable.items.wires.insert(id);
            }
        }
        for (const auto& [output, cable] : cables) {
            results.push_back(cable);
        }
        std::move(only_types.begin(), only_types.end(), std::back_inserter(results));
    }
}


namespace editor {

    std::vector<SearchResult> Find_in_project(const Project& project, const std::string& text, dCircuit::ModuleId first_module) {
        std::vector<SearchResult> results;
        if (text.find_first_not_of(' ') == std::string::npos) {
            return results;
        }
        const std::string lower_text = util::To_lower(text);
        std::vector<const Module*> modules = circuit::Sort_by_name(project.modules);
        std::stable_partition(modules.begin(), modules.end(), [first_module](const Module* module) { return module->id == first_module; });
        for (const Module* module : modules) {
            Find_in_module(project, *module, lower_text, results);
            if (results.size() >= MAX_SEARCH_RESULTS) {
                results.resize(MAX_SEARCH_RESULTS);
                break;
            }
        }
        return results;
    }
}
