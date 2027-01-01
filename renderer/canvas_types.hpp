#pragma once

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

#include "../data_classes/data_circuit.hpp"

// Everything the canvas can draw. The positions and sizes are in grid units.

namespace render {

    struct Color { // RGBA, each in the range [0, 255]
        std::uint8_t r = 0;
        std::uint8_t g = 0;
        std::uint8_t b = 0;
        std::uint8_t a = 255;
    };

    // These structs are sent to the GPU exactly as they are, one per shape.
    // They need (!) to line up with the attributes in canvas_mesh.cpp.
    //
    // "signal" says which signal of CanvasScene::signals gives this thing its color while the simulation runs.
    // 0 = none, 1 = signals[0], 2 = signals[1]...
    struct LineInstance {
        glm::vec2 start;
        glm::vec2 end;
        float thickness;
        Color color;
        std::uint32_t signal = 0;
        Color stripe_color{0, 0, 0, 0}; // Every second stripe has this color, and the others the normal one. Transparent = no stripes
    };

    struct ShapeInstance { // A rectangle with round corners. Radius = half of the size gives a circle
        glm::vec2 pos;
        glm::vec2 size;
        float corner_radius;
        float border_width;
        Color fill_color;
        Color border_color;
        std::uint32_t signal = 0; // For the whole shape, not only for the border
    };

    // A circle with this diameter
    inline ShapeInstance Make_circle(const glm::vec2& middle, float size, float border_width, const Color& fill_color, const Color& border_color, std::uint32_t signal = 0) {
        return ShapeInstance{middle - size * 0.5f, glm::vec2(size), size * 0.5f, border_width, fill_color, border_color, signal};
    }

    // How the user wants to see the circuit. Changing these needs a new scene.
    struct SceneOptions {
        bool delay_inside_buffers = false; // A buffer with a longer delay shows the number of ticks inside of it, and not above it
        bool operator==(const SceneOptions& other) const = default;
    };

    struct SpriteInstance {
        glm::vec2 pos;
        glm::vec2 size;
        std::uint32_t sprite;   // See sprites.hpp. For a texture: the layer.
        std::uint32_t rotation; // Same numbers as dCircuit::Rotation
    };

    struct GlyphInstance { // One letter
        glm::vec2 pos;
        glm::vec2 size;
        glm::vec2 uv_min; // Position in the font texture
        glm::vec2 uv_max;
        Color color;
        std::uint32_t rotation = 0; // Same numbers as dCircuit::Rotation
    };

    struct SceneSignal {
        dCircuit::PinInfo pin;        // Which pin has the value (position and name are empty)
        bool has_cable_color = false; // Then "off" is always gray, so it does not look like the color of the user
    };

    /**
     * @brief Everything that is visible in one module. The vectors are drawn in this order.
     */
    struct CanvasScene {
        std::vector<ShapeInstance> groups; // These two are drawn with Draw_groups, behind everything else
        std::vector<GlyphInstance> group_titles;
        std::vector<LineInstance> lines;
        std::vector<ShapeInstance> shapes;
        std::vector<SpriteInstance> sprites;
        std::vector<ShapeInstance> pins; // Own list, because they are skipped when zoomed out
        std::vector<GlyphInstance> glyphs;
        std::vector<SceneSignal> signals;

        // The rectangle around everything
        glm::vec2 min{0.0f, 0.0f};
        glm::vec2 max{0.0f, 0.0f};
    };

    inline glm::vec2 To_vec2(const dCircuit::GridPos& pos) {
        return glm::vec2(pos.x, pos.y);
    }

    struct Camera { // One per open tab
        glm::dvec2 center{0.0, 0.0}; // The grid position in the middle of the canvas
        double zoom = 20.0;          // Pixels per grid unit
    };

    const double MIN_ZOOM = 0.02;
    const double MAX_ZOOM = 400.0;
}
