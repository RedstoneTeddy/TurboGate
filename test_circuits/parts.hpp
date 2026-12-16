#pragma once

#include <cstdint>
#include <vector>

#include "../simulation/circuit_builder.hpp"

// Circuits built in C++ code, used by the tests and by the benchmark.

namespace circuits {

    struct AdderOutput {
        sim::Signal sum;
        sim::Signal carry;
    };

    struct LatchOutput {
        sim::Signal q;
        sim::Signal not_q;
    };

    /**
     * @brief Builds bigger parts out of gates.
     *
     * bus_wide = true:  an 8-bit AND is one gate that works on the whole cable
     * bus_wide = false: an 8-bit AND is 8 gates with 1 bit each
     */
    class Parts {
    public:
        Parts(sim::CircuitBuilder& builder, bool bus_wide) : builder(builder), bus_wide(bus_wide) {}

        // Gates, all inputs need the same width
        sim::Signal And(const std::vector<sim::Signal>& inputs) { return this->Gate(dSim::NodeKind::AND, false, inputs); }
        sim::Signal Or(const std::vector<sim::Signal>& inputs) { return this->Gate(dSim::NodeKind::OR, false, inputs); }
        sim::Signal Xor(const std::vector<sim::Signal>& inputs) { return this->Gate(dSim::NodeKind::XOR, false, inputs); }
        sim::Signal Nand(const std::vector<sim::Signal>& inputs) { return this->Gate(dSim::NodeKind::AND, true, inputs); }
        sim::Signal Nor(const std::vector<sim::Signal>& inputs) { return this->Gate(dSim::NodeKind::OR, true, inputs); }
        sim::Signal Not(const sim::Signal& input) { return this->Gate(dSim::NodeKind::OR, true, {input}); }

        // Calculating
        AdderOutput Adder(const sim::Signal& a, const sim::Signal& b, const sim::Signal& carry_in); // Ripple-carry

        // Selecting
        std::vector<sim::Signal> Decoder(const sim::Signal& select); // One output for every possible number
        sim::Signal Mux(const sim::Signal& select, const sim::Signal& if_0, const sim::Signal& if_1);
        sim::Signal Select_one(const std::vector<sim::Signal>& decoded, const std::vector<sim::Signal>& options);

        // Remembering
        LatchOutput Sr_latch(const sim::Signal& set, const sim::Signal& reset);
        sim::Signal Flip_flop(const sim::Signal& data, const sim::Signal& clock); // Takes the data on the rising edge
        sim::Signal Register(const sim::Signal& data, const sim::Signal& write_enable, const sim::Signal& reset, const sim::Signal& clock);
        sim::Signal Counter(int bit_width, const sim::Signal& reset, const sim::Signal& clock);

    private:
        sim::Signal Gate(dSim::NodeKind kind, bool inverted, const std::vector<sim::Signal>& inputs);

        // For loops: create the gate first, connect it later
        sim::Signal Open_gate(dSim::NodeKind kind, bool inverted, int bit_width);
        void Connect(const sim::Signal& gate, const std::vector<sim::Signal>& inputs);

        sim::CircuitBuilder& builder;
        bool bus_wide;
    };

}
