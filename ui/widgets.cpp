#include "widgets.hpp"

#include <array>
#include <utility>

// "Library-private" functions
namespace {
    // This needs (!) to line up with dCircuit::ComponentType
    constexpr std::array<const char*, std::to_underlying(dCircuit::ComponentType::COUNT)> type_names = {
        "AND", "OR", "XOR", "NAND", "NOR", "XNOR", "NOT", "Buffer",
        "Splitter", "Merger",
        "Constant", "Clock",
        "RAM", "ROM",
        "Switch", "Button", "Lamp", "Number Display",
        "Module Input", "Module Output", "Module"
    };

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

    void Error_text(const std::string& text) {
        if (!text.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ERROR_TEXT_COLOR);
            ImGui::TextWrapped("%s", text.c_str());
            ImGui::PopStyleColor();
        }
    }

    const char* Get_type_name(dCircuit::ComponentType type) {
        return type_names[std::to_underlying(type)];
    }
}
