#pragma once

#include <cstdint>
#include <optional>

#include <glad/glad.h>

#include "../data_classes/data_circuit.hpp"

namespace render {

    // Which sprite shows this component? Returns nothing for components which are drawn by code.
    std::optional<std::uint32_t> Get_sprite(dCircuit::ComponentType type);

    /**
     * @brief All sprites from assets/gates/ in one texture. Every sprite is one layer of it.
     *
     * The sprites can have any size, but all of them need the same one.
     */
    class SpriteTexture {
    public:
        SpriteTexture();
        ~SpriteTexture();
        SpriteTexture(const SpriteTexture&) = delete;
        SpriteTexture& operator=(const SpriteTexture&) = delete;

        void Bind() const;

    private:
        GLuint texture = 0;
    };
}
