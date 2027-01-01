# TurboGate

A fast logic gate simulator for building real digital circuits, from a half adder up to your own CPU.

You place gates, wires, memories and displays on a canvas, group them into reusable modules, and watch the signals travel tick by tick. The simulator is event-driven and written in C++23, so circuits with hundreds of thousands of gates still run at interactive speed.

## Features

**Building circuits**
- Gates (AND, OR, XOR, NAND, NOR, XNOR, NOT, Buffer). Each one can be up to 64 bits wide, so one gate can work on a whole bus.
- Splitters, Mergers, Cable Nodes and **Underground Cables** (a named entrance and any number of exits in the same module, with no wire in between), constants, clocks, RAM and ROM (up to 24 address bits, loaded from and saved to files), and Disks that keep their content in a file.
- Things to interact with: switches, buttons, lamps (including color lamps and breakpoint lamps), number displays, keypads (which can also be driven by your real keyboard) and pixel screens up to 1024 × 1024.
- **Modules:** build a part once and place it anywhere as a linked instance. Select some parts and press `Ctrl+G` to turn them into a module.
- Wires find a free path on their own. Cables can have labels and colors. Hold `Ctrl` when you finish a wire to connect many pins at once, in order.
- Sort your modules into folders in the library.
- **Easy Mode** (the default for new projects) hides the advanced parts and tools, so a first circuit like a D-Latch is not buried in options. Switch it per project with File > Advanced Mode.
- Groups and comments keep big circuits organized.
- Undo and redo, copy and paste, search across the whole project (`Ctrl+F`), quick place (`Space`), back and forward, a minimap, and PNG export of a module.

**Simulating**
- Run, pause and single-step, at a set speed or as fast as possible. The simulation runs in its own thread.
- Every gate and memory takes exactly 1 tick. Wires and module borders take none. Timing is part of what you learn here, so there is no mode that skips gate delays.
- Hover over any wire to see its value in decimal, hex and binary. Double-click a module to look inside that instance.
- **Signal meters** record a cable over time, like the waveform view of a Verilog simulator.
- Memory viewer for RAM and ROM while the simulation runs.
- **Module tests:** a table of inputs and expected outputs per module, run in the background.
- The Problems panel lists errors, warnings (such as unconnected inputs) and hints while you build. Many of them have a quick-fix button, like "Delete the wire", "Connect to 0" or "Add a Null Output".

**Speed** (`make benchmark`, a small test CPU):

| Circuit | Gates | Ticks/s | CPU cycles/s |
|---|---|---|---|
| 16 registers, 32 bit | 6 826 | 2 900 000 | 30 000 |
| 256 registers, 32 bit | 100 198 | 220 000 | 2 300 |
| 16 registers, 32 bit, bus-wide gates | 505 | 11 500 000 | 123 000 |

Using bus-wide gates makes the same CPU run 3 to 7 times faster.

## Building

TurboGate is built with `make` and g++ (C++23). Typing `make` alone only shows the help text.

```
make windows      # output/TurboGate.exe
make linux        # output/TurboGate
make tests        # build and run all tests (no window or graphics card needed)
make benchmark    # speed test of the simulator
make clean        # delete build/ and output/
```

Compiling runs in parallel with one job per CPU core. Use `JOBS=4` to change that.

### Windows (MSYS2 / MinGW-w64)

