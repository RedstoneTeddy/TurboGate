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
}
