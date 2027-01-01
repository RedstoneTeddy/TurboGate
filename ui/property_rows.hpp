#pragma once

#include <cstdint>
#include <optional>
#include <string>

// A table with two columns: the names on the left, and the values or widgets on the right

namespace ui {
    bool Begin_property_table(const char* id); // Like ImGui::BeginTable, it only needs an ImGui::EndTable if it returns true
    void Begin_row(const char* name);          // The next widget comes into the right column

    void Text_row(const char* name, const std::string& value);

    // These return true when the user is done, and not after every letter
    bool Number_row(const char* name, int& value);
    bool Number_row(const char* name, std::uint64_t& value); // Also understands 0xFF and 0b101
    bool Input_row(const char* name, std::string& value);
    // For many components at once: empty with the hint "different" if they do not have the same value
    bool Shared_number_row(const char* name, std::optional<std::uint64_t>& value);
}
