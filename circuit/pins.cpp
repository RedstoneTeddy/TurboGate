#include "pins.hpp"

#include <algorithm>
#include <string>
#include <tuple>

using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::PinDirection;
using dCircuit::PinInfo;

// "Library-private" functions
namespace {
    const int GATE_SIZE = 4;         // Has to fit to the sprites: 32x32 pixels with 8 pixels per grid unit
    const int CABLE_WIDTH = 2;       // SPLITTER and MERGER
    const int SMALL_BLOCK_WIDTH = 4; // Switches, lamps, ports...
    const int BIG_BLOCK_WIDTH = 8;   // RAM, ROM and modules

    bool Is_gate(const dCircuit::Component& component) { // Everything with a sprite
        return std::holds_alternative<dCircuit::GateSettings>(component.settings) || component.type == ComponentType::METER;
    }

    // The pins without positions
    struct PinList {
        std::vector<PinInfo> inputs;
        std::vector<PinInfo> outputs;
    };

    PinList Get_pin_list(const dCircuit::Project& project, const dCircuit::Component& component) {
        PinList list;
        const auto add_input = [&](int bit_width, const std::string& name) {
            const std::uint32_t index = static_cast<std::uint32_t>(list.inputs.size());
            list.inputs.push_back(PinInfo{{component.id, PinDirection::INPUT, index}, {}, bit_width, name});
        };
        const auto add_output = [&](int bit_width, const std::string& name) {
            const std::uint32_t index = static_cast<std::uint32_t>(list.outputs.size());
            list.outputs.push_back(PinInfo{{component.id, PinDirection::OUTPUT, index}, {}, bit_width, name});
        };

        switch (component.type) {
            case ComponentType::AND:
            case ComponentType::OR:
            case ComponentType::XOR:
            case ComponentType::NAND:
            case ComponentType::NOR:
            case ComponentType::XNOR:
            case ComponentType::NOT:
            case ComponentType::BUFFER: {
                const auto& settings = std::get<dCircuit::GateSettings>(component.settings);
                for (int i = 0; i < settings.input_count; i++) {
                    add_input(settings.bit_width, "");
                }
                add_output(settings.bit_width, "");
                break;
            }
            case ComponentType::SPLITTER:
            case ComponentType::MERGER: {
                const auto& settings = std::get<dCircuit::CableSettings>(component.settings);
                const bool is_splitter = component.type == ComponentType::SPLITTER;
                int total_width = 0;
                for (const int width : settings.part_widths) {
                    // The name shows which bits these are, like "3" or "4-7"
                    const std::string name = width == 1
                        ? std::to_string(total_width)
                        : std::to_string(total_width) + "-" + std::to_string(total_width + width - 1);
                    is_splitter ? add_output(width, name) : add_input(width, name);
                    total_width += width;
                }
                is_splitter ? add_input(total_width, "") : add_output(total_width, "");
                break;
            }
            case ComponentType::CONSTANT:
                add_output(std::get<dCircuit::ConstantSettings>(component.settings).bit_width, "");
                break;
            case ComponentType::CLOCK:
                add_output(1, "");
                break;
            case ComponentType::RAM:
            case ComponentType::ROM: {
                const auto& settings = std::get<dCircuit::MemorySettings>(component.settings);
                add_input(settings.address_bits, "address");
                if (component.type == ComponentType::RAM) {
                    add_input(settings.data_bits, "data in");
                    add_input(1, "write");
                }
                add_output(settings.data_bits, "data out");
                break;
            }
            case ComponentType::SWITCH:
            case ComponentType::BUTTON:
                add_output(std::get<dCircuit::InteractionSettings>(component.settings).bit_width, "");
                break;
            case ComponentType::LAMP:
            case ComponentType::NUMBER_DISPLAY:
            case ComponentType::METER:
                add_input(std::get<dCircuit::InteractionSettings>(component.settings).bit_width, "");
                break;
            case ComponentType::MODULE_INPUT: // Seen from inside the module, an input is a source
                add_output(std::get<dCircuit::PortSettings>(component.settings).bit_width, "");
                break;
            case ComponentType::MODULE_OUTPUT:
                add_input(std::get<dCircuit::PortSettings>(component.settings).bit_width, "");
                break;
            case ComponentType::MODULE: {
                const auto module = project.modules.find(std::get<dCircuit::ModuleSettings>(component.settings).module_id);
                if (module == project.modules.end()) {
                    break; // The validation reports this
                }
                for (const PinDirection direction : {PinDirection::INPUT, PinDirection::OUTPUT}) {
                    for (const dCircuit::Component* port : circuit::Get_ports(module->second, direction)) {
                        const int bit_width = std::get<dCircuit::PortSettings>(port->settings).bit_width;
                        (direction == PinDirection::INPUT ? list.inputs : list.outputs).push_back(
                            PinInfo{{component.id, direction, port->id}, {}, bit_width, port->label}
                        );
                    }
                }
                break;
            }
            case ComponentType::GROUP:
            case ComponentType::COUNT:
                break;
        }
        return list;
    }

