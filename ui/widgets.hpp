#pragma once

#include <optional>
#include <string>

#include "imgui/imgui.h"

#include "../data_classes/data_circuit.hpp"

// Small things that several panels need

namespace ui {

    const ImVec4 ERROR_TEXT_COLOR = ImVec4(0.8f, 0.1f, 0.1f, 1.0f);
    const ImVec4 READY_TEXT_COLOR = ImVec4(0.0f, 0.5f, 0.2f, 1.0f);
    const ImVec4 WARNING_TEXT_COLOR = ImVec4(0.6f, 0.4f, 0.0f, 1.0f);

    // Like ImGui::InputText, but for a std::string
    bool Input_text(const char* label, std::string& text, ImGuiInputTextFlags flags = 0);

    void Error_text(const std::string& text); // Draws nothing if it is empty

    // All 16 colors as small buttons, and one for no color. Returns what the user has clicked on.
    std::optional<dCircuit::CableColor> Color_palette(std::optional<dCircuit::CableColor> current_color);

    const char* Get_type_name(dCircuit::ComponentType type); // For the user, for example "Number Display"
}
