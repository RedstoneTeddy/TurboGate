#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "../data_classes/data_simulation.hpp"

namespace sim {
    std::string Get_memory_size_text(int address_bits, int data_bits);       // For example "32 x 8 bits = 32 B"
    std::uint64_t Get_memory_file_size(int address_bits, int data_bits);     // The biggest file that fits, in bytes

    // Raw bytes: every word uses as many full bytes as it needs (12 bits = 2 bytes), lowest byte first.

    // Returns why this file can not be loaded, or an empty string. It does not read the file, so it is fast.
    std::string Check_memory_file(const std::filesystem::path& file_path, int address_bits, int data_bits);

    std::vector<std::uint64_t> Load_memory_file(const std::filesystem::path& file_path, int address_bits, int data_bits); // Missing words at the end are 0
    void Save_memory_file(const std::filesystem::path& file_path, const dSim::MemoryBlock& memory);
    void Save_memory_words(const std::filesystem::path& file_path, const std::vector<std::uint64_t>& words, int data_bits);

    // The text of the memory editor: hex numbers, one per word, separated by spaces, commas or new lines. "0x" is allowed, a small "0b" means binary.
    // "@1F" continues at address 0x1F. "#" and "//" start a comment until the end of the line.
    struct MemoryText {
        std::vector<std::uint64_t> words; // Until the last word in the text. The rest of the memory is 0
        std::string error;                // With the line number, or empty
    };
    MemoryText Parse_memory_text(const std::string& text, int address_bits, int data_bits);
    std::size_t Count_used_words(const std::vector<std::uint64_t>& words); // Without the zeros at the end
    std::string Memory_to_text(const std::vector<std::uint64_t>& words, int address_bits, int data_bits); // Without the zeros at the end

    // The memory editor keeps its text, with the comments and the lines of the user, next to the file: "Program.bin" -> "Program.bin.txt".
    // The .bin file stays the one that counts, the text is only used again if it still gives the same words.
    std::filesystem::path Get_memory_text_path(const std::filesystem::path& file_path);
    bool Has_same_words(const std::string& text, const std::vector<std::uint64_t>& words, int address_bits, int data_bits); // Zeros at the end do not count
}
