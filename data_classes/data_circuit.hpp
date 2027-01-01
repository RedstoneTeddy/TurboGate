#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

// The circuit how the user edits it: modules, components and wires.
// See docs/PLAN.md, chapter 4.

namespace dCircuit {

    using ComponentId = std::uint32_t; // Unique inside one module, never reused
    using WireId = std::uint32_t;      // Unique inside one module, never reused
    using ModuleId = std::uint64_t;    // Random, so modules can be copied between projects

    const int MAX_BIT_WIDTH = 64;
    const int MAX_INPUT_COUNT = 64;
    const int MAX_ADDRESS_BITS = 24;
    const int MAX_DISK_DATA_BITS = 62; // Its node also has the bits "busy" and "done"
    const int MAX_DELAY = 1000000; // Ticks
    const int MIN_GROUP_SIZE = 4;  // Grid units
    const int MAX_GROUP_SIZE = 100000;
    const int MAX_SCREEN_BITS = 10; // For each direction, so up to 1024 x 1024 pixels
    const int MIN_SCREEN_SIZE = 2;  // Grid units
    const int MAX_KEYS = 256;       // Of one keypad
    const int MIN_KEY_SIZE = 2;     // Grid units
    const int MAX_KEY_SIZE = 10;
    const int COLOR_LAMP_BITS = 12; // 0xRGB, 4 bits per color
    const int MAX_SCREEN_SIZE = 1000;

    enum class ComponentType : std::uint8_t {
        // Gates
        AND,
        OR,
        XOR,
        NAND,
        NOR,
        XNOR,
        NOT,
        BUFFER, // Output = input, but later. The user can choose how many ticks
        // Cables
        SPLITTER,
        MERGER,
        CABLE_NODE, // One signal in, as many cables out as you want. Only to organize the cables, the simulation does not see it
        UNDERGROUND_IN,  // An Underground Cable starts here. The label is its name
        UNDERGROUND_OUT, // ... and comes out here, at every exit with the same name in the same module
        // Sources
        CONSTANT,
        CLOCK,
        // Memory
        RAM,
        ROM,
        DISK, // Like a RAM, but every access takes some ticks, and the content stays in its file
        // Things to interact with
        SWITCH,
        BUTTON,
        KEYPAD, // Many keys. A click puts the code of the key into a buffer, which the circuit reads
        LAMP,
        NUMBER_DISPLAY,
        METER, // Records when its input changes, to look at it later
        NULL_OUTPUT, // Does nothing with its input, so a signal that is not needed gives no hint
        SCREEN, // Many pixels, which keep their color until they get a new one
        // Modules
        MODULE_INPUT,  // A pin on the left border of this module
        MODULE_OUTPUT, // A pin on the right border of this module
        MODULE,        // An instance of another module
        // Only for the eye
        GROUP,   // A colored rectangle behind the circuit
        COMMENT, // A box with text
        COUNT
    };

    // This needs (!) to line up with ComponentType. The names are also used in the save files.
    constexpr std::array<std::string_view, std::to_underlying(ComponentType::COUNT)> component_type_names = {
        "AND", "OR", "XOR", "NAND", "NOR", "XNOR", "NOT", "BUFFER",
        "SPLITTER", "MERGER", "CABLE_NODE", "UNDERGROUND_IN", "UNDERGROUND_OUT",
        "CONSTANT", "CLOCK",
        "RAM", "ROM", "DISK",
        "SWITCH", "BUTTON", "KEYPAD", "LAMP", "NUMBER_DISPLAY", "METER", "NULL_OUTPUT", "SCREEN",
        "MODULE_INPUT", "MODULE_OUTPUT", "MODULE",
        "GROUP", "COMMENT"
    };

    // The user can give a cable or a group one of these colors. How they look is in renderer/colors.cpp.
    enum class CableColor : std::uint8_t {
        NONE,
        RED, DARK_RED, ORANGE, PEACH, YELLOW, BROWN, OLIVE, LIME,
        TEAL, TURQUOISE, SKY, BLUE, NAVY, PURPLE, PINK, MAGENTA,
        COUNT
    };

    // This needs (!) to line up with CableColor
    constexpr std::array<std::string_view, std::to_underlying(CableColor::COUNT)> cable_color_names = {
        "none",
        "red", "dark red", "orange", "peach", "yellow", "brown", "olive", "lime",
        "teal", "turquoise", "sky", "blue", "navy", "purple", "pink", "magenta"
    };

