#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The circuit how the simulator sees it: flat arrays, no modules, no positions.
// See docs/PLAN.md, chapter 5.

namespace dSim {

    using NodeIndex = std::uint32_t;

    const NodeIndex ZERO_NODE = 0; // Always 0. Unconnected inputs read from here
    const int MAX_BIT_WIDTH = 64;
    const int MAX_ADDRESS_BITS = 24;
    const std::uint64_t NO_ADDRESS = ~std::uint64_t{0}; // A disk that was never used
    const int MAX_DELAY = 1000000;
    const int MAX_SCREEN_BITS = 10; // For each direction

    enum class NodeKind : std::uint8_t {
        AND,
        OR,
        XOR,
        MEMORY,
        DELAY,  // Output = input, but more than 1 tick later
        METER,  // Records every change of its input. Its value is the last one it has recorded
        SCREEN, // Its value is always 0, the pixels are in a ScreenImage
        KEYPAD, // Its value is the key that was read in the last tick, see dSim::Keypad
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

    struct MemoryBlock { // Input pins: address, and for a RAM also data_in, write_enable. For a disk: address, data_in, read, write
        NodeIndex node = ZERO_NODE;
        int address_bits = 8;
        int data_bits = 8;
        bool writable = false;   // true = RAM or disk, false = ROM
        std::vector<std::uint64_t> words{};

        // Only for a disk. Its value is data_out, then the bit "busy" above it, then "done" (on for 1 tick when an access is finished).
        bool is_disk = false;
        std::uint64_t seek_ticks = 1; // How long an access takes...
        std::uint64_t next_ticks = 1; // ...or at the same address as the last one, or the next one
        std::string file_path{};      // Complete, the content is saved there
        std::uint64_t busy_until = 0; // The tick in which the current access is finished
        std::uint64_t last_address = NO_ADDRESS;
        bool has_changes = false;     // Something was written since the last save
        bool was_reading = false;     // An access only starts when read or write turns on
        bool was_writing = false;
    };

    struct Clock {
        NodeIndex node = ZERO_NODE;
        std::uint64_t half_period = 100; // Ticks between two flips
        std::uint64_t next_flip = 100;   // Tick of the next flip
    };

    struct Delay { // Does the same as this many buffers in a row
        NodeIndex node = ZERO_NODE;
        std::uint64_t ticks = 2;
    };

    struct Screen { // Input pins: x, y, color, set (this pixel), fill (all pixels)
        NodeIndex node = ZERO_NODE;
        int x_bits = 6;
        int y_bits = 6;
        int color_bits = 1;
    };

    struct Keypad { // Input pin: read. Output: the code, and "valid" in the bit above it
        NodeIndex node = ZERO_NODE;
        int code_bits = 4;
    };

    struct ScreenImage { // What a screen shows right now
        NodeIndex node = ZERO_NODE;
        int width = 0;
        int height = 0;
        std::uint64_t revision = 0;        // Changes with every new picture. The first one is 1
        std::vector<std::uint32_t> pixels; // The number from the color input. Row after row, starting at the top left
    };

    struct LateSource { // A constant with "Start at 0". Its readers see the value in tick 1, like a switch flipped before the start
        NodeIndex node = 0;
        std::uint64_t value = 0;
    };

    struct CompiledCircuit {
        std::vector<Node> nodes;
        std::vector<std::uint64_t> start_values; // One per node
        std::vector<InputPart> inputs;
        std::vector<Reader> readers;
        std::vector<MemoryBlock> memories;
        std::vector<Clock> clocks;
        std::vector<Delay> delays;
        std::vector<NodeIndex> meters;
        std::vector<Screen> screens;
        std::vector<Keypad> keypads;
        std::vector<NodeIndex> settle_order; // Which node is the first one in the settle phase. Empty = like in "nodes"
        std::vector<LateSource> late_sources; // Sources that are 0 in the settle phase and get their value right after it
    };

    // Returns a number with the lowest bit_width bits set to 1
    inline std::uint64_t Get_bit_mask(int bit_width) {
        return bit_width >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bit_width) - 1;
    }
}
