#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "imgui/imgui.h"

#include "../data_classes/data_circuit.hpp"

// Small things that several panels need

namespace ui {

    const ImVec4 ERROR_TEXT_COLOR = ImVec4(0.8f, 0.1f, 0.1f, 1.0f);
    const ImVec4 READY_TEXT_COLOR = ImVec4(0.0f, 0.5f, 0.2f, 1.0f);
    const ImVec4 WARNING_TEXT_COLOR = ImVec4(0.6f, 0.4f, 0.0f, 1.0f);
    const ImVec4 INFO_TEXT_COLOR = ImVec4(0.4f, 0.4f, 0.4f, 1.0f);

    enum class NumberFormat : std::uint8_t {
        HEXADECIMAL,
        DECIMAL,
        BINARY,
        COUNT
    };
    void Number_format_combo(const char* label, NumberFormat& format); // To choose one

    // Like ImGui::InputText, but for a std::string
    bool Input_text(const char* label, std::string& text, ImGuiInputTextFlags flags = 0);
    bool Input_text_lines(const char* label, std::string& text, const ImVec2& size, ImGuiInputTextFlags flags = 0); // With more than one line

    void Error_text(const std::string& text); // Draws nothing if it is empty

    // All 16 colors as small buttons, and one for no color. Returns what the user has clicked on.
    std::optional<dCircuit::CableColor> Color_palette(std::optional<dCircuit::CableColor> current_color);

    std::string Format_number(std::uint64_t number); // 1234567 -> "1 234 567"
    std::string Format_word(std::uint64_t word, int bit_width, NumberFormat format); // All words with the same width have the same length
    std::string Format_value(std::uint64_t value, int bit_width); // Decimal, hexadecimal and binary in 3 lines
    std::optional<std::uint64_t> Text_to_value(std::string text); // Understands 12, 0xC and 0b1100

    const char* Get_type_name(dCircuit::ComponentType type); // For the user, for example "Number Display"
}
