#include "node_order.hpp"

#include <utility>

using dSim::NodeIndex;

// "Library-private" functions
namespace {
    // First the sources, then everything that reads them, then everything that reads those... like the signals travel
    std::vector<NodeIndex> Find_order(const dSim::CompiledCircuit& circuit) {
        const std::size_t node_count = circuit.nodes.size();
        std::vector<NodeIndex> order;
        order.reserve(node_count);
        std::vector<bool> is_known(node_count, false);
        std::size_t next = 0; // Until here, the readers are already in the list

        const auto add = [&](std::size_t node) {
            if (!is_known[node]) {
                is_known[node] = true;
                order.push_back(static_cast<NodeIndex>(node));
            }
        };
        const auto follow_signals = [&] {
            for (; next < order.size(); next++) {
                const dSim::Node& node = circuit.nodes[order[next]];
                for (std::uint32_t i = 0; i < node.reader_count; i++) {
                    add(circuit.readers[node.first_reader + i].node);
                }
            }
        };
        for (std::size_t i = 0; i < node_count; i++) { // ZERO_NODE is the first one, so it keeps its number
            if (circuit.nodes[i].kind == dSim::NodeKind::SOURCE) {
                add(i);
                follow_signals();
            }
        }
        for (std::size_t i = 0; i < node_count; i++) { // Not connected to any source
            add(i);
            follow_signals();
        }
        return order;
    }
}


namespace sim {

    std::vector<NodeIndex> Improve_node_order(dSim::CompiledCircuit& circuit) {
        const std::vector<NodeIndex> order = Find_order(circuit); // New number -> old number
        std::vector<NodeIndex> new_numbers(order.size());
        for (std::size_t i = 0; i < order.size(); i++) {
            new_numbers[order[i]] = static_cast<NodeIndex>(i);
        }

        dSim::CompiledCircuit result;
        result.nodes.reserve(circuit.nodes.size());
        result.start_values.reserve(circuit.nodes.size());
        result.inputs.reserve(circuit.inputs.size());
        result.readers.reserve(circuit.readers.size());
        for (const NodeIndex old_number : order) {
            dSim::Node node = circuit.nodes[old_number];
            const std::uint32_t old_input = node.first_input;
            const std::uint32_t old_reader = node.first_reader;
            node.first_input = static_cast<std::uint32_t>(result.inputs.size());
            node.first_reader = static_cast<std::uint32_t>(result.readers.size());
            for (std::uint32_t i = 0; i < node.input_count; i++) {
                dSim::InputPart part = circuit.inputs[old_input + i];
                part.node = new_numbers[part.node];
                result.inputs.push_back(part);
            }
            for (std::uint32_t i = 0; i < node.reader_count; i++) {
                dSim::Reader reader = circuit.readers[old_reader + i];
                reader.node = new_numbers[reader.node];
                result.readers.push_back(reader);
            }
            result.nodes.push_back(node);
            result.start_values.push_back(circuit.start_values[old_number]);
        }

        result.memories = std::move(circuit.memories);
        for (dSim::MemoryBlock& memory : result.memories) {
            memory.node = new_numbers[memory.node];
        }
        result.clocks = std::move(circuit.clocks);
        for (dSim::Clock& clock : result.clocks) {
            clock.node = new_numbers[clock.node];
        }
        result.delays = std::move(circuit.delays);
        for (dSim::Delay& delay : result.delays) {
            delay.node = new_numbers[delay.node];
        }
        result.meters = std::move(circuit.meters);
        for (NodeIndex& meter : result.meters) {
            meter = new_numbers[meter];
        }
        result.screens = std::move(circuit.screens);
        for (dSim::Screen& screen : result.screens) {
            screen.node = new_numbers[screen.node];
        }
        result.keypads = std::move(circuit.keypads);
        for (dSim::Keypad& keypad : result.keypads) {
            keypad.node = new_numbers[keypad.node];
        }
        result.settle_order = std::move(circuit.settle_order);
        if (result.settle_order.empty()) { // It was the order of the old numbers
            result.settle_order = new_numbers;
        } else {
            for (NodeIndex& node : result.settle_order) {
                node = new_numbers[node];
            }
        }
        result.late_sources = std::move(circuit.late_sources);
        for (dSim::LateSource& source : result.late_sources) {
            source.node = new_numbers[source.node];
        }
        circuit = std::move(result);
        return new_numbers;
    }
}
