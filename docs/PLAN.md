# TurboGate: Plan

This plan covers the architecture, the data structures and the build order. The code blocks are the intended headers. Details may change once we build them.

Contents: [1 Overview](#1-overview) · [2 Folders](#2-folders) · [3 Code style](#3-code-style) · [4 Circuit data](#4-circuit-data-what-you-edit) · [5 Simulation](#5-simulation-what-runs) · [6 Threads](#6-threads) · [7 Window and rendering](#7-window-and-rendering) · [8 Editor](#8-editor) · [9 Files](#9-files) · [10 Milestones](#10-milestones) · [11 Open questions](#11-open-questions)


## 1. Overview

There are two separate representations of a circuit:

```
 CIRCUIT (what you edit)                      SIMULATION (what runs)
 modules, components, wires,    Compiler      flat arrays of nodes,
 positions, names             ------------>   no modules, no positions
        ^                                             |
        |  edits                                      |  snapshot of all values, once per frame
        |                                             v
 EDITOR + RENDERER  <---------------------------------+
        |
        +--- commands (run, pause, flip a switch) ---> SIMULATION THREAD
```

Rules of the simulation:

| Topic | Decision |
|---|---|
| Values | Only 0 and 1. Every wire carries 1 to 64 bits. |
| Delay | Every gate and every RAM/ROM takes exactly 1 tick. |
| Free things | Wires, Splitters, Mergers, Cable Nodes and module borders take 0 ticks. |
| Drivers | Every input pin has at most one wire. An output can feed many inputs. |
| Unconnected input | Reads as 0. The editor shows a warning. |


## 2. Folders

```
main.cpp            Window, main loop
data_classes/       Plain data: enums and structs, almost no logic
circuit/            Pins, connection rules, editing functions, wire paths, save and load
simulation/         Compiler, simulator, simulation thread
engine/             Window (GLFW and OpenGL)
renderer/           Shader, sprites, text, canvas, and the code that turns a module into shapes
editor/             Mouse logic, selection, undo, clipboard, free ways for wires, the open project
ui/                 ImGui panels, the canvas tabs, the toolbar of the simulation, open and save
utilities/          Log, files, texts of numbers, PNG pictures
benchmark/          Own program: measures simulation speed (make benchmark)
tests/              Own program: checks that circuits behave correctly (make tests)
test_circuits/      Adder, flip-flop, mini CPU... for tests and benchmark
assets/             Sprites, shaders, fonts, example project
```

In `ui/`, `user_interface` only puts everything together. The work is done by parts with one job each: `simulation_controls` (toolbar, shortcuts, full window), `project_files` (open, save, recent projects, saving automatically), `memory_files` (files of RAMs and ROMs), `memory_editor` (writing them as hex), `module_popups` (making and deleting modules), `search_popup` (`Ctrl` + `F`), `quick_place` (`Space`), `shortcuts_window` (`F1`), `start_page`, one file per panel, `canvas_tab` with its `context_menu` and `minimap`, and `status_bar`. The bottom panels are `problems_panel`, `tests_panel`, `meters_panel` and `module_uses_panel`. The properties also use `port_list` (the order of the pins) and `property_rows`. Small widgets that more than one panel needs are in `widgets`.

Some big parts are split into two files: `circuit/project_file` handles the files of a project, and `circuit/module_json` what is inside of one. `editor/module_editor_mouse.cpp` is the part of `module_editor` that reacts to the mouse.

Lists that the user can see, and files, must not depend on the order in an `unordered_map`. `circuit/sorting.hpp` sorts them by id or by name.

**The most important rule:** `circuit/`, `simulation/` and `editor/` never include OpenGL, GLFW or ImGui. Only then can the benchmark and the tests run without a window.


## 3. Code style

This keeps the style of `old_project`:

- one namespace per folder (`engine`, `render`, `util`), and data namespaces with a `d` prefix (`dCircuit`, `dSim`)
- `PascalCase` types, `Upper_snake` functions, `snake_case` variables, `this->` for members
- an `enum class` ends with `COUNT` when we loop over it
- `util::Log_info("folder/file.cpp", "message")`

A few things I would do differently this time:

| Old project | New project | Why |
|---|---|---|
| Global `data` object used everywhere | Objects are passed as parameters. `main.cpp` owns them. | The simulation has its own thread. A global that two threads write to causes bugs that are very hard to find. |
| `throw "text" + std::string(...)` | `throw std::runtime_error(...)` | The old version throws a `std::string`. Neither `catch (const char*)` nor `catch (const std::exception&)` catches that, so the program just crashes. |
| `log_handler` includes glad | `Write_opengl_info` moves to `engine/` | Otherwise the benchmark needs OpenGL just to write a log. |
| Log file is opened for every message | Log file stays open, protected by a mutex | Both threads write to the log. |

Gate names are uppercase (`AND`, `OR`) for a reason: `and`, `or`, `not` and `xor` are reserved words in C++.


## 4. Circuit data (what you edit)

### 4.1 Ids and enums

```cpp
// data_classes/data_circuit.hpp
#include <cstdint>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace dCircuit {

    using ComponentId = std::uint32_t; // Unique inside one module, never reused
    using WireId = std::uint32_t;      // Unique inside one module, never reused
    using ModuleId = std::uint64_t;    // Random, so modules can be copied between projects

    const int MAX_BIT_WIDTH = 64;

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

    enum class PinDirection : std::uint8_t {
        INPUT,
        OUTPUT
    };

    enum class Rotation : std::uint8_t {
        right, // Default: inputs on the left, outputs on the right
        down,
        left,
        up
    };

    struct GridPos { // Everything snaps to the grid, so integers are enough
        int x = 0;
        int y = 0;
        bool operator==(const GridPos& other) const = default;
    };
```

### 4.2 Components

A component has common fields plus settings that depend on its type. The settings are a `std::variant`, like `TextItem` in the old project.

```cpp
    struct GateSettings {
        int bit_width = 1;   // 8 = one gate that works on a whole 8-bit cable
        int input_count = 2; // Always 1 for NOT and BUFFER
        int delay = 1;       // Ticks until the output changes. Always 1, only a BUFFER can have more
    };

    struct CableSettings { // SPLITTER and MERGER
        std::vector<int> part_widths = {1, 1}; // {4, 4} splits an 8-bit cable into two 4-bit cables, lowest bits first
    };

    struct ConstantSettings {
        int bit_width = 1;
        std::uint64_t value = 0;
        bool is_hex = false; // Shows 0x..., one digit per 4 bits
        bool starts_at_zero = false;
        bool is_binary = false; // Shows 0b..., one digit per bit. The Constant gets wider for it
    };

    struct ClockSettings {
        std::uint64_t half_period = 100; // Ticks between two flips
    };

    struct MemorySettings { // RAM and ROM
        int address_bits = 8;  // 8 = 256 entries, maximum 24
        int data_bits = 8;
        std::string file_path; // Loaded when the simulation starts. Empty = all 0
    };

    struct InteractionSettings { // SWITCH, BUTTON, LAMP, NUMBER_DISPLAY, METER, NULL_OUTPUT
        int bit_width = 1;
        bool is_color = false; // Only LAMP: shows 0xRGB, then it has 12 bits
        bool pauses = false;   // Only LAMP: a breakpoint
        bool is_hex = false;   // Only NUMBER_DISPLAY: shows 0x..., one digit per 4 bits
    };

    struct KeypadSettings {
        std::string keys = "0 1 2 3\n4 5 6 7\n8 9 A B\nC D E F"; // One line per row, the keys are separated by spaces
        KeyCodes codes = KeyCodes::POSITION; // POSITION, ASCII or OWN
        std::vector<std::uint64_t> values;   // Only for OWN: one per key
        int key_size = 2;                    // Grid units
        bool use_keyboard = false;           // The real keyboard presses the keys
    };

    struct ScreenSettings {
        int x_bits = 6; // 6 = 64 pixels, maximum 10
        int y_bits = 6;
        ScreenColor color = ScreenColor::BLACK_WHITE;
        int size = 16;  // Length of the longer side on the canvas, in grid units
    };

    struct PortSettings { // MODULE_INPUT and MODULE_OUTPUT
        int bit_width = 1;
        int order = 0; // Position on the border of the module, from top to bottom
    };

    struct ModuleSettings {
        ModuleId module_id = 0; // Which module this is an instance of
    };

    struct GroupSettings { // The name is the label
        int width = 24;
        int height = 16;
        CableColor color = CableColor::ORANGE;
    };

    struct CommentSettings {}; // The text is the label. The size comes from the text

    using ComponentSettings = std::variant<
        GateSettings, CableSettings, ConstantSettings, ClockSettings,
        MemorySettings, InteractionSettings, PortSettings, ModuleSettings, GroupSettings, CommentSettings
    >;

    struct Component {
        ComponentId id = 0;
        ComponentType type = ComponentType::AND;
        GridPos pos;
        Rotation rotation = Rotation::right;
        std::string label; // Optional name shown on the canvas
        ComponentSettings settings;
    };
```

### 4.3 Pins and wires

Pins are **not stored**. They are calculated from the component, because an AND gate with 4 inputs always has the same pins. That way they can never contradict the settings.

```cpp
    struct PinRef { // Points to one pin of one component
        ComponentId component = 0;
        PinDirection direction = PinDirection::INPUT;
        std::uint32_t pin = 0; // Index for built-in components, see below for modules
        bool operator==(const PinRef& other) const = default;
    };

    struct PinInfo { // Calculated by circuit/pins.hpp, never saved
        PinRef ref;
        GridPos pos;
        int bit_width = 1;
        std::string name;
    };

    struct Wire {
        WireId id = 0;
        PinRef from; // Always an OUTPUT pin
        PinRef to;   // Always an INPUT pin
        std::vector<GridPos> bend_points;
    };
```

- **Module pins:** for a module instance, `PinRef::pin` is the `ComponentId` of the `MODULE_INPUT` or `MODULE_OUTPUT` inside that module. If you reorder or rename the pins of your ALU, every wire on every ALU stays connected correctly.
- **Branching wires:** one output that feeds three inputs is three wires. If you start a wire in the middle of another one, the editor copies its path up to that point.

### 4.4 Modules and the project

A module is a **definition**. Placing it creates an instance, and editing the definition changes all instances. Your main circuit is a module too, so the editor only has to know one kind of thing.

```cpp
    struct Module {
        ModuleId id = 0;
        std::string name;
        std::unordered_map<ComponentId, Component> components;
        std::unordered_map<WireId, Wire> wires;
        std::uint32_t next_id = 1; // Used for components and for wires
    };

    struct Project {
        std::string name;
        std::unordered_map<ModuleId, Module> modules;
        ModuleId main_module = 0;
    };
}
```

Connection rules, checked in `circuit/validation.hpp`:

1. A wire connects an output to an input with the same bit width.
2. An input has at most one wire.
3. A module can never contain itself, not even indirectly.
4. Existing wires can break when a module changes, for example when a pin becomes wider. These are not deleted. They turn red and show up in the Problems panel.


## 5. Simulation (what runs)

### 5.1 Nodes

After compiling, only **nodes** are left. Every gate, memory, clock, constant and switch becomes one node with exactly **one output value** of up to 64 bits. So the node index is also the index of its value: `values[node]`.

Splitters, Mergers, wires and module borders disappear completely. Instead, every input knows which bits of which node it reads:

```cpp
// data_classes/data_simulation.hpp
#include <cstdint>
#include <vector>

namespace dSim {

    using NodeIndex = std::uint32_t;

    const NodeIndex ZERO_NODE = 0; // Always 0. Unconnected inputs read from here

    enum class NodeKind : std::uint8_t {
        AND,
        OR,
        XOR,
        MEMORY,
        DELAY,  // Output = input, but more than 1 tick later
        METER,  // Records every change of its input. Its value is the last one it has recorded
        SOURCE, // Constant, clock, switch, button: never evaluated, only set from outside
        COUNT
    };

    // Reads ((value >> source_shift) & mask) * multiplier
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
```

Example: an input connected through a Splitter to bit 5 of an 8-bit register is `{mask = 1, node = register, source_shift = 5}`. A Merger with 8 cables becomes 8 parts, and the multiplier moves each one to its place. The multiplier can also copy a bit: if one enable signal goes to all 32 bits of a register, that is still only one part. This is why cables are free, no matter how many Splitters you chain.

`NOT`, `NAND`, `NOR` and `XNOR` need no own kind. They are `OR`, `AND`, `OR` and `XOR` with an inverted output, and `BUFFER` is an `OR` with one input. Only a `BUFFER` with a longer delay has its own kind, `DELAY`.

### 5.2 The compiled circuit

```cpp
    struct Node {
        std::uint64_t output_mask = 1;  // Which bits exist, 8-bit node = 0xFF
        std::uint64_t invert_mask = 0;  // 0 = normal, output_mask = inverted (NAND, NOR, XNOR, NOT)
        std::uint32_t first_input = 0;  // Index in CompiledCircuit::inputs
        std::uint32_t first_reader = 0; // Index in CompiledCircuit::readers
        std::uint32_t reader_count = 0;
        std::uint16_t input_count = 0;  // Number of InputParts, not of pins
        NodeKind kind = NodeKind::SOURCE;
    };

    struct MemoryBlock { // Input pins: address, and for a RAM also data_in, write_enable
        NodeIndex node = ZERO_NODE;
        int address_bits = 8;
        int data_bits = 8;
        bool writable = false;   // true = RAM, false = ROM
        std::vector<std::uint64_t> words;
    };

    struct Clock {
        NodeIndex node = ZERO_NODE;
        std::uint64_t half_period = 100;
        std::uint64_t next_flip = 100; // Tick of the next flip
    };

    struct Delay { // Does the same as this many buffers in a row
        NodeIndex node = ZERO_NODE;
        std::uint64_t ticks = 2;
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
        std::vector<Screen> screens; // Node and number of bits
        std::vector<NodeIndex> settle_order; // See 5.5
    };
}
```

The inputs of a node are `inputs[first_input]` and the `input_count - 1` entries after it. The readers work the same way. There is one big `inputs` array instead of one `std::vector` per node. With a vector per node, the inputs would be scattered all over the memory, and waiting for memory is what makes simulators slow.

### 5.3 One tick

```
EVALUATE  for every node in the dirty list:
              calculate its new value from values[]
              if it is different: remember (node, new value)

COMMIT    for every remembered change:
              changed_bits = old value XOR new value
              values[node] = new value
              for every reader of the node:
                  if changed_bits & reader.mask is not 0, and it is not in the list yet:
                      add it to the dirty list of the next tick
```

During EVALUATE nobody writes to `values[]`, so all gates see the state of the previous tick and their order does not matter. That is exactly "1 tick per gate".

**Free speed-up:** when the dirty list is empty, nothing can happen until the next clock flip or the next change that waits in a buffer. With unlimited speed we jump directly there. If your clock is slower than necessary, the waiting ticks cost nothing.

**Buffers with a longer delay:** a buffer needs 1 tick like every gate, but you can choose more (up to 1 000 000). It does exactly the same as that many buffers in a row, so short pulses are not lost. When its input changes, the new value waits in a queue until its tick has come. So a long delay costs no more time than a short one. In the settle phase it is like a normal buffer.

### 5.4 RAM and ROM

```
addr[address_bits]  data_in[data_bits]  write_enable   ->   data_out[data_bits]
```

- **Read:** `data_out` follows `addr` with 1 tick delay.
- **Write:** in every tick in which `write_enable` is 1. There is no clock. So turn `write_enable` on only when `addr` and `data_in` are stable, otherwise a wrong entry is overwritten on the way. If you want to write on a clock edge, build that out of gates.
- **ROM:** has only `addr` and `data_out`.
- **Load and save:** both can be filled from a file, and the current content can be saved to a file at any time, also while the simulation is paused.
- **Memory editor** (`ui/memory_editor`, "Edit Content..." in the properties): you write the content as hex numbers, one per word, separated by spaces, commas or lines. `0x` and `_` are allowed, a small `0b` means binary (`0b1010`, `0B` stays the hex number 11), `@20` continues at address 0x20, `#` and `//` start a comment. It checks the text while you type (`sim::Parse_memory_text`, with the line of the mistake). Save writes the file (default `memory/<name>.bin`, missing folders are created) and makes the memory use it, as one undo step. Save also writes the text itself, with the comments and lines of the user, next to the file (`Program.bin` -> `Program.bin.txt`, `sim::Get_memory_text_path`). Opening it again shows this text if it still gives the same words as the file (`sim::Has_same_words`, zeros at the end do not count). Otherwise (a RAM wrote to the file, another program changed it, or there is no text file) it shows the file as text, 16 or 8 words per line, each line starting with its address; if an old text exists, a note says where it is.
- **Look inside:** double-click on a RAM or ROM while the simulation is active (`ui/memory_panel`). The yellow word is the one at the address input. **Look Up** (or Enter in the address box, which takes decimal, `0x` and `0b`) shows the word at an address below the toolbar, in decimal, hex and binary, always up to date, and marks it blue in the table. The simulation only sends the visible words and the looked-up one, so this is fast for big memories too.

**Screens** work like a RAM that you can see:

```
x[x_bits]  y[y_bits]  color[color_bits]  set  fill
```

- `set` gives the pixel at `x`, `y` the color, and `fill` gives it to all pixels. Both do it in every tick in which they are 1, so the same rule as for `write_enable` applies. x = 0, y = 0 is at the top left.
- **Colors:** black and white (1 bit), grayscale (8 bits), simple color (12 bits, `0xRGB`) and true color (24 bits, `0xRRGGBB`).
- The size is up to 1024 x 1024 pixels. The pixels are always squares, and the user chooses how big the picture is on the canvas.
- A screen has no output. To read pixels back, use a RAM next to it.
- At the start of the simulation all pixels are 0 (black).
- The window gets a copy of the picture, but only if it is different from the last one. `renderer/screen_texture` puts it into a texture, and it is drawn like a sprite.

A **Keypad** is many buttons in one component, for a num pad or a keyboard:

```
read   ->   code[code_bits]  valid
```

- **Keys:** the user writes them as text, one line per row and separated by spaces (`7 8 9 /`). Short rows are in the middle. At most 256 keys.
- **Codes:** what a key sends. *Position* = 0, 1, 2... row by row from the top left. *ASCII* = the code of its letter (`7` = 55, `A` = 65), and the names `Space`, `Enter`, `Back`, `Tab`, `Esc` and `Del`. ASCII has no codes for `Left`, `Up`, `Right`, `Down` and `Shift`, so they get 128 to 132. *Own* = a number for every key. ASCII has at least 7 bits (8 with Shift or an arrow), the others as many as the biggest code needs.
- **Presets:** Num Pad (ASCII), Hex Keypad (position = its value) and Keyboard (ASCII, with Shift and the arrows, so 8 bits). Its rows have 11 and 13 keys, because short rows are centered: then the columns stay in line and `Up` is above `Down`.
- **Buffer:** a click on a key puts its code into a buffer for one key. A newer key replaces an older one that was not read yet.
- **Reading:** like `write_enable` of the RAM, it happens in every tick in which `read` is 1. Then the buffer goes to the outputs and is emptied, so a key is on the outputs for exactly one tick. `valid` = 1 means there was a key, `valid` = 0 and `code` = 0 means the buffer was empty. When `read` is 0, both outputs are 0.
- **In the simulator** it is a node with the bits `code` and `valid` above them. It reads its own output, so it is evaluated again in the tick after every change, and the outputs go back to 0.
- **The real keyboard** (`ui/keyboard_capture`): with "Use the keyboard", the keyboard presses the keys while the simulation is active and the canvas (or the full window) has the focus. The status bar then shows "Keyboard: keypads".
  - Letters, numbers and signs come from the typed text, so they follow the layout of the keyboard (`$` on a German keyboard too). `a` also presses a key `A`, if there is no key `a`.
  - Space, Enter, Back, Tab, Esc, Del, Shift and the arrows come from the keys themselves. They repeat while held down. With Ctrl or Alt they are shortcuts, not keys.
  - It works for every keypad with the option, in every instance of its module, also when another module is visible. If several keypads have the key, all of them get it. The key looks pressed for a moment.
  - A key without a real one ("Start", "Exit") is only clicked with the mouse.
  - A keypad with the key `F` or `Esc` takes it away from the shortcuts "show everything" and "leave the full window" (F11 still works).

### 5.5 Start state

If everything starts at 0, a latch made of two NOR gates blinks forever, because both gates switch at exactly the same time. So before tick 0 there is a **settle phase**: gates are evaluated one after the other, and each result is visible immediately. One NOR gate is then first, like in real hardware, and the latch settles.

- The order is fixed, so a circuit always starts the same way.
- The phase has a limit, because some circuits (a NOT connected to itself) never settle.
- It only helps at the start. If you release Set and Reset in the same tick later, the latch still blinks. In real hardware this is a forbidden input too.
- **Constants** are normally on already in the settle phase, as if they had always been there. So the circuit never sees them turn on, and an edge detector behind one never fires. With **"Start at 0"** (in the properties) a constant is 0 in the settle phase and gets its value in tick 0, like a switch that is flipped before the first tick: its readers see the change in tick 1, with the real delays. The compiler puts these constants into `CompiledCircuit::late_sources`.

### 5.6 How fast is it?

Measured with `make benchmark` in milestone 1, on your PC. The circuit is a small test CPU that executes one instruction per clock cycle:

| Circuit | Gates | Active per tick | Ticks/s | CPU cycles/s |
|---|---|---|---|---|
| 8 registers, 16 bit | 1 919 | 2.2 % | 5 400 000 | 87 000 |
| 16 registers, 32 bit | 6 826 | 1.3 % | 2 900 000 | 30 000 |
| 256 registers, 32 bit | 100 198 | 0.9 % | 220 000 | 2 300 |
| 16 registers, 32 bit, **bus-wide gates** | 505 | 2.3 % | 11 500 000 | 123 000 |
| 256 registers, 32 bit, **bus-wide gates** | 4 585 | 1.4 % | 1 600 000 | 17 000 |

The simulator does about 100 to 250 million gate evaluations per second. Use bus-wide gates where you can: the same CPU then runs 3 to 7 times faster.

What really counts is **CPU clock cycles per second**. Possible improvements, in the order I would try them:

1. **Better memory layout** (done, `simulation/node_order`): the nodes are numbered in the order the signals travel, so gates that switch at the same time are close together. Circuits out of nested modules run 1.1 times (7 000 gates), 1.6 times (73 000 gates) or 1.8 times (219 000 gates) faster. The settle phase still uses the old order, so every circuit starts like before.
2. **Bit-parallel simulator** for circuits with a lot of activity.

There will be no mode that skips the delays of the gates (evaluating everything once per clock cycle). It would be faster, but timing is one of the things you should learn here.

### 5.7 The simulator interface

```cpp
// simulation/simulator.hpp
#include <cstdint>
#include <span>

namespace sim {

    class Simulator { // So we can try a second simulator without changing the rest
    public:
        virtual ~Simulator() = default;

        virtual void Load(dSim::CompiledCircuit circuit) = 0; // Also does the settle phase
        virtual void Run_ticks(std::uint64_t count) = 0;
        virtual void Set_source(dSim::NodeIndex node, std::uint64_t value) = 0; // Switches and buttons

        virtual std::span<const std::uint64_t> Get_values() const = 0;
        virtual const dSim::MemoryBlock& Get_memory(dSim::NodeIndex node) const = 0;
        virtual const MeterRecording& Get_meter(dSim::NodeIndex node) const = 0;
        virtual std::vector<MeterRecording> Take_meters() = 0; // Do not use the simulator anymore after this
        virtual const std::vector<dSim::ScreenImage>& Get_screens() const = 0;
        virtual std::uint64_t Get_tick() const = 0;
        virtual std::uint64_t Get_evaluation_count() const = 0; // For the benchmark
    };
}
```

### 5.8 The compiler

1. Walk through the main module and all module instances inside it. Every gate, memory and source gets a node.
2. For every input pin, follow the wire backwards through Splitters, Mergers and module borders until a real node is reached. The result is a list of `InputPart`.
3. Build the `readers` list from the `inputs` list.
4. Report errors: cables that form a loop without any gate, broken wires, missing modules.

The compiler also keeps a tree of all module instances. With it, the editor can answer "which node is this wire in `ALU 2 -> Adder 7`?", so you can open a running module and look inside.


### 5.9 Tests of modules

Every module except the main module can have tests (`simulation/module_tests`, panel "Tests"). A test is a table with one row per step. A step sets the inputs, waits, and compares the outputs. Empty outputs are not checked.

- **The steps depend on each other:** nothing is reset between them, so flip-flops and memories can be tested too. Clock inputs are set like every other input. Every test starts with a fresh module.
- **Waiting:** normally until nothing changes anymore. If that never happens (after 10 000 ticks), for example because there is a Clock inside, choose the number of ticks per step.
- **Wait steps** ("+ Add Wait"): a row that only lets a number of ticks pass. The inputs stay as they were, and nothing is checked. So "set the inputs in tick 1, wait 10 ticks, check in tick 12" is three rows with 1 tick per step. The result column shows the tick of every row. A step with a fixed number of ticks always runs exactly that many, and ticks without changes cost nothing, so a long wait is fast.
- **How it works:** the module is put alone into a new main module with a switch at every input. This runs in the background with a copy of the project.
- The tests are saved in the file of the module. They know the pins by their id, so you can rename and sort the pins.

### 5.10 Signal meters

A Meter is connected to a cable and records every change of the signal with its exact tick (`simulation/meter_recording`). The panel "Signal Meters" (`ui/meters_panel`) shows all of them below each other, with the time from left to right, like the waveforms of a Verilog simulator.

- **Name:** the one of the meter, or of its cable. A meter inside a module records every instance on its own: "Adder #2 > Carry".
- **Width:** a meter gets the width of the cable when you connect it.
- **How it works:** a meter is a node without readers. It is only evaluated when its input changes, so a signal that does not change costs nothing.
- **Memory:** every meter keeps its newest 1 000 000 changes (16 MB), and all together not more than 16 000 000.
- **Window:** it only asks for the visible rows and ticks. Changes that are closer together than one pixel are sent as one block.
- **Mouse:** a tooltip over the wave shows the value at the tick under the mouse, also when a segment is too short for its number. The cursor snaps to a change that is less than 6 pixels away, but not inside a segment that is narrower than 12 pixels: there it would always jump to the end of a short pulse and show the value after it.
- After stopping, the recordings stay until the next start. They are not saved in the project.

### 5.11 Lamps: colors and breakpoints

- **Color lamp:** "Shows: Color 0xRGB" gives the lamp 12 bits, 4 per color (`0xF00` = red, `0xFFF` = white, `0` = black). Each channel is multiplied by 17, so `0xF` = 255. In the editor it says "RGB".
- **Breakpoint:** "Pause when on" (a red dot on the lamp). The simulation thread pauses itself right after the tick in which the value of the lamp changes from 0 to something else. That is exact, also in the middle of a batch or a long step. A lamp that stays on does not pause again: only the next time it turns on.
- **How:** at the start, `sim::Simulation` collects the signals of all breakpoint lamps in every instance and gives them to the `SimulationThread`. Without breakpoints it runs the ticks in batches as before. With breakpoints it runs tick by tick and checks them, which is a bit slower.
- **Window:** the snapshot counts the hits. When the number grows, the state becomes PAUSED and a popup says which lamp in which module and in which tick. "Show the lamp" opens that instance and moves the camera to it. Run (F5) continues.


## 6. Threads

| Thread | Does |
|---|---|
| Main | Window, input, editor, rendering at 60 fps (or your setting) |
| Simulation | Owns the simulator, runs ticks in small batches |

They share only two things, both protected by the same mutex:

- **Commands**, window to simulation: run, pause, steps, speed, flip a switch.
- **Snapshot**, simulation to window: a copy of all values and of the visible words of open memories, and the visible part of the signal meters. It is made when the window has used the last one, so it is never made for nothing.

The structs are in `data_classes/data_sim_control.hpp`.

| Part | What |
|---|---|
| `simulation/simulation_thread` | The loop: do the commands, run a small batch of ticks, make a snapshot. It knows nothing about modules |
| `simulation/simulation` | What the window uses. Compiles the project, starts and stops the thread, finds the value of a pin |

Details:

- **Start:** the project is translated (chapter 5) every time you start, in a background thread. The example needs 0.2 ms, 1.5 million gates about 0.7 seconds. If it takes longer than 0.1 seconds, there is a progress bar.
- **Unlimited speed:** the batches get bigger or smaller until they take about 1 ms. So the commands never wait long.
- **Limited speed:** the thread sleeps until the next tick has to be done. If the circuit is too big for the speed, it runs as fast as it can and does not try to catch up later.
- **Short clicks:** a button stays pressed for at least 1 tick, even if you release it earlier. Otherwise a click at 1 tick per second would do nothing.

### In the editor

| Input | Does |
|---|---|
| `F5` | Run and pause |
| `F10` | 1 tick. Keep it pressed for many, or click on the button with the right mouse button to do more ticks at once. The first one only starts the simulation, so you can set the switches before |
| `Shift` + `F5` | Stop, then you can edit again |
| `F11` | Full-window mode: only the circuit, without the panels. `Esc` goes back |
| Click on a switch or an input of the main module | Flips it. With more than 1 bit, you type the value (`12`, `0xC` or `0b1100`) |
| Hold a button | Pressed until you release it |
| Mouse on a wire or pin | Shows the value and the number of bits. The whole cable lights up |
| `Alt` + `Left`, `Alt` + `Right` | Back and forward, like in the editor |
| Double-click on a RAM or ROM | Shows its content, and can save it to a file |
| Double-click on a module | Looks inside this instance. The path above the canvas leads back |

While the simulation runs or is paused, the circuit can not be edited. The simulation always starts with the main module. Every module has one tab, which shows one of its instances. If a module is placed several times, its instances are numbered in the order you placed them ("Adder #2"), and a list above the canvas switches between them. If you go back to the outside, the instance you come from is selected.


## 7. Window and rendering

### 7.1 What we take from the old project

| Part | Plan |
|---|---|
| `window`, `callbacks` | One small `Window` class with OpenGL 4.3 core, without the global objects |
| `shader` | Almost unchanged. Uniform locations are cached instead of asked for every time |
| `mesh`, `file_handler`, `log_handler` | Almost unchanged |
| `time` | Not needed, because VSync limits the frames and ImGui counts them |
| `input` | Not needed, because ImGui already knows everything about mouse and keyboard |
| `renderer`, `text_drawer` | New, see below |

The old renderer was right for a pixel-art game, but three things do not fit here:

- It calculates all vertices again on the CPU every frame. With 100 000 wires this gets slow.
- Every text and every color is its own texture, and every texture is its own draw call.
- Positions are rounded to whole pixels, which makes smooth zooming jump.

### 7.2 Panels: Dear ImGui

ImGui (docking version) draws everything around the canvas. It is a library of source files that we put into `include/imgui/`.

```
+---------------------------------------------------------------+
|  File  Edit  View      [Run] [Pause] [Step]   Speed: [ 100 ]  |
+------------+-------------------------------------+------------+
| GATES      |  Main  |  ALU  |  Register  |       | PROPERTIES |
|  AND       +-------------------------------------+  Type: AND |
|  OR        |                                     |  Width: 8  |
|  ...       |                                     |  Inputs: 2 |
| MODULES    |          canvas (our OpenGL)        |            |
|  ALU       |                                     |            |
|  Adder     |                                     |            |
+------------+-------------------------------------+------------+
|  PROBLEMS: 1 wire has the wrong width in "ALU"                |
+---------------------------------------------------------------+
|  Tick 12 480 112      184 000 ticks/s      60 fps             |
+---------------------------------------------------------------+
```

### 7.3 Canvas: our own OpenGL

The canvas is drawn into a texture, and ImGui shows this texture inside a tab. We use **instancing**: one small struct per shape, and the GPU makes the quad out of it.

The structs are in `renderer/canvas_types.hpp`. Every list is one draw call, and they are drawn in this order:

| List | What |
|---|---|
| `ShapeInstance`, `GlyphInstance` (groups) | The colored rectangles of the groups and their names, behind everything else |
| `LineInstance` | One straight piece of a wire. Multi-bit cables are thicker and blue |
| `ShapeInstance` | A box with round corners and a border: switches, modules, RAM... |
| `SpriteInstance` | A gate, with its rotation |
| `ShapeInstance` (pins) | Pins and the dots where a wire splits up |
| `GlyphInstance` | One letter, with its rotation |

`renderer/scene_builder` turns a module into these lists: it does the signals and the wires, `component_painter` knows how every component looks like, and `cable_labels` finds the places for the labels. All vertex shaders start with the same code, so it is only once in `common_vertex.glsl`. There is no MSAA: the shaders calculate smooth edges themselves.

This is what makes it fast:

- **Moving and zooming** only changes the camera uniform. No shape is uploaded again.
- **Changing signals** only updates one small buffer with the color of each signal (`SignalColors`). Lines and shapes know the number of their signal, and the shader looks up the color.
- **Switches, lamps and displays** change their shape and text, so `renderer/live_scene` builds them again in every frame. But only the visible ones.
- **Shapes are uploaded again** only when you edit something. While you drag something, only the moving parts and their cables.
- **Text** uses one font texture with all letters (made with FreeType, stored as distances to the edge, so it stays sharp at every zoom), so all text is one draw call.
- **Zoomed far out**, text and pins are skipped. Only the names of groups stay.

If a component is rotated by 90° or 270°, all of its texts are rotated with it, so they have as much space as before. By 180° they stay normal, because nobody reads upside down.

Measured on your PC: 100 000 gates with 199 200 wires take 1.4 ms per frame, and 2.0 ms while the simulation runs. 60 fps allows 16.7 ms.

### 7.4 Wires

A wire without bend points finds a simple way by itself (`circuit/wire_path`). It does not know the other wires. If two different signals would lie on top of each other, the editor adds bend points when you connect them (see chapter 8).

### 7.5 Colors

The canvas has a **white background**, so the dark gates are easy to see. The ImGui panels use a light theme too. The signal colors have to be visible on white: gray (or blue for cables with more than 1 bit) for 0, and green for everything else.

### 7.6 Gate shapes

The gates use the curved American shapes. They are not pictures: `assets/shaders/gate_fragment.glsl` calculates them from circles, lines and rectangles for every pixel, so they have smooth edges and stay sharp at every zoom. The meter is drawn the same way. Everything else (wires, pins, lamps, switches, modules, RAM) is drawn with the normal shapes and lines.

- Every gate is 4x4 grid units and faces right. `renderer/sprites.cpp` gives every type the number of its shape in the shader. All gates are one draw call.
- Inputs are on the left edge at y = 1 and y = 3 (one input: y = 2). The output is on the right edge at y = 2.
- The lines from the pins to the gate are normal lines *below* the shape, so they end correctly at the curved back of an OR. At a XOR they end at its extra curve, so the gap behind it stays free.
- With more than 3 inputs the gate stays the same size, and a vertical line makes its back longer.
- The sizes (border, back, front, bubble, the curves of the OR) are in the shader and in `renderer/component_painter.cpp`. If one changes, the other has to change too.
- The bubble of NAND, NOR, XNOR and NOT is the output pin, so no other circle is drawn there. It has the color of the gate and a thick border, so it looks like a part of the gate and not like a normal pin (pins are white). While the simulation runs, it is filled with the color of the signal.
- A buffer with a longer delay shows it: normally as a title above it ("4 ticks"). With View > Ticks Inside Buffers (on by default, also in the settings), only the number is inside the triangle, in white and always upright. That is more compact in circuits with many delays. Only buffers can have another delay than 1.
- `assets/icons/` contains the 16x16 icons of the toolbar.


## 8. Editor

The editor is split in two. `editor/` does the work and knows nothing about the window, so the tests can use it with a simulated mouse. `ui/` gives it the mouse and the keyboard, and draws the result.

| Part | What |
|---|---|
| `editor/document` | The open project: open, save, was it changed, list of problems |
| `editor/module_editor` | One per module: what the mouse does, selection, undo |
| `editor/actions` | Bigger changes: move, rotate, delete, copy, insert |
| `editor/module_extraction` | Turns the selected parts into a new module |
| `editor/geometry` | Where is everything? Finds what is below the mouse |
| `editor/routing` | Finds a free way for new wires, or a new way for old ones |
| `editor/search` | Finds components, cables and modules by their name |
| `data_classes/data_editor.hpp` | Selection, clipboard, the wire that is being drawn... |

How it works:

| Input | Does |
|---|---|
| Drag or click in the library | New component hangs on the mouse. Shift places more than one |
| `Space` on the canvas | Type a name (`xor`, or the name of a module), `Enter`: it hangs on the mouse |
| Drag from pin to pin, or click both | New wire. Clicks in between add corners |
| Drag from a wire | New wire with the same signal |
| Drag a selected wire | Moves this piece of it |
| Drag a component, or the arrow keys | Moves the selection, the wires follow |
| Drag on an empty place | Selection box |
| `Ctrl` or `Shift` + click | Adds to the selection, or takes it out again; with a selection box, adds everything inside. `Ctrl` on a pin draws a wire (many in the Advanced Mode), only `Shift` places more than one |
| Drag the title of a group | Moves the group and everything inside of it |
| Drag the edge or corner of a group | Changes its size |
| Double-click on a module | Opens it |
| Double-click on a comment | Changes its text |
| Keep the mouse on a pin | Shows its name and how many bits it has |
| Mouse on a wire or pin | The whole cable lights up, with the pins at its ends |
| Click with the right mouse button | Menu: open, rotate, change to another type, duplicate, copy, cut, delete, paste. On a wire: label, color, find a new way |
| `R`, `Del`, `Esc`, `F` | Rotate, delete, cancel, show everything |
| `Ctrl` + `Z` `Y` `C` `X` `V` `D` `A` | Undo, redo, copy, cut, paste, duplicate, select all |
| `Ctrl` + `G` | Make a module from the selection |
| `Ctrl` + `Shift` + `G` | Make a group around the selection |
| `Ctrl` + `N` `O` `S` | New, open, save |
| `Ctrl` + `F` | Find something in the whole project |
| `Alt` + `Left`, `Alt` + `Right` | Back and forward: to the module and the place where you were before. The side buttons of the mouse do the same |
| `F1` | A window with all keys and mouse actions |

- **Undo** stores a copy of the module before every edit. That sounds wasteful, but one module usually has a few hundred components, because big things are built from smaller modules. In return we need no "undo" code for every single action. The history is limited to 100 steps, and to fewer for huge modules.
- **Wires do not lie on top of each other:** when you connect or move something, the editor looks for a free way (`editor/routing`). If you add corners yourself, it does not change them. It does not know rotated components yet, so add corners there.
- **Dragging in huge modules** only calculates the parts that move, and their cables. With 100 000 gates in one module, a step takes as long as a normal frame (30 ms on the laptop, before it was 440 ms). Only the start and the end of a drag are slow (0.4 and 0.8 seconds), because everything is built again there.
- **Cables** can have a label and one of 16 colors. All wires from the same output are one cable and look the same. The stripes are your color and the state: gray = off, green = on.
- **Labels of cables** look for a free place (`renderer/cable_labels`): next to the 8 longest straight pieces of the cable, on both sides, starting in the middle. If nothing is free, the label goes where it covers the least. While you drag something, the moving part does not know the rest, so labels can cover something until you let go.
- **Values on hover:** while the simulation is active, a pin or a cable under the mouse shows its value in decimal, hex and binary (in groups of 4 bits). The name is the label of the cable, or the name of the pin. If the highest bit is set, it also shows the value as a signed number: `200 (signed: -56)`.
- **Pictures:** File > Save Picture saves a PNG, with the colors of the simulation if it is active. *Whole Module* draws everything once more into its own framebuffer, at 40 pixels per grid unit (less for huge modules: at most 16384 pixels per side and 30 million pixels), without the selection, and with the grid only if it is switched on. *Visible Part* is exactly what the canvas shows. `utilities/png_file` writes it without a library: RGB, and a simple compression that only looks one pixel to the left and one row up, which is enough for flat colors. Without a file dialog, it goes next to the project.
- **Search:** `Ctrl` + `F` finds components (by name or type), labels of cables and modules, and `Enter` goes there. It also works while the simulation runs. Results in the open module come first, and there are at most 500. The search field in the library filters the library, and `Enter` takes the first result.
- **Quick place:** `Space` opens a small list at the mouse with all types of components and all modules that can be placed here (not the module itself, and not one that contains it). The best fit comes first: the same name, then names that start with the text, then names with a word that starts with it, then the rest (`util::Get_match_rank`).
- **Change to another type** keeps the id, the name and the wires. Only types with nearly the same pins are offered: gates among each other, Switch and Button, Lamp, Number Display and Meter, RAM and ROM (`editor::Get_type_changes`). Settings that only the old type had are reset, for example the delay of a Buffer. If the new type has fewer inputs, the free ones go away first (see "Fewer inputs"), only then wires are lost. It is one undo step, also for many selected components.
- **Find a new way** forgets the corners of the selected wires and lets `editor/routing` search again, one wire after the other, so later wires see the new ways of the earlier ones.
- **Back and forward** remember the module and the camera, before you open another module (double-click, library, tabs), before a search result or a problem moves the camera, and before the start page. At most 50 places. Opening another project forgets them.
- **Minimap:** if the module does not fit into the view, a small picture of it is in the bottom right corner, with a rectangle for the visible part. A click or a drag on it moves the camera there. It is drawn into its own framebuffer, only when the module changes. It can be switched off in the View menu.
- **Start page:** when no module is open, the canvas shows big buttons: continue with the open project, new project, open project, the examples and the recent projects. At the start of the program it is shown instead of the last project, unless it is switched off in the settings. Help > Start Page closes all tabs to get there.
- **Size of the user interface:** 75 % to 200 % in the settings, on top of the scale of the operating system. Changing it builds the style again from the normal sizes, between two frames.
- **Copy-paste** duplicates loose parts. Placing a module creates a linked instance.
- **The example** can be changed, but saving asks for a new folder. `make` copies the assets again, so your changes would be lost there.
- **Make a module from a selection:** the selected parts move into a new module, and an instance of it takes their place. Every signal that crosses the border of the selection becomes one pin, named after the cable label or what it was connected to. Switches, buttons, lamps, displays and module pins stay outside. Undo brings the old parts back, but the new module stays in the library.
- **Cable Nodes** (library, "Cables") are a small dark box with one input and one output, to bring a signal to a fixed place, for example to the edge of a group, and fan it out from there. They take the width of the cable that is connected to their input, like a Meter. This also happens later: after every edit, Cable Nodes, Meters, Null Outputs and Underground Cables follow the width of their cable, along whole chains (`circuit::Sync_cable_widths` in `ModuleEditor::Finish_edit`). While connected, the properties show their width without a field to change it. The compiler goes through them like through a Splitter (`Compiler::Follow_output`), so they are no nodes of the simulation and cost nothing.
- **Underground Cables** (library, "Cables"), like the underground belts in factory games: an **Underground Entrance** takes a signal, and every **Underground Exit** with the same name in the same module gives it out again, without a wire in between. The name is the label of the component.
    - New entrances get a free name ("Cable 3"), a new exit gets the name of the newest entrance. The exit has a list of all entrances in its properties. Renaming an entrance takes its exits along.
    - The entrance takes the width of the cable like a Meter. The exits always get the width of their entrance (`circuit::Sync_underground_widths`, after every edit in `ModuleEditor::Finish_edit`).
    - Errors: an entrance without a name, two entrances with the same name, an exit without an entrance, different widths. An entrance without exits is an info.
    - The compiler goes from an exit to the input of its entrance, like through a Cable Node, so they cost nothing. Every copy of a module has its own cables.
    - Copying an entrance gives it a new name, together with the exits that were copied with it. A copied exit alone stays at its cable. "Make module" refuses to cut a cable in two.
- **Disks** (library, "Memory") are permanent memory. Inputs: address, data in, read, write. Outputs: data out, busy, done.
    - An access starts when read or write turns on (an edge, so a request that stays on until "done" does not start twice; if both are on, it writes). While it is busy, it ignores its inputs.
    - Time: "Seek ticks" (default 20) for a new address, "Next ticks" (default 2) for the same address as the last access or the one after it. Exact ticks, so the simulation stays the same on every computer. Then "done" is on for 1 tick, and data out has the word that was read.
    - The node value is data out, then busy and done above it, so a disk has at most `MAX_DISK_DATA_BITS` = 62 data bits. `Follow_output` uses this offset like for a keypad.
    - The file is required (default `disks/disk.bin`), in the same format as RAM/ROM files. A missing file = a new disk that starts with 0, also in the document checks. Two disks with the same file are a critical problem, also the same disk in two copies of a module.
    - Saving: `Simulator::Save_disks()` writes only disks with changes, without the zeros at the end. `SimulationThread` calls it when the simulation is paused, at most once a second while it runs, and when the thread ends; `Simulation::Stop` saves again and reports errors, the window shows them as a message. Module tests never save.
- **Groups** are colored rectangles with a name, to keep a big circuit organized. They change nothing in the simulation. A component belongs to a group if it is completely inside, nothing else is saved. Moving, rotating and copying a group takes its content with it, deleting it only removes the rectangle. Only the title and the edges react to the mouse, the inside is like an empty canvas. Groups can be inside of other groups.
- **Comments** are boxes with text, with as many lines as you want. The box gets as big as its text (the size is estimated in `circuit/pins`, because the font belongs to the renderer). The text is written in the properties. Comments are never turned: if you rotate them together with other parts, only their place changes. Wires go around them.
- **Delete a module:** right-click on it in the library. Its instances disappear from all other modules. If you undo that in one of them, the module comes back, but the other ones need their own undo. A module that is not used anywhere can not be brought back. The main module can not be deleted.
- **Problems panel:** every problem has a level, and you can hide each level. A click on a line selects everything it is about.
    - **Error** (red): the circuit can not run. The files of RAMs and ROMs are checked once per second, so a missing one is already visible before the start.
    - **Warning** (yellow): probably a mistake. Inputs that are not connected, components on top of each other (one line for the whole pile), pins with the same name, a ROM without a file, an empty module that is used, and signals that never settle at the start (chapter 5.5).
    - **Info** (gray): normal while you are still building. To silence "The output is not used" on purpose, connect a **Null Output**: it takes the width of the cable like a Meter, and the compiler makes no node for it, so it costs nothing. Modules that the main module never needs (also gray in the library), outputs nobody uses, module inputs that do nothing, pins without a name. An unused module only gets this one info. The number in the title of the panel does not count infos.
    - `circuit/validation` finds the errors and the inputs that are not connected, `circuit/hints` almost everything else.
    - **Quick fixes:** some problems have a button in front of them (`dCircuit::QuickFix`, done in `editor/quick_fixes`). Delete a broken wire or a second wire to the same input, connect all open inputs of a component to a Constant 0, give all unused outputs a Null Output, give a Disk its own file, name the module pins (and make double names unique), add an exit to an Underground Cable. The new components are placed in front of the pins, turned like the component, every second one further away. Each fix is one undo step in its module. Fixed problems of the last start disappear from the list until the next start.
- **Fewer inputs:** if a gate gets fewer inputs (in the properties, for many at once, or with Change to NOT or Buffer), the free inputs go away first, from the bottom up, and the wires move to the inputs that are left (`editor::Keep_connected_inputs`). Only if there are not enough free inputs, the wires of the lowest connected ones are lost.
- **Library tooltips:** every component explains itself in one or two sentences, the gates also with a truth table for 2 inputs (NOT: 1 input). The Clock says its default half period.
- **Many components at once** (Advanced Mode; the Easy Mode only shows how many of which type)**:** if several components are selected, the properties show how many of which type, and the settings that all of them have (`editor/shared_settings`): bit width (not where the cable or the entrance decides it), inputs, delay, half period, value and "Start at 0" of Constants. A different value shows an empty field with "different". The rows are in an orange box that says "Editing ALL 8 components at once", and each name says "(all 8)". `ModuleEditor::Change_components` changes all of them in one undo step; if one of them is not allowed (for example 0 inputs), nothing changes and the message says why.
- **Line up and spread evenly** (Advanced Mode, right click > Line Up, or the buttons in the properties of several components, `editor/arrange`): left edges, centers, right edges, top edges, middles, bottom edges, and the same space between them across or down (at least 3; the first and the last one stay). Groups are left out. Each component is moved with `Move_components` like with the arrow keys, so the wires follow; all of it is one undo step.
- **Zoom to the selection:** `Shift` + `F` (Advanced Mode, also View > Zoom to Selection), like `F` but only for what is selected.
- **Module Uses panel** (`ui/module_uses_panel`, at the bottom next to the Problems): where a module is placed, so after a change (for example of its timing) you know what to check again. It shows the module of the open tab, or the one chosen in its list (with a search field, Enter takes the first match), or from right click > "Find All Uses" on an instance or in the library. One row per instance (`circuit::Find_uses`): the module it is in, its title like "Adder #2", and how often that place is in the whole circuit (`circuit::Count_copies`: the main module is there once; a loop counts 0). A click on a row opens it and selects the instance, and the panel keeps that module instead of following the new tab. Below: the modules that contain it through other modules (`circuit::Find_all_users`), and in the Advanced Mode the modules with tests (itself or a user) to run again. It is only found again when the revision of the document changes.
- **Many wires at once:** hold `Ctrl` when you finish a wire (`editor/many_wires`). Each end is a *row*, this pin and the next ones of the same component, or a *column*: the same pin of all selected components, from top to bottom, if its component is selected with others and the other one is not. Both start at the pin of the drawn wire. Pairs with different widths are left out, and a message says how many. While drawing with `Ctrl`, the other wires are shown as straight lines, and a tooltip says how many there will be.
- **Easy Mode and Advanced Mode** (per project, File > Advanced Mode, saved as `advanced_mode` in `project.json`). A new project asks, "No" is the default; projects from before version 9 open in the Advanced Mode. The Easy Mode only hides ways to *create* things, everything that is already there keeps working and shows all its properties. Hidden in the Easy Mode:
    - Components (`dCircuit::Is_advanced_type`): Underground Cables, Cable Nodes, RAM, ROM, Disks, Keypads, Null Outputs, Screens. Without RAM, ROM and Disk there is no way to the Memory Editor either, and without a Keypad the real keyboard does nothing.
    - Properties: the color and the breakpoint of a Lamp, Hex of a Number Display and the "Shows" choice of a Constant (unless it is not Decimal), and "Equal Pins..." of Splitters and Mergers.
    - Tools: many wires at once (Ctrl), module folders (the library shows one list), quick place (Space), the Tests panel, right click > Change to, right click > Find a New Way, right click > Line Up (and its buttons in the properties), changing many components at once in the properties, Shift+F, the quick fix "Add a Null Output", File > Save Picture. The shortcuts window and the status bar do not mention them. If the user presses Space, or Ctrl while drawing a wire, the status bar says where the tool is.
    - Speeds above 1 000 ticks/s, also "Unlimited". A faster speed is set back to 1 000 when the project is in the Easy Mode.
    - The library says at the bottom: "More components: File > Advanced Mode". The Counter example is in the Easy Mode.
    - Not hidden, on purpose: wide cables with Splitters and Mergers, Meters, modules (also Make Module from the selection), groups and comments, labels and colors of cables, the order of module pins, the problem filters and infos in the Problems panel, search, back and forward, the minimap, the instance chooser, the full window mode, clocks, the delay of a Buffer and "Start at 0".
- **Module folders:** in the library, right-click on a module > Move to folder, or the button "New Folder". Folders and their modules have their own order (right click > Move up / Move down), the modules without a folder are sorted by name, the main module is always at the top. While searching, the folders are not shown. They are saved in `project.json` (`module_folders`), without modules that do not exist anymore.
- **Sort the pins of a module:** drag them in the properties while nothing is selected, or use the arrows or "Sort by Position". The wires on all instances stay connected.


## 9. Files

A project is a folder, so it works well with git:

```
MyComputer/
    project.json          name, main module, version of the file format
    modules/
        ALU.json          one file per module
        Adder.json
    memory/
        program.bin       content of ROM and RAM
```

- **Modules** are JSON with a version number, so old projects can still be opened after we change something. Version 9 added Disks, Cable Nodes, Null Outputs, Underground Cables, the folders of the modules and the Easy and Advanced Mode. Version 8 added wait steps in tests and "Start at 0" for constants, version 7 keypads, version 6 screens, version 5 comments, version 4 groups, version 3 the tests of modules. Version 2 removed the clock of the RAM, module pins in the main module and wide buttons. When an old project is opened, the pins in the main module become switches and lamps, and the clock wire of a RAM is removed.
- **Settings** of the program (V-Sync, frame limit, grid, minimap, size of the user interface, start page, saving automatically) are in `settings.json` next to the program, because they do not belong to a project.
- **File dialogs** (`engine/file_dialog`): the normal one of Windows, and `zenity` or `kdialog` on Linux. If none of them is installed, you type the path.
- **Saving is safe:** a new file is written first and then replaces the old one, so a crash never destroys your project.
- **Memory files** are raw bytes. Every entry uses as many full bytes as it needs (12 bits = 2 bytes), lowest byte first. This is easy to create from your own assembler later.


## 10. Milestones

Every milestone ends with something you can try out.

| # | Content | Done when |
|---|---|---|
| **1** (done) | **Simulator core.** Compiled circuit, event-driven simulator, RAM/ROM, tests and benchmark. No window. Circuits are built in C++ code. | Adder, SR latch, flip-flop, counter and RAM pass their tests. We have real speed numbers for 1k, 10k and 100k gates. |
| **2** (done) | **Circuit and compiler.** Circuit data, pins, validation, modules, Splitter/Merger, save and load. | A counter built from nested modules is loaded from a file and runs correctly. |
| **3** (done) | **Window and canvas.** Window, ImGui layout, camera, shapes, lines, text. | A loaded circuit is visible, and 100k gates can be moved and zoomed at 60 fps. |
| **4** (done) | **Editor.** Place, move, delete, wire, select, undo, copy-paste, properties. | You can build a full adder with the mouse and save it. |
| **5** (done) | **Simulation in the editor.** Thread, run/pause/step, speed, live colors, switches and lamps, looking inside instances, full-window mode. | You flip a switch and see the signal travel through the circuit. |
| **6** (done) | **Modules in the editor.** Module from selection, deleting modules, sorting pins. | You can build a 16-bit ALU from your own modules. |
| **7** (started) | **Comfort and speed.** Done: tests per module, memory viewer, saving a RAM to a file, faster dragging in huge modules, better memory layout, buffers with a longer delay, signal meters, groups, comments, search, screens, keypads, quick place, changing the type, back and forward, minimap, start page. Open: the bit-parallel simulator from 5.6. | You build your computer, and we improve what is actually slow. |


## 11. Tests

`make tests` builds and runs all of them in a few seconds. They need no window and no graphics card. `./build/tests Groups` only runs the tests with "Groups" in their name (start it in the folder of the project). On Windows it is `./build/tests.exe`.

| File in `tests/` | What it checks |
|---|---|
| `simulator_tests` | The simulator: gates, delays, clocks, memories, a small CPU, random circuits against a slow but simple simulator |
| `component_tests` | Every type of component: limits of its settings, pins, and what it does. Also the list of problems, the tips and the compiler |
| `circuit_tests` | Pins, connection rules, project files, paths of the wires |
| `file_tests` | Random projects survive saving and loading, broken files give a message and never a crash, file names for Windows, the examples |
| `geometry_tests` | Finding, moving, rotating and copying without a mouse, free ways and new ways for wires |
| `editor_tests`, `module_editor_tests` | Building circuits with the mouse, undo, cancelling, selection, changing the type of components |
| `lamp_tests` | Color lamps and breakpoints: rules, colors, saving, pausing exactly in the right tick, also in a long step |
| `keypad_tests` | Keypads: keys and their codes, layout, problems, saving, the one tick of reading, keypads inside modules, which ones use the keyboard |
| `own_module_tests` | Making, deleting and changing modules, and a 16-bit ALU out of them. Also the search |
| `document_tests` | Opening and saving, changes in several modules, random actions of a user |
| `simulation_tests` | The simulation thread: run, pause, steps, speed, signal meters, tests of modules |
| `scene_tests` | Which lines, boxes and texts are drawn. The font is replaced with one that only writes down the text |
| `utility_tests` | Files, log, memory files, errors while building a circuit, PNG pictures (read again with stb_image), texts of numbers, the order of search results |

A test is a function that throws an exception if something is wrong. To add one, write the function with `Check(...)` and `Check_equal(...)` from `test_tools.hpp`, and add it to the list at the end of the file.

- **If you find a bug:** first write a test that fails because of it, then repair it. Then it can never come back unnoticed.
- **Never wait a fixed time** for the simulation thread, because a busy computer can need longer. Use `Wait_until` or `Pause_and_wait`.
- **Not tested:** the panels (`ui/`), the OpenGL code and the shaders. You have to look at these yourself.


## 12. Open questions

Decided:

- **Gate symbols:** curved American shapes as pixel art, see 7.6.
- **Flip-flop:** not built in. You build it from gates.
- **RAM:** has no clock, see 5.4.
- **Main module:** can not have module pins, because nothing is outside of it. Use switches, buttons and lamps there.
- **Buttons** always have 1 bit. A switch can have more: then it is a number that you type.
