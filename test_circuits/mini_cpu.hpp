#pragma once

#include <cstdint>
#include <vector>

#include "parts.hpp"

namespace circuits {

    /*
    A tiny CPU to test the simulator with something realistic. It executes one instruction per clock cycle:
        register[target] = register[a] <operation> register[b]
    It has no jumps. The program just starts again at the beginning after 256 instructions.

    Instruction, lowest bits first: operation (2 bits), target, a, b (register_bits each)
    */

    const int PROGRAM_ADDRESS_BITS = 8;

    enum class Operation : std::uint8_t {
        ADD_PLUS_1, // a + b + 1, so a program can create numbers even if all registers are 0
        XOR,
        AND,
        NOR
    };

    struct MiniCpuSettings {
        int register_bits = 3; // 3 = 8 registers
        int bit_width = 16;
    };

    struct MiniCpu {
        sim::Signal program_counter;
        std::vector<sim::Signal> registers;
    };

    std::uint64_t Get_half_period(const MiniCpuSettings& settings); // Slow enough, so all signals arrive in time
    std::vector<std::uint64_t> Create_random_program(const MiniCpuSettings& settings, unsigned int seed);

    MiniCpu Build_mini_cpu(sim::CircuitBuilder& builder, bool bus_wide, const MiniCpuSettings& settings,
                           const std::vector<std::uint64_t>& program, const sim::Signal& reset, const sim::Signal& clock);

    /**
     * @brief The same CPU as normal C++ code. Returns the registers after some instructions.
     */
    std::vector<std::uint64_t> Run_cpu_model(const MiniCpuSettings& settings, const std::vector<std::uint64_t>& program, int instruction_count);
}
