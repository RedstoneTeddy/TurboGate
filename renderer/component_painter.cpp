#include "component_painter.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "../circuit/instances.hpp"
#include "../circuit/keypad.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../utilities/text.hpp"
#include "colors.hpp"
#include "sprites.hpp"

using dCircuit::Component;
using dCircuit::ComponentType;
using dCircuit::PinDirection;
using dCircuit::PinInfo;
using dCircuit::Rotation;
using render::To_vec2;

// "Library-private" functions
namespace {
    const render::Color DARK = {48, 44, 46}; // Same color as the outline of the sprites
    const render::Color PIN_COLOR = {255, 255, 255};
    const render::Color PIN_TEXT_COLOR = {95, 95, 110};
    const render::Color BLOCK_COLOR = {240, 241, 245};
    const render::Color MODULE_COLOR = {222, 233, 250};
    const render::Color PORT_COLOR = {228, 244, 228};
    const render::Color MEMORY_COLOR = {250, 239, 218};
    const render::Color LAMP_COLOR = {255, 250, 205};
    const render::Color BREAKPOINT_COLOR = {225, 45, 45};

    const render::Color CABLE_BODY_COLOR = {74, 78, 96}; // Splitter and Merger
    const render::Color CABLE_TEXT_COLOR = {255, 255, 255};
    const render::Color TUNNEL_COLOR = {24, 25, 32}; // The opening where an Underground Cable goes into the ground
    const float TUNNEL_DEPTH = 0.8f;

    const render::Color COMMENT_COLOR = {255, 247, 196};
    const render::Color COMMENT_BORDER_COLOR = {205, 186, 110};

    const render::Color DARK_SCREEN_COLOR = {24, 25, 30};
    const render::Color SCREEN_TEXT_COLOR = {125, 128, 140};

    const render::Color KEY_COLOR = {255, 255, 255};
    const float KEY_SPACE = 0.15f; // Between two keys, and to the edge of the keypad

    const float PIN_SIZE = 0.5f;
    const float TEXT_SIZE = 1.1f;
    const float PIN_TEXT_SIZE = 0.75f;

    // The bubble of NAND, NOR, XNOR and NOT in the sprites: pixel 27 to 32, with 8 pixels per grid unit
    const glm::vec2 BUBBLE_POS(3.6875f, 2.0f);
    const float BUBBLE_SIZE = 0.4f;

    bool Has_bubble(ComponentType type) {
        return type == ComponentType::NAND || type == ComponentType::NOR || type == ComponentType::XNOR || type == ComponentType::NOT;
    }

    // Where is this position of an unrotated component on the canvas?
    glm::vec2 To_canvas(const Component& component, const glm::vec2& size, const glm::vec2& pos) {
        const glm::vec2 corner = To_vec2(component.pos);
        switch (component.rotation) { // Like in circuit/pins.cpp, but the positions are not always on the grid
            case Rotation::down: return corner + glm::vec2(size.y - pos.y, pos.x);
            case Rotation::left: return corner + size - pos;
            case Rotation::up: return corner + glm::vec2(pos.y, size.x - pos.x);
            case Rotation::right:
            case Rotation::COUNT:
                break;
        }
        return corner + pos;
    }

    bool Is_color_lamp(const Component& component) {
        const auto* lamp = std::get_if<dCircuit::InteractionSettings>(&component.settings);
        return component.type == ComponentType::LAMP && lamp != nullptr && lamp->is_color;
    }

    bool Is_breakpoint(const Component& component) { // A lamp with "pause when on"
        const auto* lamp = std::get_if<dCircuit::InteractionSettings>(&component.settings);
        return component.type == ComponentType::LAMP && lamp != nullptr && lamp->pauses;
    }
}


namespace render {

    CanvasArea Get_screen_area(const dCircuit::Project& project, const Component& screen) {
        const circuit::ScreenPicture picture = circuit::Get_screen_picture(std::get<dCircuit::ScreenSettings>(screen.settings));
        const glm::vec2 size = To_vec2(circuit::Get_size(project, screen));
        const glm::vec2 corner = To_canvas(screen, size, {picture.x, picture.y});
        const glm::vec2 other_corner = To_canvas(screen, size, {picture.x + picture.width, picture.y + picture.height});
        return CanvasArea{glm::min(corner, other_corner), glm::abs(corner - other_corner)};
    }

