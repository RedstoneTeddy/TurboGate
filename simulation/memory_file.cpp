#include "memory_file.hpp"

#include "../utilities/file_handler.hpp"

#include <fstream>
#include <iterator>
#include <stdexcept>

namespace sim {

    std::vector<std::uint64_t> Load_memory_file(const std::filesystem::path& file_path, int address_bits, int data_bits) {
        std::ifstream file(file_path, std::ios::binary);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open memory file: " + util::Path_to_text(file_path));
        }
        const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        const std::size_t bytes_per_word = static_cast<std::size_t>(data_bits + 7) / 8;
        const std::size_t word_count = std::size_t{1} << address_bits;
        if (bytes.size() > word_count * bytes_per_word) {
            throw std::runtime_error("The file is too big for this memory: " + util::Path_to_text(file_path));
        }

        std::vector<std::uint64_t> words(word_count, 0);
        for (std::size_t i = 0; i < bytes.size(); i++) {
            const std::uint64_t byte = static_cast<unsigned char>(bytes[i]);
            words[i / bytes_per_word] |= byte << (8 * (i % bytes_per_word));
        }
        for (std::uint64_t& word : words) {
            word &= dSim::Get_bit_mask(data_bits);
        }
        return words;
    }

    void Save_memory_file(const std::filesystem::path& file_path, const dSim::MemoryBlock& memory) {
        const int bytes_per_word = (memory.data_bits + 7) / 8;
        std::vector<char> bytes;
        bytes.reserve(memory.words.size() * static_cast<std::size_t>(bytes_per_word));
        for (const std::uint64_t word : memory.words) {
            for (int i = 0; i < bytes_per_word; i++) {
                bytes.push_back(static_cast<char>((word >> (8 * i)) & 0xFF));
            }
        }

        std::ofstream file(file_path, std::ios::binary);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.close();
        if (!file) {
            throw std::runtime_error("Failed to write memory file: " + util::Path_to_text(file_path));
        }
    }
}
