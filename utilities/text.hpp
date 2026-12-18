#pragma once

#include <cstdint>
#include <string>

namespace util {
    std::string To_lower(std::string text); // Also umlauts and accents of western languages. The text is UTF-8.
    bool Contains_ignoring_case(const std::string& text, const std::string& part);
    std::string Format_hex(std::uint64_t value, int bit_width); // "0x0F8": one digit per 4 bits, with leading zeros
    // Decimal, hexadecimal and binary in 3 lines. With "(signed: -3)" if the highest bit is set. Only decimal for 1 bit.
    std::string Format_value(std::uint64_t value, int bit_width);
}