    std::vector<CanvasArea> Get_key_areas(const Component& keypad) {
        const auto& settings = std::get<dCircuit::KeypadSettings>(keypad.settings);
        const glm::vec2 size = To_vec2(circuit::Get_keypad_size(settings));
        std::vector<CanvasArea> areas;
        for (const circuit::KeyArea& key : circuit::Get_key_areas(settings)) {
            const glm::vec2 corner = To_canvas(keypad, size, {key.x, key.y});
            const glm::vec2 other_corner = To_canvas(keypad, size, {key.x + key.size, key.y + key.size});
            areas.push_back(CanvasArea{glm::min(corner, other_corner), glm::abs(corner - other_corner)});
        }
        return areas;
    }

    void ComponentPainter::Add_component(const Component& component, const std::vector<PinInfo>& pins, int instance_number) {
        if (component.type == ComponentType::COMMENT) {
            this->Add_comment(component);
            return;
        }
        const glm::vec2 size = To_vec2(circuit::Get_size(this->project, component));
        const bool is_turned = dCircuit::Is_turned(component.rotation);
        const glm::vec2 canvas_size = is_turned ? glm::vec2(size.y, size.x) : size;
        const glm::vec2 corner = To_vec2(component.pos);
        this->bounds.Add(corner);
        this->bounds.Add(is_turned ? To_canvas(component, size, {0.0f, -1.5f}) : corner - glm::vec2(0.0f, 1.5f)); // With space for the title
        this->bounds.Add(corner + canvas_size);

        std::string title = component.label;
        if (const auto sprite = Get_sprite(component.type)) {
            const auto* gate = std::get_if<dCircuit::GateSettings>(&component.settings); // nullptr = a meter
            if (gate != nullptr) {
                this->Add_gate_lines(component, size);
            }
            this->scene.sprites.push_back(SpriteInstance{corner, canvas_size, *sprite, static_cast<std::uint32_t>(component.rotation)});
            if (gate != nullptr && gate->delay != 1) {
                const std::string delay_text = std::to_string(gate->delay) + " ticks";
                title = title.empty() ? delay_text : title + " (" + delay_text + ")";
            }
        } else if (std::holds_alternative<dCircuit::CableSettings>(component.settings)) {
            this->Add_cable_component(component, size, pins);
        } else {
            title = this->Add_block(component, corner, canvas_size, pins, instance_number);
        }
        if (!title.empty()) {
            // Above the component. If it is turned, the pins are there, so then the title is turned too.
            const glm::vec2 title_pos = is_turned ? To_canvas(component, size, {size.x * 0.5f, -0.75f}) : corner + glm::vec2(size.x * 0.5f, -0.75f);
            this->Add_text(title, title_pos, TEXT_SIZE, TextAlignment::CENTER, TEXT_COLOR, std::max(size.x * 2.0f, 8.0f), component.rotation);
        }
    }

    void ComponentPainter::Add_pin(const Component& component, const PinInfo& pin, std::uint32_t signal) {
        if (Has_bubble(component.type) && pin.ref.direction == PinDirection::OUTPUT) {
            const glm::vec2 size = To_vec2(circuit::Get_size(this->project, component));
            // The bubble in the sprite already looks like a pin. It only gets filled while the simulation runs.
            this->scene.pins.push_back(Make_circle(To_canvas(component, size, BUBBLE_POS), BUBBLE_SIZE, 0.0f, NO_COLOR, NO_COLOR, signal));
        } else {
            const bool is_bus = pin.bit_width > 1;
            this->scene.pins.push_back(Make_circle(To_vec2(pin.pos), is_bus ? PIN_SIZE * 1.3f : PIN_SIZE, 0.1f, PIN_COLOR, is_bus ? BUS_COLOR : DARK, signal));
        }
        this->bounds.Add(To_vec2(pin.pos));
    }

