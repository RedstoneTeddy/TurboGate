#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "../data_classes/data_simulation.hpp"

namespace sim {
    // Raw bytes: every word uses as many full bytes as it needs (12 bits = 2 bytes), lowest byte first.

    std::vector<std::uint64_t> Load_memory_file(const std::filesystem::path& file_path, int address_bits, int data_bits); // Missing words at the end are 0
    void Save_memory_file(const std::filesystem::path& file_path, const dSim::MemoryBlock& memory);
}
