#include "pins.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "../utilities/text.hpp"
#include "keypad.hpp"

using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::PinDirection;
using dCircuit::PinInfo;

// "Library-private" functions
namespace {
    const int GATE_SIZE = 4;         // Has to fit to the sprites: 32x32 pixels with 8 pixels per grid unit
    const int CABLE_WIDTH = 2;       // SPLITTER, MERGER, CABLE_NODE and the Underground Cable
    const int SMALL_BLOCK_WIDTH = 4; // Switches, lamps, ports...
    const int BIG_BLOCK_WIDTH = 8;   // RAM, ROM and modules
    const int SCREEN_PIN_SPACE = 3;  // For the names of the pins, left of the picture
    const int SCREEN_BORDER = 1;     // On the other sides
    const int SCREEN_PIN_COUNT = 5;
    const float CONSTANT_TEXT_SIZE = 0.99f; // Like in renderer/component_painter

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
                    if (is_splitter) {
                        add_output(width, name);
                    } else {
                        add_input(width, name);
                    }
                    total_width += width;
                }
                if (is_splitter) {
                    add_input(total_width, "");
                } else {
                    add_output(total_width, "");
                }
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
            case ComponentType::DISK: {
                const auto& settings = std::get<dCircuit::MemorySettings>(component.settings);
                add_input(settings.address_bits, "address");
                add_input(settings.data_bits, "data in");
                add_input(1, "read");
                add_input(1, "write");
                add_output(settings.data_bits, "data out");
                add_output(1, "busy");
                add_output(1, "done");
                break;
            }
            case ComponentType::SWITCH:
            case ComponentType::BUTTON:
                add_output(std::get<dCircuit::InteractionSettings>(component.settings).bit_width, "");
                break;
            case ComponentType::CABLE_NODE: {
                const int bit_width = std::get<dCircuit::InteractionSettings>(component.settings).bit_width;
                add_input(bit_width, "");
                add_output(bit_width, "");
                break;
            }
            case ComponentType::UNDERGROUND_IN:
                add_input(std::get<dCircuit::InteractionSettings>(component.settings).bit_width, "");
                break;
            case ComponentType::UNDERGROUND_OUT:
                add_output(std::get<dCircuit::InteractionSettings>(component.settings).bit_width, "");
                break;
            case ComponentType::KEYPAD:
                add_input(1, "read");
                add_output(circuit::Get_code_bits(std::get<dCircuit::KeypadSettings>(component.settings)), "code");
                add_output(1, "valid");
                break;
            case ComponentType::LAMP:
            case ComponentType::NUMBER_DISPLAY:
            case ComponentType::METER:
            case ComponentType::NULL_OUTPUT:
                add_input(std::get<dCircuit::InteractionSettings>(component.settings).bit_width, "");
                break;
            case ComponentType::SCREEN: {
                const auto& settings = std::get<dCircuit::ScreenSettings>(component.settings);
                add_input(settings.x_bits, "x");
                add_input(settings.y_bits, "y");
                add_input(settings.Get_color_bits(), "color");
                add_input(1, "set");
                add_input(1, "fill");
                break;
            }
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
            case ComponentType::COMMENT:
            case ComponentType::COUNT:
                break;
        }
        return list;
    }

    // The font itself belongs to the renderer. These numbers are a bit bigger than the real ones, so the text always fits.
    float Estimate_text_width(std::string_view text) {
        float width = 0.0f;
        for (const char letter : text) {
            const bool is_ascii = static_cast<unsigned char>(letter) < 0x80;
            if (!is_ascii) {
                const bool is_first_byte = (static_cast<unsigned char>(letter) & 0xC0) == 0xC0; // One letter has many bytes in UTF-8
                width += is_first_byte ? 0.72f : 0.0f;
            } else if (std::string_view(" ijlI.,:;'|![]").contains(letter)) {
                width += 0.28f;
            } else if (std::string_view("frt(){}/\\*\"-`").contains(letter)) {
                width += 0.42f;
            } else if (std::string_view("mwMW@%").contains(letter)) {
                width += 0.9f;
            } else if (letter >= 'A' && letter <= 'Z') {
                width += 0.72f;
            } else {
                width += 0.61f;
            }
        }
        return width;
    }

    GridPos Get_comment_size(const std::string& text) {
        const std::vector<std::string> lines = circuit::Split_lines(text);
        float width = 0.0f;
        for (const std::string& line : lines) {
            width = std::max(width, Estimate_text_width(line) * circuit::COMMENT_TEXT_SIZE);
        }
        const float height = static_cast<float>(lines.size()) * circuit::COMMENT_LINE_HEIGHT;
        return GridPos{
            std::max(static_cast<int>(std::ceil(width + 2.0f * circuit::COMMENT_MARGIN)), 4),
            static_cast<int>(std::ceil(height + 0.5f))
        };
    }

    GridPos Get_screen_size(const dCircuit::ScreenSettings& settings) {
        const circuit::ScreenPicture picture = circuit::Get_screen_picture(settings);
        const int width = static_cast<int>(std::ceil(picture.width));
        const int height = static_cast<int>(std::ceil(picture.height));
        return GridPos{SCREEN_PIN_SPACE + width + SCREEN_BORDER, std::max(height + 2 * SCREEN_BORDER, SCREEN_PIN_COUNT + 1)};
    }

    GridPos Calculate_size(const dCircuit::Component& component, const PinList& pins) {
        if (Is_gate(component)) {
            return GridPos{GATE_SIZE, GATE_SIZE};
        }
        if (const auto* group = std::get_if<dCircuit::GroupSettings>(&component.settings)) {
            return GridPos{group->width, group->height};
        }
        if (component.type == ComponentType::COMMENT) {
            return Get_comment_size(component.label);
        }
        if (const auto* screen = std::get_if<dCircuit::ScreenSettings>(&component.settings)) {
            return Get_screen_size(*screen);
        }
        if (const auto* keypad = std::get_if<dCircuit::KeypadSettings>(&component.settings)) {
            return circuit::Get_keypad_size(*keypad);
        }
        int width = SMALL_BLOCK_WIDTH;
        if (const auto* constant = std::get_if<dCircuit::ConstantSettings>(&component.settings); constant != nullptr && constant->is_binary) {
            // Wide enough for all the digits, with the size of the text in renderer/component_painter
            const float text_width = Estimate_text_width(util::Format_binary(constant->value, constant->bit_width)) * CONSTANT_TEXT_SIZE;
            width = std::max(SMALL_BLOCK_WIDTH, static_cast<int>(std::ceil(text_width)) + 2);
        } else if (std::holds_alternative<dCircuit::CableSettings>(component.settings) || component.type == ComponentType::CABLE_NODE || dCircuit::Is_underground(component.type)) {
            width = CABLE_WIDTH;
        } else if (dCircuit::Is_memory(component.type) || component.type == ComponentType::MODULE) {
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

    // From the body without rotation to the rotated one. Both start at (0, 0)
    GridPos Rotate(const GridPos& pos, const GridPos& size, dCircuit::Rotation rotation) {
        switch (rotation) {
            case dCircuit::Rotation::down: return GridPos{size.y - pos.y, pos.x};
            case dCircuit::Rotation::left: return size - pos;
            case dCircuit::Rotation::up: return GridPos{pos.y, size.x - pos.x};
            case dCircuit::Rotation::right:
            case dCircuit::Rotation::COUNT:
                break;
        }
        return pos;
    }
}


namespace circuit {

    GridPos Get_size(const dCircuit::Project& project, const dCircuit::Component& component) {
        return Calculate_size(component, Get_pin_list(project, component));
    }

    GridPos Get_rotated_size(const dCircuit::Project& project, const dCircuit::Component& component) {
        GridPos size = Get_size(project, component);
        if (dCircuit::Is_turned(component.rotation)) {
            std::swap(size.x, size.y);
        }
        return size;
    }

    int Get_group_title_height(const GridPos& size) {
        return std::clamp(std::min(size.x, size.y) / 10, 2, 3); // Big groups have a bigger title, but not so big that it looks strange
    }

    ScreenPicture Get_screen_picture(const dCircuit::ScreenSettings& settings) {
        const float pixel_size = static_cast<float>(settings.size) / static_cast<float>(std::max(settings.Get_width(), settings.Get_height()));
        ScreenPicture picture;
        picture.width = static_cast<float>(settings.Get_width()) * pixel_size;
        picture.height = static_cast<float>(settings.Get_height()) * pixel_size;
        picture.x = static_cast<float>(SCREEN_PIN_SPACE) + (std::ceil(picture.width) - picture.width) * 0.5f; // In the middle of its space
        const float box_height = std::max(std::ceil(picture.height) + 2.0f * SCREEN_BORDER, SCREEN_PIN_COUNT + 1.0f);
        picture.y = (box_height - picture.height) * 0.5f;
        return picture;
    }

    std::vector<std::string> Split_lines(const std::string& text) {
        std::vector<std::string> lines;
        std::size_t start = 0;
        for (std::size_t end = text.find('\n'); end != std::string::npos; end = text.find('\n', start)) {
            lines.push_back(text.substr(start, end - start));
            start = end + 1;
        }
        lines.push_back(text.substr(start));
        return lines;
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
            pin.pos = component.pos + Rotate(pin.pos, size, component.rotation);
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

    std::optional<WirePins> Find_wire_pins(const dCircuit::Project& project, const dCircuit::Module& module, const dCircuit::Wire& wire) {
        const auto from = Find_pin(project, module, wire.from);
        const auto to = Find_pin(project, module, wire.to);
        return from && to ? std::optional(WirePins{*from, *to}) : std::nullopt;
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
