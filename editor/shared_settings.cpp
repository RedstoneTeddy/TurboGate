#include "shared_settings.hpp"

#include <algorithm>
#include <array>
#include <utility>

using dCircuit::Component;
using dCircuit::ComponentType;
using editor::SharedSetting;

// "Library-private" functions
namespace {
    // This needs (!) to line up with editor::SharedSetting
    constexpr std::array<const char*, std::to_underlying(SharedSetting::COUNT)> setting_names = {
        "Bit width", "Inputs", "Delay (ticks)", "Half period", "Value", "Start at 0"
    };

    bool Has_input_wire(const dCircuit::Module& module, dCircuit::ComponentId id) {
        return std::any_of(module.wires.begin(), module.wires.end(), [id](const auto& entry) { return entry.second.to.component == id; });
    }

    // The place of the setting in this component, or nullptr if it does not have it (or the user can not change it)
    int* Find_int(Component& component, SharedSetting setting, bool has_input_wire) {
        if (auto* gate = std::get_if<dCircuit::GateSettings>(&component.settings)) {
            const bool has_inputs = component.type != ComponentType::NOT && component.type != ComponentType::BUFFER;
            switch (setting) {
                case SharedSetting::BIT_WIDTH: return &gate->bit_width;
                case SharedSetting::INPUT_COUNT: return has_inputs ? &gate->input_count : nullptr;
                case SharedSetting::DELAY: return component.type == ComponentType::BUFFER ? &gate->delay : nullptr;
                default: return nullptr;
            }
        }
        if (setting != SharedSetting::BIT_WIDTH) {
            return nullptr;
        }
        if (auto* constant = std::get_if<dCircuit::ConstantSettings>(&component.settings)) {
            return &constant->bit_width;
        }
        if (auto* port = std::get_if<dCircuit::PortSettings>(&component.settings)) {
            return &port->bit_width;
        }
        if (auto* interaction = std::get_if<dCircuit::InteractionSettings>(&component.settings)) {
            // Like the properties of one component: some of them always take their width from somewhere else
            const bool is_fixed = component.type == ComponentType::BUTTON || component.type == ComponentType::UNDERGROUND_OUT || interaction->is_color
                || (dCircuit::Takes_cable_width(component.type) && has_input_wire);
            return is_fixed ? nullptr : &interaction->bit_width;
        }
        return nullptr;
    }

    std::uint64_t* Find_uint64(Component& component, SharedSetting setting) {
        if (auto* clock = std::get_if<dCircuit::ClockSettings>(&component.settings); clock != nullptr && setting == SharedSetting::HALF_PERIOD) {
            return &clock->half_period;
        }
        if (auto* constant = std::get_if<dCircuit::ConstantSettings>(&component.settings); constant != nullptr && setting == SharedSetting::VALUE) {
            return &constant->value;
        }
        return nullptr;
    }

    bool* Find_bool(Component& component, SharedSetting setting) {
        if (auto* constant = std::get_if<dCircuit::ConstantSettings>(&component.settings); constant != nullptr && setting == SharedSetting::STARTS_AT_ZERO) {
            return &constant->starts_at_zero;
        }
        return nullptr;
    }

    std::optional<std::uint64_t> Read(Component component, SharedSetting setting, bool has_input_wire) { // A copy, so the pointers can point into it
        if (const int* number = Find_int(component, setting, has_input_wire)) {
            return static_cast<std::uint64_t>(std::max(*number, 0));
        }
        if (const std::uint64_t* number = Find_uint64(component, setting)) {
            return *number;
        }
        if (const bool* flag = Find_bool(component, setting)) {
            return *flag ? 1 : 0;
        }
        return std::nullopt;
    }

    bool Write(Component& component, SharedSetting setting, std::uint64_t value, bool has_input_wire) {
        if (int* number = Find_int(component, setting, has_input_wire)) {
            *number = static_cast<int>(std::min<std::uint64_t>(value, 1'000'000'000)); // The check of the settings says what is too big
            return true;
        }
        if (std::uint64_t* number = Find_uint64(component, setting)) {
            *number = value;
            return true;
        }
        if (bool* flag = Find_bool(component, setting)) {
            *flag = value != 0;
            return true;
        }
        return false;
    }
}


namespace editor {

    const char* Get_setting_name(SharedSetting setting) {
        return setting_names[std::to_underlying(setting)];
    }

    std::vector<SharedSetting> Get_shared_settings(const dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids) {
        std::vector<SharedSetting> settings;
        if (ids.size() < 2) {
            return settings;
        }
        for (int i = 0; i < std::to_underlying(SharedSetting::COUNT); i++) {
            const auto setting = static_cast<SharedSetting>(i);
            const bool all_have_it = std::all_of(ids.begin(), ids.end(), [&](dCircuit::ComponentId id) {
                const auto found = module.components.find(id);
                return found != module.components.end() && Read(found->second, setting, Has_input_wire(module, id)).has_value();
            });
            if (all_have_it) {
                settings.push_back(setting);
            }
        }
        return settings;
    }

    std::optional<std::uint64_t> Get_shared_value(const dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids, SharedSetting setting) {
        std::optional<std::uint64_t> shared;
        for (const dCircuit::ComponentId id : ids) {
            const auto found = module.components.find(id);
            const std::optional<std::uint64_t> value = found == module.components.end() ? std::nullopt : Read(found->second, setting, Has_input_wire(module, id));
            if (!value || (shared && *shared != *value)) {
                return std::nullopt;
            }
            shared = value;
        }
        return shared;
    }

    std::vector<Component> Set_shared_value(const dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids, SharedSetting setting, std::uint64_t value) {
        std::vector<Component> changed;
        for (const dCircuit::ComponentId id : ids) {
            const auto found = module.components.find(id);
            if (found == module.components.end()) {
                continue;
            }
            Component component = found->second;
            if (Write(component, setting, value, Has_input_wire(module, id)) && component != found->second) {
                changed.push_back(std::move(component));
            }
        }
        std::sort(changed.begin(), changed.end(), [](const Component& left, const Component& right) { return left.id < right.id; });
        return changed;
    }
}
