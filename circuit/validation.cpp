#include "validation.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "editing.hpp"
#include "keypad.hpp"
#include "pins.hpp"
#include "sorting.hpp"

using dCircuit::ComponentType;
using dCircuit::PinDirection;
using dCircuit::ProblemLevel;

// "Library-private" functions
namespace {
    const std::string MAIN_PIN_ERROR = "Nothing is outside of the main module, so it can not have module pins. Use a Switch or a Lamp";

    std::string Check_range(const std::string& name, std::int64_t value, std::int64_t min, std::int64_t max) {
        if (value >= min && value <= max) {
            return "";
        }
        return name + " is " + std::to_string(value) + ", but has to be between " + std::to_string(min) + " and " + std::to_string(max);
    }

    const std::uint64_t MAX_KEY_CODE = (std::uint64_t{1} << circuit::MAX_KEY_CODE_BITS) - 1;

    std::string Check_bit_width(int bit_width) {
        return Check_range("The bit width", bit_width, 1, dCircuit::MAX_BIT_WIDTH);
    }

    // One function for every type of settings. Without one, a new type does not compile.
    std::string Check(ComponentType type, const dCircuit::GateSettings& gate) {
        if (type == ComponentType::NOT || type == ComponentType::BUFFER) {
            if (gate.input_count != 1) {
                return "This gate can only have 1 input";
            }
        } else if (const std::string error = Check_range("The number of inputs", gate.input_count, 2, dCircuit::MAX_INPUT_COUNT); !error.empty()) {
            return error;
        }
        if (type != ComponentType::BUFFER && gate.delay != 1) {
            return "Only a Buffer can have a longer delay";
        }
        if (const std::string error = Check_range("The delay", gate.delay, 1, dCircuit::MAX_DELAY); !error.empty()) {
            return error;
        }
        return Check_bit_width(gate.bit_width);
    }

    std::string Check(ComponentType, const dCircuit::CableSettings& cable) {
        if (cable.part_widths.empty()) {
            return "A Splitter or Merger needs at least one part";
        }
        std::int64_t total_width = 0;
        for (const int width : cable.part_widths) {
            if (const std::string error = Check_bit_width(width); !error.empty()) {
                return error;
            }
            total_width += width;
        }
        return Check_range("The total bit width", total_width, 1, dCircuit::MAX_BIT_WIDTH);
    }

    std::string Check(ComponentType, const dCircuit::ConstantSettings& constant) {
        if (const std::string error = Check_bit_width(constant.bit_width); !error.empty()) {
            return error;
        }
        if (constant.is_hex && constant.is_binary) {
            return "A Constant shows its value in hex or in binary, not in both";
        }
        if (constant.bit_width < 64 && (constant.value >> constant.bit_width) != 0) { // A shift by 64 is not allowed in C++
            return "The value " + std::to_string(constant.value) + " needs more than " + std::to_string(constant.bit_width) + " bits";
        }
        return "";
    }

    std::string Check(ComponentType, const dCircuit::ClockSettings& clock) {
        return clock.half_period == 0 ? "The half period of a clock has to be at least 1 tick" : "";
    }

    std::string Check(ComponentType type, const dCircuit::MemorySettings& memory) {
        if (const std::string error = Check_range("The number of address bits", memory.address_bits, 1, dCircuit::MAX_ADDRESS_BITS); !error.empty()) {
            return error;
        }
        if (type != ComponentType::DISK) {
            return Check_bit_width(memory.data_bits);
        }
        if (const std::string error = Check_range("The number of data bits", memory.data_bits, 1, dCircuit::MAX_DISK_DATA_BITS); !error.empty()) {
            return error;
        }
        if (memory.seek_ticks == 0 || memory.next_ticks == 0) {
            return "Every access of a Disk takes at least 1 tick";
        }
        if (memory.file_path.find_first_not_of(' ') == std::string::npos) {
            return "A Disk needs a file to keep its content. Enter a name in the properties, for example disks/data.bin";
        }
        return "";
    }