Install [MSYS2](https://www.msys2.org/) in `C:\msys64`. Then install the compiler, GLFW and FreeType in the MinGW64 shell:

```
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-glfw mingw-w64-x86_64-freetype make
```

`make windows` copies the needed DLLs from `C:\msys64\mingw64\bin` into `output/`. If MSYS2 is installed somewhere else, change `WIN_FT_CFLAGS`, `WIN_FT_LIBS` and `WINDOWS_RUNTIME_DLL_DIR` in the [Makefile](Makefile).

### Linux

You need g++ with C++23 support, GLFW, OpenGL and FreeType (found with `pkg-config`). On Debian or Ubuntu:

```
sudo apt install g++ make pkg-config libglfw3-dev libgl-dev libfreetype-dev
```

For the native file dialogs, install `zenity` or `kdialog`. Without one of them, you type the path yourself.

### Running

Start `output/TurboGate.exe` (or `output/TurboGate`). Give it a project folder as its first argument to open that project. Without one, the start page appears, where you can open a recent project or the **Counter** example.

## Basic controls

| Input | Does |
|---|---|
| Drag from the library, or `Space` and type a name (Advanced Mode) | Place a component or module |
| Drag from pin to pin | New wire. Clicks in between add corners |
| `Ctrl` at the end of a wire (Advanced Mode) | Connect the next pins too, or the same pin of all selected components |
| `R`, `Del`, `Esc`, `F` | Rotate, delete, cancel, show everything |
| `Ctrl` + `Z` `Y` `C` `X` `V` `D` `A` | Undo, redo, copy, cut, paste, duplicate, select all |
| `Ctrl` + `G` / `Ctrl` + `Shift` + `G` | Make a module / a group from the selection |
| `Ctrl` + `F` | Search the whole project |
| Double-click a module | Open it |
| `F5` | Run and pause |
| `F10` | One tick (hold it for many) |
| `Shift` + `F5` | Stop and go back to editing |
| `F11` | Full-window mode |
| `F1` | List of all keys and mouse actions |

## Projects

A project is a folder of JSON files, so it works well with git:

```
MyComputer/
    project.json          name, main module, version of the file format
    modules/
        ALU.json          one file per module
    memory/
        program.bin       content of ROM and RAM (raw bytes, lowest byte first)
```

The file format has a version number, and older projects are upgraded when they are opened. Saving writes a new file first and then replaces the old one, so a crash never destroys a project. Program settings are kept in `settings.json` next to the executable.

## Code overview

| Folder | Contents |
|---|---|
| `data_classes/` | Plain data: enums and structs |
| `circuit/` | Pins, connection rules, validation, wire paths, saving and loading |
| `simulation/` | Compiler (circuit → flat node arrays), event-driven simulator, simulation thread, meters, module tests |
| `editor/` | Editing logic, undo, selection, routing, search. It knows nothing about the window, so the tests can drive it |
| `renderer/` | OpenGL canvas: shapes, lines, text, gate sprites, screens |
| `ui/` | Dear ImGui panels, menus and dialogs |
| `engine/` | Window (GLFW, OpenGL 4.3) and file dialogs |
| `utilities/` | Files, log, text, PNG writer |
| `tests/`, `test_circuits/` | Tests and the circuits they use |
| `benchmark/` | Speed test of the simulator |
| `assets/` | Shaders, gate sprites, icons, font and the example project |

The full design (data structures, how a tick works, threads, rendering, editor and milestones) is in [docs/PLAN.md](docs/PLAN.md).

### Tests

`make tests` runs all tests in a few seconds. To run only some of them, give part of their name, from the project folder: `./build/tests.exe Groups` on Windows, `./build/tests Groups` on Linux. A test is a function that uses `Check(...)` and `Check_equal(...)` from [tests/test_tools.hpp](tests/test_tools.hpp). It is added to the list at the end of its file. When you fix a bug, first write a test that fails because of it.

The panels in `ui/` and the OpenGL code are not tested automatically.

## Third-party code

- [Dear ImGui](https://github.com/ocornut/imgui) (docking branch) for the panels
- [GLFW](https://www.glfw.org/) and [glad](https://github.com/Dav1dde/glad) for the window and OpenGL
- [FreeType](https://freetype.org/) for text
- [nlohmann/json](https://github.com/nlohmann/json) for the project files
- [stb_image](https://github.com/nothings/stb) for loading images
- [Roboto](https://fonts.google.com/specimen/Roboto) font by Christian Robertson, Apache License 2.0
