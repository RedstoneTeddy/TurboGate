#include "mini_cpu.hpp"

#include <random>

using sim::Signal;
using sim::Split;

namespace circuits {

    std::uint64_t Get_half_period(const MiniCpuSettings& settings) {
        // The carry needs 2 ticks per bit, everything else together about 25 ticks
        return static_cast<std::uint64_t>(settings.bit_width) + 15;
    }

    std::vector<std::uint64_t> Create_random_program(const MiniCpuSettings& settings, unsigned int seed) {
        std::mt19937_64 random(seed);
        std::vector<std::uint64_t> program;
        for (int i = 0; i < (1 << PROGRAM_ADDRESS_BITS); i++) {
            program.push_back(random() & dSim::Get_bit_mask(2 + 3 * settings.register_bits));
        }
        return program;
    }

    MiniCpu Build_mini_cpu(sim::CircuitBuilder& builder, bool bus_wide, const MiniCpuSettings& settings,
                           const std::vector<std::uint64_t>& program, const Signal& reset, const Signal& clock) {
        Parts parts(builder, bus_wide);
        MiniCpu cpu;
        const int register_bits = settings.register_bits;
        const int register_count = 1 << register_bits;

        // Fetch the instruction
        cpu.program_counter = parts.Counter(PROGRAM_ADDRESS_BITS, reset, clock);
        const Signal instruction = builder.Add_rom(PROGRAM_ADDRESS_BITS, 2 + 3 * register_bits, cpu.program_counter, program);
        const std::vector<Signal> operation = parts.Decoder(Split(instruction, 0, 2));
        const std::vector<Signal> target = parts.Decoder(Split(instruction, 2, register_bits));
        const std::vector<Signal> select_a = parts.Decoder(Split(instruction, 2 + register_bits, register_bits));
        const std::vector<Signal> select_b = parts.Decoder(Split(instruction, 2 + 2 * register_bits, register_bits));

        // The registers need the result, and the result needs the registers.
        // So the result is first an OR gate without inputs.
        std::vector<Signal> result_bits;
        for (int i = 0; i < settings.bit_width; i++) {
            result_bits.push_back(builder.Add_gate(dSim::NodeKind::OR, false, 1));
        }
        const Signal result = sim::Merge(result_bits);
        for (int i = 0; i < register_count; i++) {
            cpu.registers.push_back(parts.Register(result, target[static_cast<std::size_t>(i)], reset, clock));
        }

        // Read the registers and calculate
        const Signal a = parts.Select_one(select_a, cpu.registers);
        const Signal b = parts.Select_one(select_b, cpu.registers);
        const Signal one = builder.Add_source(1, 1);
        const Signal alu_output = parts.Select_one(operation, {
            parts.Adder(a, b, one).sum,
            parts.Xor({a, b}),
            parts.And({a, b}),
            parts.Nor({a, b})
        });
        for (int i = 0; i < settings.bit_width; i++) {
            builder.Connect(Split(result, i), {Split(alu_output, i)});
        }
        return cpu;
    }

    std::vector<std::uint64_t> Run_cpu_model(const MiniCpuSettings& settings, const std::vector<std::uint64_t>& program, int instruction_count) {
        const std::uint64_t register_mask = dSim::Get_bit_mask(settings.register_bits);
        std::vector<std::uint64_t> registers(std::size_t{1} << settings.register_bits, 0);
        for (int i = 0; i < instruction_count; i++) {
            const std::uint64_t instruction = program[static_cast<std::size_t>(i) % program.size()];
            const std::uint64_t target = (instruction >> 2) & register_mask;
            const std::uint64_t a = registers[(instruction >> (2 + settings.register_bits)) & register_mask];
            const std::uint64_t b = registers[(instruction >> (2 + 2 * settings.register_bits)) & register_mask];

            std::uint64_t result = 0;
            switch (static_cast<Operation>(instruction & 3)) {
                case Operation::ADD_PLUS_1: result = a + b + 1; break;
                case Operation::XOR: result = a ^ b; break;
                case Operation::AND: result = a & b; break;
                case Operation::NOR: result = ~(a | b); break;
            }
            registers[target] = result & dSim::Get_bit_mask(settings.bit_width);
        }
        return registers;
    }
}