    std::string Check(ComponentType type, const dCircuit::InteractionSettings& interaction) {
        if (type == ComponentType::BUTTON && interaction.bit_width != 1) {
            return "A Button is on or off, so it always has 1 bit";
        }
        if (type != ComponentType::LAMP && (interaction.is_color || interaction.pauses)) {
            return "Only a Lamp can show a color or pause the simulation";
        }
        if (type != ComponentType::NUMBER_DISPLAY && interaction.is_hex) {
            return "Only a Number Display can show hex";
        }
        if (interaction.is_color && interaction.bit_width != dCircuit::COLOR_LAMP_BITS) {
            return "A color lamp has 12 bits: 0xRGB, 4 bits each for red, green and blue";
        }
        return Check_bit_width(interaction.bit_width);
    }

    std::string Check(ComponentType, const dCircuit::ScreenSettings& screen) {
        if (const std::string error = Check_range("The number of x bits", screen.x_bits, 1, dCircuit::MAX_SCREEN_BITS); !error.empty()) {
            return error;
        }
        if (const std::string error = Check_range("The number of y bits", screen.y_bits, 1, dCircuit::MAX_SCREEN_BITS); !error.empty()) {
            return error;
        }
        return Check_range("The size", screen.size, dCircuit::MIN_SCREEN_SIZE, dCircuit::MAX_SCREEN_SIZE);
    }

    std::string Check(ComponentType, const dCircuit::KeypadSettings& keypad) {
        const std::vector<std::string> labels = circuit::Get_key_labels(keypad);
        if (labels.empty()) {
            return "A Keypad needs at least one key. Write the keys in the properties, separated by spaces";
        }
        if (const std::string error = Check_range("The number of keys", static_cast<std::int64_t>(labels.size()), 1, dCircuit::MAX_KEYS); !error.empty()) {
            return error;
        }
        if (const std::string error = Check_range("The key size", keypad.key_size, dCircuit::MIN_KEY_SIZE, dCircuit::MAX_KEY_SIZE); !error.empty()) {
            return error;
        }
        if (keypad.codes == dCircuit::KeyCodes::ASCII) {
            const auto no_code = std::find_if(labels.begin(), labels.end(), [](const std::string& label) { return !circuit::Get_ascii_code(label); });
            if (no_code != labels.end()) {
                return "The key \"" + *no_code + "\" has no ASCII code. Use one letter, or Space, Enter, Back, Tab, Esc, Del, Shift, Up, Down, Left or Right";
            }
        }
        if (keypad.codes == dCircuit::KeyCodes::OWN) {
            if (keypad.values.size() != labels.size()) {
                return "Every key needs its own value";
            }
            const auto too_big = std::find_if(keypad.values.begin(), keypad.values.end(), [](std::uint64_t value) { return value > MAX_KEY_CODE; });
            if (too_big != keypad.values.end()) {
                return "The value of the key \"" + labels[static_cast<std::size_t>(too_big - keypad.values.begin())] + "\" is too big, the biggest one is "
                    + std::to_string(MAX_KEY_CODE);
            }
        }
        return "";
    }

    std::string Check(ComponentType, const dCircuit::PortSettings& port) {
        return Check_bit_width(port.bit_width);
    }

    std::string Check(ComponentType, const dCircuit::ModuleSettings&) {
        return ""; // This needs the whole project, so Find_problems does it
    }

    std::string Check(ComponentType, const dCircuit::GroupSettings& group) {
        if (const std::string error = Check_range("The width", group.width, dCircuit::MIN_GROUP_SIZE, dCircuit::MAX_GROUP_SIZE); !error.empty()) {
            return error;
        }
        return Check_range("The height", group.height, dCircuit::MIN_GROUP_SIZE, dCircuit::MAX_GROUP_SIZE);
    }

    std::string Check(ComponentType, const dCircuit::CommentSettings&) {
        return "";
    }

    bool Is_blank(const std::string& text) {
        return text.find_first_not_of(" \t") == std::string::npos;
    }