    enum class ScreenColor : std::uint8_t {
        BLACK_WHITE,
        GRAYSCALE,
        SIMPLE_COLOR, // RGB with 4 bits each, red is in the highest bits
        TRUE_COLOR,   // RGB with 8 bits each, red is in the highest bits
        COUNT
    };

    // These two need (!) to line up with ScreenColor
    constexpr std::array<std::string_view, std::to_underlying(ScreenColor::COUNT)> screen_color_names = {
        "black and white", "grayscale", "simple color", "true color"
    };
    constexpr std::array<int, std::to_underlying(ScreenColor::COUNT)> screen_color_bits = {1, 8, 12, 24};

    // What a key of a keypad sends
    enum class KeyCodes : std::uint8_t {
        POSITION, // 0, 1, 2... row by row from the top left
        ASCII,    // The code of its letter: "7" = 55, "A" = 65
        OWN,      // A number for every key, chosen by the user
        COUNT
    };

    // This needs (!) to line up with KeyCodes. The names are also used in the save files.
    constexpr std::array<std::string_view, std::to_underlying(KeyCodes::COUNT)> key_codes_names = {
        "position", "ascii", "own"
    };

    enum class PinDirection : std::uint8_t {
        INPUT,
        OUTPUT
    };

    enum class Rotation : std::uint8_t {
        right, // Default: inputs on the left, outputs on the right
        down,
        left,
        up,
        COUNT
    };

    // This needs (!) to line up with Rotation
    constexpr std::array<std::string_view, std::to_underlying(Rotation::COUNT)> rotation_names = {
        "right", "down", "left", "up"
    };

    struct GridPos { // Everything snaps to the grid, so integers are enough
        int x = 0;
        int y = 0;
        bool operator==(const GridPos& other) const = default;
        GridPos operator+(const GridPos& other) const { return {this->x + other.x, this->y + other.y}; }
        GridPos operator-(const GridPos& other) const { return {this->x - other.x, this->y - other.y}; }
    };



    // Settings, depending on the type of the component
    struct GateSettings {
        int bit_width = 1;   // 8 = one gate that works on a whole 8-bit cable
        int input_count = 2; // Always 1 for NOT and BUFFER
        int delay = 1;       // Ticks until the output changes. Always 1, only a BUFFER can have more
        bool operator==(const GateSettings& other) const = default;
    };

    struct CableSettings { // SPLITTER and MERGER
        std::vector<int> part_widths = {1, 1}; // {4, 4} splits an 8-bit cable into two 4-bit cables, lowest bits first
        bool operator==(const CableSettings& other) const = default;
    };

    struct ConstantSettings {
        int bit_width = 1;
        std::uint64_t value = 0;
        bool is_hex = false;         // Shows the value as 0x...
        bool starts_at_zero = false; // 0 until the simulation starts, so the circuit sees it turn on. Normally it was always on, also in the settle phase
        bool is_binary = false;      // Shows the value as 0b..., then the box gets wider. Not together with is_hex
        bool operator==(const ConstantSettings& other) const = default;
    };

    struct ClockSettings {
        std::uint64_t half_period = 100; // Ticks between two flips
        bool operator==(const ClockSettings& other) const = default;
    };

    struct MemorySettings { // RAM, ROM and DISK
        int address_bits = 8;  // 8 = 256 entries
        int data_bits = 8;
        std::string file_path; // Relative to the project folder, loaded when the simulation starts. Empty = all 0. A DISK also saves its content there
        std::uint64_t seek_ticks = 20; // Only DISK: an access somewhere else takes this long
        std::uint64_t next_ticks = 2;  // Only DISK: the same address or the next one again, takes this long
        bool operator==(const MemorySettings& other) const = default;
    };

    struct InteractionSettings { // SWITCH, BUTTON, LAMP, NUMBER_DISPLAY, METER, NULL_OUTPUT, CABLE_NODE, UNDERGROUND_IN, UNDERGROUND_OUT
        int bit_width = 1; // Always 1 for a BUTTON. A SWITCH with more bits is a number that the user can type.
        bool is_color = false; // Only for a LAMP: it shows the color 0xRGB, then it has COLOR_LAMP_BITS
        bool pauses = false;   // Only for a LAMP: a breakpoint. The simulation pauses when it turns on
        bool is_hex = false;   // Only for a NUMBER_DISPLAY: shows the value as 0x...
        bool operator==(const InteractionSettings& other) const = default;
    };

