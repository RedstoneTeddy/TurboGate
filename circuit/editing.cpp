#include "editing.hpp"

#include <random>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include "pins.hpp"
#include "validation.hpp"

using dCircuit::ComponentType;

namespace circuit {

    dCircuit::ComponentSettings Get_default_settings(ComponentType type) {
        switch (type) { // Without a default case, so the compiler warns if a type is missing
            case ComponentType::AND:
            case ComponentType::OR:
            case ComponentType::XOR:
            case ComponentType::NAND:
            case ComponentType::NOR:
            case ComponentType::XNOR:
                return dCircuit::GateSettings{};
            case ComponentType::NOT:
            case ComponentType::BUFFER:
                return dCircuit::GateSettings{1, 1};
            case ComponentType::SPLITTER:
            case ComponentType::MERGER:
                return dCircuit::CableSettings{};
            case ComponentType::CONSTANT:
                return dCircuit::ConstantSettings{};
            case ComponentType::CLOCK:
                return dCircuit::ClockSettings{};
            case ComponentType::RAM:
            case ComponentType::ROM:
                return dCircuit::MemorySettings{};
            case ComponentType::DISK:
                return dCircuit::MemorySettings{.file_path = "disks/disk.bin"}; // A disk always needs a file
            case ComponentType::SWITCH:
            case ComponentType::BUTTON:
            case ComponentType::LAMP:
            case ComponentType::NUMBER_DISPLAY:
            case ComponentType::METER:
            case ComponentType::NULL_OUTPUT:
            case ComponentType::CABLE_NODE:
            case ComponentType::UNDERGROUND_IN:
            case ComponentType::UNDERGROUND_OUT:
                return dCircuit::InteractionSettings{};
            case ComponentType::SCREEN:
                return dCircuit::ScreenSettings{};
            case ComponentType::KEYPAD:
                return dCircuit::KeypadSettings{};
            case ComponentType::MODULE_INPUT:
            case ComponentType::MODULE_OUTPUT:
                return dCircuit::PortSettings{};
            case ComponentType::MODULE:
                return dCircuit::ModuleSettings{};
            case ComponentType::GROUP:
                return dCircuit::GroupSettings{};
            case ComponentType::COMMENT:
                return dCircuit::CommentSettings{};
            case ComponentType::COUNT:
                break;
        }
        return dCircuit::GateSettings{};
    }

    dCircuit::Module& Add_module(dCircuit::Project& project, const std::string& name) {
        static std::mt19937_64 random(
            (static_cast<std::uint64_t>(std::random_device{}()) << 32) | std::random_device{}()
        );
        dCircuit::Module module;
        do {
            module.id = random();
        } while (module.id == 0 || project.modules.contains(module.id));
        module.name = name;
        const dCircuit::ModuleId id = module.id;
        return project.modules.emplace(id, std::move(module)).first->second;
    }

    dCircuit::ComponentId Add_component(dCircuit::Module& module, ComponentType type, const dCircuit::GridPos& pos,
                                        const dCircuit::ComponentSettings& settings, const std::string& label) {
        dCircuit::Component component;
        component.id = module.next_id++;
        component.type = type;
        component.pos = pos;
        component.settings = settings;
        component.label = label;
        module.components.emplace(component.id, component);
        return component.id;
    }

    void Remove_component(dCircuit::Module& module, dCircuit::ComponentId id) {
        std::erase_if(module.wires, [id](const auto& entry) {
            return entry.second.from.component == id || entry.second.to.component == id;
        });
        module.components.erase(id);
    }

    dCircuit::WireId Add_wire(const dCircuit::Project& project, dCircuit::Module& module, const dCircuit::PinRef& from, const dCircuit::PinRef& to,
                              const std::vector<dCircuit::GridPos>& bend_points) {
        if (const std::string error = Check_wire(project, module, from, to); !error.empty()) {
            throw std::invalid_argument(error);
        }
        for (const auto& [id, wire] : module.wires) {
            if (wire.to == to) {
                throw std::invalid_argument("This input is already connected to another wire");
            }
        }
        const dCircuit::WireId id = module.next_id++;
        module.wires.emplace(id, dCircuit::Wire{id, from, to, bend_points, "", dCircuit::CableColor::NONE});
        return id;
    }

    const dCircuit::Component* Find_underground_entrance(const dCircuit::Module& module, const std::string& name) {
        const dCircuit::Component* found = nullptr;
        for (const auto& [id, component] : module.components) {
            if (component.type == ComponentType::UNDERGROUND_IN && component.label == name) {
                if (found != nullptr) {
                    return nullptr; // Two of them, the validation reports this
                }
                found = &component;
            }
        }
        return found;
    }

    bool Sync_underground_widths(dCircuit::Module& module) {
        bool changed = false;
        std::unordered_map<std::string, const dCircuit::Component*> entrances; // Only looked up once per name
        for (auto& [id, exit] : module.components) {
            auto* settings = std::get_if<dCircuit::InteractionSettings>(&exit.settings);
            if (exit.type != ComponentType::UNDERGROUND_OUT || settings == nullptr) {
                continue;
            }
            auto [entrance, is_new] = entrances.try_emplace(exit.label, nullptr);
            if (is_new) {
                entrance->second = Find_underground_entrance(module, exit.label);
            }
            const auto* entrance_settings = entrance->second == nullptr ? nullptr : std::get_if<dCircuit::InteractionSettings>(&entrance->second->settings);
            if (entrance_settings != nullptr && entrance_settings->bit_width != settings->bit_width) {
                settings->bit_width = entrance_settings->bit_width;
                changed = true;
            }
        }
        return changed;
    }

    bool Sync_cable_widths(const dCircuit::Project& project, dCircuit::Module& module) {
        // The wires into components that take the width of their cable. Only these are looked at, Find_pin is not free.
        std::vector<const dCircuit::Wire*> wires;
        for (const auto& [id, wire] : module.wires) {
            const auto target = module.components.find(wire.to.component);
            if (target != module.components.end() && dCircuit::Takes_cable_width(target->second.type)) {
                wires.push_back(&wire);
            }
        }
        bool changed = false;
        // A chain of n nodes needs up to n rounds. The limit stops a loop of nodes, which never settles if the widths disagree
        for (std::size_t round = 0; round <= module.components.size(); round++) {
            bool changed_now = false;
            for (const dCircuit::Wire* wire : wires) {
                auto* settings = std::get_if<dCircuit::InteractionSettings>(&module.components.at(wire->to.component).settings);
                const auto source = module.components.find(wire->from.component);
                if (settings == nullptr || source == module.components.end() || !Check_settings(source->second).empty()) {
                    continue; // The validation reports this
                }
                const auto pin = Find_pin(project, module, wire->from);
                if (pin && pin->bit_width != settings->bit_width && pin->bit_width >= 1 && pin->bit_width <= dCircuit::MAX_BIT_WIDTH) {
                    settings->bit_width = pin->bit_width;
                    changed_now = true;
                }
            }
            changed_now |= Sync_underground_widths(module);
            changed |= changed_now;
            if (!changed_now) {
                break;
            }
        }
        return changed;
    }

    dCircuit::PinRef Input_pin(dCircuit::ComponentId component, std::uint32_t pin) {
        return dCircuit::PinRef{component, dCircuit::PinDirection::INPUT, pin};
    }

    dCircuit::PinRef Output_pin(dCircuit::ComponentId component, std::uint32_t pin) {
        return dCircuit::PinRef{component, dCircuit::PinDirection::OUTPUT, pin};
    }
}
