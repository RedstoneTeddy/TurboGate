#pragma once

#include <string>
#include <vector>

#include <glad/glad.h>

namespace render {

    struct Image {
        int width = 0;
        int height = 0;
        std::vector<unsigned char> pixels; // RGBA. The color is already multiplied with alpha, so there are no dark edges when it is drawn smaller
    };

    Image Load_image(const std::string& asset_name); // A PNG, for example "gates/and.png"

    /**
     * @brief A small picture for the toolbar.
     */
    class Icon {
    public:
        explicit Icon(const std::string& asset_name);
        ~Icon();
        Icon(const Icon&) = delete;
        Icon& operator=(const Icon&) = delete;

        GLuint Get_texture() const { return this->texture; }

    private:
        GLuint texture = 0;
    };
}
