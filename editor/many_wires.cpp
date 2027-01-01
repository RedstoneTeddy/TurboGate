#include "many_wires.hpp"

#include <algorithm>
#include <tuple>

#include "../circuit/pins.hpp"
#include "../circuit/sorting.hpp"
#include "../circuit/validation.hpp"

using dCircuit::ComponentType;
using dCircuit::PinInfo;
using dCircuit::PinRef;

// "Library-private" functions
namespace {
    bool Takes_any_width(ComponentType type) { // It gets the width of the cable when it is connected, see Get_meter_width
        return type == ComponentType::METER || type == ComponentType::NULL_OUTPUT || type == ComponentType::CABLE_NODE || type == ComponentType::UNDERGROUND_IN;
    }

    // The same pin of every selected component that has it, from top to bottom and then from left to right
    std::vector<PinInfo> Get_column(const dCircuit::Project& project, const dCircuit::Module& module, const PinRef& pin,
                                    const std::unordered_set<dCircuit::ComponentId>& selected) {
        std::vector<PinInfo> column;
        for (const dCircuit::Component* component : circuit::Sort_by_id(module.components)) {
            if (!selected.contains(component->id) || !circuit::Check_settings(*component).empty()) {
                continue;
            }
            for (const PinInfo& other : circuit::Get_pins(project, *component)) {
                if (other.ref.direction == pin.direction && other.ref.pin == pin.pin) {
                    column.push_back(other);
                }
            }
        }
        std::stable_sort(column.begin(), column.end(), [](const PinInfo& left, const PinInfo& right) {
            return std::tie(left.pos.y, left.pos.x) < std::tie(right.pos.y, right.pos.x);
        });
        return column;
    }

    // This pin and the ones after it on the same side of the component
    std::vector<PinInfo> Get_row(const dCircuit::Project& project, const dCircuit::Module& module, const PinRef& pin) {
        const auto component = module.components.find(pin.component);
        if (component == module.components.end() || !circuit::Check_settings(component->second).empty()) {
            return {};
        }
        std::vector<PinInfo> row;
        for (const PinInfo& other : circuit::Get_pins(project, component->second)) {
            if (other.ref.direction == pin.direction && (other.ref == pin || !row.empty())) {
                row.push_back(other);
            }
        }
        return row;
    }
}


namespace editor {

    WirePlan Plan_many_wires(const dCircuit::Project& project, const dCircuit::Module& module, const PinRef& start, const PinRef& end,
                             const std::unordered_set<dCircuit::ComponentId>& selected) {
        const bool has_many = selected.size() > 1;
        const bool start_is_column = has_many && selected.contains(start.component) && !selected.contains(end.component);
        const bool end_is_column = has_many && selected.contains(end.component) && !selected.contains(start.component);
        std::vector<PinInfo> starts = start_is_column ? Get_column(project, module, start, selected) : Get_row(project, module, start);
        std::vector<PinInfo> ends = end_is_column ? Get_column(project, module, end, selected) : Get_row(project, module, end);
        // The drawn wire is always the first one, so a column starts at the component the user has used, like a row
        const auto start_at = [](std::vector<PinInfo>& list, const PinRef& pin) {
            const auto found = std::find_if(list.begin(), list.end(), [&pin](const PinInfo& other) { return other.ref == pin; });
            list.erase(list.begin(), found == list.end() ? list.end() : found);
        };
        start_at(starts, start);
        start_at(ends, end);

        WirePlan plan;
        const std::size_t count = std::min(starts.size(), ends.size());
        for (std::size_t i = 0; i < count; i++) {
            const bool starts_at_input = starts[i].ref.direction == dCircuit::PinDirection::INPUT;
            const PinInfo& from = starts_at_input ? ends[i] : starts[i];
            const PinInfo& to = starts_at_input ? starts[i] : ends[i];
            const bool fits = from.ref.direction == dCircuit::PinDirection::OUTPUT && to.ref.direction == dCircuit::PinDirection::INPUT
                && (from.bit_width == to.bit_width || Takes_any_width(module.components.at(to.ref.component).type));
            if (fits) {
                plan.wires.emplace_back(from.ref, to.ref);
                plan.lines.emplace_back(from.pos, to.pos);
            } else {
                plan.skipped++;
            }
        }
        return plan;
    }
}