    void ComponentPainter::Add_group(const Component& group) {
        const auto& settings = std::get<dCircuit::GroupSettings>(group.settings);
        const glm::vec2 pos = To_vec2(group.pos);
        const glm::vec2 size(settings.width, settings.height);
        const float title_height = static_cast<float>(circuit::Get_group_title_height({settings.width, settings.height}));
        const bool has_color = settings.color != dCircuit::CableColor::NONE;
        const auto get_color = [&](std::uint8_t alpha) {
            Color color = has_color ? Get_cable_color(settings.color) : WIRE_COLOR;
            color.a = alpha;
            return color;
        };
        this->scene.groups.push_back(ShapeInstance{pos, size, 0.5f, 0.15f, get_color(45), get_color(220)});
        this->scene.groups.push_back(ShapeInstance{pos, glm::vec2(size.x, title_height), 0.5f, 0.0f, get_color(100), get_color(100)});
        this->font.Add_text(this->scene.group_titles, group.label, pos + glm::vec2(0.35f, 0.5f) * title_height, title_height * 0.65f,
                            TextAlignment::LEFT, TEXT_COLOR, size.x - 0.7f * title_height);
        this->bounds.Add(pos);
        this->bounds.Add(pos + size);
    }



    // Details
    void ComponentPainter::Add_comment(const Component& comment) {
        const glm::vec2 corner = To_vec2(comment.pos);
        const glm::vec2 size = To_vec2(circuit::Get_size(this->project, comment));
        this->scene.shapes.push_back(ShapeInstance{corner, size, 0.2f, 0.12f, COMMENT_COLOR, COMMENT_BORDER_COLOR});
        this->bounds.Add(corner);
        this->bounds.Add(corner + size);

        const std::vector<std::string> lines = circuit::Split_lines(comment.label);
        float y = (size.y - static_cast<float>(lines.size()) * circuit::COMMENT_LINE_HEIGHT) * 0.5f;
        for (const std::string& line : lines) {
            const glm::vec2 pos = corner + glm::vec2(circuit::COMMENT_MARGIN, y + circuit::COMMENT_LINE_HEIGHT * 0.5f);
            this->Add_text(line, pos, circuit::COMMENT_TEXT_SIZE, TextAlignment::LEFT, TEXT_COLOR, size.x - 2.0f * circuit::COMMENT_MARGIN);
            y += circuit::COMMENT_LINE_HEIGHT;
        }
    }

    // The sprites only have lines for 1 or 2 inputs. Everything else is drawn here, below the sprite.
    void ComponentPainter::Add_gate_lines(const Component& component, const glm::vec2& size) {
        const float back_x = 0.5f; // The back of the gate in the sprite
        const float line_width = 0.25f;
        const int input_count = std::get<dCircuit::GateSettings>(component.settings).input_count;
        if (input_count < 3) {
            return;
        }

        const int half = input_count / 2;
        const float middle = size.y * 0.5f;
        for (int y = -half; y <= half; y++) {
            if (y == 0 && input_count % 2 == 0) {
                continue; // No pin in the middle
            }
            const float pin_y = middle + static_cast<float>(y);
            const float end_x = y == 0 ? 1.1f : back_x; // The back of an OR is curved, so this line is longer
            this->Add_line(To_canvas(component, size, {0.0f, pin_y}), To_canvas(component, size, {end_x, pin_y}), line_width, DARK);
        }
        if (input_count > 3) { // Make the back longer, so it reaches all inputs
            const float back_top = middle - static_cast<float>(half);
            const float back_bottom = middle + static_cast<float>(half);
            this->Add_line(To_canvas(component, size, {back_x, back_top}), To_canvas(component, size, {back_x, 0.6f}), line_width, DARK);
            this->Add_line(To_canvas(component, size, {back_x, size.y - 0.6f}), To_canvas(component, size, {back_x, back_bottom}), line_width, DARK);
        }
    }

    // SPLITTER and MERGER: a solid block. The numbers of the bits are in the middle of it, next to their pins.
    void ComponentPainter::Add_cable_component(const Component& component, const glm::vec2& size, const std::vector<PinInfo>& pins) {
        const float space = 0.25f; // Above the first and below the last pin
        const glm::vec2 corner = To_canvas(component, size, {0.0f, space});
        const glm::vec2 other_corner = To_canvas(component, size, {size.x, size.y - space});
        const glm::vec2 min = glm::min(corner, other_corner);
        this->scene.shapes.push_back(ShapeInstance{min, glm::abs(corner - other_corner), 0.3f, 0.15f, CABLE_BODY_COLOR, DARK});

        const PinDirection part_direction = component.type == ComponentType::SPLITTER ? PinDirection::OUTPUT : PinDirection::INPUT;
        for (const PinInfo& pin : pins) {
            if (pin.ref.direction != part_direction) {
                continue;
            }
            const glm::vec2 middle = To_canvas(component, size, {size.x * 0.5f, static_cast<float>(pin.ref.pin) + 1.0f});
            this->Add_text(pin.name, middle, PIN_TEXT_SIZE, TextAlignment::CENTER, CABLE_TEXT_COLOR, size.x - 0.75f, component.rotation);
        }
    }

