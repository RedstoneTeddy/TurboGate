#include "mouse_tools.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/project_file.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"
#include "../editor/actions.hpp"
#include "../editor/arrange.hpp"
#include "../editor/shared_settings.hpp"
#include "../editor/document.hpp"
#include "../circuit/hints.hpp"
#include "../editor/geometry.hpp"
#include "../editor/quick_fixes.hpp"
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
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("turbogate_test_" + std::to_string(std::random_device{}())) / "Full Adder";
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

        const ComponentId null_output = Place(document, editor, ComponentType::NULL_OUTPUT, {20, 20});
        Draw_wire(document, editor, Output_pin(source), Input_pin(null_output));
        Check_equal("A null output also gets the width of the cable",
                    std::get<dCircuit::InteractionSettings>(editor.Get_module().components.at(null_output).settings).bit_width, 8);
        const ComponentId cable_node = Place(document, editor, ComponentType::CABLE_NODE, {20, 30});
        Draw_wire(document, editor, Output_pin(source), Input_pin(cable_node));
        Check_equal("A cable node too", std::get<dCircuit::InteractionSettings>(editor.Get_module().components.at(cable_node).settings).bit_width, 8);

        // When the cable gets wider later, everything that follows it gets wider too, also in a chain
        const ComponentId second_node = Place(document, editor, ComponentType::CABLE_NODE, {30, 30});
        const ComponentId entrance = Place(document, editor, ComponentType::UNDERGROUND_IN, {40, 30});
        const ComponentId exit = Place(document, editor, ComponentType::UNDERGROUND_OUT, {50, 30});
        const ComponentId last_node = Place(document, editor, ComponentType::CABLE_NODE, {60, 30});
        Draw_wire(document, editor, Output_pin(cable_node), Input_pin(second_node));
        Draw_wire(document, editor, Output_pin(second_node), Input_pin(entrance));
        Draw_wire(document, editor, Output_pin(exit), Input_pin(last_node));
        dCircuit::Component wider = editor.Get_module().components.at(source);
        wider.settings = dCircuit::GateSettings{16, 1};
        Check("The source gets wider", editor.Change_component(wider));
        bool all_follow = true;
        for (const ComponentId id : {meter, null_output, cable_node, second_node, entrance, exit, last_node}) {
            all_follow = all_follow && std::get<dCircuit::InteractionSettings>(editor.Get_module().components.at(id).settings).bit_width == 16;
        }
        Check("Everything along the cable follows", all_follow);
        document.Update();
        const std::vector<dCircuit::Problem> problems = circuit::Find_problems(document.Get_project(), editor.Get_module());
        Check("No broken wires", std::none_of(problems.begin(), problems.end(), [](const dCircuit::Problem& problem) { return problem.level == dCircuit::ProblemLevel::CRITICAL; }));
        editor.Undo();
        Check_equal("Undo makes them narrow again in one step", std::get<dCircuit::InteractionSettings>(editor.Get_module().components.at(last_node).settings).bit_width, 8);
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
        editor.Rotate();
        const auto turned = editor.Get_module().components;
        editor.Rotate(true);
        Check("Rotating back changes nothing", editor.Get_module().components == before.components && editor.Get_module().wires == before.wires);
        editor.Rotate(true);
        editor.Rotate(true);
        editor.Rotate(true);
        Check("3 times back is 1 time forward", editor.Get_module().components == turned);
        const auto before_back = editor.Get_module().components;
        editor.Rotate(true);
        editor.Undo();
        Check("Rotating back is one undo step", editor.Get_module().components == before_back);
        editor.Rotate(true); // Back to the start, for the rest of the test
        Check("At the start again", editor.Get_module().components == before.components);

        const dEditor::Fragment copy = editor.Copy_selected();
        editor.Start_floating(copy);
        Click(editor, {100, 100});
        Check_equal("Components after pasting", editor.Get_module().components.size(), 4);
        Check_equal("Wires after pasting", editor.Get_module().wires.size(), 2);
        editor.Delete_selected();
        Check("The copy is gone again", editor.Get_module().components == before.components && editor.Get_module().wires == before.wires);

        // A gate with fewer inputs removes free inputs first (more in Test_fewer_inputs)
        const ComponentId gate = Place(document, editor, ComponentType::AND, {40, 0});
        dCircuit::Component component = editor.Get_module().components.at(gate);
        component.settings = dCircuit::GateSettings{1, 3};
        Check("3 inputs are allowed", editor.Change_component(component));
        Draw_wire(document, editor, Output_pin(left), Input_pin(gate, 2));
        component.settings = dCircuit::GateSettings{1, 2};
        Check("2 inputs are allowed", editor.Change_component(component));
        std::set<std::vector<std::uint32_t>> expected = Get_connections(before);
        expected.insert({left, 0, gate, 1});
        Check("The wire of input 3 is now at input 2, because input 2 was free", Get_connections(editor.Get_module()) == expected);
        component.settings = dCircuit::GateSettings{1, 1};
        Check("1 input is not allowed", !editor.Change_component(component) && !editor.Get_message().empty());
    }

    // Placing, naming, copying and cutting out Underground Cables
    void Test_underground_editing() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const auto get = [&editor](ComponentId id) { return editor.Get_module().components.at(id); };
        const auto get_width = [&get](ComponentId id) { return std::get<dCircuit::InteractionSettings>(get(id).settings).bit_width; };

        const ComponentId source = Place(document, editor, ComponentType::SWITCH, {0, 0});
        dCircuit::Component wide_source = get(source);
        wide_source.settings = dCircuit::InteractionSettings{8};
        editor.Change_component(wide_source);
        const ComponentId entrance = Place(document, editor, ComponentType::UNDERGROUND_IN, {10, 0});
        const ComponentId second_entrance = Place(document, editor, ComponentType::UNDERGROUND_IN, {10, 10});
        Check_text("The first name", get(entrance).label, "Cable 1");
        Check_text("The second name", get(second_entrance).label, "Cable 2");
        const ComponentId exit = Place(document, editor, ComponentType::UNDERGROUND_OUT, {30, 10});
        Check_text("An exit belongs to the newest entrance", get(exit).label, "Cable 2");

        Draw_wire(document, editor, Output_pin(source), Input_pin(second_entrance));
        Check_equal("The entrance gets the width of the cable", get_width(second_entrance), 8);
        Check_equal("... and the exit too", get_width(exit), 8);

        // Renaming the entrance takes the exits along
        dCircuit::Component renamed = get(second_entrance);
        renamed.label = "Bus";
        Check("Renaming works", editor.Change_component(renamed));
        Check_text("The exit has the new name", get(exit).label, "Bus");
        editor.Undo();
        Check_text("Undo brings back both names", get(exit).label + "/" + get(second_entrance).label, "Cable 2/Cable 2");

        // A copy of the entrance is a new cable, a copy of an exit is another exit
        editor.Select(dEditor::Selection{{second_entrance, exit}, {}});
        editor.Start_floating(editor.Copy_selected());
        Click(editor, {60, 60});
        std::vector<std::string> names;
        for (const ComponentId id : editor.Get_selection().components) {
            names.push_back(get(id).label);
        }
        Check("The copy has a new name, for entrance and exit", names == std::vector<std::string>{"Cable 2 2", "Cable 2 2"});
        editor.Select(dEditor::Selection{{exit}, {}});
        editor.Start_floating(editor.Copy_selected());
        Click(editor, {60, 80});
        Check_text("A copied exit stays at its cable", get(*editor.Get_selection().components.begin()).label, "Cable 2");
        document.Update();

        // A new module can not take only a part of a cable
        const auto result = editor::Extract_module(document.Get_project(), editor.Get_module(), {second_entrance});
        Check("The cable would be cut in two", result.error.contains("Underground Cable \"Cable 2\""));
    }

    // With Ctrl, one wire connects many pins in order
    // Line up and spread evenly, and the settings of many components at once
    void Test_arrange_and_shared() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const ComponentId a = Place(document, editor, ComponentType::AND, {0, 0});
        const ComponentId b = Place(document, editor, ComponentType::AND, {3, 10});
        const ComponentId c = Place(document, editor, ComponentType::AND, {9, 30});
        Draw_wire(document, editor, Output_pin(a), Input_pin(b, 0));
        const auto box = [&editor](ComponentId id) {
            const auto& shapes = editor.Get_geometry().components;
            return *std::find_if(shapes.begin(), shapes.end(), [id](const dEditor::ComponentShape& shape) { return shape.id == id; });
        };
        const auto positions = [&editor] {
            std::map<ComponentId, GridPos> result;
            for (const auto& [id, component] : editor.Get_module().components) {
                result[id] = component.pos;
            }
            return result;
        };
        const std::map<ComponentId, GridPos> start = positions();
        editor.Select(dEditor::Selection{{a, b, c}, {}});
        const int left = box(a).min.x; // The leftmost one
        const int top = box(a).min.y;
        const int b_top = box(b).min.y;

        editor.Arrange(editor::Arrangement::LEFT);
        Check("Left edges in one line", box(a).min.x == left && box(b).min.x == left && box(c).min.x == left);
        Check("Only across", box(b).min.y == b_top);
        Check_equal("The wire stays", editor.Get_module().wires.size(), 1);
        editor.Undo();
        Check("One undo step", positions() == start);
        editor.Arrange(editor::Arrangement::RIGHT);
        Check("Right edges in one line", box(a).max.x == box(c).max.x && box(b).max.x == box(c).max.x);
        editor.Undo();
        editor.Arrange(editor::Arrangement::SPREAD_DOWN);
        const int gap_1 = box(b).min.y - box(a).max.y;
        const int gap_2 = box(c).min.y - box(b).max.y;
        Check("The same space between them", std::abs(gap_1 - gap_2) <= 1 && gap_1 > 0);
        Check("The first and the last one stay", box(a).min.y == top && editor.Get_module().components.at(c).pos == start.at(c));
        editor.Undo();
        editor.Select(dEditor::Selection{{a, b}, {}});
        editor.Arrange(editor::Arrangement::SPREAD_ACROSS);
        Check("Spreading needs 3", positions() == start);
        Check("Nothing to do: no undo step", editor::Plan_arrangement(editor.Get_geometry(), {a}, editor::Arrangement::TOP).empty());

        // Many settings at once
        const ComponentId not_gate = Place(document, editor, ComponentType::NOT, {30, 0});
        const std::unordered_set<ComponentId> gates = {a, b, c};
        using editor::SharedSetting;
        Check("3 AND gates share the bit width and the inputs", editor::Get_shared_settings(editor.Get_module(), gates) == std::vector{SharedSetting::BIT_WIDTH, SharedSetting::INPUT_COUNT});
        Check("With a NOT only the bit width", editor::Get_shared_settings(editor.Get_module(), {a, b, not_gate}) == std::vector{SharedSetting::BIT_WIDTH});
        Check("One component is not many", editor::Get_shared_settings(editor.Get_module(), {a}).empty());
        Check("The same width", editor::Get_shared_value(editor.Get_module(), gates, SharedSetting::BIT_WIDTH) == std::optional<std::uint64_t>{1});
        Check("Change all of them", editor.Change_components(editor::Set_shared_value(editor.Get_module(), gates, SharedSetting::BIT_WIDTH, 8)));
        Check("All are 8 bits", std::all_of(gates.begin(), gates.end(), [&](ComponentId id) {
            return std::get<dCircuit::GateSettings>(editor.Get_module().components.at(id).settings).bit_width == 8;
        }));
        editor.Undo();
        Check("One undo step for all", editor::Get_shared_value(editor.Get_module(), gates, SharedSetting::BIT_WIDTH) == std::optional<std::uint64_t>{1});
        editor.Change_components(editor::Set_shared_value(editor.Get_module(), {a}, SharedSetting::INPUT_COUNT, 3));
        Check("Different values", !editor::Get_shared_value(editor.Get_module(), gates, SharedSetting::INPUT_COUNT).has_value());
        Check("Only the changed ones", editor::Set_shared_value(editor.Get_module(), gates, SharedSetting::INPUT_COUNT, 3).size() == 2);
        const Module before = editor.Get_module();
        Check("0 inputs are not allowed", !editor.Change_components(editor::Set_shared_value(editor.Get_module(), gates, SharedSetting::INPUT_COUNT, 0)));
        Check("... then nothing changes, and it says why", editor.Get_module() == before && !editor.Get_message().empty());

        const ComponentId meter = Place(document, editor, ComponentType::METER, {30, 10});
        const ComponentId lamp = Place(document, editor, ComponentType::LAMP, {30, 20});
        Check("A free meter and a lamp share the bit width", editor::Get_shared_settings(editor.Get_module(), {meter, lamp}) == std::vector{SharedSetting::BIT_WIDTH});
        Draw_wire(document, editor, Output_pin(not_gate), Input_pin(meter, 0));
        Check("A meter at a cable does not", editor::Get_shared_settings(editor.Get_module(), {meter, lamp}).empty());
        const ComponentId clock = Place(document, editor, ComponentType::CLOCK, {40, 0});
        const ComponentId other_clock = Place(document, editor, ComponentType::CLOCK, {40, 10});
        Check("Clocks share the half period", editor::Get_shared_settings(editor.Get_module(), {clock, other_clock}) == std::vector{SharedSetting::HALF_PERIOD});
    }

    // Fewer inputs: the free ones go away first, so no wire is lost
    void Test_fewer_inputs() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const ComponentId gate = Place(document, editor, ComponentType::AND, {20, 0});
        std::vector<ComponentId> switches;
        for (int i = 0; i < 4; i++) {
            switches.push_back(Place(document, editor, ComponentType::SWITCH, {0, static_cast<float>(i * 6)}));
        }
        const auto set_inputs = [&](int count) {
            dCircuit::Component component = editor.Get_module().components.at(gate);
            std::get<dCircuit::GateSettings>(component.settings).input_count = count;
            Check("Allowed", editor.Change_component(component));
        };
        const auto input_of = [&](ComponentId source) { // Which input the switch is connected to, or -1
            for (const auto& [id, wire] : editor.Get_module().wires) {
                if (wire.from.component == source && wire.to.component == gate) {
                    return static_cast<int>(wire.to.pin);
                }
            }
            return -1;
        };

        set_inputs(3);
        Draw_wire(document, editor, Output_pin(switches[0]), Input_pin(gate, 0));
        Draw_wire(document, editor, Output_pin(switches[2]), Input_pin(gate, 2));
        set_inputs(2);
        Check("The free middle input went away", input_of(switches[0]) == 0 && input_of(switches[2]) == 1);
        Check_equal("Both wires stay", editor.Get_module().wires.size(), 2);
        editor.Undo();
        Check("Undo brings the old pins back", input_of(switches[0]) == 0 && input_of(switches[2]) == 2);

        set_inputs(4);
        Draw_wire(document, editor, Output_pin(switches[3]), Input_pin(gate, 3));
        set_inputs(2); // Connected: 0, 2, 3. One free input is not enough
        Check("The lowest connected one is lost", input_of(switches[0]) == 0 && input_of(switches[2]) == 1 && input_of(switches[3]) == -1);
        editor.Undo();
        Check_equal("Undo brings the lost wire back", editor.Get_module().wires.size(), 3);
    }

    void Test_many_wires() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const auto place_cable = [&](ComponentType type, const dCircuit::CableSettings& settings, const Point& pos) {
            const ComponentId id = Place(document, editor, type, pos);
            dCircuit::Component component = editor.Get_module().components.at(id);
            component.settings = settings;
            editor.Change_component(component);
            return id;
        };
        const auto ctrl_drag = [&](const PinRef& from, const PinRef& to) {
            editor.Set_many_wires(true);
            Drag(editor, To_point(Get_pos(document, editor, from)), To_point(Get_pos(document, editor, to)));
            editor.Set_many_wires(false);
        };
        const auto has_wire = [&editor](const PinRef& from, const PinRef& to) {
            return std::any_of(editor.Get_module().wires.begin(), editor.Get_module().wires.end(), [&](const auto& entry) {
                return entry.second.from == from && entry.second.to == to;
            });
        };

        // Row to row: a splitter into a merger. Only in the Advanced Mode
        const ComponentId splitter = place_cable(ComponentType::SPLITTER, {{1, 1, 1, 1}}, {0, 0});
        const ComponentId merger = place_cable(ComponentType::MERGER, {{1, 1, 1, 1}}, {20, 0});
        ctrl_drag(Output_pin(splitter, 1), Input_pin(merger, 0));
        Check_equal("The Easy Mode connects only one", editor.Get_module().wires.size(), 1);
        editor.Undo();
        document.Set_advanced_mode(true);
        ctrl_drag(Output_pin(splitter, 1), Input_pin(merger, 0));
        Check_equal("3 wires, from the second output on", editor.Get_module().wires.size(), 3);
        Check("In order", has_wire(Output_pin(splitter, 1), Input_pin(merger, 0)) && has_wire(Output_pin(splitter, 3), Input_pin(merger, 2)));
        editor.Undo();
        Check("Undo removes all of them", editor.Get_module().wires.empty());
        Drag(editor, To_point(Get_pos(document, editor, Output_pin(splitter, 0))), To_point(Get_pos(document, editor, Input_pin(merger, 0))));
        Check_equal("Without Ctrl only one", editor.Get_module().wires.size(), 1);
        editor.Undo();

        // Row to column: the outputs of the splitter into 4 selected gates, from top to bottom
        std::vector<ComponentId> gates;
        for (int i = 3; i >= 0; i--) { // Placed from the bottom, so the ids have the other order
            gates.insert(gates.begin(), Place(document, editor, ComponentType::NOT, {40, 10.0 + 8.0 * i}));
        }
        editor.Select(dEditor::Selection{{gates.begin(), gates.end()}, {}});
        ctrl_drag(Output_pin(splitter, 0), Input_pin(gates[0]));
        Check_equal("4 wires into the gates", editor.Get_module().wires.size(), 4);
        bool is_in_order = true;
        for (std::size_t i = 0; i < 4; i++) {
            is_in_order = is_in_order && has_wire(Output_pin(splitter, static_cast<std::uint32_t>(i)), Input_pin(gates[i]));
        }
        Check("Output i goes to the i-th gate from the top", is_in_order);

        // Column to row: the outputs of the selected gates into the merger
        editor.Select(dEditor::Selection{{gates.begin(), gates.end()}, {}});
        ctrl_drag(Output_pin(gates[0]), Input_pin(merger, 0));
        Check("The gates go into the merger", has_wire(Output_pin(gates[0]), Input_pin(merger, 0)) && has_wire(Output_pin(gates[3]), Input_pin(merger, 3)));
        Check_equal("8 wires now", editor.Get_module().wires.size(), 8);
        document.Update();
        const std::vector<dCircuit::Problem> problems = circuit::Find_problems(document.Get_project(), editor.Get_module());
        Check("No errors", std::none_of(problems.begin(), problems.end(), [](const dCircuit::Problem& problem) { return problem.level == dCircuit::ProblemLevel::CRITICAL; }));

        // Pins that do not fit are left out
        const ComponentId wide = place_cable(ComponentType::MERGER, {{1, 2, 1}}, {20, 40});
        ctrl_drag(Output_pin(splitter, 0), Input_pin(wide, 0));
        Check("Only the fitting pins are connected", has_wire(Output_pin(splitter, 0), Input_pin(wide, 0)) && !has_wire(Output_pin(splitter, 1), Input_pin(wide, 1))
              && has_wire(Output_pin(splitter, 2), Input_pin(wide, 2)));
        Check("A message says why", editor.Get_message().contains("1 pin was left out"));
    }

    // One click in the Problems panel repairs a problem
    void Test_quick_fixes() {
        dCircuit::Project project;
        Module& main = circuit::Add_module(project, "Main");
        project.main_module = main.id;
        const auto find_all = [&project, &main]() {
            std::vector<dCircuit::Problem> all = circuit::Find_problems(project, main);
            const std::vector<dCircuit::Problem> hints = circuit::Find_hints(project, main);
            all.insert(all.end(), hints.begin(), hints.end());
            return all;
        };
        const auto find = [&find_all](dCircuit::QuickFix fix, ComponentId component) -> std::optional<dCircuit::Problem> {
            for (const dCircuit::Problem& problem : find_all()) {
                if (problem.fix == fix && (component == 0 || problem.component == component)) {
                    return problem;
                }
            }
            return std::nullopt;
        };
        const auto apply = [&](dCircuit::QuickFix fix, ComponentId component) {
            const auto problem = find(fix, component);
            return problem && editor::Apply_fix(project, main, *problem, "") && !find(fix, component);
        };

        // Open inputs and unused outputs
        const ComponentId gate = circuit::Add_component(main, ComponentType::AND, {20, 20}, dCircuit::GateSettings{4, 3});
        Check("Open inputs get a Constant 0", apply(dCircuit::QuickFix::CONNECT_ZERO, gate));
        Check_equal("3 constants and 3 wires", main.components.size() + main.wires.size(), 7);
        Check("The constants are left of the gate", std::all_of(main.components.begin(), main.components.end(), [](const auto& entry) {
            return entry.second.type == ComponentType::AND || entry.second.pos.x < 20;
        }));
        Check("An unused output gets a Null Output", apply(dCircuit::QuickFix::ADD_NULL_OUTPUT, gate));
        const std::vector<dCircuit::Problem> after_fixes = find_all();
        Check("Everything is valid, and nothing lies on top of each other", circuit::Find_problems(project, main).empty()
              && std::none_of(after_fixes.begin(), after_fixes.end(), [](const dCircuit::Problem& problem) { return problem.message.contains("on top of each other"); }));

        // A turned component
        const ComponentId turned = circuit::Add_component(main, ComponentType::NOT, {60, 20}, dCircuit::GateSettings{1, 1});
        main.components.at(turned).rotation = dCircuit::Rotation::down;
        Check("A turned gate", apply(dCircuit::QuickFix::CONNECT_ZERO, turned));
        const auto input = circuit::Find_pin(project, main, Input_pin(turned)).value();
        Check("The constant is above it", std::any_of(main.components.begin(), main.components.end(), [&input](const auto& entry) {
            return entry.second.type == ComponentType::CONSTANT && entry.second.pos.y < input.pos.y && entry.second.rotation == dCircuit::Rotation::down;
        }));

        // A broken wire
        const ComponentId wide = circuit::Add_component(main, ComponentType::SWITCH, {0, 60}, dCircuit::InteractionSettings{8});
        const ComponentId lamp = circuit::Add_component(main, ComponentType::LAMP, {20, 60}, dCircuit::InteractionSettings{8});
        circuit::Add_wire(project, main, Output_pin(wide), Input_pin(lamp));
        std::get<dCircuit::InteractionSettings>(main.components.at(lamp).settings).bit_width = 1;
        Check("A broken wire can be deleted", apply(dCircuit::QuickFix::DELETE_WIRE, 0));
        Check_equal("The lamp has no wire now", std::count_if(main.wires.begin(), main.wires.end(), [lamp](const auto& entry) { return entry.second.to.component == lamp; }), 0);

        // Names of module pins
        Module& inner = circuit::Add_module(project, "Inner");
        circuit::Add_component(inner, ComponentType::MODULE_INPUT, {0, 0}, dCircuit::PortSettings{1, 0}, "a");
        circuit::Add_component(inner, ComponentType::MODULE_INPUT, {0, 4}, dCircuit::PortSettings{1, 1}, "a");
        circuit::Add_component(inner, ComponentType::MODULE_INPUT, {0, 8}, dCircuit::PortSettings{1, 2}, "");
        const std::vector<dCircuit::Problem> inner_hints = circuit::Find_hints(project, inner);
        const auto name_hint = std::find_if(inner_hints.begin(), inner_hints.end(), [](const dCircuit::Problem& hint) { return hint.fix == dCircuit::QuickFix::NAME_MODULE_PINS; });
        Check("There is a hint about the names", name_hint != inner_hints.end() && editor::Apply_fix(project, inner, *name_hint, ""));
        std::vector<std::string> names;
        for (const dCircuit::Component* port : circuit::Get_ports(inner, dCircuit::PinDirection::INPUT)) {
            names.push_back(port->label);
        }
        Check("Every pin has its own name", names == std::vector<std::string>{"a", "a 2", "In 3"});

        // Underground Cable without an exit
        const ComponentId entrance = circuit::Add_component(main, ComponentType::UNDERGROUND_IN, {0, 80}, dCircuit::InteractionSettings{1}, "Lonely");
        Check("An exit is added", apply(dCircuit::QuickFix::ADD_UNDERGROUND_EXIT, entrance));

        // Two disks with the same file
        const ComponentId disk = circuit::Add_component(main, ComponentType::DISK, {0, 100}, dCircuit::MemorySettings{.file_path = "disks/disk.bin"});
        const ComponentId other_disk = circuit::Add_component(main, ComponentType::DISK, {20, 100}, dCircuit::MemorySettings{.file_path = "disks/disk.bin"});
        sim::Compiler compiler;
        compiler.Compile(project, "");
        const auto disk_problem = std::find_if(compiler.Get_problems().begin(), compiler.Get_problems().end(), [](const dCircuit::Problem& problem) {
            return problem.fix == dCircuit::QuickFix::NEW_DISK_FILE;
        });
        Check("The compiler offers a new file", disk_problem != compiler.Get_problems().end() && editor::Apply_fix(project, main, *disk_problem, ""));
        const std::string first_file = std::get<dCircuit::MemorySettings>(main.components.at(disk).settings).file_path;
        const std::string second_file = std::get<dCircuit::MemorySettings>(main.components.at(other_disk).settings).file_path;
        Check("Now they have different files", first_file != second_file && (first_file == "disks/disk 2.bin" || second_file == "disks/disk 2.bin"));
        Check_text("The names of the buttons", editor::Get_fix_name(dCircuit::QuickFix::CONNECT_ZERO), "Connect to 0");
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
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("turbogate_test_" + std::to_string(std::random_device{}()));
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
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / "turbogate_group_test";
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
            const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("turbogate_test_" + std::to_string(std::random_device{}()));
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
        {"Underground Cables", Test_underground_editing},
        {"Quick fixes", Test_quick_fixes},
        {"Many wires at once", Test_many_wires},
        {"Line up, spread, and many settings at once", Test_arrange_and_shared},
        {"Fewer inputs keep the wires", Test_fewer_inputs},
        {"Cable labels, colors and parts", Test_cables_and_parts},
        {"New modules and saving", Test_document},
        {"Dragging", Test_dragging},
        {"Groups", Test_groups},
        {"Random edits", Test_random_edits}
    };
}