    struct ScreenSettings {
        int x_bits = 6; // 6 = 64 pixels
        int y_bits = 6;
        ScreenColor color = ScreenColor::BLACK_WHITE;
        int size = 16;  // How long the longer side of the picture is on the canvas, in grid units. The pixels are always squares
        int Get_width() const { return 1 << this->x_bits; } // In pixels
        int Get_height() const { return 1 << this->y_bits; }
        int Get_color_bits() const { return screen_color_bits[std::to_underlying(this->color)]; }
        bool operator==(const ScreenSettings& other) const = default;
    };

    struct KeypadSettings {
        std::string keys = "0 1 2 3\n4 5 6 7\n8 9 A B\nC D E F"; // One line per row, the keys are separated by spaces
        KeyCodes codes = KeyCodes::POSITION;
        std::vector<std::uint64_t> values; // Only for KeyCodes::OWN: one per key, in the same order as the keys
        int key_size = 2; // Grid units
        bool use_keyboard = false; // The real keyboard presses the keys while the simulation is active
        bool operator==(const KeypadSettings& other) const = default;
    };

    struct PortSettings { // MODULE_INPUT and MODULE_OUTPUT, the name is the label of the component
        int bit_width = 1;
        int order = 0; // Position on the border of the module, from top to bottom
        bool operator==(const PortSettings& other) const = default;
    };

    struct ModuleSettings {
        ModuleId module_id = 0; // Which module this is an instance of
        bool operator==(const ModuleSettings& other) const = default;
    };

    struct GroupSettings { // The name is the label of the component. A group is never rotated, only its width and height are swapped
        int width = 24;
        int height = 16;
        CableColor color = CableColor::ORANGE;
        bool operator==(const GroupSettings& other) const = default;
    };

    struct CommentSettings { // The text is the label of the component, with "\n" between the lines. The box is always as big as the text, and never rotated
        bool operator==(const CommentSettings& other) const = default;
    };

    using ComponentSettings = std::variant<
        GateSettings, CableSettings, ConstantSettings, ClockSettings,
        MemorySettings, InteractionSettings, ScreenSettings, KeypadSettings, PortSettings, ModuleSettings, GroupSettings, CommentSettings
    >;

    struct Component {
        ComponentId id = 0;
        ComponentType type = ComponentType::AND;
        GridPos pos; // Top left corner of the body
        Rotation rotation = Rotation::right;
        std::string label; // Optional name shown on the canvas
        ComponentSettings settings;
        bool operator==(const Component& other) const = default;
    };



    // Questions that many files ask
    inline bool Is_decoration(ComponentType type) { // These change nothing in the simulation, they are only there for the user
        return type == ComponentType::GROUP || type == ComponentType::COMMENT;
    }

    inline bool Is_module_pin(ComponentType type) { // Not allowed in the main module, because nothing is outside of it
        return type == ComponentType::MODULE_INPUT || type == ComponentType::MODULE_OUTPUT;
    }

    inline bool Is_underground(ComponentType type) {
        return type == ComponentType::UNDERGROUND_IN || type == ComponentType::UNDERGROUND_OUT;
    }

    // These have no own width: they take the width of the cable at their input, also when it changes later
    inline bool Takes_cable_width(ComponentType type) {
        return type == ComponentType::METER || type == ComponentType::NULL_OUTPUT || type == ComponentType::CABLE_NODE || type == ComponentType::UNDERGROUND_IN;
    }

    // Easy Mode does not offer these. Components that are already there still work and can be edited.
    inline bool Is_advanced_type(ComponentType type) {
        switch (type) {
            case ComponentType::CABLE_NODE:
            case ComponentType::UNDERGROUND_IN:
            case ComponentType::UNDERGROUND_OUT:
            case ComponentType::RAM:
            case ComponentType::ROM:
            case ComponentType::DISK:
            case ComponentType::KEYPAD:
            case ComponentType::NULL_OUTPUT:
            case ComponentType::SCREEN:
                return true;
            default:
                return false;
        }
    }

    inline bool Is_memory(ComponentType type) {
        return type == ComponentType::RAM || type == ComponentType::ROM || type == ComponentType::DISK;
    }

    inline bool Is_turned(Rotation rotation) { // Then width and height are swapped
        return rotation == Rotation::down || rotation == Rotation::up;
    }

    inline bool Is_instance_of(const Component& component, ModuleId module_id) {
        const auto* settings = std::get_if<ModuleSettings>(&component.settings);
        return settings != nullptr && settings->module_id == module_id;
    }



