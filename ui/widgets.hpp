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
    bool Input_text_with_hint(const char* label, const char* hint, std::string& text, ImGuiInputTextFlags flags = 0); // "hint" is visible while it is empty
    bool Input_text_lines(const char* label, std::string& text, const ImVec2& size, ImGuiInputTextFlags flags = 0); // With more than one line

    bool Search_field(const char* hint, std::string& text); // "hint" is visible while it is empty. Returns true if the user pressed enter.

    void Error_text(const std::string& text); // Draws nothing if it is empty

    // Popups in the middle of the window, which have to be answered before anything else works
    bool Begin_popup(const char* title, bool& should_open); // If it returns true, call ImGui::EndPopup at the end. "should_open" is set to false again.
    bool Cancel_button();                                   // Also true if the user pressed escape
    bool Path_field(std::string& path_text, const std::string& error); // To type a path. Returns true if the user pressed enter.
    bool Is_any_popup_open();

    // All 16 colors as small buttons, and one for no color. Returns what the user has clicked on.
    std::optional<dCircuit::CableColor> Color_palette(std::optional<dCircuit::CableColor> current_color);

    std::string Format_number(std::uint64_t number); // 1234567 -> "1 234 567"
    std::string Format_count(std::size_t count, const std::string& name); // "1 input" or "3 inputs"
    std::string Format_word(std::uint64_t word, int bit_width, NumberFormat format); // All words with the same width have the same length

    // Understands 12, 0xC and 0b1100. If it is not a number or does not fit, it returns nothing and "error" says why.
    std::optional<std::uint64_t> Text_to_value(std::string text, int bit_width, std::string& error);

    const char* Get_type_name(dCircuit::ComponentType type); // For the user, for example "Number Display"
}
