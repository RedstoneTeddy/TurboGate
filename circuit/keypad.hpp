#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"

// Everything about a keypad that does not need the window: its keys, their codes and where they are.
// See docs/PLAN.md, chapter 5.4.

namespace circuit {

    // The keys
    std::vector<std::vector<std::string>> Get_key_rows(const std::string& keys); // The labels, row by row. Empty lines are skipped
    std::vector<std::string> Get_key_labels(const dCircuit::KeypadSettings& settings); // All keys, row by row from the top left
    // For the real keyboard: a typed letter like "a" or "$", or a name like "Enter". The same label wins over the same label in other case.
    std::optional<std::size_t> Find_key(const std::vector<std::string>& labels, const std::string& name);

    // The codes
    const int MAX_KEY_CODE_BITS = dCircuit::MAX_BIT_WIDTH - 1; // One bit is needed for "valid"
    const int ASCII_CODE_BITS = 7; // At least. Shift and the arrows have codes from 128 up, then it is 8
    std::optional<std::uint64_t> Get_ascii_code(const std::string& label); // One letter, or a name like "Enter" or "Up". Nothing = it has none
    std::vector<std::optional<std::uint64_t>> Get_key_codes(const dCircuit::KeypadSettings& settings); // One per key. Nothing = this key has no code
    int Get_code_bits(const dCircuit::KeypadSettings& settings); // The width of the output "code"
    void Change_key_codes(dCircuit::KeypadSettings& settings, dCircuit::KeyCodes codes); // Own values start with the codes of the old kind
    void Fit_key_values(dCircuit::KeypadSettings& settings); // After the keys were changed: one own value for every key

    // Where everything is, in grid units without rotation
    const int KEYPAD_PIN_SPACE = 3; // Left and right of the keys, for the names of the pins
    struct KeyArea {
        float x = 0.0f; // Top left corner
        float y = 0.0f;
        float size = 0.0f;
    };
    std::vector<KeyArea> Get_key_areas(const dCircuit::KeypadSettings& settings); // In the same order as the labels
    dCircuit::GridPos Get_keypad_size(const dCircuit::KeypadSettings& settings);

    struct KeypadPreset {
        const char* name;
        const char* keys;
        dCircuit::KeyCodes codes;
    };
    const std::array<KeypadPreset, 3> KEYPAD_PRESETS = {{
        {"Num Pad", "7 8 9 /\n4 5 6 *\n1 2 3 -\n0 . = +", dCircuit::KeyCodes::ASCII},
        {"Hex Keypad", "0 1 2 3\n4 5 6 7\n8 9 A B\nC D E F", dCircuit::KeyCodes::POSITION},
        // Rows with 11 and 13 keys, so the columns stay in line and Up is above Down
        {"Keyboard", "1 2 3 4 5 6 7 8 9 0 Back\nTab Q W E R T Y U I O P $ Enter\nA S D F G H J K L , Up\nShift Z X C V B N M . Space Left Down Right", dCircuit::KeyCodes::ASCII}
    }};
}