    // Pins and wires
    struct PinRef { // Points to one pin of one component
        ComponentId component = 0;
        PinDirection direction = PinDirection::INPUT;
        std::uint32_t pin = 0; // Built-in components: 0, 1, 2... Instance of a module: id of the MODULE_INPUT or MODULE_OUTPUT inside
        auto operator<=>(const PinRef& other) const = default; // So it can be the key of a std::map
    };

    // The same pin as one number, for big lists where a std::unordered_map is faster.
    // It does not contain the direction, so never mix inputs and outputs in the same list.
    inline std::uint64_t Get_pin_key(const PinRef& ref) {
        return (static_cast<std::uint64_t>(ref.component) << 32) | ref.pin;
    }

    struct PinInfo { // Calculated by circuit/pins.hpp, never saved
        PinRef ref;
        GridPos pos;
        int bit_width = 1;
        std::string name;
    };

    // All wires from the same output are one cable, so they always have the same label and color
    struct Wire {
        WireId id = 0;
        PinRef from; // Always an OUTPUT pin
        PinRef to;   // Always an INPUT pin
        std::vector<GridPos> bend_points;
        std::string label; // Optional name shown on the canvas
        CableColor color = CableColor::NONE;
        bool operator==(const Wire& other) const = default;
    };



    // Tests of a module. They are done one step after the other, so a step can also check what the module remembers.
    struct TestStep {
        std::map<ComponentId, std::uint64_t> values; // MODULE_INPUT -> its value, MODULE_OUTPUT -> what it should be. Missing = 0, or not checked
        std::uint64_t wait_ticks = 0;                // More than 0: only waits this many ticks. The inputs stay as they are, and nothing is checked
        bool Is_wait() const { return this->wait_ticks > 0; }
        bool operator==(const TestStep& other) const = default;
    };

    struct ModuleTest {
        std::string name;
        std::uint64_t ticks_per_step = 0; // 0 = wait until nothing changes anymore
        std::vector<TestStep> steps;
        bool operator==(const ModuleTest& other) const = default;
    };

    struct Module {
        ModuleId id = 0;
        std::string name;
        std::unordered_map<ComponentId, Component> components;
        std::unordered_map<WireId, Wire> wires;
        std::uint32_t next_id = 1; // Used for components and for wires
        std::vector<ModuleTest> tests;
        bool operator==(const Module& other) const = default;
    };

    struct ModuleFolder { // Only to sort the modules in the library
        std::string name;
        std::vector<ModuleId> modules; // In the order the user wants
        bool operator==(const ModuleFolder& other) const = default;
    };

    struct Project {
        std::string name;
        std::unordered_map<ModuleId, Module> modules;
        ModuleId main_module = 0;
        std::vector<ModuleFolder> module_folders; // Modules that are in none of them are shown without a folder
        bool advanced_mode = false; // Easy Mode hides some components and tools in the editor, see Is_advanced_type. Projects from before version 9 are advanced.
        bool operator==(const Project& other) const = default;
    };



    // Something that is wrong with the circuit, shown in the Problems panel
    enum class ProblemLevel : std::uint8_t { // Sorted, the worst one is the last
        INFO,    // Completely normal while you are still building
        WARNING, // The circuit can still run
        CRITICAL // It can not. (Not called ERROR, because windows.h defines a macro with this name)
    };

    // What the Problems panel can do about a problem with one click, see editor/quick_fixes.cpp
    enum class QuickFix : std::uint8_t {
        NONE,
        DELETE_WIRE,         // A broken wire, or a second wire to the same input
        CONNECT_ZERO,        // All open inputs of the component get a Constant 0
        ADD_NULL_OUTPUT,     // All unused outputs of the component get a Null Output
        NEW_DISK_FILE,       // The Disk gets a file that no other Disk uses
        NAME_MODULE_PINS,    // Every module pin of the module gets a name, and every name is there only once
        ADD_UNDERGROUND_EXIT // Next to the entrance
    };

    struct Problem {
        ProblemLevel level = ProblemLevel::CRITICAL;
        std::string message;
        ModuleId module_id = 0;
        ComponentId component = 0; // 0 = not about a component
        WireId wire = 0;           // 0 = not about a wire
        std::vector<ComponentId> more_components = {}; // If several components have the same problem, it is only in the list once
        QuickFix fix = QuickFix::NONE;
    };
}
