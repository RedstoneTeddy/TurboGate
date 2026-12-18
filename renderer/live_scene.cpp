#include "live_scene.hpp"

#include <algorithm>
#include <string>

#include "../utilities/text.hpp"
#include "colors.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    const render::Color HIGH_COLOR = {0, 190, 75};

    const render::Color OFF_COLOR = {236, 237, 241};
    const render::Color ON_COLOR = {176, 240, 194};
    const render::Color OFF_KNOB_COLOR = {165, 168, 180};
    const render::Color LAMP_ON_COLOR = {255, 214, 40};
    const render::Color LAMP_OFF_COLOR = {214, 215, 221};
    const render::Color SCREEN_COLOR = {32, 38, 40};
    const render::Color DIGIT_COLOR = {120, 250, 150};
    const render::Color WHITE = {255, 255, 255};
    const float SPACE = 0.3f; // To the edge of the component, so the border and the pins stay visible

    void Add_circle(render::CanvasScene& scene, const glm::vec2& middle, float radius, const render::Color& color) {
        scene.shapes.push_back(render::Make_circle(middle, radius * 2.0f, 0.0f, color, color));
    }

    void Add_component(render::CanvasScene& scene, const render::LiveComponent& live, const render::Font& font) {
        const glm::vec2 middle = live.pos + live.size * 0.5f;
        const glm::vec2 inner_size = live.size - 2.0f * SPACE;
        const float small_side = std::min(live.size.x, live.size.y);
        const bool is_on = live.value != 0;
        const bool is_bus = live.bit_width > 1;

        const auto add_background = [&](const render::Color& color, float radius) {
            scene.shapes.push_back(render::ShapeInstance{live.pos + SPACE, inner_size, radius, 0.0f, color, color});
        };
        const auto add_text = [&](const std::string& text, const render::Color& color) {
            font.Add_text(scene.glyphs, text, middle, 1.0f, render::TextAlignment::CENTER, color, std::max(live.size.x, live.size.y) - 1.0f, live.component->rotation);
        };
        const std::string number = std::to_string(live.value);

        switch (live.component->type) {
            case ComponentType::SWITCH:
                add_background(is_bus && is_on ? ON_COLOR : OFF_COLOR, 0.1f);
                if (is_bus) {
                    add_text(number, render::TEXT_COLOR);
                } else {
                    const bool is_upright = live.size.y > live.size.x; // The component is rotated
                    const glm::vec2 size = is_upright ? glm::vec2(1.0f, 1.8f) : glm::vec2(1.8f, 1.0f);
                    const glm::vec2 knob_offset = is_upright ? glm::vec2(0.0f, -0.4f) : glm::vec2(0.4f, 0.0f); // If it is on
                    const render::Color color = is_on ? HIGH_COLOR : OFF_KNOB_COLOR;
                    scene.shapes.push_back(render::ShapeInstance{middle - size * 0.5f, size, 0.5f, 0.0f, color, color});
                    Add_circle(scene, middle + (is_on ? knob_offset : -knob_offset), 0.36f, WHITE);
                }
                break;
            case ComponentType::BUTTON:
                add_background(OFF_COLOR, 0.1f);
                Add_circle(scene, middle, is_on ? 0.5f : 0.6f, is_on ? HIGH_COLOR : OFF_KNOB_COLOR); // Smaller = pressed
                break;
            case ComponentType::LAMP:
                if (const auto* lamp = std::get_if<dCircuit::InteractionSettings>(&live.component->settings); lamp != nullptr && lamp->is_color) {
                    add_background(render::Get_lamp_color(live.value), small_side * 0.5f - SPACE);
                    break;
                }
                add_background(is_on ? LAMP_ON_COLOR : LAMP_OFF_COLOR, small_side * 0.5f - SPACE);
                if (is_bus) {
                    add_text(number, render::TEXT_COLOR);
                }
                break;
            case ComponentType::NUMBER_DISPLAY: {
                const auto* display = std::get_if<dCircuit::InteractionSettings>(&live.component->settings);
                add_background(SCREEN_COLOR, 0.1f);
                add_text(display != nullptr && display->is_hex ? util::Format_hex(live.value, live.bit_width) : number, DIGIT_COLOR);
                break;
            }
            case ComponentType::CLOCK:
                add_background(is_on ? ON_COLOR : OFF_COLOR, 0.1f);
                add_text("Clock", render::TEXT_COLOR);
                break;
            case ComponentType::MODULE_INPUT:
            case ComponentType::MODULE_OUTPUT: {
                add_background(is_on ? ON_COLOR : OFF_COLOR, small_side * 0.5f - SPACE);
                const std::string& label = live.component->label;
                add_text(is_bus ? label + (label.empty() ? "" : " = ") + number : label, render::TEXT_COLOR);
                break;
            }
            default:
                break; // Is_live is false for everything else
        }
    }
}


namespace render {

    Color Get_signal_color(std::uint64_t value, bool has_blue_low) {
        if (value != 0) {
            return HIGH_COLOR;
        }
        return has_blue_low ? BUS_COLOR : WIRE_COLOR; // The same as without the simulation
    }

    Color Get_lamp_color(std::uint64_t value) {
        const auto channel = [value](int shift) { return static_cast<std::uint8_t>(((value >> shift) & 0xF) * 17); }; // 0xF -> 255
        return Color{channel(8), channel(4), channel(0)};
    }

    bool Is_live(ComponentType type) {
        switch (type) {
            case ComponentType::SWITCH:
            case ComponentType::BUTTON:
            case ComponentType::LAMP:
            case ComponentType::NUMBER_DISPLAY:
            case ComponentType::CLOCK:
            case ComponentType::MODULE_INPUT:
            case ComponentType::MODULE_OUTPUT: return true;
            default: return false;
        }
    }

    void Add_pressed_key(CanvasScene& scene, const glm::vec2& pos, const glm::vec2& size) {
        Color color = HIGH_COLOR;
        color.a = 110; // The label of the key stays visible
        scene.shapes.push_back(ShapeInstance{pos + 0.15f, size - 0.3f, 0.3f, 0.0f, color, color});
    }

    CanvasScene Build_live_scene(const std::vector<LiveComponent>& components, const Font& font) {
        CanvasScene scene;
        for (const LiveComponent& component : components) {
            Add_component(scene, component, font);
        }
        return scene;
    }
}
