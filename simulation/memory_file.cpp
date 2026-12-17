#include "memory_file.hpp"

#include "../utilities/file_handler.hpp"

#include <array>
#include <format>
#include <fstream>
#include <iterator>
#include <stdexcept>

// "Library-private" functions
namespace {
    const std::string OPEN_ERROR = "Failed to open memory file: ";
    const std::string SIZE_ERROR = "The file is too big for this memory: ";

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
        return (std::uint64_t{1} << address_bits) * (static_cast<std::uint64_t>(data_bits + 7) / 8);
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
        std::ifstream file(file_path, std::ios::binary);
        if (!file.is_open()) {
            throw std::runtime_error(OPEN_ERROR + util::Path_to_text(file_path));
        }
        const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        const std::size_t bytes_per_word = static_cast<std::size_t>(data_bits + 7) / 8;
        const std::size_t word_count = std::size_t{1} << address_bits;
        if (bytes.size() > word_count * bytes_per_word) {
            throw std::runtime_error(SIZE_ERROR + util::Path_to_text(file_path));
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
