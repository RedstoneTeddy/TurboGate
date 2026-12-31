#include "circuit_builder.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

// "Library-private" functions
namespace {
    void Check_width(int bit_width) {
        if (bit_width < 1 || bit_width > dSim::MAX_BIT_WIDTH) {
            throw std::invalid_argument("Invalid bit width: " + std::to_string(bit_width));
        }
    }

    void Check_input_width(const sim::Signal& signal, int expected_width) {
        if (signal.Get_width() != expected_width) {
            throw std::invalid_argument("Input has " + std::to_string(signal.Get_width()) + " bits, expected " + std::to_string(expected_width));
        }
    }

    // Converts the cable of one input pin into as few InputParts as possible
    std::vector<dSim::InputPart> Convert_pin(const sim::Signal& signal) {
        // Join neighbouring bits: bit 3 and bit 4 of the same node are just one part with 2 bits
        std::vector<sim::SignalPart> joined;
        for (const sim::SignalPart& part : signal.parts) {
            if (!joined.empty() && joined.back().node == part.node && joined.back().first_bit + joined.back().bit_width == part.first_bit) {
                joined.back().bit_width += part.bit_width;
            } else {
                joined.push_back(part);
            }
        }

        std::vector<dSim::InputPart> result;
        int target_bit = 0;
        for (const sim::SignalPart& part : joined) {
            const std::uint64_t mask = dSim::Get_bit_mask(part.bit_width);
            const std::uint64_t multiplier = std::uint64_t{1} << target_bit;
            target_bit += part.bit_width;

            // The same bits again, just at another place: one part can do both
            const auto same_bits = std::find_if(result.begin(), result.end(), [&](const dSim::InputPart& other) {
                return other.node == part.node && other.source_shift == part.first_bit && other.mask == mask;
            });
            if (same_bits != result.end()) {
                same_bits->multiplier += multiplier;
                continue;
            }
            result.push_back(dSim::InputPart{
                .mask = mask,
                .multiplier = multiplier,
                .node = part.node,
                .source_shift = static_cast<std::uint8_t>(part.first_bit),
                .ends_pin = false
            });
        }
        result.back().ends_pin = true;
        return result;
    }
}


namespace sim {

    int Signal::Get_width() const {
        int width = 0;
        for (const SignalPart& part : this->parts) {
            width += part.bit_width;
        }
        return width;
    }

    std::uint64_t Signal::Read(const std::uint64_t* values) const {
        std::uint64_t result = 0;
        int target_bit = 0;
        for (const SignalPart& part : this->parts) {
            result |= ((values[part.node] >> part.first_bit) & dSim::Get_bit_mask(part.bit_width)) << target_bit;
            target_bit += part.bit_width;
        }
        return result;
    }

    Signal Split(const Signal& signal, int first_bit, int bit_width) {
        if (first_bit < 0 || bit_width < 1 || first_bit + bit_width > signal.Get_width()) {
            throw std::invalid_argument("Split: these bits do not exist");
        }
        Signal result;
        const int end_bit = first_bit + bit_width;
        int part_start = 0;
        for (const SignalPart& part : signal.parts) {
            const int start = std::max(first_bit, part_start);
            const int end = std::min(end_bit, part_start + part.bit_width);
            if (start < end) {
                result.parts.push_back(SignalPart{part.node, part.first_bit + start - part_start, end - start});
            }
            part_start += part.bit_width;
        }
        return result;
    }

    Signal Merge(const std::vector<Signal>& signals) {
        Signal result;
        for (const Signal& signal : signals) {
            result.parts.insert(result.parts.end(), signal.parts.begin(), signal.parts.end());
        }
        Check_width(result.Get_width());
        return result;
    }

    Signal Repeat(const Signal& signal, int count) {
        return Merge(std::vector<Signal>(static_cast<std::size_t>(count), signal));
    }