    // Everything that is just a box. "size" is with rotation. Returns the title, which is drawn above it.
    std::string ComponentPainter::Add_block(const Component& component, const glm::vec2& corner, const glm::vec2& size, const std::vector<PinInfo>& pins, int instance_number) {
        const bool is_turned = dCircuit::Is_turned(component.rotation);
        const float width = is_turned ? size.y : size.x; // Along the text
        std::string title = component.label;
        std::string text; // Inside of the box
        Color color = BLOCK_COLOR;
        float radius = 0.3f;

        switch (component.type) {
            case ComponentType::CONSTANT: {
                const auto& constant = std::get<dCircuit::ConstantSettings>(component.settings);
                if (constant.is_binary) {
                    text = util::Format_binary(constant.value, constant.bit_width); // The box is wide enough, see circuit/pins
                } else {
                    text = constant.is_hex ? util::Format_hex(constant.value, constant.bit_width) : std::to_string(constant.value);
                }
                break;
            }
            case ComponentType::CLOCK: text = "Clock"; break;
            case ComponentType::SWITCH: text = "Switch"; break;
            case ComponentType::BUTTON: text = "Button"; break;
            case ComponentType::LAMP:
                text = Is_color_lamp(component) ? "RGB" : "Lamp";
                color = LAMP_COLOR;
                radius = std::min(size.x, size.y) * 0.5f;
                break;
            case ComponentType::NUMBER_DISPLAY: text = "Number"; break;
            case ComponentType::NULL_OUTPUT: text = "Null"; break;
            case ComponentType::CABLE_NODE: color = CABLE_BODY_COLOR; break; // Looks like a part of the cables
            case ComponentType::UNDERGROUND_IN:
            case ComponentType::UNDERGROUND_OUT:
                color = CABLE_BODY_COLOR;
                title = component.label.empty() ? "?" : component.label;
                break;
            case ComponentType::MODULE_INPUT:
            case ComponentType::MODULE_OUTPUT:
                text = component.label.empty() ? "?" : component.label;
                title = "";
                color = PORT_COLOR;
                radius = std::min(size.x, size.y) * 0.5f;
                break;
            case ComponentType::RAM:
            case ComponentType::ROM:
            case ComponentType::DISK: {
                const auto& settings = std::get<dCircuit::MemorySettings>(component.settings);
                const std::string name = component.type == ComponentType::RAM ? "RAM " : (component.type == ComponentType::ROM ? "ROM " : "Disk ");
                const std::string memory_size = name + std::to_string(1 << settings.address_bits) + " x " + std::to_string(settings.data_bits);
                title = title.empty() ? memory_size : title + " (" + memory_size + ")";
                color = MEMORY_COLOR;
                break;
            }
            case ComponentType::MODULE:
                title = circuit::Get_instance_title(this->project, component, instance_number);
                color = MODULE_COLOR;
                break;
            default: break; // Has its own function
        }

        this->scene.shapes.push_back(ShapeInstance{corner, size, radius, 0.2f, color, DARK});
        if (dCircuit::Is_underground(component.type)) {
            // The dark opening: the entrance has it at the output side, the exit at the input side
            const glm::vec2 unrotated = is_turned ? glm::vec2(size.y, size.x) : size;
            const float start = component.type == ComponentType::UNDERGROUND_IN ? unrotated.x - TUNNEL_DEPTH : 0.0f;
            const glm::vec2 tunnel_corner = To_canvas(component, unrotated, {start, 0.35f});
            const glm::vec2 other_corner = To_canvas(component, unrotated, {start + TUNNEL_DEPTH, unrotated.y - 0.35f});
            const glm::vec2 min = glm::min(tunnel_corner, other_corner);
            this->scene.shapes.push_back(ShapeInstance{min, glm::abs(tunnel_corner - other_corner), 0.25f, 0.0f, TUNNEL_COLOR, TUNNEL_COLOR});
        }
        if (!text.empty()) {
            this->Add_text(text, corner + size * 0.5f, TEXT_SIZE * 0.9f, TextAlignment::CENTER, TEXT_COLOR, width - 1.0f, component.rotation);
        }
        if (Is_breakpoint(component)) {
            // A red dot in the top right corner, like a breakpoint in a code editor
            this->scene.shapes.push_back(Make_circle(corner + glm::vec2(size.x - 0.3f, 0.3f), 0.7f, 0.12f, BREAKPOINT_COLOR, DARK));
        }

        if (component.type == ComponentType::SCREEN) {
            this->Add_screen_picture(component);
        } else if (component.type == ComponentType::KEYPAD) {
            this->Add_keys(component);
        }
        this->Add_pin_names(component, corner, width * 0.5f - 0.8f, pins);
        return title;
    }