    // Every exit needs exactly one entrance with its name, and the same bit width
    void Check_underground(const dCircuit::Module& module, const std::vector<const dCircuit::Component*>& components, std::vector<dCircuit::Problem>& problems) {
        const auto add_problem = [&](const std::string& message, const std::vector<dCircuit::ComponentId>& ids) {
            problems.push_back(dCircuit::Problem{ProblemLevel::CRITICAL, message, module.id, ids.front(), 0, {ids.begin() + 1, ids.end()}});
        };
        std::map<std::string, std::vector<const dCircuit::Component*>> entrances;
        for (const dCircuit::Component* component : components) {
            if (component->type == ComponentType::UNDERGROUND_IN) {
                if (Is_blank(component->label)) {
                    add_problem("An Underground Entrance needs a name, so its exits can find it", {component->id});
                } else {
                    entrances[component->label].push_back(component);
                }
            }
        }
        for (const auto& [name, list] : entrances) {
            if (list.size() > 1) {
                std::vector<dCircuit::ComponentId> ids;
                for (const dCircuit::Component* entrance : list) {
                    ids.push_back(entrance->id);
                }
                add_problem(std::to_string(list.size()) + " Underground Entrances have the name \"" + name + "\". Every name can only have one entrance", ids);
            }
        }
        for (const dCircuit::Component* exit : components) {
            if (exit->type != ComponentType::UNDERGROUND_OUT) {
                continue;
            }
            const auto entrance = entrances.find(exit->label);
            if (Is_blank(exit->label)) {
                add_problem("An Underground Exit needs the name of its entrance", {exit->id});
            } else if (entrance == entrances.end()) {
                add_problem("There is no Underground Entrance \"" + exit->label + "\" in this module", {exit->id});
            } else {
                const int entrance_width = std::get<dCircuit::InteractionSettings>(entrance->second.front()->settings).bit_width;
                const int exit_width = std::get<dCircuit::InteractionSettings>(exit->settings).bit_width;
                if (entrance_width != exit_width) {
                    add_problem("The entrance \"" + exit->label + "\" has " + std::to_string(entrance_width) + " bit, but this exit has " + std::to_string(exit_width) + " bit", {exit->id});
                }
            }
        }
    }

    // Adds everything inside of the module to "found"
    void Collect_modules(const dCircuit::Project& project, dCircuit::ModuleId module_id, std::unordered_set<dCircuit::ModuleId>& found) {
        const auto module = project.modules.find(module_id);
        if (module == project.modules.end() || !found.insert(module_id).second) {
            return; // Does not exist or was already here
        }
        for (const auto& [id, component] : module->second.components) {
            if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings)) {
                Collect_modules(project, settings->module_id, found);
            }
        }
    }
}


namespace circuit {

    std::string Check_settings(const dCircuit::Component& component) {
        if (component.settings.index() != Get_default_settings(component.type).index()) {
            return "The settings do not fit to the type of the component";
        }
        return std::visit([&component](const auto& settings) { return Check(component.type, settings); }, component.settings);
    }

    std::string Check_wire(const dCircuit::Project& project, const dCircuit::Module& module, const dCircuit::PinRef& from, const dCircuit::PinRef& to) {
        if (from.direction != PinDirection::OUTPUT || to.direction != PinDirection::INPUT) {
            return "A wire has to connect an output with an input";
        }
        for (const dCircuit::PinRef& ref : {from, to}) {
            const auto component = module.components.find(ref.component);
            if (component != module.components.end() && !Check_settings(component->second).empty()) {
                return "The wire is connected to a component with invalid settings";
            }
        }
        const auto from_pin = Find_pin(project, module, from);
        const auto to_pin = Find_pin(project, module, to);
        if (!from_pin || !to_pin) {
            return "The wire is connected to a pin that does not exist";
        }
        if (from_pin->bit_width != to_pin->bit_width) {
            return "The wire connects an output with " + std::to_string(from_pin->bit_width) + " bit to an input with " + std::to_string(to_pin->bit_width) + " bit";
        }
        return "";
    }

    bool Contains_module(const dCircuit::Project& project, dCircuit::ModuleId outer, dCircuit::ModuleId inner) {
        std::unordered_set<dCircuit::ModuleId> found;
        Collect_modules(project, outer, found);
        return found.contains(inner);
    }

    std::vector<dCircuit::ModuleId> Get_used_modules(const dCircuit::Project& project, dCircuit::ModuleId module_id) {
        std::unordered_set<dCircuit::ModuleId> found;
        Collect_modules(project, module_id, found);
        std::vector<dCircuit::ModuleId> result(found.begin(), found.end());
        std::sort(result.begin(), result.end());
        return result;
    }

