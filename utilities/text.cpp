#include "text.hpp"

#include <cctype>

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
}
