#include "text.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>

namespace util {

    std::string To_lower(std::string text) {
        unsigned char last = 0;
        for (char& c : text) {
            const unsigned char byte = static_cast<unsigned char>(c);
            if (byte < 0x80) {
                c = static_cast<char>(std::tolower(byte));
            } else if (last == 0xC3 && byte <= 0x9E && byte != 0x97) { // U+00C0 to U+00DE in UTF-8, except the multiplication sign
                c = static_cast<char>(byte + 0x20);
            }
            last = byte;
        }
        return text;
    }

    bool Contains_ignoring_case(const std::string& text, const std::string& part) {
        return To_lower(text).contains(To_lower(part));
    }

    std::optional<int> Get_match_rank(const std::string& name, const std::string& search) {
        const std::string lower_name = To_lower(name);
        const std::string lower_search = To_lower(search);
        const std::size_t pos = lower_name.find(lower_search);
        if (lower_search.empty() || (pos != 0 && pos != std::string::npos)) {
            const bool starts_a_word = !lower_search.empty() && lower_name.contains(" " + lower_search);
            return starts_a_word ? 2 : (pos == std::string::npos ? std::nullopt : std::optional<int>(3));
        }
        if (pos == std::string::npos) {
            return std::nullopt;
        }
        return lower_name == lower_search ? 0 : 1;
    }

    std::string To_file_name(std::string name) {
        std::replace_if(name.begin(), name.end(), [](char c) { return std::string_view("/\\:*?\"<>|").contains(c); }, '_');
        return name;
    }

    std::string Format_hex(std::uint64_t value, int bit_width) {
        return std::format("0x{:0{}X}", value, std::clamp((bit_width + 3) / 4, 1, 16));
    }

    std::string Format_binary(std::uint64_t value, int bit_width) {
        return std::format("0b{:0{}b}", value, std::clamp(bit_width, 1, 64));
    }

    std::string Format_value(std::uint64_t value, int bit_width) {
        if (bit_width <= 1) {
            return std::to_string(value);
        }
        std::string binary = std::format("{:0{}b}", value, bit_width);
        for (int i = bit_width - 4; i > 0; i -= 4) { // Groups of 4 bits from the right, like the hex digits
            binary.insert(static_cast<std::size_t>(i), " ");
        }
        std::string decimal = std::to_string(value);
        if (bit_width <= 64 && ((value >> (bit_width - 1)) & 1) != 0) { // The highest bit is set: it could also be a negative number
            const std::uint64_t extended = bit_width == 64 ? value : value | (~std::uint64_t{0} << bit_width);
            decimal += std::format(" (signed: {})", static_cast<std::int64_t>(extended));
        }
        return std::format("{}\n0x{:0{}X}\n0b{}", decimal, value, (bit_width + 3) / 4, binary);
    }
}
