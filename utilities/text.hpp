#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace util {
    std::string To_lower(std::string text); // Also umlauts and accents of western languages. The text is UTF-8.
    bool Contains_ignoring_case(const std::string& text, const std::string& part);
    // How well a name fits to what the user typed, ignoring the case. Smaller is better: 0 = the same, 1 = it starts with it,
    // 2 = one of its words starts with it, 3 = somewhere inside. Nothing if it does not fit. An empty search fits everything with 3.
    std::optional<int> Get_match_rank(const std::string& name, const std::string& search);
    std::string To_file_name(std::string name); // Replaces the letters that Windows or Linux do not allow in a file name with _
    std::string Format_hex(std::uint64_t value, int bit_width); // "0x0F8": one digit per 4 bits, with leading zeros
    std::string Format_binary(std::uint64_t value, int bit_width); // "0b00101": one digit per bit, with leading zeros
    // Decimal, hexadecimal and binary in 3 lines. With "(signed: -3)" if the highest bit is set. Only decimal for 1 bit.
    std::string Format_value(std::uint64_t value, int bit_width);
}
