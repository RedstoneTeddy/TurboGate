#include "keypad.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <sstream>
#include <utility>

using dCircuit::KeyCodes;
using dCircuit::KeypadSettings;

// "Library-private" functions
namespace {
    const int KEYPAD_BORDER = 1; // Above and below the keys

    struct KeyName {
        const char* name;
        std::uint64_t code;
    };
    // Keys that have no letter. Their code in ASCII.
    // ASCII has no codes for Shift and the arrows, so they get 128 and up (then "code" has 8 bits).
    const std::array<KeyName, 11> KEY_NAMES = {{
        {"space", 32}, {"enter", 13}, {"back", 8}, {"tab", 9}, {"esc", 27}, {"del", 127},
        {"left", 128}, {"up", 129}, {"right", 130}, {"down", 131}, {"shift", 132}
    }};

    // The layout is also needed for wrong settings, while the user types. Then it must not get huge.
    int Get_key_size(const KeypadSettings& settings) {
        return std::clamp(settings.key_size, dCircuit::MIN_KEY_SIZE, dCircuit::MAX_KEY_SIZE);
    }

    std::string To_lower(std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](char letter) { return static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); });
        return text;
    }
}


namespace circuit {

    // The keys
    std::vector<std::vector<std::string>> Get_key_rows(const std::string& keys) {
        std::vector<std::vector<std::string>> rows;
        std::istringstream lines(keys);
        std::string line;
        while (std::getline(lines, line)) {
            std::istringstream words(line); // Splits at spaces and tabs, and skips several of them in a row
            std::vector<std::string> row;
            std::string word;
            while (words >> word) {
                row.push_back(word);
            }
            if (!row.empty()) {
                rows.push_back(std::move(row));
            }
        }
        return rows;
    }

    std::vector<std::string> Get_key_labels(const KeypadSettings& settings) {
        std::vector<std::string> labels;
        for (std::vector<std::string>& row : Get_key_rows(settings.keys)) {
            std::move(row.begin(), row.end(), std::back_inserter(labels));
        }
        return labels;
    }

    std::optional<std::size_t> Find_key(const std::vector<std::string>& labels, const std::string& name) {
        auto found = std::find(labels.begin(), labels.end(), name);
        if (found == labels.end()) { // "a" also presses "A", and "ENTER" is "Enter"
            const std::string lower_name = To_lower(name);
            found = std::find_if(labels.begin(), labels.end(), [&lower_name](const std::string& label) { return To_lower(label) == lower_name; });
        }
        return found == labels.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - labels.begin()));
    }



    // The codes
    std::optional<std::uint64_t> Get_ascii_code(const std::string& label) {
        if (label.size() == 1 && label[0] > ' ' && label[0] < 127) { // Only visible letters, a space separates the keys
            return static_cast<std::uint64_t>(label[0]);
        }
        const std::string name = To_lower(label);
        const auto found = std::find_if(KEY_NAMES.begin(), KEY_NAMES.end(), [&name](const KeyName& key) { return name == key.name; });
        return found == KEY_NAMES.end() ? std::nullopt : std::optional(found->code);
    }

    std::vector<std::optional<std::uint64_t>> Get_key_codes(const KeypadSettings& settings) {
        const std::vector<std::string> labels = Get_key_labels(settings);
        std::vector<std::optional<std::uint64_t>> codes(labels.size());
        for (std::size_t i = 0; i < labels.size(); i++) {
            switch (settings.codes) {
                case KeyCodes::POSITION: codes[i] = i; break;
                case KeyCodes::ASCII: codes[i] = Get_ascii_code(labels[i]); break;
                case KeyCodes::OWN:
                    if (i < settings.values.size()) {
                        codes[i] = settings.values[i];
                    }
                    break;
                case KeyCodes::COUNT: break;
            }
        }
        return codes;
    }

    int Get_code_bits(const KeypadSettings& settings) {
        std::uint64_t biggest = 0;
        for (const std::optional<std::uint64_t>& code : Get_key_codes(settings)) {
            biggest = std::max(biggest, code.value_or(0));
        }
        // ASCII has at least 7 bits, like in real computers, so the width does not change with every key
        const int smallest = settings.codes == KeyCodes::ASCII ? ASCII_CODE_BITS : 1;
        return std::clamp(static_cast<int>(std::bit_width(biggest)), smallest, MAX_KEY_CODE_BITS);
    }

    void Change_key_codes(KeypadSettings& settings, KeyCodes codes) {
        if (codes == KeyCodes::OWN && settings.codes != KeyCodes::OWN) { // The user only has to change a few of them
            settings.values.clear();
            for (const std::optional<std::uint64_t>& code : Get_key_codes(settings)) {
                settings.values.push_back(code.value_or(0));
            }
        } else if (codes != KeyCodes::OWN) {
            settings.values.clear(); // Only own codes need them
        }
        settings.codes = codes;
    }

    void Fit_key_values(KeypadSettings& settings) {
        if (settings.codes != KeyCodes::OWN) {
            return;
        }
        const std::size_t key_count = Get_key_labels(settings).size();
        while (settings.values.size() < key_count) { // A new key gets its position, like without own values
            settings.values.push_back(settings.values.size());
        }
        settings.values.resize(key_count);
    }



    // Where everything is
    std::vector<KeyArea> Get_key_areas(const KeypadSettings& settings) {
        const std::vector<std::vector<std::string>> rows = Get_key_rows(settings.keys);
        std::size_t column_count = 0;
        for (const std::vector<std::string>& row : rows) {
            column_count = std::max(column_count, row.size());
        }
        const float size = static_cast<float>(Get_key_size(settings));
        std::vector<KeyArea> areas;
        for (std::size_t row = 0; row < rows.size(); row++) {
            const float left = static_cast<float>(KEYPAD_PIN_SPACE) + static_cast<float>(column_count - rows[row].size()) * size * 0.5f; // Short rows are in the middle
            for (std::size_t column = 0; column < rows[row].size(); column++) {
                areas.push_back(KeyArea{left + static_cast<float>(column) * size, static_cast<float>(KEYPAD_BORDER) + static_cast<float>(row) * size, size});
            }
        }
        return areas;
    }

    dCircuit::GridPos Get_keypad_size(const KeypadSettings& settings) {
        const std::vector<std::vector<std::string>> rows = Get_key_rows(settings.keys);
        int column_count = 0;
        for (const std::vector<std::string>& row : rows) {
            column_count = std::max(column_count, static_cast<int>(row.size()));
        }
        const int key_size = Get_key_size(settings);
        const int pin_rows = 3; // "read" on the left, "code" and "valid" on the right, with one free row below
        return dCircuit::GridPos{
            2 * KEYPAD_PIN_SPACE + column_count * key_size,
            std::max(static_cast<int>(rows.size()) * key_size + 2 * KEYPAD_BORDER, pin_rows)
        };
    }
}
