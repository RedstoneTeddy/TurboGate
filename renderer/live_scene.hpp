#pragma once

#include <cstdint>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "canvas_types.hpp"
#include "font.hpp"

namespace render {

    // The color of a wire or pin with this value
    Color Get_signal_color(std::uint64_t value, bool has_blue_low); // Wide cables are blue if all bits are 0, others are gray

    struct LiveComponent { // A component that looks different depending on its value
        const dCircuit::Component* component = nullptr;
        glm::vec2 pos; // On the canvas, so with rotation
        glm::vec2 size;
        std::uint64_t value = 0;
        int bit_width = 1;
    };

    bool Is_live(dCircuit::ComponentType type); // Switches, lamps...
    Color Get_lamp_color(std::uint64_t value); // Of a color lamp: 0xRGB with 4 bits per color

    // Switches, lamps and displays with their current value. It is drawn on top of the normal scene.
    CanvasScene Build_live_scene(const std::vector<LiveComponent>& components, const Font& font);
    void Add_pressed_key(CanvasScene& scene, const glm::vec2& pos, const glm::vec2& size); // The key of a keypad that the mouse holds
}
