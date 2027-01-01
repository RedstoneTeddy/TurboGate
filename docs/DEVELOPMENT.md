# Developing TurboGate

Everything for people who build or change the code. The full design (data structures, how a tick works, threads, rendering, editor) is in [PLAN.md](PLAN.md).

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

`make windows` copies the needed DLLs from `C:\msys64\mingw64\bin` into `output/`. If MSYS2 is installed somewhere else, change `WIN_FT_CFLAGS`, `WIN_FT_LIBS` and `WINDOWS_RUNTIME_DLL_DIR` in the [Makefile](../Makefile).

### Linux

You need g++ with C++23 support, GLFW, OpenGL and FreeType (found with `pkg-config`). On Debian or Ubuntu:

```
sudo apt install g++ make pkg-config libglfw3-dev libgl-dev libfreetype-dev
```

For the native file dialogs, install `zenity` or `kdialog`. Without one of them, you type the path yourself.

### Running

Start `output/TurboGate.exe` (or `output/TurboGate`). Give it a project folder as its first argument to open that project. Without one, the start page appears.

## Project files

A project is a folder of JSON files:

```
MyComputer/
    project.json          name, main module, mode, module folders, version of the file format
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
| `editor/` | Editing logic, undo, selection, routing, search, quick fixes. It knows nothing about the window, so the tests can drive it |
| `renderer/` | OpenGL canvas: shapes, lines, text, gate sprites, screens |
| `ui/` | Dear ImGui panels, menus and dialogs |
| `engine/` | Window (GLFW, OpenGL 4.3) and file dialogs |
| `utilities/` | Files, log, text, PNG writer |
| `tests/`, `test_circuits/` | Tests and the circuits they use |
| `benchmark/` | Speed test of the simulator |
| `assets/` | Shaders (also the shapes of the gates), icons, font and the example project |

## Tests

`make tests` runs all tests in a few seconds. To run only some of them, give part of their name, from the project folder: `./build/tests.exe Groups` on Windows, `./build/tests Groups` on Linux. A test is a function that uses `Check(...)` and `Check_equal(...)` from [tests/test_tools.hpp](../tests/test_tools.hpp). It is added to the list at the end of its file. When you fix a bug, first write a test that fails because of it.

The panels in `ui/` and the OpenGL code are not tested automatically.

## Speed

`make benchmark`, with a small test CPU:

| Circuit | Gates | Ticks/s | CPU cycles/s |
|---|---|---|---|
| 16 registers, 32 bit | 6 826 | 2 900 000 | 30 000 |
| 256 registers, 32 bit | 100 198 | 220 000 | 2 300 |
| 16 registers, 32 bit, bus-wide gates | 505 | 11 500 000 | 123 000 |

Using bus-wide gates makes the same CPU run 3 to 7 times faster.
