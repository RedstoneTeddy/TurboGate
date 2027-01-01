#include "memory_file.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <stdexcept>

#include "../utilities/file_handler.hpp"

// "Library-private" functions
namespace {
    const std::string OPEN_ERROR = "Failed to open memory file: ";
    const std::string SIZE_ERROR = "The file is too big for this memory: ";

    std::size_t Get_bytes_per_word(int data_bits) {
        return static_cast<std::size_t>(data_bits + 7) / 8;
    }

    std::string Format_bits(std::uint64_t bits) {
        if (bits % 8 != 0) {
            return std::to_string(bits) + (bits == 1 ? " bit" : " bits");
        }
        double size = static_cast<double>(bits) / 8.0;
        const std::array<const char*, 4> units = {"B", "KiB", "MiB", "GiB"}; // 1 KiB = 1024 B
        std::size_t unit = 0;
        while (size >= 1024.0 && unit + 1 < units.size()) {
            size /= 1024.0;
            unit++;
        }
        return std::format("{:.4g} {}", size, units[unit]);
    }
}


namespace sim {

    std::string Get_memory_size_text(int address_bits, int data_bits) {
        const std::uint64_t word_count = std::uint64_t{1} << address_bits;
        return std::format("{} x {} {} = {}", word_count, data_bits, data_bits == 1 ? "bit" : "bits", Format_bits(word_count * static_cast<std::uint64_t>(data_bits)));
    }

    std::uint64_t Get_memory_file_size(int address_bits, int data_bits) {
        return (std::uint64_t{1} << address_bits) * Get_bytes_per_word(data_bits);
    }

    std::string Check_memory_file(const std::filesystem::path& file_path, int address_bits, int data_bits) {
        std::error_code error;
        if (!std::filesystem::is_regular_file(file_path, error)) {
            return OPEN_ERROR + util::Path_to_text(file_path);
        }
        const std::uintmax_t size = std::filesystem::file_size(file_path, error);
        return !error && size > Get_memory_file_size(address_bits, data_bits) ? SIZE_ERROR + util::Path_to_text(file_path) : "";
    }

    std::vector<std::uint64_t> Load_memory_file(const std::filesystem::path& file_path, int address_bits, int data_bits) {
        const std::optional<std::string> bytes = util::Try_read_file(file_path);
        if (!bytes) {
            throw std::runtime_error(OPEN_ERROR + util::Path_to_text(file_path));
        }
        if (bytes->size() > Get_memory_file_size(address_bits, data_bits)) {
            throw std::runtime_error(SIZE_ERROR + util::Path_to_text(file_path));
        }

        const std::size_t bytes_per_word = Get_bytes_per_word(data_bits);
        std::vector<std::uint64_t> words(std::size_t{1} << address_bits, 0);
        for (std::size_t i = 0; i < bytes->size(); i++) {
            const std::uint64_t byte = static_cast<unsigned char>((*bytes)[i]);
            words[i / bytes_per_word] |= byte << (8 * (i % bytes_per_word));
        }
        for (std::uint64_t& word : words) {
            word &= dSim::Get_bit_mask(data_bits);
        }
        return words;
    }

    void Save_memory_file(const std::filesystem::path& file_path, const dSim::MemoryBlock& memory) {
        Save_memory_words(file_path, memory.words, memory.data_bits);
    }

    void Save_memory_words(const std::filesystem::path& file_path, const std::vector<std::uint64_t>& words, int data_bits) {
        const std::size_t bytes_per_word = Get_bytes_per_word(data_bits);
        std::string bytes;
        bytes.reserve(words.size() * bytes_per_word);
        for (const std::uint64_t word : words) {
            for (std::size_t i = 0; i < bytes_per_word; i++) {
                bytes.push_back(static_cast<char>((word >> (8 * i)) & 0xFF));
            }
        }
        util::Write_file(file_path, bytes);
    }



