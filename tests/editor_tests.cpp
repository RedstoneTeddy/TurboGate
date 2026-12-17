#include "test_tools.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/project_file.hpp"
#include "../circuit/instances.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"
#include "../editor/actions.hpp"
#include "../editor/document.hpp"
#include "../editor/geometry.hpp"
#include "../simulation/compiler.hpp"
#include "../simulation/event_simulator.hpp"
#include "../test_circuits/counter_project.hpp"

// Tests for editor/. They use the mouse like a real user, just without a window.

using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::PinRef;
using dEditor::Mode;
using dEditor::Point;
using editor::Document;
using editor::ModuleEditor;

namespace {
    const double WIRE_REACH = 0.3;

    Point To_point(const GridPos& pos) {
        return Point{static_cast<double>(pos.x), static_cast<double>(pos.y)};
    }

    void Click(ModuleEditor& editor, const Point& point, bool keep = false) {
        editor.Mouse_move(point);
        editor.Mouse_down(point, WIRE_REACH, keep);
        editor.Mouse_up(point, keep);
    }

    void Drag(ModuleEditor& editor, const Point& from, const Point& to) {
        editor.Mouse_move(from);
        editor.Mouse_down(from, WIRE_REACH, false);
        for (int i = 1; i <= 10; i++) {
            editor.Mouse_move(Point{from.x + (to.x - from.x) * i / 10.0, from.y + (to.y - from.y) * i / 10.0});
        }
        editor.Mouse_up(to, false);
    }

    // Takes a component from the library and places it. Returns its id.
    ComponentId Place(Document& document, ModuleEditor& editor, ComponentType type, const Point& middle) {
        editor.Start_floating(editor::Create_fragment(editor.Get_module(), type));
        Click(editor, middle);
        Check("The new component is selected", editor.Get_selection().components.size() == 1);
        document.Update();
        return *editor.Get_selection().components.begin();
    }

    GridPos Get_pos(const Document& document, const ModuleEditor& editor, const PinRef& pin) {
        return circuit::Find_pin(document.Get_project(), editor.Get_module(), pin).value().pos;
    }

    void Draw_wire(Document& document, ModuleEditor& editor, const PinRef& from, const PinRef& to) {
        const std::size_t wire_count = editor.Get_module().wires.size();
        Drag(editor, To_point(Get_pos(document, editor, from)), To_point(Get_pos(document, editor, to)));
        Check("The wire is connected", editor.Get_module().wires.size() == wire_count + 1 && editor.Get_mode() == Mode::IDLE);
    }

    // Which pins are connected, without the positions
    std::set<std::vector<std::uint32_t>> Get_connections(const Module& module) {
        std::set<std::vector<std::uint32_t>> connections;
        for (const auto& [id, wire] : module.wires) {
            connections.insert({wire.from.component, wire.from.pin, wire.to.component, wire.to.pin});
        }
        return connections;
    }



    // The goal of milestone 4: build a full adder with the mouse, save it, load it, and it calculates correctly
    void Test_build_full_adder() {
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("logic_gate_simulator_test_" + std::to_string(std::random_device{}())) / "Full Adder";
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);

        const ComponentId a = Place(document, editor, ComponentType::SWITCH, {0, 0});
        const ComponentId b = Place(document, editor, ComponentType::SWITCH, {0, 8});
        const ComponentId carry_in = Place(document, editor, ComponentType::SWITCH, {0, 16});
        const ComponentId half_sum = Place(document, editor, ComponentType::XOR, {12, 4});
        const ComponentId both = Place(document, editor, ComponentType::AND, {12, 24});
        const ComponentId sum = Place(document, editor, ComponentType::XOR, {24, 4});
        const ComponentId carry = Place(document, editor, ComponentType::AND, {24, 14});
        const ComponentId any_carry = Place(document, editor, ComponentType::OR, {36, 20});
        const ComponentId sum_lamp = Place(document, editor, ComponentType::LAMP, {46, 4});
        const ComponentId carry_lamp = Place(document, editor, ComponentType::LAMP, {46, 20});

        Draw_wire(document, editor, Output_pin(a), Input_pin(half_sum, 0));
        Draw_wire(document, editor, Output_pin(b), Input_pin(half_sum, 1));
        Draw_wire(document, editor, Output_pin(half_sum), Input_pin(sum, 0));
        Draw_wire(document, editor, Input_pin(sum, 1), Output_pin(carry_in)); // The other way around
        Draw_wire(document, editor, Output_pin(half_sum), Input_pin(carry, 0));
        Draw_wire(document, editor, Output_pin(carry_in), Input_pin(carry, 1));
        Draw_wire(document, editor, Output_pin(a), Input_pin(both, 0));
        Draw_wire(document, editor, Output_pin(b), Input_pin(both, 1));
        Draw_wire(document, editor, Output_pin(carry), Input_pin(any_carry, 0));
        Draw_wire(document, editor, Output_pin(both), Input_pin(any_carry, 1));
        Draw_wire(document, editor, Output_pin(sum), Input_pin(sum_lamp));
        Draw_wire(document, editor, Output_pin(any_carry), Input_pin(carry_lamp));
        document.Update();
        Check_equal("Number of problems", document.Get_problems().size(), 0);

        Check("It is not saved yet", document.Is_modified());
        document.Save_as(folder);
        Check("It is saved now", !document.Is_modified());
        Check("The project has the name of its folder", document.Get_project().name == "Full Adder");
        const dCircuit::Project project = circuit::Load_project(folder);
        Check("Loading gives the same project", project == document.Get_project());
        std::filesystem::remove_all(folder.parent_path());

