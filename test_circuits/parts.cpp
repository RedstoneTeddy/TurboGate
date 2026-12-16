#include "parts.hpp"

using dSim::NodeKind;
using sim::Merge;
using sim::Repeat;
using sim::Signal;
using sim::Split;

namespace circuits {

    Signal Parts::Open_gate(NodeKind kind, bool inverted, int bit_width) {
        if (this->bus_wide) {
            return this->builder.Add_gate(kind, inverted, bit_width);
        }
        std::vector<Signal> bits;
        for (int i = 0; i < bit_width; i++) {
            bits.push_back(this->builder.Add_gate(kind, inverted, 1));
        }
        return Merge(bits);
    }

    void Parts::Connect(const Signal& gate, const std::vector<Signal>& inputs) {
        if (this->bus_wide) {
            this->builder.Connect(gate, inputs);
            return;
        }
        for (int i = 0; i < gate.Get_width(); i++) {
            std::vector<Signal> input_bits;
            for (const Signal& input : inputs) {
                input_bits.push_back(Split(input, i));
            }
            this->builder.Connect(Split(gate, i), input_bits);
        }
    }

    Signal Parts::Gate(NodeKind kind, bool inverted, const std::vector<Signal>& inputs) {
        const Signal gate = this->Open_gate(kind, inverted, inputs.at(0).Get_width());
        this->Connect(gate, inputs);
        return gate;
    }



    // Calculating
    AdderOutput Parts::Adder(const Signal& a, const Signal& b, const Signal& carry_in) {
        std::vector<Signal> sum_bits;
        Signal carry = carry_in;
        for (int i = 0; i < a.Get_width(); i++) {
            const Signal bit_a = Split(a, i);
            const Signal bit_b = Split(b, i);
            const Signal half_sum = this->Xor({bit_a, bit_b});
            sum_bits.push_back(this->Xor({half_sum, carry}));
            carry = this->Or({
                this->And({bit_a, bit_b}),
                this->And({half_sum, carry})
            });
        }
        return AdderOutput{Merge(sum_bits), carry};
    }



    // Selecting
    std::vector<Signal> Parts::Decoder(const Signal& select) {
        const Signal inverted = this->Not(select);
        std::vector<Signal> outputs;
        for (int number = 0; number < (1 << select.Get_width()); number++) {
            std::vector<Signal> bits;
            for (int i = 0; i < select.Get_width(); i++) {
                const bool bit_is_one = ((number >> i) & 1) != 0;
                bits.push_back(Split(bit_is_one ? select : inverted, i));
            }
            outputs.push_back(this->And(bits));
        }
        return outputs;
    }

    Signal Parts::Mux(const Signal& select, const Signal& if_0, const Signal& if_1) {
        return this->Select_one({this->Not(select), select}, {if_0, if_1});
    }

    Signal Parts::Select_one(const std::vector<Signal>& decoded, const std::vector<Signal>& options) {
        std::vector<Signal> masked;
        for (std::size_t i = 0; i < options.size(); i++) {
            masked.push_back(this->And({options[i], Repeat(decoded[i], options[i].Get_width())}));
        }
        return this->Or(masked);
    }



    // Remembering
    LatchOutput Parts::Sr_latch(const Signal& set, const Signal& reset) {
        const Signal q = this->Open_gate(NodeKind::OR, true, set.Get_width());
        const Signal not_q = this->Nor({set, q});
        this->Connect(q, {reset, not_q});
        return LatchOutput{q, not_q};
    }

    Signal Parts::Flip_flop(const Signal& data, const Signal& clock) {
        // The classic edge-triggered D flip-flop out of 6 NAND gates
        const int width = data.Get_width();
        const Signal clocks = Repeat(clock, width);

        const Signal data_gate = this->Open_gate(NodeKind::AND, true, width);
        const Signal set_gate = this->Open_gate(NodeKind::AND, true, width);
        const Signal hold_gate = this->Nand({data_gate, set_gate});
        this->Connect(set_gate, {hold_gate, clocks});
        const Signal reset_gate = this->Nand({set_gate, clocks, data_gate});
        this->Connect(data_gate, {reset_gate, data});

        const Signal q = this->Open_gate(NodeKind::AND, true, width);
        const Signal not_q = this->Nand({q, reset_gate});
        this->Connect(q, {set_gate, not_q});
        return q;
    }

    Signal Parts::Register(const Signal& data, const Signal& write_enable, const Signal& reset, const Signal& clock) {
        // The flip-flop needs its own output as input (to keep the value), so this gate is connected at the end
        const int width = data.Get_width();
        const Signal next_value = this->Open_gate(NodeKind::AND, false, width);
        const Signal q = this->Flip_flop(next_value, clock);
        const Signal new_or_old = this->Mux(write_enable, q, data);
        this->Connect(next_value, {new_or_old, Repeat(this->Not(reset), width)});
        return q;
    }

    Signal Parts::Counter(int bit_width, const Signal& reset, const Signal& clock) {
        const Signal next_value = this->Open_gate(NodeKind::AND, false, bit_width);
        const Signal q = this->Flip_flop(next_value, clock);

        // Add 1: a bit flips if all lower bits are 1
        std::vector<Signal> plus_one = {this->Not(Split(q, 0))};
        Signal all_ones = Split(q, 0);
        for (int i = 1; i < bit_width; i++) {
            plus_one.push_back(this->Xor({Split(q, i), all_ones}));
            all_ones = this->And({all_ones, Split(q, i)});
        }
        this->Connect(next_value, {Merge(plus_one), Repeat(this->Not(reset), bit_width)});
        return q;
    }
}
