# TurboGate

Build digital circuits, from a D-Latch up to your own CPU, and watch the signals move tick by tick. It's fast enough for circuits with hundreds of thousands of gates.

![TurboGate with the RAM controller of a small CPU: modules, groups, colored cables and a module test](docs/ram_image.png)

## What you can do

- Place gates, switches, lamps, displays, clocks and memory, and wire them up. Wires find their own way.
- Turn a part into a **module** and reuse it anywhere, like a function in code.
- Run the simulation, step it tick by tick, and hover over any wire to see its value.
- Record signals over time with **Meters**, like a waveform viewer.
- The **Problems** panel tells you what's wrong, and often fixes it with one click.
- The **Module Uses** panel lists every place a module is used, so after changing one you know what to check.

New projects start in **Easy Mode**, which shows only the basics. For RAM, screens, keypads and the other big-project tools, turn on *File > Advanced Mode*.

## Getting started

Start `TurboGate.exe`. The start page lets you create a new project or open the **Counter** example.

| Do this | To |
|---|---|
| Drag from the library onto the canvas | Place a component |
| Drag from pin to pin | Draw a wire |
| `Ctrl` + click | Select several things |
| `R` / `Shift` + `R` / `Del` | Rotate / rotate back / delete |
| `Ctrl` + `Z` / `Ctrl` + `Y` | Undo / redo |
| `Ctrl` + `G` | Make a module from the selection |
| Double-click a module | Look inside |
| `F5` / `F10` / `Shift` + `F5` | Run or pause / one tick / stop |
| `F1` | All keys and mouse actions |

A project is a folder of small text files, so you can keep it in git.

## Building it yourself

With MSYS2 on Windows (`mingw-w64-x86_64-gcc`, `-glfw`, `-freetype` and `make`) or g++ on Linux:

```
make windows      # or: make linux
```

The details, the code overview and the tests are in [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

## Thanks to

[Dear ImGui](https://github.com/ocornut/imgui), [GLFW](https://www.glfw.org/), [glad](https://github.com/Dav1dde/glad), [FreeType](https://freetype.org/), [nlohmann/json](https://github.com/nlohmann/json), [stb_image](https://github.com/nothings/stb) and the [Roboto](https://fonts.google.com/specimen/Roboto) font by Christian Robertson (Apache License 2.0).
