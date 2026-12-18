#include "keyboard_capture.hpp"

#include <algorithm>
#include <array>
#include <cctype>

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"

#include "../circuit/keypad.hpp"

// "Library-private" functions
namespace {
    const double PRESSED_SECONDS = 0.15; // How long a key looks pressed

    struct NamedKey {
        ImGuiKey key;
        const char* name; // Like the names in circuit::Get_ascii_code
    };
    // Keys that do not type a visible letter
    const std::array<NamedKey, 13> NAMED_KEYS = {{
        {ImGuiKey_Space, "Space"}, {ImGuiKey_Enter, "Enter"}, {ImGuiKey_KeypadEnter, "Enter"}, {ImGuiKey_Backspace, "Back"},
        {ImGuiKey_Tab, "Tab"}, {ImGuiKey_Escape, "Esc"}, {ImGuiKey_Delete, "Del"}, {ImGuiKey_LeftShift, "Shift"}, {ImGuiKey_RightShift, "Shift"},
        {ImGuiKey_LeftArrow, "Left"}, {ImGuiKey_UpArrow, "Up"}, {ImGuiKey_RightArrow, "Right"}, {ImGuiKey_DownArrow, "Down"}
    }};

    std::string To_lower(std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](char letter) { return static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); });
        return text;
    }
}


namespace ui {

    void KeyboardCapture::Update(sim::Simulation& simulation, const dCircuit::Project& project, bool is_canvas_focused) {
        if (!simulation.Is_active()) {
            this->keypads.clear();
            this->lower_labels.clear();
            this->pressed_keys.clear();
            this->seen_start_count = 0;
        } else if (this->seen_start_count != simulation.Get_start_count()) { // Nothing can be edited while it is active, so once per start is enough
            this->seen_start_count = simulation.Get_start_count();
            this->keypads = simulation.Find_keyboard_keypads(project);
            this->lower_labels.clear();
            for (const sim::KeyboardKeypad& keypad : this->keypads) {
                for (const std::string& label : keypad.labels) {
                    this->lower_labels.insert(To_lower(label));
                }
            }
        }
        const double now = ImGui::GetTime();
        std::erase_if(this->pressed_keys, [now](const PressedKey& key) { return now - key.time > PRESSED_SECONDS; });

        const ImGuiIO& io = ImGui::GetIO();
        this->is_capturing = !this->keypads.empty() && is_canvas_focused && !io.WantTextInput;
        if (!this->is_capturing) {
            return;
        }
        for (const ImWchar letter : io.InputQueueCharacters) {
            if (letter > ' ') { // A space comes as the key "Space"
                char text[5] = {};
                ImTextCharToUtf8(text, letter);
                this->Press(simulation, text);
            }
        }
        if (io.KeyCtrl || io.KeyAlt || io.KeySuper) {
            return; // Ctrl+S and so on are shortcuts
        }
        for (const NamedKey& named : NAMED_KEYS) {
            if (ImGui::IsKeyPressed(named.key)) { // Also repeats while it is held down, like in a text field
                this->Press(simulation, named.name);
            }
        }
    }

    bool KeyboardCapture::Catches(const std::string& name) const {
        return this->is_capturing && this->lower_labels.contains(To_lower(name));
    }

    void KeyboardCapture::Press(sim::Simulation& simulation, const std::string& name) {
        for (const sim::KeyboardKeypad& keypad : this->keypads) {
            const auto key = circuit::Find_key(keypad.labels, name);
            if (key && keypad.codes[*key]) { // Several keypads can have the same key. Then all of them get it.
                simulation.Press_key(keypad.node, *keypad.codes[*key]);
                std::erase_if(this->pressed_keys, [&](const PressedKey& pressed) { return pressed.instance == keypad.instance && pressed.keypad == keypad.component; });
                this->pressed_keys.push_back({keypad.instance, keypad.component, *key, ImGui::GetTime()});
            }
        }
    }
}
