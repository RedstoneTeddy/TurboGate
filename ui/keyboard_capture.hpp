#pragma once

#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

#include "../simulation/simulation.hpp"

namespace ui {

    // A key that was just pressed with the real keyboard. Only to show it pressed.
    struct PressedKey {
        sim::InstanceIndex instance = sim::MAIN_INSTANCE;
        dCircuit::ComponentId keypad = 0;
        std::size_t key = 0; // Like in circuit::Get_key_labels
        double time = 0.0;   // ImGui::GetTime() when it was pressed
    };

    /**
     * @brief The real keyboard presses the keys of keypads with "use the keyboard", while the simulation is active
     * and the canvas has the focus. Letters and signs come from the typed text, so they follow the layout of the keyboard.
     * Space, Enter, Back, Tab, Esc, Del, Shift and the arrows come from the keys themselves.
     */
    class KeyboardCapture {
    public:
        // Call it once per frame, before the shortcuts. The project must be the one that was started.
        void Update(sim::Simulation& simulation, const dCircuit::Project& project, bool is_canvas_focused);

        bool Is_capturing() const { return this->is_capturing; } // In this frame
        bool Catches(const std::string& name) const; // A keypad takes this key away from a shortcut, like "F" or "Esc"
        const std::vector<PressedKey>& Get_pressed_keys() const { return this->pressed_keys; } // Of the last moment, in all instances

    private:
        void Press(sim::Simulation& simulation, const std::string& name);

        std::uint64_t seen_start_count = 0;
        std::vector<sim::KeyboardKeypad> keypads;
        std::unordered_set<std::string> lower_labels; // Of all keypads above
        std::vector<PressedKey> pressed_keys;
        bool is_capturing = false;
    };
}
