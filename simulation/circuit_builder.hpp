#pragma once

#include <cstdint>
#include <vector>

#include "../data_classes/data_simulation.hpp"

namespace sim {

    struct SignalPart { // Some neighbouring bits of one node
        dSim::NodeIndex node = dSim::ZERO_NODE;
        int first_bit = 0;
        int bit_width = 1;
    };

    /**
     * @brief A cable with 1 to 64 bits. The bits can come from different nodes. Lowest bits first.
     */
    struct Signal {
        std::vector<SignalPart> parts;

        int Get_width() const;
        std::uint64_t Read(const std::uint64_t* values) const; // The current value of this cable
    };

    Signal Split(const Signal& signal, int first_bit, int bit_width = 1); // What a Splitter does
    Signal Merge(const std::vector<Signal>& signals);                     // What a Merger does, lowest bits first
    Signal Repeat(const Signal& signal, int count);                       // Merges the same signal several times

    std::size_t Count_gates(const dSim::CompiledCircuit& circuit); // What the user calls a gate: AND, OR, XOR and DELAY nodes

    /**
     * @brief Builds a CompiledCircuit step by step.
     *
     * For loops (latches), create a gate, delay or memory without inputs first and connect it later with Connect().
     */
    class CircuitBuilder {
    public:
        CircuitBuilder();

        Signal Add_source(int bit_width, std::uint64_t start_value = 0); // Constant, switch or button
        Signal Add_late_source(int bit_width, std::uint64_t value);       // Constant that is 0 in the settle phase and gets its value just before tick 1
        Signal Add_clock(std::uint64_t half_period);
        Signal Add_gate(dSim::NodeKind kind, bool inverted, int bit_width, const std::vector<Signal>& inputs = {});
        Signal Add_delay(int bit_width, int ticks, const std::vector<Signal>& inputs = {}); // A buffer, does the same as several buffers in a row
        Signal Add_meter(int bit_width, const std::vector<Signal>& inputs = {}); // Has exactly one input
        Signal Add_screen(int x_bits, int y_bits, int color_bits, const std::vector<Signal>& inputs = {}); // See dSim::Screen. The result is only there for Connect()
        Signal Add_keypad(int code_bits, const std::vector<Signal>& inputs = {}); // See dSim::Keypad. The output has code_bits + 1 bits
        Signal Add_memory(bool writable, int address_bits, int data_bits, std::vector<std::uint64_t> words = {}); // Without inputs
        Signal Add_rom(int address_bits, int data_bits, const Signal& address, std::vector<std::uint64_t> words);
        Signal Add_ram(int address_bits, int data_bits, const Signal& address, const Signal& data_in, const Signal& write_enable);
        // Without inputs. The output has data_bits + 2 bits: data_out, busy, done. See dSim::MemoryBlock
        Signal Add_disk(int address_bits, int data_bits, std::uint64_t seek_ticks, std::uint64_t next_ticks, std::vector<std::uint64_t> words, const std::string& file_path);

        void Connect(const Signal& output, const std::vector<Signal>& inputs); // Sets all inputs of the gate, delay, meter, screen, keypad or memory with this output

        std::size_t Get_gate_count() const { return Count_gates(this->circuit); }
        dSim::CompiledCircuit Build() const;

    private:
        dSim::NodeIndex Add_node(dSim::NodeKind kind, bool inverted, int bit_width, std::uint64_t start_value);
        Signal Finish_node(dSim::NodeIndex node, int bit_width, const std::vector<Signal>& inputs); // Connects it if there are inputs, and returns its output

        dSim::CompiledCircuit circuit;                // Without inputs and readers, Build() adds them
        std::vector<std::vector<Signal>> node_inputs; // One entry per node
    };
}
