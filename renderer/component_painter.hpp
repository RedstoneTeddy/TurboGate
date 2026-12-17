#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "canvas_types.hpp"
#include "font.hpp"

namespace render {

    struct Bounds { // The rectangle around everything that was added to it
        glm::vec2 min{std::numeric_limits<float>::max()};
        glm::vec2 max{std::numeric_limits<float>::lowest()};

        bool Is_empty() const { return this->min.x > this->max.x; }
        void Add(const glm::vec2& pos) {
            this->min = glm::min(this->min, pos);
            this->max = glm::max(this->max, pos);
        }
    };

    struct ScreenArea { // Where the picture of a screen is on the canvas, with rotation
        glm::vec2 pos;
        glm::vec2 size;
    };
    ScreenArea Get_screen_area(const dCircuit::Project& project, const dCircuit::Component& screen);

    /**
     * @brief Knows how every type of component looks like, and adds its shapes to a scene. It knows nothing about wires.
     * "scene" and "bounds" have to exist longer than the painter.
     */
    class ComponentPainter {
    public:
        ComponentPainter(const dCircuit::Project& project, const Font& font, CanvasScene& scene, Bounds& bounds) : project(project), font(font), scene(scene), bounds(bounds) {}

        // Everything except groups, and without the pins. "instance_number" is for modules, see circuit/instances.hpp
        void Add_component(const dCircuit::Component& component, const std::vector<dCircuit::PinInfo>& pins, int instance_number);
        void Add_pin(const dCircuit::Component& component, const dCircuit::PinInfo& pin, std::uint32_t signal);
        void Add_group(const dCircuit::Component& group); // Groups that are added later are in front of the others

    private:
        void Add_comment(const dCircuit::Component& comment);
        void Add_gate_lines(const dCircuit::Component& component, const glm::vec2& size);
        void Add_cable_component(const dCircuit::Component& component, const glm::vec2& size, const std::vector<dCircuit::PinInfo>& pins);
        std::string Add_block(const dCircuit::Component& component, const glm::vec2& corner, const glm::vec2& size, const std::vector<dCircuit::PinInfo>& pins, int instance_number);
        void Add_screen_picture(const dCircuit::Component& screen); // Without the simulation it is just dark
        void Add_pin_names(const dCircuit::Component& component, const glm::vec2& corner, float max_width, const std::vector<dCircuit::PinInfo>& pins);
        void Add_line(const glm::vec2& start, const glm::vec2& end, float thickness, const Color& color);
        void Add_text(const std::string& text, const glm::vec2& pos, float size, TextAlignment alignment, const Color& color, float max_width,
                      dCircuit::Rotation rotation = dCircuit::Rotation::right);

        const dCircuit::Project& project;
        const Font& font;
        CanvasScene& scene;
        Bounds& bounds;
    };
}
