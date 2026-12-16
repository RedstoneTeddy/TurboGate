#pragma once

#include <string>

#include "imgui/imgui.h"

#include "../data_classes/data_circuit.hpp"

// Small things that several panels need

namespace ui {

    const ImVec4 ERROR_TEXT_COLOR = ImVec4(0.8f, 0.1f, 0.1f, 1.0f);
    const ImVec4 WARNING_TEXT_COLOR = ImVec4(0.6f, 0.4f, 0.0f, 1.0f);

    // Like ImGui::InputText, but for a std::string
    bool Input_text(const char* label, std::string& text, ImGuiInputTextFlags flags = 0);

    void Error_text(const std::string& text); // Draws nothing if it is empty

    const char* Get_type_name(dCircuit::ComponentType type); // For the user, for example "Number Display"
}
