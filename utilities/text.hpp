#pragma once

#include <string>

namespace util {
    std::string To_lower(std::string text); // Also umlauts and accents of western languages. The text is UTF-8.
    bool Contains_ignoring_case(const std::string& text, const std::string& part);
}