    std::size_t Count_gates(const dSim::CompiledCircuit& circuit) {
        return static_cast<std::size_t>(std::count_if(circuit.nodes.begin(), circuit.nodes.end(), [](const dSim::Node& node) {
            return node.kind == dSim::NodeKind::AND || node.kind == dSim::NodeKind::OR || node.kind == dSim::NodeKind::XOR || node.kind == dSim::NodeKind::DELAY;
        }));
    }



    CircuitBuilder::CircuitBuilder() {
        this->Add_node(dSim::NodeKind::SOURCE, false, dSim::MAX_BIT_WIDTH, 0); // ZERO_NODE
    }

    dSim::NodeIndex CircuitBuilder::Add_node(dSim::NodeKind kind, bool inverted, int bit_width, std::uint64_t start_value) {
        Check_width(bit_width);
        const std::uint64_t mask = dSim::Get_bit_mask(bit_width);
        dSim::Node node;
        node.kind = kind;
        node.output_mask = mask;
        node.invert_mask = inverted ? mask : 0;

        this->circuit.nodes.push_back(node);
        this->circuit.start_values.push_back(start_value & mask);
        this->node_inputs.emplace_back();
        return static_cast<dSim::NodeIndex>(this->circuit.nodes.size() - 1);
    }

    Signal CircuitBuilder::Finish_node(dSim::NodeIndex node, int bit_width, const std::vector<Signal>& inputs) {
        const Signal output{{SignalPart{node, 0, bit_width}}};
        if (!inputs.empty()) {
            this->Connect(output, inputs);
        }
        return output;
    }

    Signal CircuitBuilder::Add_source(int bit_width, std::uint64_t start_value) {
        const dSim::NodeIndex node = this->Add_node(dSim::NodeKind::SOURCE, false, bit_width, start_value);
        return Signal{{SignalPart{node, 0, bit_width}}};
    }

    Signal CircuitBuilder::Add_late_source(int bit_width, std::uint64_t value) {
        const Signal output = this->Add_source(bit_width, 0);
        this->circuit.late_sources.push_back(dSim::LateSource{output.parts[0].node, value & dSim::Get_bit_mask(bit_width)});
        return output;
    }

    Signal CircuitBuilder::Add_clock(std::uint64_t half_period) {
        if (half_period == 0) {
            throw std::invalid_argument("The half period of a clock has to be at least 1 tick");
        }
        const Signal output = this->Add_source(1);
        this->circuit.clocks.push_back(dSim::Clock{output.parts[0].node, half_period, half_period});
        return output;
    }

    Signal CircuitBuilder::Add_gate(dSim::NodeKind kind, bool inverted, int bit_width, const std::vector<Signal>& inputs) {
        if (kind != dSim::NodeKind::AND && kind != dSim::NodeKind::OR && kind != dSim::NodeKind::XOR) {
            throw std::invalid_argument("Add_gate only works for AND, OR and XOR");
        }
        return this->Finish_node(this->Add_node(kind, inverted, bit_width, 0), bit_width, inputs);
    }

    Signal CircuitBuilder::Add_delay(int bit_width, int ticks, const std::vector<Signal>& inputs) {
        if (ticks < 1 || ticks > dSim::MAX_DELAY) {
            throw std::invalid_argument("Invalid delay: " + std::to_string(ticks));
        }
        if (ticks == 1) { // Every gate already needs 1 tick
            return this->Add_gate(dSim::NodeKind::OR, false, bit_width, inputs);
        }
        const dSim::NodeIndex node = this->Add_node(dSim::NodeKind::DELAY, false, bit_width, 0);
        this->circuit.delays.push_back(dSim::Delay{node, static_cast<std::uint64_t>(ticks)});
        return this->Finish_node(node, bit_width, inputs);
    }

    Signal CircuitBuilder::Add_meter(int bit_width, const std::vector<Signal>& inputs) {
        const dSim::NodeIndex node = this->Add_node(dSim::NodeKind::METER, false, bit_width, 0);
        this->circuit.meters.push_back(node);
        return this->Finish_node(node, bit_width, inputs);
    }