    void ComponentPainter::Add_screen_picture(const Component& screen) {
        const auto& settings = std::get<dCircuit::ScreenSettings>(screen.settings);
        const CanvasArea area = Get_screen_area(this->project, screen);
        this->scene.shapes.push_back(ShapeInstance{area.pos, area.size, 0.0f, 0.0f, DARK_SCREEN_COLOR, DARK_SCREEN_COLOR});
        const bool is_turned = dCircuit::Is_turned(screen.rotation); // The text too
        const float width = is_turned ? area.size.y : area.size.x;
        const float height = is_turned ? area.size.x : area.size.y;
        const std::string text = std::to_string(settings.Get_width()) + " x " + std::to_string(settings.Get_height());
        this->Add_text(text, area.pos + area.size * 0.5f, std::min(TEXT_SIZE, height * 0.8f), TextAlignment::CENTER, SCREEN_TEXT_COLOR, width * 0.8f, screen.rotation);
    }

    void ComponentPainter::Add_keys(const Component& keypad) {
        const std::vector<std::string> labels = circuit::Get_key_labels(std::get<dCircuit::KeypadSettings>(keypad.settings));
        const std::vector<CanvasArea> areas = Get_key_areas(keypad);
        for (std::size_t i = 0; i < areas.size(); i++) {
            const CanvasArea& key = areas[i];
            this->scene.shapes.push_back(ShapeInstance{key.pos + KEY_SPACE, key.size - 2.0f * KEY_SPACE, 0.3f, 0.1f, KEY_COLOR, DARK});
            const float side = key.size.x; // Keys are squares
            this->Add_text(labels[i], key.pos + key.size * 0.5f, std::min(TEXT_SIZE, side * 0.45f), TextAlignment::CENTER, TEXT_COLOR, side - 0.6f, keypad.rotation);
        }
    }

    // Inside of the box, next to the pin
    void ComponentPainter::Add_pin_names(const Component& component, const glm::vec2& corner, float max_width, const std::vector<PinInfo>& pins) {
        for (const PinInfo& pin : pins) {
            const glm::vec2 pos = To_vec2(pin.pos);
            if (dCircuit::Is_turned(component.rotation)) { // The text goes from the inputs to the outputs, like always
                const bool is_input = pin.ref.direction == PinDirection::INPUT;
                const TextAlignment alignment = is_input ? TextAlignment::LEFT : TextAlignment::RIGHT;
                const float to_outputs = component.rotation == Rotation::down ? 1.0f : -1.0f;
                const glm::vec2 offset(0.0f, is_input ? 0.5f * to_outputs : -0.5f * to_outputs);
                this->Add_text(pin.name, pos + offset, PIN_TEXT_SIZE, alignment, PIN_TEXT_COLOR, max_width, component.rotation);
            } else if (pos.x == corner.x) { // On the left border
                this->Add_text(pin.name, pos + glm::vec2(0.5f, 0.0f), PIN_TEXT_SIZE, TextAlignment::LEFT, PIN_TEXT_COLOR, max_width);
            } else {
                this->Add_text(pin.name, pos - glm::vec2(0.5f, 0.0f), PIN_TEXT_SIZE, TextAlignment::RIGHT, PIN_TEXT_COLOR, max_width);
            }
        }
    }

    void ComponentPainter::Add_line(const glm::vec2& start, const glm::vec2& end, float thickness, const Color& color) {
        this->scene.lines.push_back(LineInstance{start, end, thickness, color});
    }

    void ComponentPainter::Add_text(const std::string& text, const glm::vec2& pos, float size, TextAlignment alignment, const Color& color, float max_width, Rotation rotation) {
        this->font.Add_text(this->scene.glyphs, text, pos, size, alignment, color, max_width, rotation);
    }
}
