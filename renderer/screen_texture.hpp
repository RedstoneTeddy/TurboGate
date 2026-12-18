#pragma once

#include <cstdint>
#include <vector>

#include <glad/glad.h>

#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_simulation.hpp"
#include "canvas_mesh.hpp"
#include "canvas_types.hpp"
#include "component_painter.hpp"

namespace render {

    /**
     * @brief The picture of one screen in the running simulation. It is drawn like a sprite, see CanvasRenderer::Draw_screen.
     */
    class ScreenTexture {
    public:
        ScreenTexture(const CanvasArea& area, dCircuit::Rotation rotation, dCircuit::ScreenColor new_color);
        ~ScreenTexture();
        ScreenTexture(const ScreenTexture&) = delete;
        ScreenTexture& operator=(const ScreenTexture&) = delete;

        void Update(const dSim::ScreenImage& image); // Does nothing if it already shows this picture
        void Draw() const;                           // With the shader for sprites

    private:
        GLuint texture = 0;
        InstanceBuffer quad; // One SpriteInstance
        dCircuit::ScreenColor color;
        std::uint64_t seen_revision = 0; // 0 = it has no picture yet
        std::vector<Color> colors;       // Only here to use the same memory again
    };
}
