#pragma once

#include <cstdint>
#include <vector>

// The circuit how the simulator sees it: flat arrays, no modules, no positions.
// See docs/PLAN.md, chapter 5.

namespace dSim {

    using NodeIndex = std::uint32_t;

    const NodeIndex ZERO_NODE = 0; // Always 0. Unconnected inputs read from here
    const int MAX_BIT_WIDTH = 64;
    const int MAX_ADDRESS_BITS = 24;

    enum class NodeKind : std::uint8_t {
        AND,
        OR,
        XOR,
        MEMORY,
        SOURCE, // Constant, clock, switch, button: never evaluated, only set from outside
        COUNT
    };

    /**
     * @brief Tells an input which bits of which node it reads: ((value >> source_shift) & mask) * multiplier
     *
     * The multiplier moves the bits to their place in the input pin: 1 = stay, 2 = one bit higher, 4 = two bits higher...
     * It can also copy them to several places at once: 1 bit * 0b1111 = the same bit 4 times.
     */
    struct InputPart {
        std::uint64_t mask = 1;
        std::uint64_t multiplier = 1;
        NodeIndex node = ZERO_NODE;
        std::uint8_t source_shift = 0;
        bool ends_pin = true; // false = the next part belongs to the same pin (Merger)
    };

    struct Reader { // "If one of these bits changes, evaluate that node"
        std::uint64_t mask = 0;
        NodeIndex node = ZERO_NODE;
    };

    struct Node {
        std::uint64_t output_mask = 1;  // Which bits exist, 8-bit node = 0xFF
        std::uint64_t invert_mask = 0;  // 0 = normal, output_mask = inverted (NAND, NOR, XNOR, NOT)
        std::uint32_t first_input = 0;  // Index in CompiledCircuit::inputs
        std::uint32_t first_reader = 0; // Index in CompiledCircuit::readers
        std::uint32_t reader_count = 0;
        std::uint16_t input_count = 0;  // Number of InputParts, not of pins
        NodeKind kind = NodeKind::SOURCE;
    };

    struct MemoryBlock { // Input pins: address, and for a RAM also data_in, write_enable, clock
        NodeIndex node = ZERO_NODE;
        int address_bits = 8;
        int data_bits = 8;
        bool writable = false;   // true = RAM, false = ROM
        bool last_clock = false; // To detect the rising edge
        std::vector<std::uint64_t> words;
    };

    struct Clock {
        NodeIndex node = ZERO_NODE;
        std::uint64_t half_period = 100; // Ticks between two flips
        std::uint64_t next_flip = 100;   // Tick of the next flip
    };

    struct CompiledCircuit {
        std::vector<Node> nodes;
        std::vector<std::uint64_t> start_values; // One per node
        std::vector<InputPart> inputs;
        std::vector<Reader> readers;
        std::vector<MemoryBlock> memories;
        std::vector<Clock> clocks;
    };

    // Returns a number with the lowest bit_width bits set to 1
    inline std::uint64_t Get_bit_mask(int bit_width) {
        return bit_width >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bit_width) - 1;
    }
}