    Signal CircuitBuilder::Add_screen(int x_bits, int y_bits, int color_bits, const std::vector<Signal>& inputs) {
        if (std::min(x_bits, y_bits) < 1 || std::max(x_bits, y_bits) > dSim::MAX_SCREEN_BITS || color_bits < 1 || color_bits > 32) {
            throw std::invalid_argument("Invalid screen: " + std::to_string(x_bits) + ", " + std::to_string(y_bits) + " and " + std::to_string(color_bits) + " bits");
        }
        const dSim::NodeIndex node = this->Add_node(dSim::NodeKind::SCREEN, false, 1, 0);
        this->circuit.screens.push_back(dSim::Screen{node, x_bits, y_bits, color_bits});
        return this->Finish_node(node, 1, inputs);
    }

    Signal CircuitBuilder::Add_keypad(int code_bits, const std::vector<Signal>& inputs) {
        if (code_bits < 1 || code_bits >= dSim::MAX_BIT_WIDTH) {
            throw std::invalid_argument("Invalid number of code bits for a keypad: " + std::to_string(code_bits));
        }
        const dSim::NodeIndex node = this->Add_node(dSim::NodeKind::KEYPAD, false, code_bits + 1, 0);
        this->circuit.keypads.push_back(dSim::Keypad{node, code_bits});
        return this->Finish_node(node, code_bits + 1, inputs);
    }

    Signal CircuitBuilder::Add_memory(bool writable, int address_bits, int data_bits, std::vector<std::uint64_t> words) {
        if (address_bits < 1 || address_bits > dSim::MAX_ADDRESS_BITS) {
            throw std::invalid_argument("Invalid number of address bits: " + std::to_string(address_bits));
        }
        const std::size_t word_count = std::size_t{1} << address_bits;
        if (words.size() > word_count) {
            throw std::invalid_argument("The content is too big for this memory");
        }

        dSim::MemoryBlock memory;
        memory.node = this->Add_node(dSim::NodeKind::MEMORY, false, data_bits, 0);
        memory.address_bits = address_bits;
        memory.data_bits = data_bits;
        memory.writable = writable;
        memory.words = std::move(words);
        memory.words.resize(word_count, 0);
        for (std::uint64_t& word : memory.words) {
            word &= dSim::Get_bit_mask(data_bits);
        }
        const Signal output{{SignalPart{memory.node, 0, data_bits}}};
        this->circuit.memories.push_back(std::move(memory));
        return output;
    }

    Signal CircuitBuilder::Add_disk(int address_bits, int data_bits, std::uint64_t seek_ticks, std::uint64_t next_ticks, std::vector<std::uint64_t> words,
                                    const std::string& file_path) {
        if (data_bits < 1 || data_bits > dSim::MAX_BIT_WIDTH - 2 || seek_ticks == 0 || next_ticks == 0) {
            throw std::invalid_argument("Invalid settings of a disk");
        }
        this->Add_memory(true, address_bits, data_bits, std::move(words));
        dSim::MemoryBlock& disk = this->circuit.memories.back();
        disk.is_disk = true;
        disk.seek_ticks = seek_ticks;
        disk.next_ticks = next_ticks;
        disk.file_path = file_path;
        dSim::Node& node = this->circuit.nodes[disk.node];
        node.output_mask = dSim::Get_bit_mask(data_bits + 2); // With busy and done
        return Signal{{SignalPart{disk.node, 0, data_bits + 2}}};
    }

    Signal CircuitBuilder::Add_rom(int address_bits, int data_bits, const Signal& address, std::vector<std::uint64_t> words) {
        const Signal output = this->Add_memory(false, address_bits, data_bits, std::move(words));
        this->Connect(output, {address});
        return output;
    }

    Signal CircuitBuilder::Add_ram(int address_bits, int data_bits, const Signal& address, const Signal& data_in, const Signal& write_enable) {
        const Signal output = this->Add_memory(true, address_bits, data_bits);
        this->Connect(output, {address, data_in, write_enable});
        return output;
    }