    // Text
    MemoryText Parse_memory_text(const std::string& text, int address_bits, int data_bits) {
        MemoryText result;
        const std::uint64_t word_count = std::uint64_t{1} << address_bits;
        std::uint64_t address = 0;
        std::size_t line_number = 0;
        std::size_t line_start = 0;
        while (line_start <= text.size() && result.error.empty()) {
            line_number++;
            std::size_t line_end = text.find('\n', line_start);
            line_end = line_end == std::string::npos ? text.size() : line_end;
            std::string line = text.substr(line_start, line_end - line_start);
            line_start = line_end + 1;
            line = line.substr(0, std::min(line.find('#'), line.find("//"))); // Without the comment

            std::size_t pos = 0;
            while (result.error.empty()) {
                pos = line.find_first_not_of(" \t\r,", pos);
                if (pos == std::string::npos) {
                    break;
                }
                const std::size_t end = std::min(line.find_first_of(" \t\r,", pos), line.size());
                const std::string token = line.substr(pos, end - pos);
                pos = end;
                const auto fail = [&](const std::string& message) { result.error = std::format("Line {}: {}", line_number, message); };

                const bool is_address = token.starts_with('@');
                std::string digits = token.substr(is_address ? 1 : 0);
                const bool is_binary = digits.starts_with("0b"); // Only small, because "0B" is the hex number 11, and Memory_to_text writes it like that
                if (is_binary || digits.starts_with("0x") || digits.starts_with("0X")) {
                    digits = digits.substr(2);
                }
                std::erase(digits, '_'); // To group long numbers: FFFF_0000 or 0b1010_0101
                if (digits.empty() || digits.find_first_not_of(is_binary ? "01" : "0123456789abcdefABCDEF") != std::string::npos) {
                    fail(std::format("\"{}\" is not a {} number", token, is_binary ? "binary" : "hex"));
                    break;
                }
                const std::size_t first_digit = std::min(digits.find_first_not_of('0'), digits.size() - 1);
                if (digits.size() - first_digit > (is_binary ? 64u : 16u)) {
                    fail(std::format("{} is too big", token));
                    break;
                }
                const std::uint64_t value = std::stoull(digits.substr(first_digit), nullptr, is_binary ? 2 : 16);
                if (is_address) {
                    if (value >= word_count) {
                        fail(std::format("the address {} is outside of the memory, the last one is {:X}", token, word_count - 1));
                    }
                    address = value;
                    continue;
                }
                if (value > dSim::Get_bit_mask(data_bits)) {
                    fail(std::format("{} has more than {} {}", token, data_bits, data_bits == 1 ? "bit" : "bits"));
                } else if (address >= word_count) {
                    fail(std::format("the memory is full, it has {} words", word_count));
                } else {
                    if (address >= result.words.size()) {
                        result.words.resize(address + 1, 0);
                    }
                    result.words[address++] = value;
                }
            }
        }
        if (!result.error.empty()) {
            result.words.clear();
        }
        return result;
    }

    std::filesystem::path Get_memory_text_path(const std::filesystem::path& file_path) {
        std::filesystem::path text_path = file_path;
        text_path += ".txt";
        return text_path;
    }

    bool Has_same_words(const std::string& text, const std::vector<std::uint64_t>& words, int address_bits, int data_bits) {
        const MemoryText parsed = Parse_memory_text(text, address_bits, data_bits);
        if (!parsed.error.empty()) {
            return false;
        }
        const std::size_t count = Count_used_words(words);
        const std::size_t parsed_count = Count_used_words(parsed.words);
        return count == parsed_count && std::equal(words.begin(), words.begin() + static_cast<std::ptrdiff_t>(count), parsed.words.begin());
    }

    std::size_t Count_used_words(const std::vector<std::uint64_t>& words) {
        std::size_t count = words.size();
        while (count > 0 && words[count - 1] == 0) {
            count--;
        }
        return count;
    }

    std::string Memory_to_text(const std::vector<std::uint64_t>& words, int address_bits, int data_bits) {
        const std::size_t count = Count_used_words(words);
        const std::size_t per_line = data_bits <= 8 ? 16 : 8;
        const int address_digits = std::max((address_bits + 3) / 4, 1);
        const int word_digits = std::max((data_bits + 3) / 4, 1);
        std::string text;
        for (std::size_t i = 0; i < count; i++) {
            if (i % per_line == 0) {
                text += std::format("{}@{:0{}X} ", i == 0 ? "" : "\n", i, address_digits); // Every line says where it starts
            }
            text += std::format(" {:0{}X}", words[i], word_digits);
        }
        return text;
    }
}
