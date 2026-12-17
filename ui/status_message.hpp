#pragma once

#include <string>

#include "imgui/imgui.h"

namespace ui {

    /**
     * @brief A short text in the status bar. It disappears by itself after a few seconds.
     */
    class StatusMessage {
    public:
        void Show(const std::string& new_text, bool is_new_error) {
            this->text = new_text;
            this->is_error = is_new_error;
            this->end_time = ImGui::GetTime() + (is_new_error ? 15.0 : 4.0);
        }

        bool Is_visible() const { return ImGui::GetTime() < this->end_time; }
        bool Is_error() const { return this->is_error; }
        const std::string& Get_text() const { return this->text; }

    private:
        std::string text;
        bool is_error = false;
        double end_time = 0.0;
    };
}