    void CircuitBuilder::Connect(const Signal& output, const std::vector<Signal>& inputs) {
        const dSim::NodeIndex node = output.parts.at(0).node;
        const dSim::NodeKind kind = this->circuit.nodes[node].kind;
        if (output.parts.size() != 1 || kind == dSim::NodeKind::SOURCE) {
            throw std::invalid_argument("Connect: this is not the output of a gate, delay, meter, screen, keypad or memory");
        }

        // Which width does every input need?
        std::vector<int> widths(inputs.size(), output.Get_width());
        if (kind == dSim::NodeKind::MEMORY) {
            const auto memory = std::find_if(this->circuit.memories.begin(), this->circuit.memories.end(), [node](const dSim::MemoryBlock& other) {
                return other.node == node;
            });
            widths = {memory->address_bits};
            if (memory->is_disk) {
                widths.insert(widths.end(), {memory->data_bits, 1, 1}); // read and write
            } else if (memory->writable) {
                widths.insert(widths.end(), {memory->data_bits, 1});
            }
        } else if (kind == dSim::NodeKind::SCREEN) {
            const auto screen = std::find_if(this->circuit.screens.begin(), this->circuit.screens.end(), [node](const dSim::Screen& other) { return other.node == node; });
            widths = {screen->x_bits, screen->y_bits, screen->color_bits, 1, 1};
        } else if (kind == dSim::NodeKind::KEYPAD) {
            widths = {1}; // read
        } else if (kind == dSim::NodeKind::DELAY || kind == dSim::NodeKind::METER) {
            widths = {output.Get_width()};
        }
        if (inputs.empty() || inputs.size() != widths.size()) {
            throw std::invalid_argument("Connect: wrong number of inputs");
        }
        for (std::size_t i = 0; i < inputs.size(); i++) {
            Check_input_width(inputs[i], widths[i]);
        }
        this->node_inputs[node] = inputs;
    }

    dSim::CompiledCircuit CircuitBuilder::Build() const {
        dSim::CompiledCircuit result = this->circuit;
        std::vector<std::vector<dSim::Reader>> node_readers(result.nodes.size());

        // Inputs
        for (std::size_t i = 0; i < result.nodes.size(); i++) {
            dSim::Node& node = result.nodes[i];
            if (node.kind != dSim::NodeKind::SOURCE && this->node_inputs[i].empty()) {
                throw std::runtime_error("Node " + std::to_string(i) + " has no inputs");
            }

            node.first_input = static_cast<std::uint32_t>(result.inputs.size());
            for (const Signal& pin : this->node_inputs[i]) {
                for (const dSim::InputPart& part : Convert_pin(pin)) {
                    result.inputs.push_back(part);
                    if (part.node == dSim::ZERO_NODE) {
                        continue; // Never changes, so nobody has to listen to it
                    }

                    // A node that reads several bits of the same node should only be in its list once
                    const std::uint64_t read_bits = part.mask << part.source_shift;
                    std::vector<dSim::Reader>& readers = node_readers[part.node];
                    if (!readers.empty() && readers.back().node == i) {
                        readers.back().mask |= read_bits;
                    } else {
                        readers.push_back(dSim::Reader{read_bits, static_cast<dSim::NodeIndex>(i)});
                    }
                }
            }
            if (node.kind == dSim::NodeKind::KEYPAD) { // It reads itself: after every change, it is evaluated again in the next tick
                node_readers[i].push_back(dSim::Reader{node.output_mask, static_cast<dSim::NodeIndex>(i)});
            }
            const std::size_t input_count = result.inputs.size() - node.first_input;
            if (input_count > std::numeric_limits<std::uint16_t>::max()) {
                throw std::runtime_error("Node " + std::to_string(i) + " has too many inputs");
            }
            node.input_count = static_cast<std::uint16_t>(input_count);
        }

        // Readers
        for (std::size_t i = 0; i < result.nodes.size(); i++) {
            result.nodes[i].first_reader = static_cast<std::uint32_t>(result.readers.size());
            result.nodes[i].reader_count = static_cast<std::uint32_t>(node_readers[i].size());
            result.readers.insert(result.readers.end(), node_readers[i].begin(), node_readers[i].end());
        }
        return result;
    }
}