        sim::Compiler compiler;
        Check("It can run", compiler.Compile(project, ""));
        const Module& main = project.modules.at(project.main_module);
        const sim::Signal sum_signal = compiler.Get_signal(sim::MAIN_INSTANCE, circuit::Get_pins(project, main.components.at(sum_lamp)).at(0));
        const sim::Signal carry_signal = compiler.Get_signal(sim::MAIN_INSTANCE, circuit::Get_pins(project, main.components.at(carry_lamp)).at(0));
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        for (std::uint64_t i = 0; i < 8; i++) {
            simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, a).value(), i & 1);
            simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, b).value(), (i >> 1) & 1);
            simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, carry_in).value(), (i >> 2) & 1);
            simulator.Run_ticks(10);
            const std::uint64_t expected = (i & 1) + ((i >> 1) & 1) + ((i >> 2) & 1);
            const std::uint64_t* values = simulator.Get_values().data();
            Check_equal("The result", sum_signal.Read(values) + 2 * carry_signal.Read(values), expected);
        }
    }

    // Wires with different signals must not lie on top of each other, because then they look connected
    std::size_t Count_overlaps(ModuleEditor& editor) {
        std::map<std::vector<int>, std::set<std::pair<ComponentId, std::uint32_t>>> signals; // Short pieces of 1 grid unit, and who uses them
        for (const dEditor::WireShape& shape : editor.Get_geometry().wires) {
            const PinRef from = editor.Get_module().wires.at(shape.id).from;
            for (std::size_t i = 0; i + 1 < shape.path.size(); i++) {
                const auto [min_x, max_x] = std::minmax(shape.path[i].x, shape.path[i + 1].x);
                const auto [min_y, max_y] = std::minmax(shape.path[i].y, shape.path[i + 1].y);
                for (int x = min_x; x < max_x; x++) {
                    signals[{0, x, min_y}].insert({from.component, from.pin});
                }
                for (int y = min_y; y < max_y; y++) {
                    signals[{1, min_x, y}].insert({from.component, from.pin});
                }
            }
        }
        return static_cast<std::size_t>(std::count_if(signals.begin(), signals.end(), [](const auto& entry) { return entry.second.size() > 1; }));
    }

    void Test_free_ways() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        std::vector<ComponentId> sources;
        std::vector<ComponentId> gates;
        for (int i = 0; i < 3; i++) {
            sources.push_back(Place(document, editor, ComponentType::SWITCH, {0.0, i * 8.0}));
            gates.push_back(Place(document, editor, ComponentType::NAND, {24.0, i * 8.0 + 1.0}));
        }
        for (std::size_t i = 0; i < 3; i++) {
            Draw_wire(document, editor, Output_pin(sources[i]), Input_pin(gates[(i + 1) % 3], 0));
            Draw_wire(document, editor, Input_pin(gates[i], 1), Output_pin(sources[(i + 1) % 3]));
        }
        Check_equal("Overlaps after connecting", Count_overlaps(editor), 0);
        Drag(editor, {24, 1}, {20, -3});
        Check_equal("Overlaps after moving a gate", Count_overlaps(editor), 0);
        Draw_wire(document, editor, Output_pin(gates[2]), Input_pin(Place(document, editor, ComponentType::LAMP, {0, -6}))); // A long way back
        Check_equal("Overlaps after going back", Count_overlaps(editor), 0);
    }

    void Test_wiring() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const ComponentId source = Place(document, editor, ComponentType::SWITCH, {0, 0});
        const ComponentId other_source = Place(document, editor, ComponentType::SWITCH, {0, 20});
        const ComponentId gate = Place(document, editor, ComponentType::AND, {20, 10});
        const auto pos = [&](const PinRef& pin) { return To_point(Get_pos(document, editor, pin)); };
        const auto get_wire = [&](const PinRef& to) -> const dCircuit::Wire* {
            for (const auto& [id, wire] : editor.Get_module().wires) {
                if (wire.to == to) {
                    return &wire;
                }
            }
            return nullptr;
        };

        // Click on both pins, with a bend point in between
        Click(editor, pos(Output_pin(source)));
        Check("Now a wire is drawn", editor.Get_mode() == Mode::WIRE);
        Click(editor, {12, 1});
        Click(editor, pos(Input_pin(gate, 0)));
        Check("The wire is connected", get_wire(Input_pin(gate, 0)) != nullptr && get_wire(Input_pin(gate, 0))->from == Output_pin(source));
        const std::vector<GridPos> bend_points = get_wire(Input_pin(gate, 0))->bend_points;
        Check("The wire goes through the bend point", bend_points == std::vector<GridPos>{{12, 0}, {12, 9}});

        // Drag from the middle of this wire to get a second one with the same signal
        Drag(editor, {10, 0.1}, pos(Input_pin(gate, 1)));
        Check("The branch has the same source", get_wire(Input_pin(gate, 1)) != nullptr && get_wire(Input_pin(gate, 1))->from == Output_pin(source));

        // A new wire replaces the old one
        Drag(editor, pos(Output_pin(other_source)), pos(Input_pin(gate, 1)));
        Check("The wire was replaced", get_wire(Input_pin(gate, 1))->from == Output_pin(other_source));
        Check_equal("Number of wires", editor.Get_module().wires.size(), 2);

        // From an input to the middle of a wire
        const ComponentId lamp = Place(document, editor, ComponentType::LAMP, {20, -8});
        Drag(editor, pos(Input_pin(lamp)), {11, 0});
        Check("The lamp has the same source", get_wire(Input_pin(lamp)) != nullptr && get_wire(Input_pin(lamp))->from == Output_pin(source));

        // Things that are not allowed
        const std::size_t wire_count = editor.Get_module().wires.size();
        Drag(editor, pos(Output_pin(source)), pos(Output_pin(gate)));
        Check("Two outputs can not be connected", editor.Get_module().wires.size() == wire_count && editor.Get_message() == "Both pins are outputs");
        editor.Cancel();
        dCircuit::Component wide_lamp = editor.Get_module().components.at(Place(document, editor, ComponentType::LAMP, {40, 10}));
        wide_lamp.settings = dCircuit::InteractionSettings{8};
        Check("The lamp gets 8 bits", editor.Change_component(wide_lamp));
        Drag(editor, pos(Output_pin(gate)), pos(Input_pin(wide_lamp.id)));
        Check("1 bit does not fit to 8 bits", editor.Get_module().wires.size() == wire_count && editor.Get_message().contains("8 bit"));
        editor.Cancel();
        Check("Nothing hangs on the mouse", editor.Get_mode() == Mode::IDLE);

        // A selected wire can be moved
        Click(editor, {10, 0});
        Check("The wire is selected", editor.Get_selection().wires.size() == 1 && editor.Get_selection().components.empty());
        const dCircuit::WireId id = *editor.Get_selection().wires.begin();
        Drag(editor, {10, 0}, {10, -3});
        const dCircuit::Wire& moved = editor.Get_module().wires.at(id);
        const std::vector<GridPos> path = circuit::Get_wire_path(Get_pos(document, editor, moved.from), Get_pos(document, editor, moved.to), moved.bend_points);
        Check("The wire has moved up", std::any_of(path.begin(), path.end(), [](const GridPos& point) { return point.y == -3; }));
        Check_equal("Number of wires", editor.Get_module().wires.size(), wire_count);
    }

    void Test_meter_width() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const ComponentId source = Place(document, editor, ComponentType::BUFFER, {0, 0});
        const ComponentId meter = Place(document, editor, ComponentType::METER, {20, 0});
        dCircuit::Component component = editor.Get_module().components.at(source);
        component.settings = dCircuit::GateSettings{8, 1};
        editor.Change_component(component);
        const auto get_width = [&] { return std::get<dCircuit::InteractionSettings>(editor.Get_module().components.at(meter).settings).bit_width; };

        Draw_wire(document, editor, Output_pin(source), Input_pin(meter));
        Check_equal("The meter is connected", editor.Get_module().wires.size(), 1);
        Check_equal("It has the width of the cable", get_width(), 8);
        editor.Undo();
        Check("Undo removes both in one step", editor.Get_module().wires.empty() && get_width() == 1);
        Draw_wire(document, editor, Input_pin(meter), Output_pin(source)); // In the other direction
        Check_equal("It has the width again", get_width(), 8);
    }

    void Test_selecting_and_moving() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const ComponentId left = Place(document, editor, ComponentType::BUFFER, {0, 0});
        const ComponentId right = Place(document, editor, ComponentType::BUFFER, {20, 10});
        Draw_wire(document, editor, Output_pin(left), Input_pin(right));
        const Module before = editor.Get_module();

        Click(editor, {0, 0});
        Check("Only the left one is selected", editor.Get_selection() == dEditor::Selection{{left}, {}});
        Click(editor, {20, 10}, true);
        Check("Shift adds the right one", editor.Get_selection() == dEditor::Selection{{left, right}, {}});
        Click(editor, {20, 10}, true);
        Check("Shift removes it again", editor.Get_selection() == dEditor::Selection{{left}, {}});
        Click(editor, {50, 50});
        Check("Nothing is selected", editor.Get_selection().Is_empty());
        Drag(editor, {-5, -5}, {30, 20});
        Check("The box selects everything", editor.Get_selection().components.size() == 2 && editor.Get_selection().wires.size() == 1);

        Drag(editor, {0, 0}, {7, 3});
        Check("Both have moved", editor.Get_module().components.at(left).pos == GridPos{before.components.at(left).pos.x + 7, before.components.at(left).pos.y + 3}
            && editor.Get_module().components.at(right).pos == GridPos{before.components.at(right).pos.x + 7, before.components.at(right).pos.y + 3});
        editor.Undo();
        Check("Undo moves them back in one step", editor.Get_module().components == before.components && editor.Get_module().wires == before.wires);
        editor.Redo();
        Check("Redo", editor.Get_module().components.at(left).pos.x == before.components.at(left).pos.x + 7);
        editor.Undo();

        editor.Mouse_down({0, 0}, WIRE_REACH, false);
        editor.Mouse_move({30, 30});
        Check("It moves while dragging", editor.Get_module().components.at(left).pos != before.components.at(left).pos);
        editor.Cancel();
        Check("Escape moves it back", editor.Get_module().components == before.components);

        editor.Select_all();
        for (int i = 0; i < 4; i++) {
            editor.Rotate();
        }
        Check("4 rotations change nothing", editor.Get_module().components == before.components && Get_connections(editor.Get_module()) == Get_connections(before));

        const dEditor::Fragment copy = editor.Copy_selected();
        editor.Start_floating(copy);
        Click(editor, {100, 100});
        Check_equal("Components after pasting", editor.Get_module().components.size(), 4);
        Check_equal("Wires after pasting", editor.Get_module().wires.size(), 2);
        editor.Delete_selected();
        Check("The copy is gone again", editor.Get_module().components == before.components && editor.Get_module().wires == before.wires);

        // A gate with fewer inputs loses the wires of the others
        const ComponentId gate = Place(document, editor, ComponentType::AND, {40, 0});
        dCircuit::Component component = editor.Get_module().components.at(gate);
        component.settings = dCircuit::GateSettings{1, 3};
        Check("3 inputs are allowed", editor.Change_component(component));
        Draw_wire(document, editor, Output_pin(left), Input_pin(gate, 2));
        component.settings = dCircuit::GateSettings{1, 2};
        Check("2 inputs are allowed", editor.Change_component(component));
        Check("The wire of input 3 is gone", Get_connections(editor.Get_module()) == Get_connections(before));
        component.settings = dCircuit::GateSettings{1, 1};
        Check("1 input is not allowed", !editor.Change_component(component) && !editor.Get_message().empty());
    }

    // All wires from one output are one cable with the same label and color
    void Test_cables_and_parts() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const ComponentId source = Place(document, editor, ComponentType::SWITCH, {0, 0});
        const ComponentId other_source = Place(document, editor, ComponentType::SWITCH, {0, 20});
        const ComponentId merger = Place(document, editor, ComponentType::MERGER, {20, 0});
        dCircuit::Component component = editor.Get_module().components.at(merger);
        component.settings = dCircuit::CableSettings{{1, 4, 1, 1}};
        Check("The merger gets 4 parts", editor.Change_component(component));
        Draw_wire(document, editor, Output_pin(source), Input_pin(merger, 0));
        Draw_wire(document, editor, Output_pin(other_source), Input_pin(merger, 3));
        const auto get_wire = [&](std::uint32_t pin) -> const dCircuit::Wire* {
            for (const auto& [id, wire] : editor.Get_module().wires) {
                if (wire.to == Input_pin(merger, pin)) {
                    return &wire;
                }
            }
            return nullptr;
        };

        editor.Select(dEditor::Selection{{}, {get_wire(0)->id}});
        editor.Set_cable_label("Data");
        editor.Set_cable_color(dCircuit::CableColor::TEAL);
        Draw_wire(document, editor, Output_pin(source), Input_pin(merger, 2));
        Check("A new wire of the same cable looks the same", get_wire(2)->label == "Data" && get_wire(2)->color == dCircuit::CableColor::TEAL);
        Check("The other cable did not change", get_wire(3)->label.empty() && get_wire(3)->color == dCircuit::CableColor::NONE);
        editor.Select(dEditor::Selection{{}, {get_wire(2)->id}});
        editor.Set_cable_color(dCircuit::CableColor::PINK);
        Check("Both wires change together", get_wire(0)->color == dCircuit::CableColor::PINK && get_wire(2)->color == dCircuit::CableColor::PINK);
        editor.Undo();
        Check("Undo works for both", get_wire(0)->color == dCircuit::CableColor::TEAL && get_wire(2)->color == dCircuit::CableColor::TEAL);

        // Without the second part, the wires after it belong to one pin before
        editor.Remove_cable_part(merger, 1);
        Check("The other parts are still there", std::get<dCircuit::CableSettings>(editor.Get_module().components.at(merger).settings).part_widths == std::vector<int>{1, 1, 1});
        Check("The wires stay at their parts", get_wire(0)->from == Output_pin(source) && get_wire(1)->from == Output_pin(source) && get_wire(2)->from == Output_pin(other_source));
        editor.Remove_cable_part(merger, 0);
        Check_equal("The wire of a removed part is gone", editor.Get_module().wires.size(), 2);
        editor.Remove_cable_part(merger, 0);
        editor.Remove_cable_part(merger, 0);
        Check("The last part can not be removed", std::get<dCircuit::CableSettings>(editor.Get_module().components.at(merger).settings).part_widths.size() == 1);

        editor.Start_floating(editor::Create_fragment(editor.Get_module(), ComponentType::MODULE_INPUT));
        Check("No module pins in the main module", editor.Get_mode() == Mode::IDLE && editor.Get_message().contains("main module"));
    }

    void Test_document() {
        Document document;
        const dCircuit::ModuleId main = document.Get_project().main_module;
        const dCircuit::ModuleId inner = document.Add_module("Inner");
        Check("Names are only used once", document.Get_project().modules.at(document.Add_module("Inner")).name == "Inner 2");
        Check("A new module counts as a change", document.Is_modified());

        // An instance in the main module, connected to a pin which is deleted later
        ModuleEditor& inner_editor = document.Get_editor(inner);
        ModuleEditor& main_editor = document.Get_editor(main);
        const ComponentId port = Place(document, inner_editor, ComponentType::MODULE_INPUT, {0, 0});
        const ComponentId second_port = Place(document, inner_editor, ComponentType::MODULE_INPUT, {0, 5});
        Check("The second pin comes after the first one", circuit::Get_ports(inner_editor.Get_module(), dCircuit::PinDirection::INPUT).at(1)->id == second_port);
        main_editor.Start_floating(editor::Create_fragment(main_editor.Get_module(), ComponentType::MODULE, dCircuit::ModuleSettings{inner}));
        Click(main_editor, {20, 0});
        const ComponentId instance = *main_editor.Get_selection().components.begin();
        document.Update();
        const ComponentId source = Place(document, main_editor, ComponentType::SWITCH, {0, 0});
        Draw_wire(document, main_editor, Output_pin(source), Input_pin(instance, port));

        inner_editor.Start_floating(editor::Create_fragment(inner_editor.Get_module(), ComponentType::MODULE, dCircuit::ModuleSettings{main}));
        Check("A module can not contain itself", inner_editor.Get_mode() == Mode::IDLE && inner_editor.Get_message().contains("itself"));

        const auto has_error = [&document] {
            return std::any_of(document.Get_problems().begin(), document.Get_problems().end(), [](const dCircuit::Problem& problem) {
                return problem.level == dCircuit::ProblemLevel::CRITICAL;
            });
        };
        document.Update();
        Check("There is no error yet", !has_error());
        inner_editor.Select(dEditor::Selection{{port}, {}});
        inner_editor.Delete_selected();
        document.Update();
        Check("The wire in the other module is broken now", has_error());
        inner_editor.Undo();
        document.Update();
        Check("Undo repairs it", !has_error());

        // "Save as" also takes the memory files with it
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("logic_gate_simulator_test_" + std::to_string(std::random_device{}()));
        {
            Document with_memory;
            ModuleEditor& memory_editor = with_memory.Get_editor(with_memory.Get_project().main_module);
            dCircuit::Component rom = memory_editor.Get_module().components.at(Place(with_memory, memory_editor, ComponentType::ROM, {0, 0}));
            rom.settings = dCircuit::MemorySettings{4, 8, "memory/program.bin"};
            Check("The ROM gets a file", memory_editor.Change_component(rom));
            with_memory.Save_as(folder / "First");
            std::filesystem::create_directories(folder / "First" / "memory");
            std::ofstream(folder / "First" / "memory" / "program.bin") << "abc";
            with_memory.Save_as(folder / "Second");
            Check("The memory file was copied", std::filesystem::exists(folder / "Second" / "memory" / "program.bin"));
            std::filesystem::remove_all(folder);
        }

        bool has_failed = false;
        try {
            document.Save();
        } catch (const std::exception&) {
            has_failed = true;
        }
        Check("A new project has no folder", has_failed);
    }

    ComponentId Find_port(const Module& module, const std::string& name) {
        for (const auto& [id, component] : module.components) {
            if (component.label == name && dCircuit::Is_module_pin(component.type)) {
                return id;
            }
        }
        throw std::runtime_error("There is no pin with the name " + name);
    }

    dCircuit::ModuleId Find_module(const Document& document, const std::string& name) {
        for (const auto& [id, module] : document.Get_project().modules) {
            if (module.name == name) {
                return id;
            }
        }
        throw std::runtime_error("There is no module with the name " + name);
    }

    // Puts a whole circuit into the empty main module
    void Place_circuit(Document& document, ModuleEditor& editor, const Module& circuit) {
        dEditor::Selection all;
        for (const auto& [id, component] : circuit.components) {
            all.components.insert(id);
        }
        editor.Select_all();
        editor.Delete_selected();
        editor.Start_floating(editor::Copy_selection(circuit, all));
        Click(editor, {0, 0});
        document.Update();
        Check_equal("Placed components", editor.Get_module().components.size(), circuit.components.size());
        Check_equal("Placed wires", editor.Get_module().wires.size(), circuit.wires.size());
    }

    // The goal of milestone 6: a 16-bit ALU out of own modules
    void Test_alu() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const dCircuit::Project& project = document.Get_project();

        // One bit, first built and tested directly in the main module
        Module slice;
        const auto add = [](Module& module, ComponentType type, GridPos pos, const dCircuit::ComponentSettings& settings, const std::string& label = "") {
            return circuit::Add_component(module, type, pos, settings, label);
        };
        const auto gate = [&](ComponentType type, GridPos pos, int input_count = 2) { return add(slice, type, pos, dCircuit::GateSettings{1, input_count}); };
        const auto connect = [&](Module& module, ComponentId from, std::uint32_t from_pin, ComponentId to, std::uint32_t to_pin) {
            circuit::Add_wire(project, module, Output_pin(from, from_pin), Input_pin(to, to_pin));
        };
        const std::vector<std::string> input_names = {"A", "B", "Carry In", "Add", "And", "Or", "Xor"};
        std::map<std::string, ComponentId> inputs;
        for (int i = 0; i < 7; i++) {
            const std::string& name = input_names[static_cast<std::size_t>(i)];
            inputs[name] = add(slice, ComponentType::SWITCH, {0, i * 6}, dCircuit::InteractionSettings{1}, name);
        }
        const ComponentId half_sum = gate(ComponentType::XOR, {20, 0});
        const ComponentId sum = gate(ComponentType::XOR, {30, 2});
        const ComponentId both = gate(ComponentType::AND, {20, 8});
        const ComponentId carry = gate(ComponentType::AND, {30, 10});
        const ComponentId any_carry = gate(ComponentType::OR, {40, 8});
        const ComponentId any = gate(ComponentType::OR, {20, 20});
        const ComponentId result = gate(ComponentType::OR, {60, 22}, 4);
        for (const ComponentId id : {half_sum, both, any}) {
            connect(slice, inputs["A"], 0, id, 0);
            connect(slice, inputs["B"], 0, id, 1);
        }
        connect(slice, half_sum, 0, sum, 0);
        connect(slice, inputs["Carry In"], 0, sum, 1);
        connect(slice, half_sum, 0, carry, 0);
        connect(slice, inputs["Carry In"], 0, carry, 1);
        connect(slice, both, 0, any_carry, 0);
        connect(slice, carry, 0, any_carry, 1);
        const std::vector<std::pair<std::string, ComponentId>> operations = {{"Add", sum}, {"And", both}, {"Or", any}, {"Xor", half_sum}};
        for (std::uint32_t i = 0; i < 4; i++) {
            const ComponentId select = gate(ComponentType::AND, {48, 16 + static_cast<int>(i) * 6});
            connect(slice, operations[i].second, 0, select, 0);
            connect(slice, inputs[operations[i].first], 0, select, 1);
            connect(slice, select, 0, result, i);
        }
        connect(slice, result, 0, add(slice, ComponentType::LAMP, {70, 22}, dCircuit::InteractionSettings{1}, "Result"), 0);
        connect(slice, any_carry, 0, add(slice, ComponentType::LAMP, {70, 8}, dCircuit::InteractionSettings{1}, "Carry Out"), 0);
        Place_circuit(document, editor, slice);

        // Everything is selected, but the switches and lamps stay outside
        editor.Select_all();
        const Module before = editor.Get_module();
        Check("The slice becomes a module", document.Make_module(project.main_module, "Slice").empty());
        document.Update();
        Check_equal("Problems", document.Get_problems().size(), 0);
        const dCircuit::ModuleId slice_id = Find_module(document, "Slice");
        const Module& slice_module = project.modules.at(slice_id);
        Check_equal("Components outside", editor.Get_module().components.size(), 7 + 2 + 1);
        Check_equal("Inputs", circuit::Get_ports(slice_module, dCircuit::PinDirection::INPUT).size(), 7);
        Check_equal("Outputs", circuit::Get_ports(slice_module, dCircuit::PinDirection::OUTPUT).size(), 2);
        Check("The new module is selected", editor.Get_module().components.at(*editor.Get_selection().components.begin()).type == ComponentType::MODULE);
        editor.Undo();
        Check("Undo brings the gates back", editor.Get_module().components == before.components && editor.Get_module().wires == before.wires);
        editor.Redo();

        // 16 of them, between splitters and mergers
        Module alu;
        const ComponentId a = add(alu, ComponentType::SWITCH, {0, 0}, dCircuit::InteractionSettings{16}, "A");
        const ComponentId b = add(alu, ComponentType::SWITCH, {0, 20}, dCircuit::InteractionSettings{16}, "B");
        const ComponentId operation = add(alu, ComponentType::SWITCH, {0, 40}, dCircuit::InteractionSettings{4}, "Operation");
        const dCircuit::CableSettings bits{std::vector<int>(16, 1)};
        const ComponentId a_bits = add(alu, ComponentType::SPLITTER, {12, 0}, bits);
        const ComponentId b_bits = add(alu, ComponentType::SPLITTER, {12, 20}, bits);
        const ComponentId operation_bits = add(alu, ComponentType::SPLITTER, {12, 40}, dCircuit::CableSettings{{1, 1, 1, 1}});
        const ComponentId result_bits = add(alu, ComponentType::MERGER, {60, 0}, bits);
        connect(alu, a, 0, a_bits, 0);
        connect(alu, b, 0, b_bits, 0);
        connect(alu, operation, 0, operation_bits, 0);
        ComponentId last_slice = 0;
        for (std::uint32_t i = 0; i < 16; i++) {
            const ComponentId id = add(alu, ComponentType::MODULE, {30, static_cast<int>(i) * 10}, dCircuit::ModuleSettings{slice_id});
            connect(alu, a_bits, i, id, Find_port(slice_module, "A"));
            connect(alu, b_bits, i, id, Find_port(slice_module, "B"));
            for (std::uint32_t k = 0; k < 4; k++) {
                connect(alu, operation_bits, k, id, Find_port(slice_module, operations[k].first));
            }
            if (last_slice != 0) {
                connect(alu, last_slice, Find_port(slice_module, "Carry Out"), id, Find_port(slice_module, "Carry In"));
            }
            connect(alu, id, Find_port(slice_module, "Result"), result_bits, i);
            last_slice = id;
        }
        connect(alu, result_bits, 0, add(alu, ComponentType::NUMBER_DISPLAY, {70, 0}, dCircuit::InteractionSettings{16}, "Result"), 0);
        connect(alu, last_slice, Find_port(slice_module, "Carry Out"), add(alu, ComponentType::LAMP, {70, 150}, dCircuit::InteractionSettings{1}, "Carry"), 0);
        Place_circuit(document, editor, alu);
        editor.Select_all();
        Check("The ALU becomes a module", document.Make_module(project.main_module, "ALU").empty());
        document.Update();
        const Module& alu_module = project.modules.at(Find_module(document, "ALU"));
        Check("The ALU has wide pins", std::get<dCircuit::PortSettings>(alu_module.components.at(Find_port(alu_module, "Operation")).settings).bit_width == 4);

        // Save it, load it, and calculate
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("logic_gate_simulator_test_" + std::to_string(std::random_device{}()));
        document.Save_as(folder);
        const dCircuit::Project loaded = circuit::Load_project(folder);
        std::filesystem::remove_all(folder);
        Check("Loading gives the same project", loaded == project);
        sim::Compiler compiler;
        Check("It can run", compiler.Compile(loaded, ""));
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        std::map<std::string, dCircuit::Component> parts;
        for (const auto& [id, component] : loaded.modules.at(loaded.main_module).components) {
            parts[component.label] = component;
        }
        const auto set = [&](const std::string& name, std::uint64_t value) { simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, parts.at(name).id).value(), value); };
        const auto read = [&](const std::string& name) {
            return compiler.Get_signal(sim::MAIN_INSTANCE, circuit::Get_pins(loaded, parts.at(name)).at(0)).Read(simulator.Get_values().data());
        };
        std::mt19937 random(1);
        for (std::uint64_t i = 0; i < 400; i++) {
            const std::uint64_t x = random() & 0xFFFF;
            const std::uint64_t y = random() & 0xFFFF;
            set("A", x);
            set("B", y);
            set("Operation", std::uint64_t{1} << (i % 4));
            simulator.Run_ticks(100);
            const std::uint64_t expected[] = {(x + y) & 0xFFFF, x & y, x | y, x ^ y};
            Check_equal("The result", read("Result"), expected[i % 4]);
            Check_equal("The carry", read("Carry"), (x + y) >> 16);
        }
    }

    void Test_delete_module() {
        Document document;
        const dCircuit::ModuleId main = document.Get_project().main_module;
        const dCircuit::ModuleId outer = document.Add_module("Outer");
        const dCircuit::ModuleId inner = document.Add_module("Inner");
        const auto place = [&](dCircuit::ModuleId module_id, dCircuit::ModuleId other_module, Point pos) {
            ModuleEditor& editor = document.Get_editor(module_id);
            editor.Start_floating(editor::Create_fragment(editor.Get_module(), ComponentType::MODULE, dCircuit::ModuleSettings{other_module}));
            Click(editor, pos);
            document.Update();
        };
        Place(document, document.Get_editor(inner), ComponentType::AND, {0, 0});
        place(outer, inner, {0, 0});
        place(main, outer, {0, 0});
        place(main, outer, {20, 0});
        place(main, inner, {40, 0});
        const std::vector<circuit::ModuleUser> users = circuit::Find_users(document.Get_project(), inner);
        Check("Inner is used in both", users.size() == 2 && users[0].module_id == main && users[0].instance_count == 1 && users[1].module_id == outer);

        bool has_failed = false;
        try {
            document.Delete_module(main);
        } catch (const std::invalid_argument&) {
            has_failed = true;
        }
        Check("The main module can not be deleted", has_failed);

        const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("logic_gate_simulator_test_" + std::to_string(std::random_device{}()));
        document.Save_as(folder);
        document.Delete_module(inner);
        document.Update();
        Check("It counts as a change", document.Is_modified());
        Check("Inner is gone", !document.Get_project().modules.contains(inner));
        Check_equal("Instances in main", document.Get_editor(main).Get_module().components.size(), 2);
        document.Delete_module(outer);
        document.Update();
        Check_equal("Instances in main", document.Get_editor(main).Get_module().components.size(), 0);
        document.Save();
        Check_equal("Saved modules", circuit::Load_project(folder).modules.size(), 1);
        std::filesystem::remove_all(folder);

        document.Get_editor(main).Undo(); // The instances of Outer come back. So Outer is needed again.
        document.Update();
        Check("Undo brings Outer back, but Inner was deleted before that", document.Get_project().modules.contains(outer) && !document.Get_project().modules.contains(inner));
        document.Get_editor(main).Undo();
        document.Update();
        Check("Now Inner is back too", document.Get_project().modules.contains(inner) && document.Get_project().modules.at(inner).components.size() == 1);
        for (const dCircuit::Problem& problem : document.Get_problems()) {
            Check("There is no error", problem.level != dCircuit::ProblemLevel::CRITICAL);
        }
    }

    void Test_sort_pins() {
        Document document;
        const dCircuit::ModuleId module_id = document.Add_module("Pins");
        ModuleEditor& editor = document.Get_editor(module_id);
        const ComponentId first = Place(document, editor, ComponentType::MODULE_INPUT, {0, 20});
        const ComponentId second = Place(document, editor, ComponentType::MODULE_INPUT, {0, 10});
        const ComponentId third = Place(document, editor, ComponentType::MODULE_INPUT, {0, 0});
        const auto get_order = [&] {
            std::vector<ComponentId> ids;
            for (const dCircuit::Component* port : circuit::Get_ports(editor.Get_module(), dCircuit::PinDirection::INPUT)) {
                ids.push_back(port->id);
            }
            return ids;
        };
        Check("New pins come last", get_order() == std::vector<ComponentId>{first, second, third});
        editor.Set_port_order({second, third, first});
        Check("The new order", get_order() == std::vector<ComponentId>{second, third, first});
        editor.Sort_ports_by_position(dCircuit::PinDirection::INPUT);
        Check("Like on the canvas", get_order() == std::vector<ComponentId>{third, second, first});
        editor.Undo();
        Check("Undo", get_order() == std::vector<ComponentId>{second, third, first});
    }

    // Everything is at the same place, the order does not matter
    bool Is_same_geometry(const dEditor::Geometry& left, const dEditor::Geometry& right) {
        const auto get_content = [](const dEditor::Geometry& geometry) {
            std::map<std::vector<std::uint32_t>, std::vector<GridPos>> content;
            for (const dEditor::ComponentShape& shape : geometry.components) {
                content[{0, shape.id}] = {shape.min, shape.max};
            }
            for (const dEditor::ComponentShape& shape : geometry.groups) {
                content[{3, shape.id}] = {shape.min, shape.max};
            }
            for (const dCircuit::PinInfo& pin : geometry.pins) {
                content[{1, pin.ref.component, std::to_underlying(pin.ref.direction), pin.ref.pin}] = {pin.pos};
            }
            for (const dEditor::WireShape& wire : geometry.wires) {
                content[{2, wire.id}] = wire.path;
            }
            return content;
        };
        return get_content(left) == get_content(right);
    }

    // While dragging, only the moving parts are calculated. The result has to be the same as moving everything at once.
    void Test_dragging() {
        for (unsigned int seed = 0; seed < 100; seed++) {
            std::mt19937 random(seed);
            dCircuit::Project project = circuits::Create_counter_project().project;
            std::vector<dCircuit::ModuleId> ids;
            for (const auto& [id, module] : project.modules) {
                ids.push_back(id);
            }
            std::sort(ids.begin(), ids.end());
            const dCircuit::ModuleId module_id = ids[random() % ids.size()];
            ModuleEditor editor(project, module_id);
            for (int drag = 0; drag < 5; drag++) {
                dEditor::Selection selection;
                for (const dEditor::ComponentShape& shape : editor.Get_geometry().components) {
                    if (random() % 3 == 0) {
                        selection.components.insert(shape.id);
                    }
                }
                if (selection.components.empty()) {
                    continue;
                }
                editor.Select(selection);
                const Module before = editor.Get_module();
                const dCircuit::Component& component = before.components.at(*selection.components.begin());
                const Point start = {component.pos.x + 1.5, component.pos.y + 1.5}; // Between the pins
                editor.Mouse_down(start, WIRE_REACH, false);
                const std::uint64_t old_drag = editor.Get_drag_number();
                for (int step = 0; step < 8; step++) {
                    const GridPos offset = {static_cast<int>(random() % 21) - 10, static_cast<int>(random() % 21) - 10};
                    editor.Mouse_move({start.x + offset.x, start.y + offset.y});
                    if (editor.Get_mode() != Mode::MOVE) {
                        continue; // Not moved yet, or something else was below the mouse
                    }
                    if (random() % 4 == 0) {
                        editor.Forget_geometry();
                    }
                    Check_equal("Number of the drag", editor.Get_drag_number(), old_drag + 1);
                    Module expected = before;
                    editor::Move_components(project, expected, editor.Get_selection().components, offset);
                    Check("The parts are at the right place", editor.Get_module() == expected);
                    Check("The positions are up to date", Is_same_geometry(editor.Get_geometry(), editor::Build_geometry(project, editor.Get_module())));
                }
                if (random() % 3 == 0) {
                    editor.Cancel();
                    Check("Cancel brings everything back", editor.Get_module() == before);
                } else {
                    editor.Mouse_up({start.x + 3.0, start.y + 2.0}, false);
                }
                Check("The positions are up to date after dragging", Is_same_geometry(editor.Get_geometry(), editor::Build_geometry(project, editor.Get_module())));
            }
        }
    }

    // A group is a colored rectangle behind the circuit. Dragging its title moves everything inside of it.
    void Test_groups() {
        Document document;
        const dCircuit::ModuleId main = document.Get_project().main_module;
        ModuleEditor& editor = document.Get_editor(main);
        const ComponentId input = Place(document, editor, ComponentType::SWITCH, {0, 10});
        const ComponentId gate = Place(document, editor, ComponentType::NOT, {20, 10});
        const ComponentId lamp = Place(document, editor, ComponentType::LAMP, {60, 10});
        Draw_wire(document, editor, Output_pin(input), Input_pin(gate));
        Draw_wire(document, editor, Output_pin(gate), Input_pin(lamp));
        const auto get = [&](ComponentId id) { return editor.Get_module().components.at(id); };
        const auto is_fresh = [&] { return Is_same_geometry(editor.Get_geometry(), editor::Build_geometry(document.Get_project(), editor.Get_module())); };

        // Make Group goes around the selection
        editor.Select(dEditor::Selection{{input, gate}, {}});
        editor.Make_group();
        Check("The new group is selected", editor.Get_selection().components.size() == 1);
        const ComponentId group = *editor.Get_selection().components.begin();
        const auto get_size = [&] { const auto settings = std::get<dCircuit::GroupSettings>(get(group).settings); return GridPos{settings.width, settings.height}; };
        Check("It is a group", get(group).type == ComponentType::GROUP);
        Check("Both components are inside", editor.Get_selected_with_contents() == std::unordered_set<ComponentId>{group, input, gate});
        Check("The module is still valid", circuit::Find_problems(document.Get_project(), editor.Get_module()).empty());

        // Its inside behaves like the empty canvas, and things in it can still be clicked
        const GridPos corner = get(group).pos;
        const GridPos size = get_size();
        Click(editor, {corner.x + size.x * 0.5, corner.y + size.y - 1.0});
        Check("A click inside selects nothing", editor.Get_selection().components.empty());
        Click(editor, {20, 10});
        Check("A gate in a group can be clicked", editor.Get_selection().components == std::unordered_set<ComponentId>{gate});

        // Dragging the title
        const Module before = editor.Get_module();
        const Point title = {corner.x + size.x * 0.5, corner.y + 1.0};
        editor.Mouse_move(title);
        Check("The title is found", editor.Get_hovered_group() && !editor.Get_hovered_group()->Is_edge());
        editor.Mouse_down(title, WIRE_REACH, false);
        editor.Mouse_move({title.x + 3, title.y + 7});
        Check("The positions are up to date", is_fresh());
        editor.Mouse_up({title.x + 3, title.y + 7}, false);
        Check("The group moved", get(group).pos == GridPos{corner.x + 3, corner.y + 7});
        Check("The gate moved too", get(gate).pos == GridPos{before.components.at(gate).pos.x + 3, before.components.at(gate).pos.y + 7});
        Check("The lamp is not inside", get(lamp).pos == before.components.at(lamp).pos);
        Check("The positions are up to date after dragging", is_fresh());
        editor.Undo();
        Check("One undo brings everything back", editor.Get_module() == before);

        // Dragging the edges
        Drag(editor, {corner.x + size.x + 0.0, corner.y + size.y - 2.0}, {corner.x + size.x + 5.0, corner.y + size.y - 2.0});
        Check("The right edge moved", get(group).pos == corner && get_size() == GridPos{size.x + 5, size.y});
        Check("Resizing does not move the gate", get(gate).pos == before.components.at(gate).pos && is_fresh());
        Drag(editor, To_point(corner), {corner.x - 2.0, corner.y - 3.0});
        Check("The corner moved", get(group).pos == GridPos{corner.x - 2, corner.y - 3} && get_size() == GridPos{size.x + 7, size.y + 3});
        Drag(editor, {corner.x - 2.0, corner.y + size.y - 2.0}, {corner.x + 500.0, corner.y + size.y - 2.0});
        Check("It does not get too small", get_size().x == dCircuit::MIN_GROUP_SIZE && get(group).pos.x == corner.x + size.x + 5 - dCircuit::MIN_GROUP_SIZE);
        editor.Undo();
        editor.Undo();
        editor.Undo();
        Check("Undo works for the size too", editor.Get_module() == before);

        // Rotating, with everything inside
        editor.Select(dEditor::Selection{{group}, {}});
        editor.Rotate();
        Check("The size is swapped", get_size() == GridPos{size.y, size.x} && get(group).rotation == dCircuit::Rotation::right);
        Check("The gate is rotated and still inside", get(gate).rotation == dCircuit::Rotation::down && editor.Get_selected_with_contents().contains(gate));
        editor.Undo();

        // Copying takes the content, deleting does not
        editor.Select(dEditor::Selection{{group}, {}});
        Check("The copy has everything", editor.Copy_selected().components.size() == 3 && editor.Copy_selected().wires.size() == 1);
        editor.Delete_selected();
        Check("Only the group is deleted", editor.Get_module().components.size() == 3 && editor.Get_module().wires.size() == 2);
        editor.Undo();

        // Saving and loading, with a name and a color
        dCircuit::Component changed = get(group);
        changed.label = "ALU";
        std::get<dCircuit::GroupSettings>(changed.settings).color = dCircuit::CableColor::TEAL;
        editor.Change_component(changed);
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / "logic_gate_simulator_group_test";
        circuit::Save_project(document.Get_project(), folder);
        Check("Loading gives the same circuit", circuit::Load_project(folder).modules.at(main).components == editor.Get_module().components);
        std::filesystem::remove_all(folder);

        // It does not change the simulation
        dCircuit::Project without = document.Get_project();
        without.modules.at(main).components.erase(group);
        sim::Compiler compiler;
        sim::Compiler compiler_without;
        Check("A circuit with a group can run", compiler.Compile(document.Get_project(), "") && compiler_without.Compile(without, ""));
        Check("The simulation does not know groups", compiler.Get_problems().empty() && compiler.Get_circuit().nodes.size() == compiler_without.Get_circuit().nodes.size());

        // A module out of a group
        Check("A group alone is not enough", !editor::Extract_module(document.Get_project(), editor.Get_module(), {group}).error.empty());
        editor.Select(dEditor::Selection{{group}, {}});
        Check("The group becomes a module", document.Make_module(main, "ALU").empty());
        Check("Switch, lamp and module are left", editor.Get_module().components.size() == 3 && !editor.Get_module().components.contains(group));
        Check("The project is valid", circuit::Find_problems(document.Get_project(), editor.Get_module()).empty());
    }

    // Random mouse movements and actions. The module always has to stay valid, and undo has to find the way back.
    void Test_random_edits() {
        for (unsigned int seed = 0; seed < 150; seed++) {
            std::mt19937 random(seed);
            Document document;
            circuits::CounterProject counter = circuits::Create_counter_project();
            const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("logic_gate_simulator_test_" + std::to_string(std::random_device{}()));
            circuit::Save_project(counter.project, folder);
            document.Open(folder);
            std::filesystem::remove_all(folder);

            std::vector<dCircuit::ModuleId> modules;
            for (const auto& [id, module] : document.Get_project().modules) {
                modules.push_back(id);
            }
            std::sort(modules.begin(), modules.end());
            ModuleEditor& editor = document.Get_editor(modules[random() % modules.size()]);
            const Module start = editor.Get_module();

            const auto random_point = [&]() -> Point {
                const dEditor::Geometry& geometry = editor.Get_geometry();
                if (random() % 2 == 0 && !geometry.pins.empty()) {
                    return To_point(geometry.pins[random() % geometry.pins.size()].pos);
                }
                if (random() % 2 == 0 && !geometry.wires.empty()) {
                    const std::vector<GridPos>& path = geometry.wires[random() % geometry.wires.size()].path;
                    return To_point(path[random() % path.size()]);
                }
                if (random() % 3 == 0 && !geometry.groups.empty()) { // The title or a corner
                    const dEditor::ComponentShape& group = geometry.groups[random() % geometry.groups.size()];
                    return random() % 2 == 0 ? Point{group.min.x + 2.0, group.min.y + 1.0} : To_point(group.max);
                }
                return Point{static_cast<double>(random() % 600) / 10.0 - 5.0, static_cast<double>(random() % 500) / 10.0 - 5.0};
            };
            std::uint64_t undo_count = 0;
            for (int step = 0; step < 60; step++) {
                const std::uint64_t edits_before = editor.Get_edit_count();
                const std::set<std::vector<std::uint32_t>> connections = Get_connections(editor.Get_module());
                const std::uint32_t action = random() % 15;
                switch (action) {
                    case 0: editor.Mouse_down(random_point(), WIRE_REACH, random() % 3 == 0); break;
                    case 1: editor.Mouse_move(random_point()); break;
                    case 2: editor.Mouse_up(random_point(), random() % 3 == 0); break;
                    case 3: case 4: case 5: case 6: Drag(editor, random_point(), random_point()); break;
                    case 7: Click(editor, random_point(), random() % 3 == 0); break;
                    case 8: editor.Rotate(); break;
                    case 9: editor.Move_selected({static_cast<int>(random() % 5) - 2, static_cast<int>(random() % 5) - 2}); break;
                    case 10: random() % 4 == 0 ? editor.Delete_selected() : editor.Cancel(); break;
                    case 11: editor.Start_floating(editor.Copy_selected()); break;
                    case 12: editor.Start_floating(editor::Create_fragment(editor.Get_module(), static_cast<ComponentType>(random() % 20))); break;
                    case 13: random() % 5 == 0 ? editor.Select_all() : editor.Cancel(); break;
                    case 14: editor.Make_group(); break;
                }
                document.Update();
                undo_count += editor.Get_edit_count() - edits_before;

                const Module& module = editor.Get_module();
                if (action == 8 || action == 9) {
                    Check("Moving and rotating keeps all connections", Get_connections(module) == connections);
                }
                std::set<std::pair<ComponentId, std::uint32_t>> used_inputs;
                for (const auto& [id, wire] : module.wires) {
                    Check("The ids fit", wire.id == id && id < module.next_id && !module.components.contains(id));
                    Check("The wire has a start and an end", module.components.contains(wire.from.component) && module.components.contains(wire.to.component));
                    Check("Every input has only one wire", used_inputs.insert({wire.to.component, wire.to.pin}).second);
                }
                Check("All positions are up to date", Is_same_geometry(editor.Get_geometry(), editor::Build_geometry(document.Get_project(), module)));
                Check("Every wire can be drawn", editor.Get_geometry().wires.size() == module.wires.size());
            }

            editor.Cancel();
            Check("All steps can be undone", undo_count <= 100);
            const Module end = editor.Get_module();
            while (editor.Can_undo()) {
                editor.Undo();
            }
            Check("Undo finds the way back to the start", editor.Get_module().components == start.components && editor.Get_module().wires == start.wires);
            while (editor.Can_redo()) {
                editor.Redo();
            }
            Check("Redo finds the way to the end", editor.Get_module().components == end.components && editor.Get_module().wires == end.wires);
        }
    }
}


std::vector<Test> Get_editor_tests() {
    return {
        {"Build a full adder with the mouse", Test_build_full_adder},
        {"Drawing wires", Test_wiring},
        {"Wires do not lie on top of each other", Test_free_ways},
        {"Selecting, moving, rotating, copying", Test_selecting_and_moving},
        {"Width of a signal meter", Test_meter_width},
        {"Cable labels, colors and parts", Test_cables_and_parts},
        {"New modules and saving", Test_document},
        {"16-bit ALU out of own modules", Test_alu},
        {"Deleting modules", Test_delete_module},
        {"Sorting the pins of a module", Test_sort_pins},
        {"Dragging", Test_dragging},
        {"Groups", Test_groups},
        {"Random edits", Test_random_edits}
    };
}