    GridPos Calculate_size(const dCircuit::Component& component, const PinList& pins) {
        if (Is_gate(component)) {
            return GridPos{GATE_SIZE, GATE_SIZE};
        }
        if (const auto* group = std::get_if<dCircuit::GroupSettings>(&component.settings)) {
            return GridPos{group->width, group->height};
        }
        int width = SMALL_BLOCK_WIDTH;
        if (component.type == ComponentType::SPLITTER || component.type == ComponentType::MERGER) {
            width = CABLE_WIDTH;
        } else if (component.type == ComponentType::RAM || component.type == ComponentType::ROM || component.type == ComponentType::MODULE) {
            width = BIG_BLOCK_WIDTH;
        }
        const int pin_rows = static_cast<int>(std::max(pins.inputs.size(), pins.outputs.size()));
        return GridPos{width, std::max(pin_rows, 1) + 1};
    }

    // Gate inputs are symmetric around the middle: 1 input = 2, 2 inputs = 1 and 3, 3 inputs = 1, 2 and 3, 4 inputs = 0, 1, 3 and 4
    int Get_gate_input_y(int index, int input_count) {
        const int middle = GATE_SIZE / 2;
        const int y = middle - input_count / 2 + index;
        const bool skip_middle = input_count % 2 == 0 && y >= middle;
        return skip_middle ? y + 1 : y;
    }

    GridPos Rotate(const GridPos& pos, const GridPos& size, dCircuit::Rotation rotation) {
        switch (rotation) {
            case dCircuit::Rotation::down: return GridPos{size.y - pos.y, pos.x};
            case dCircuit::Rotation::left: return GridPos{size.x - pos.x, size.y - pos.y};
            case dCircuit::Rotation::up: return GridPos{pos.y, size.x - pos.x};
            default: return pos;
        }
    }
}


namespace circuit {

    GridPos Get_size(const dCircuit::Project& project, const dCircuit::Component& component) {
        return Calculate_size(component, Get_pin_list(project, component));
    }

    int Get_group_title_height(const GridPos& size) {
        return std::clamp(std::min(size.x, size.y) / 10, 2, 6); // Big groups have a big title, so you can read it from far away
    }

    std::vector<PinInfo> Get_pins(const dCircuit::Project& project, const dCircuit::Component& component) {
        PinList list = Get_pin_list(project, component);
        const GridPos size = Calculate_size(component, list);
        const bool is_gate = Is_gate(component);

        const int input_count = static_cast<int>(list.inputs.size());
        for (int i = 0; i < input_count; i++) {
            list.inputs[static_cast<std::size_t>(i)].pos = GridPos{0, is_gate ? Get_gate_input_y(i, input_count) : i + 1};
        }
        for (int i = 0; i < static_cast<int>(list.outputs.size()); i++) {
            list.outputs[static_cast<std::size_t>(i)].pos = GridPos{size.x, is_gate ? GATE_SIZE / 2 : i + 1};
        }

        std::vector<PinInfo> pins = std::move(list.inputs);
        pins.insert(pins.end(), list.outputs.begin(), list.outputs.end());
        for (PinInfo& pin : pins) {
            pin.pos = Rotate(pin.pos, size, component.rotation);
            pin.pos.x += component.pos.x;
            pin.pos.y += component.pos.y;
        }
        return pins;
    }

    std::optional<PinInfo> Find_pin(const dCircuit::Project& project, const dCircuit::Module& module, const dCircuit::PinRef& ref) {
        const auto component = module.components.find(ref.component);
        if (component == module.components.end()) {
            return std::nullopt;
        }
        for (const PinInfo& pin : Get_pins(project, component->second)) {
            if (pin.ref == ref) {
                return pin;
            }
        }
        return std::nullopt;
    }

    std::vector<const dCircuit::Component*> Get_ports(const dCircuit::Module& module, PinDirection direction) {
        const ComponentType type = direction == PinDirection::INPUT ? ComponentType::MODULE_INPUT : ComponentType::MODULE_OUTPUT;
        std::vector<const dCircuit::Component*> ports;
        for (const auto& [id, component] : module.components) {
            if (component.type == type) {
                ports.push_back(&component);
            }
        }
        std::sort(ports.begin(), ports.end(), [](const dCircuit::Component* left, const dCircuit::Component* right) {
            const int left_order = std::get<dCircuit::PortSettings>(left->settings).order;
            const int right_order = std::get<dCircuit::PortSettings>(right->settings).order;
            return std::tie(left_order, left->id) < std::tie(right_order, right->id);
        });
        return ports;
    }
}
