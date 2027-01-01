#include "widgets.hpp"

#include <array>
#include <charconv>
#include <format>
#include <utility>

#include "../data_classes/data_simulation.hpp"
#include "../renderer/colors.hpp"

// "Library-private" functions
namespace {
    // This needs (!) to line up with dCircuit::ComponentType
    constexpr std::array<const char*, std::to_underlying(dCircuit::ComponentType::COUNT)> type_names = {
        "AND", "OR", "XOR", "NAND", "NOR", "XNOR", "NOT", "Buffer",
        "Splitter", "Merger", "Cable Node", "Underground Entrance", "Underground Exit",
        "Constant", "Clock",
        "RAM", "ROM", "Disk",
        "Switch", "Button", "Keypad", "Lamp", "Number Display", "Meter", "Null Output", "Screen",
        "Module Input", "Module Output", "Module",
        "Group", "Comment"
    };

    // This needs (!) to line up with ui::NumberFormat
    constexpr std::array<const char*, std::to_underlying(ui::NumberFormat::COUNT)> format_names = {"Hex", "Decimal", "Binary"};

    // Makes the string longer while the user types. ImGui itself only knows char arrays.
    int Resize_text(ImGuiInputTextCallbackData* data) {
        if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
            std::string* text = static_cast<std::string*>(data->UserData);
            text->resize(static_cast<std::size_t>(data->BufTextLen));
            data->Buf = text->data();
        }
        return 0;
    }
}


namespace ui {

    bool Input_text(const char* label, std::string& text, ImGuiInputTextFlags flags) {
        return ImGui::InputText(label, text.data(), text.capacity() + 1, flags | ImGuiInputTextFlags_CallbackResize, Resize_text, &text);
    }

    bool Input_text_with_hint(const char* label, const char* hint, std::string& text, ImGuiInputTextFlags flags) {
        return ImGui::InputTextWithHint(label, hint, text.data(), text.capacity() + 1, flags | ImGuiInputTextFlags_CallbackResize, Resize_text, &text);
    }

    bool Input_text_lines(const char* label, std::string& text, const ImVec2& size, ImGuiInputTextFlags flags) {
        return ImGui::InputTextMultiline(label, text.data(), text.capacity() + 1, size, flags | ImGuiInputTextFlags_CallbackResize, Resize_text, &text);
    }

    bool Search_field(const char* hint, std::string& text) {
        const ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CallbackResize;
        return ImGui::InputTextWithHint("##search", hint, text.data(), text.capacity() + 1, flags, Resize_text, &text);
    }

    void Error_text(const std::string& text) {
        if (!text.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ERROR_TEXT_COLOR);
            ImGui::TextWrapped("%s", text.c_str());
            ImGui::PopStyleColor();
        }
    }

    bool Begin_popup(const char* title, bool& should_open) {
        if (std::exchange(should_open, false)) {
            ImGui::OpenPopup(title);
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        return ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    }

    bool Cancel_button() {
        return ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
    }

    bool Path_field(std::string& path_text, const std::string& error) {
        const float width = ImGui::GetFontSize() * 40.0f;
        ImGui::SetNextItemWidth(width);
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        const bool pressed_enter = Input_text("##path", path_text, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PushTextWrapPos(width);
        Error_text(error);
        ImGui::PopTextWrapPos();
        return pressed_enter;
    }

    bool Is_any_popup_open() {
        return ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    }

    std::optional<dCircuit::CableColor> Color_palette(std::optional<dCircuit::CableColor> current_color) {
        const int colors_per_row = 4;
        std::optional<dCircuit::CableColor> clicked;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x * 0.5f, ImGui::GetStyle().ItemSpacing.x * 0.5f));
        for (int i = 1; i < std::to_underlying(dCircuit::CableColor::COUNT); i++) {
            const dCircuit::CableColor color = static_cast<dCircuit::CableColor>(i);
            const render::Color rgb = render::Get_cable_color(color);
            const std::string name(dCircuit::cable_color_names[static_cast<std::size_t>(i)]);
            if (i % colors_per_row != 1) {
                ImGui::SameLine();
            }
            const bool is_current = color == current_color;
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, is_current ? 3.0f : 0.0f);
            ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetStyleColorVec4(ImGuiCol_Text));
            if (ImGui::ColorButton(name.c_str(), ImVec4(rgb.r / 255.0f, rgb.g / 255.0f, rgb.b / 255.0f, 1.0f), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop,
                                   ImVec2(ImGui::GetFrameHeight() * 1.4f, ImGui::GetFrameHeight()))) {
                clicked = color;
            }
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
            ImGui::SetItemTooltip("%s", name.c_str());
        }
        ImGui::PopStyleVar();
        ImGui::BeginDisabled(current_color == dCircuit::CableColor::NONE);
        if (ImGui::Button("No Color")) {
            clicked = dCircuit::CableColor::NONE;
        }
        ImGui::EndDisabled();
        return clicked;
    }

    void Number_format_combo(const char* label, NumberFormat& format) {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        if (ImGui::BeginCombo(label, format_names[std::to_underlying(format)])) {
            for (std::size_t i = 0; i < format_names.size(); i++) {
                if (ImGui::Selectable(format_names[i], i == std::to_underlying(format))) {
                    format = static_cast<NumberFormat>(i);
                }
            }
            ImGui::EndCombo();
        }
    }

    std::string Format_number(std::uint64_t number) {
        std::string text = std::to_string(number);
        for (std::size_t i = text.size(); i > 3; i -= 3) {
            text.insert(i - 3, " ");
        }
        return text;
    }

    std::string Format_count(std::size_t count, const std::string& name) {
        return std::format("{} {}{}", count, name, count == 1 ? "" : "s");
    }

    std::string Format_word(std::uint64_t word, int bit_width, NumberFormat format) {
        switch (format) {
            case NumberFormat::HEXADECIMAL: return std::format("{:0{}X}", word, (bit_width + 3) / 4);
            case NumberFormat::BINARY: return std::format("{:0{}b}", word, bit_width);
            case NumberFormat::DECIMAL:
            case NumberFormat::COUNT:
                break;
        }
        return std::format("{:>{}}", word, std::to_string(dSim::Get_bit_mask(bit_width)).size());
    }

    std::optional<std::uint64_t> Text_to_value(std::string text, int bit_width, std::string& error) {
        std::erase(text, ' ');
        int base = 10;
        if (text.starts_with("0x") || text.starts_with("0X")) {
            base = 16;
        } else if (text.starts_with("0b") || text.starts_with("0B")) {
            base = 2;
        }
        const char* start = text.data() + (base == 10 ? 0 : 2);
        const char* end = text.data() + text.size();
        std::uint64_t value = 0;
        const auto result = std::from_chars(start, end, value, base);
        const bool is_huge = result.ec == std::errc::result_out_of_range; // Not even 64 bits are enough
        if (result.ptr != end || (result.ec != std::errc() && !is_huge)) {
            error = "Write a number like 12, 0xC or 0b1100";
            return std::nullopt;
        }
        if (is_huge || value > dSim::Get_bit_mask(bit_width)) {
            error = std::format("The biggest value is {}", dSim::Get_bit_mask(bit_width));
            return std::nullopt;
        }
        return value;
    }

    const char* Get_type_name(dCircuit::ComponentType type) {
        return type_names[std::to_underlying(type)];
    }
}
