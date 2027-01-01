#pragma once

#include <cstdint>
#include <optional>
#include <unordered_set>
#include <vector>

#include "../data_classes/data_circuit.hpp"

// Settings that several selected components have in common, so the properties can change all of them in one step

namespace editor {

    enum class SharedSetting {
        BIT_WIDTH,      // Gates, Constants, Switches, Lamps, Number Displays, module pins... but not where the cable decides it
        INPUT_COUNT,    // Gates with more than one input
        DELAY,          // Buffers
        HALF_PERIOD,    // Clocks
        VALUE,          // Constants
        STARTS_AT_ZERO, // Constants, 0 or 1
        COUNT
    };

    const char* Get_setting_name(SharedSetting setting); // For the user, for example "Bit width"

    // What all of these components have and the user can change. In the order of SharedSetting. Empty for fewer than 2 components.
    std::vector<SharedSetting> Get_shared_settings(const dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids);

    // The value, if all of them have the same one
    std::optional<std::uint64_t> Get_shared_value(const dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids, SharedSetting setting);

    // Copies of the components with the new value, for ModuleEditor::Change_components. Only the ones that change.
    std::vector<dCircuit::Component> Set_shared_value(const dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids,
                                                      SharedSetting setting, std::uint64_t value);
}