    std::vector<dCircuit::Problem> Find_problems(const dCircuit::Project& project, const dCircuit::Module& module) {
        std::vector<dCircuit::Problem> problems;
        const auto add_problem = [&](ProblemLevel level, const std::string& message, dCircuit::ComponentId component, dCircuit::WireId wire,
                                     dCircuit::QuickFix fix = dCircuit::QuickFix::NONE) {
            problems.push_back(dCircuit::Problem{level, message, module.id, component, wire, {}, fix});
        };

        // Both are sorted, so the list does not jump around in the Problems panel
        std::set<std::pair<dCircuit::ComponentId, std::uint32_t>> connected_inputs; // Without the direction, because a broken wire can have a wrong one
        for (const dCircuit::Wire* wire : Sort_by_id(module.wires)) {
            if (const std::string error = Check_wire(project, module, wire->from, wire->to); !error.empty()) {
                add_problem(ProblemLevel::CRITICAL, error, 0, wire->id, dCircuit::QuickFix::DELETE_WIRE);
            }
            if (!connected_inputs.insert({wire->to.component, wire->to.pin}).second) {
                add_problem(ProblemLevel::CRITICAL, "This input is already connected to another wire", wire->to.component, wire->id, dCircuit::QuickFix::DELETE_WIRE);
            }
        }

        std::unordered_map<dCircuit::ModuleId, bool> contains_this_module; // A module that is placed 50 times is only searched once
        std::vector<const dCircuit::Component*> valid_underground; // With valid settings
        for (const dCircuit::Component* sorted_component : Sort_by_id(module.components)) {
            const dCircuit::Component& component = *sorted_component;
            const dCircuit::ComponentId id = component.id;
            if (const std::string error = Check_settings(component); !error.empty()) {
                add_problem(ProblemLevel::CRITICAL, error, id, 0);
                continue;
            }
            if (dCircuit::Is_underground(component.type)) {
                valid_underground.push_back(&component);
            }
            if (module.id == project.main_module && dCircuit::Is_module_pin(component.type)) {
                add_problem(ProblemLevel::CRITICAL, MAIN_PIN_ERROR, id, 0);
                continue;
            }
            if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings)) {
                if (!project.modules.contains(settings->module_id)) {
                    add_problem(ProblemLevel::CRITICAL, "This module does not exist anymore", id, 0);
                    continue;
                }
                const auto [is_loop, is_new] = contains_this_module.try_emplace(settings->module_id, false);
                if (is_new) {
                    is_loop->second = Contains_module(project, settings->module_id, module.id);
                }
                if (is_loop->second) {
                    add_problem(ProblemLevel::CRITICAL, "A module can not contain itself", id, 0);
                    continue;
                }
            }
            for (const dCircuit::PinInfo& pin : Get_pins(project, component)) {
                if (pin.ref.direction == PinDirection::INPUT && !connected_inputs.contains({id, pin.ref.pin})) {
                    const std::string name = pin.name.empty() ? "An input" : "The input \"" + pin.name + "\"";
                    add_problem(ProblemLevel::WARNING, name + " is not connected, so it is always 0", id, 0, dCircuit::QuickFix::CONNECT_ZERO);
                }
            }
        }
        Check_underground(module, valid_underground, problems);
        return problems;
    }

    std::vector<dCircuit::Problem> Merge_problems(const std::vector<dCircuit::Problem>& problems, const std::vector<dCircuit::Problem>& more_problems) {
        std::vector<dCircuit::Problem> result;
        std::set<std::tuple<dCircuit::ModuleId, dCircuit::ComponentId, dCircuit::WireId, std::string_view>> known;
        const auto get_key = [](const dCircuit::Problem& problem) { return std::tuple(problem.module_id, problem.component, problem.wire, std::string_view(problem.message)); };
        for (const dCircuit::Problem& problem : problems) {
            known.insert(get_key(problem));
        }
        for (const dCircuit::Problem& problem : more_problems) {
            if (known.insert(get_key(problem)).second) {
                result.push_back(problem);
            }
        }
        result.insert(result.end(), problems.begin(), problems.end()); // Also if one is there twice, for example for 2 inputs of the same gate
        Sort_by_level(result);
        return result;
    }

    void Sort_by_level(std::vector<dCircuit::Problem>& problems) {
        std::stable_sort(problems.begin(), problems.end(), [](const dCircuit::Problem& left, const dCircuit::Problem& right) { return left.level > right.level; });
    }
}
