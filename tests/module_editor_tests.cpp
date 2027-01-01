#include "test_tools.hpp"


#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"
#include "../editor/actions.hpp"
#include "../editor/module_editor.hpp"

// More tests for editor/module_editor: undo, cancelling, the wire that is being drawn, and all the actions in the menus

using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::PinRef;
using dEditor::Mode;
using dEditor::Point;

namespace {
    const double WIRE_REACH = 0.3;

    struct Bench {
        dCircuit::Project project;
        dCircuit::ModuleId module_id;
        editor::ModuleEditor editor;

        Bench() : module_id(circuit::Add_module(this->project, "Module").id), editor(this->project, this->module_id) {
            this->project.main_module = circuit::Add_module(this->project, "Main").id; // So the other one can have module pins
        }

        // Directly, without undo
        ComponentId Add(ComponentType type, const GridPos& pos) {
            const ComponentId id = circuit::Add_component(this->project.modules.at(this->module_id), type, pos, circuit::Get_default_settings(type));
            this->editor.Forget_geometry();
            return id;
        }
        dCircuit::WireId Connect(const PinRef& from, const PinRef& to) {
            const dCircuit::WireId id = circuit::Add_wire(this->project, this->project.modules.at(this->module_id), from, to);
            this->editor.Forget_geometry();
            return id;
        }
        const Module& Get_module() const { return this->editor.Get_module(); }
        Point Get_pos(const PinRef& pin) const {
            const GridPos pos = circuit::Find_pin(this->project, this->Get_module(), pin).value().pos;
            return Point{static_cast<double>(pos.x), static_cast<double>(pos.y)};
        }
        void Click(const Point& point, bool keep = false) {
            this->editor.Mouse_down(point, WIRE_REACH, keep);
            this->editor.Mouse_up(point, keep);
        }
        void Drag(const Point& from, const Point& to, bool keep = false) {
            this->editor.Mouse_down(from, WIRE_REACH, keep);
            this->editor.Mouse_move(Point{(from.x + to.x) / 2.0, (from.y + to.y) / 2.0});
            this->editor.Mouse_up(to, keep);
        }
    };

    void Test_undo() {
        Bench bench;
        editor::ModuleEditor& editor = bench.editor;
        const ComponentId gate = bench.Add(ComponentType::NOT, {0, 0});
        Check("Nothing to undo", !editor.Can_undo() && !editor.Can_redo());
        const Module before_undo = bench.Get_module();
        editor.Undo();
        editor.Redo();
        Check("This does nothing", bench.Get_module() == before_undo && editor.Get_edit_count() == 0);

        editor.Select({{gate}, {}});
        for (int i = 0; i < 150; i++) {
            editor.Move_selected({1, 0});
        }
        int undo_count = 0;
        while (editor.Can_undo()) {
            editor.Undo();
            undo_count++;
        }
        Check_equal("Number of steps", static_cast<std::uint64_t>(undo_count), 100);
        Check("The oldest ones are forgotten", bench.Get_module().components.at(gate).pos == GridPos{50, 0});
        editor.Redo();
        Check("Redo", bench.Get_module().components.at(gate).pos == GridPos{51, 0} && editor.Can_redo());
        editor.Move_selected({0, 1});
        Check("Something new deletes what could be redone", !editor.Can_redo());

        // Things that change nothing are not a step
        const std::uint64_t edit_count = editor.Get_edit_count();
        editor.Move_selected({0, 0});
        editor.Set_cable_label("Nobody is selected");
        editor.Rename_module(bench.Get_module().name);
        bench.Drag({2 + 51, 2 + 1}, {2 + 51 + 0.2, 2 + 1}); // Only a click
        Check_equal("Number of edits", editor.Get_edit_count(), edit_count);

        // Ids are never used twice, because other modules could still have wires to them
        const std::uint32_t next_id = bench.Get_module().next_id;
        editor.Start_floating(editor::Create_fragment(bench.Get_module(), ComponentType::MODULE_INPUT));
        bench.Click({100, 100});
        const ComponentId first = *editor.Get_selection().components.begin();
        editor.Undo();
        Check("It is not selected anymore", editor.Get_selection().components.empty());
        editor.Start_floating(editor::Create_fragment(bench.Get_module(), ComponentType::MODULE_INPUT));
        bench.Click({100, 100});
        Check("The second one has a new id", first == next_id && *editor.Get_selection().components.begin() > first);
    }

    void Test_cancel() {
        Bench bench;
        editor::ModuleEditor& editor = bench.editor;
        const ComponentId gate = bench.Add(ComponentType::NOT, {0, 0});
        const ComponentId other = bench.Add(ComponentType::NOT, {20, 0});
        const dCircuit::WireId wire = bench.Connect(Output_pin(gate), Input_pin(other));
        const ComponentId group = bench.Add(ComponentType::GROUP, {-10, 20});
        const Module before = bench.Get_module();

        struct Case {
            std::string name;
            Mode mode;
            std::function<void()> start;
        };
        const std::vector<Case> cases = {
            {"nothing", Mode::IDLE, [] {}},
            {"pressing a gate", Mode::PRESSED, [&] { editor.Mouse_down({2, 2}, WIRE_REACH, false); }},
            {"moving a gate", Mode::MOVE, [&] { editor.Mouse_down({2, 2}, WIRE_REACH, false); editor.Mouse_move({9, 9}); }},
            {"moving a wire", Mode::MOVE_LINE, [&] { editor.Select({{}, {wire}}); editor.Mouse_down({12, 2}, WIRE_REACH, false); editor.Mouse_move({12, 9}); }},
            {"resizing a group", Mode::RESIZE_GROUP, [&] { editor.Mouse_down({-10, 30}, WIRE_REACH, false); editor.Mouse_move({-20, 30}); }},
            {"a selection box", Mode::SELECTION_BOX, [&] { editor.Mouse_down({50, 50}, WIRE_REACH, false); editor.Mouse_move({-9, -9}); }},
            {"drawing a wire", Mode::WIRE, [&] { editor.Mouse_down({24, 2}, WIRE_REACH, false); editor.Mouse_move({30, 9}); }},
            {"placing", Mode::FLOATING, [&] { editor.Start_floating(editor::Create_fragment(bench.Get_module(), ComponentType::AND)); }}
        };
        for (const Case& test : cases) {
            editor.Select({});
            test.start();
            Check("The test is right: " + test.name, editor.Get_mode() == test.mode);
            editor.Cancel();
            Check("It has stopped: " + test.name, editor.Get_mode() == Mode::IDLE && !editor.Is_dragging());
            Check("Nothing has changed: " + test.name, bench.Get_module() == before && !editor.Can_undo());
            Check("The positions are right: " + test.name, editor::Find_component_at(editor.Get_geometry(), {2, 2}) == gate);
            Check("Nothing hangs on the mouse: " + test.name, editor.Get_floating().components.empty());
        }

        // Every action ends what the mouse is doing
        editor.Mouse_down({2, 2}, WIRE_REACH, false);
        editor.Mouse_move({9, 9});
        editor.Select_all();
        Check("Select all", editor.Get_mode() == Mode::IDLE && bench.Get_module() == before && editor.Get_selection() == dEditor::Selection{{gate, other, group}, {wire}});
        editor.Mouse_down({2, 2}, WIRE_REACH, false);
        editor.Mouse_move({9, 9});
        editor.Mouse_down({50, 50}, WIRE_REACH, false); // The window did not see that the button was released
        Check("A lost \"mouse up\"", editor.Get_mode() == Mode::SELECTION_BOX && bench.Get_module() == before);
    }

    // For example a shortcut on the keyboard while the mouse is still dragging something
    void Test_actions_while_dragging() {
        Bench bench;
        editor::ModuleEditor& editor = bench.editor;
        const ComponentId gate = bench.Add(ComponentType::NOT, {0, 0});
        const ComponentId input = bench.Add(ComponentType::MODULE_INPUT, {20, 0});
        const ComponentId splitter = bench.Add(ComponentType::SPLITTER, {40, 0});
        const std::vector<std::pair<std::string, std::function<void()>>> actions = {
            {"Undo", [&] { editor.Undo(); }},
            {"Redo", [&] { editor.Redo(); }},
            {"Copy", [&] { editor.Copy_selected(); editor.Cancel(); }},
            {"Group", [&] { editor.Make_group(); }},
            {"Label", [&] { editor.Set_cable_label("A"); }},
            {"Color", [&] { editor.Set_cable_color(dCircuit::CableColor::RED); }},
            {"Rename", [&] { editor.Rename_module("New"); }},
            {"Order", [&] { editor.Set_port_order({input}); }},
            {"Sort", [&] { editor.Sort_ports_by_position(dCircuit::PinDirection::INPUT); }},
            {"Tests", [&] { editor.Set_tests({{"Test", 1, {}}}); }},
            {"Remove part", [&] { editor.Remove_cable_part(splitter, 0); }},
            {"Change", [&] { editor.Change_component(bench.Get_module().components.at(input)); }},
            {"Place", [&] { editor.Start_floating(editor::Create_fragment(bench.Get_module(), ComponentType::AND)); }},
            {"Select", [&] { editor.Select({{input}, {}}); }},
            {"Select all", [&] { editor.Select_all(); }}
        };
        for (const auto& [name, action] : actions) {
            editor.Cancel();
            editor.Mouse_down({2, 2}, WIRE_REACH, false);
            editor.Mouse_move({12, 12});
            Check("The gate is moving", editor.Is_dragging() && bench.Get_module().components.at(gate).pos == GridPos{10, 10});
            action();
            Check(name + " stops the drag", !editor.Is_dragging());
            Check(name + " does not keep the half finished drag", bench.Get_module().components.at(gate).pos == GridPos{0, 0});
            editor.Mouse_up({12, 12}, false);
            Check(name + ": releasing the mouse does not move it later", bench.Get_module().components.at(gate).pos == GridPos{0, 0});
        }

        // Error messages do not stay forever
        const auto make_error = [&] {
            dCircuit::Component component = bench.Get_module().components.at(gate);
            component.settings = dCircuit::GateSettings{99, 1};
            editor.Change_component(component);
            Check("There is a message", !editor.Get_message().empty());
        };
        make_error();
        bench.Click({200, 200});
        Check("A click removes it", editor.Get_message().empty());
        make_error();
        bench.Click(bench.Get_pos(Output_pin(gate)));
        Check("A new wire removes it", editor.Get_message().empty());
    }

    // If you drag a wire that is not selected, you get a new one from the same output
    void Test_wire_from_wire() {
        Bench bench;
        editor::ModuleEditor& editor = bench.editor;
        const ComponentId source = bench.Add(ComponentType::NOT, {0, 0}); // Output at 4, 2
        const ComponentId top = bench.Add(ComponentType::NOT, {40, 0});
        const ComponentId bottom = bench.Add(ComponentType::NOT, {40, 30});
        const dCircuit::WireId old_wire = bench.Connect(Output_pin(source), Input_pin(top));
        bench.project.modules.at(bench.module_id).wires.at(old_wire).bend_points = {{10, 2}, {10, 12}, {30, 12}, {30, 2}};
        editor.Forget_geometry();

        bench.Drag({20, 12}, bench.Get_pos(Input_pin(bottom)));
        Check_equal("There is a second wire", bench.Get_module().wires.size(), 2);
        for (const auto& [id, wire] : bench.Get_module().wires) {
            Check("From the same output", wire.from == Output_pin(source));
            if (id != old_wire) {
                Check("To the other gate", wire.to == Input_pin(bottom));
                Check("It starts like the old one and leaves it where the user pulled", wire.bend_points.size() >= 3 && wire.bend_points[0] == GridPos{10, 2}
                    && wire.bend_points[1] == GridPos{10, 12} && wire.bend_points[2].y == 12);
            }
        }
        editor.Undo();
        Check("One undo", bench.Get_module().wires.size() == 1);

        // Ending on a wire also connects to its output
        bench.Drag(bench.Get_pos(Input_pin(bottom)), {20, 12});
        Check_equal("Connected to the cable", bench.Get_module().wires.size(), 2);
        for (const auto& [id, wire] : bench.Get_module().wires) {
            Check("Also from the same output", wire.from == Output_pin(source));
        }
    }

    void Test_undo_memory() {
        Bench bench;
        for (int i = 0; i < 50'000; i++) {
            circuit::Add_component(bench.project.modules.at(bench.module_id), ComponentType::NOT, {i % 1000 * 10, i / 1000 * 10}, dCircuit::GateSettings{1, 1});
        }
        for (int i = 0; i < 25; i++) {
            bench.editor.Rename_module("Name " + std::to_string(i));
        }
        int undo_count = 0;
        for (; bench.editor.Can_undo(); undo_count++) {
            bench.editor.Undo();
        }
        Check_equal("Steps of a huge module", static_cast<std::uint64_t>(undo_count), 20); // 1 million components
    }

    // What the user sees while drawing is exactly what he gets
    void Test_wire_preview() {
        std::mt19937 random(1);
        for (int i = 0; i < 300; i++) {
            Bench bench;
            editor::ModuleEditor& editor = bench.editor;
            const auto random_pos = [&random](int x) { return GridPos{x + static_cast<int>(random() % 20), static_cast<int>(random() % 30)}; };
            const ComponentId source = bench.Add(ComponentType::NOT, random_pos(0));
            const ComponentId target = bench.Add(ComponentType::NOT, random_pos(40));
            bench.Add(ComponentType::AND, random_pos(22)); // Sometimes in the way
            const bool starts_at_output = random() % 2 == 0;
            const PinRef start = starts_at_output ? Output_pin(source) : Input_pin(target);
            const PinRef end = starts_at_output ? Input_pin(target) : Output_pin(source);

            bench.Click(bench.Get_pos(start));
            Check("A wire is drawn", editor.Get_mode() == Mode::WIRE && editor.Get_wire_draft().start == start);
            const unsigned int corner_count = random() % 3;
            for (unsigned int k = 0; k < corner_count; k++) {
                bench.Click({static_cast<double>(50 + k * 3), 40.0 + k * 2}); // Nothing is there
                Check_equal("Number of corners", editor.Get_wire_draft().bend_points.size(), k + 1);
                const std::vector<GridPos> path = editor.Get_wire_draft_path();
                const GridPos corner = {static_cast<int>(50 + k * 3), static_cast<int>(40 + k * 2)};
                Check("The preview ends at the mouse", (starts_at_output ? path.back() : path.front()) == corner);
            }
            editor.Mouse_move(bench.Get_pos(end));
            Check("The pin is found", editor.Get_hovered_pin().has_value() && editor.Get_hovered_pin()->ref == end && editor.Get_wire_draft().error.empty());
            const std::vector<GridPos> preview = editor.Get_wire_draft_path();
            bench.Click(bench.Get_pos(end));

            Check_equal("Number of wires", bench.Get_module().wires.size(), 1);
            const dCircuit::Wire& wire = bench.Get_module().wires.begin()->second;
            Check("It connects the right pins", wire.from == Output_pin(source) && wire.to == Input_pin(target));
            const GridPos from = circuit::Find_pin(bench.project, bench.Get_module(), wire.from)->pos;
            const GridPos to = circuit::Find_pin(bench.project, bench.Get_module(), wire.to)->pos;
            Check("The preview goes from the output to the input", preview.front() == from && preview.back() == to);
            if (corner_count == 0) {
                Check("The wire looks like its preview", circuit::Get_wire_path(from, to, wire.bend_points) == preview);
            }
        }

        // Wrong ends
        Bench bench;
        const ComponentId gate = bench.Add(ComponentType::AND, {0, 0});
        const ComponentId ram = bench.Add(ComponentType::RAM, {20, 0});
        bench.editor.Mouse_down(bench.Get_pos(Input_pin(gate, 0)), WIRE_REACH, false);
        bench.editor.Mouse_move(bench.Get_pos(Input_pin(gate, 1)));
        Check_text("From input to input", bench.editor.Get_wire_draft().error, "Both pins are inputs");
        bench.editor.Cancel();
        bench.editor.Mouse_down(bench.Get_pos(Output_pin(gate)), WIRE_REACH, false);
        bench.editor.Mouse_move(bench.Get_pos(Input_pin(ram)));
        Check("From 1 bit to 8 bits", bench.editor.Get_wire_draft().error.contains("8 bit"));
        bench.editor.Mouse_move({10, 10});
        Check_text("Away from the pin, there is no error", bench.editor.Get_wire_draft().error, "");
        bench.editor.Mouse_up(bench.Get_pos(Output_pin(gate)), false);
        Check("Back at the start, it is still drawn with the next click", bench.editor.Get_mode() == Mode::WIRE && bench.Get_module().wires.empty());
    }

    void Test_copy_and_cut() {
        Bench bench;
        editor::ModuleEditor& editor = bench.editor;
        const ComponentId left = bench.Add(ComponentType::NOT, {0, 4});
        const ComponentId right = bench.Add(ComponentType::NOT, {10, 4});
        const ComponentId outside = bench.Add(ComponentType::NOT, {40, 4});
        bench.Connect(Output_pin(left), Input_pin(right));
        bench.Connect(Output_pin(right), Input_pin(outside));
        const Module before = bench.Get_module();

        editor.Select({{left, right}, {}});
        const dEditor::Fragment cut = editor.Cut_selected();
        Check("Two gates and their wire", cut.components.size() == 2 && cut.wires.size() == 1);
        Check("Only the other one is left", bench.Get_module().components.size() == 1 && bench.Get_module().wires.empty());
        editor.Undo();
        Check("One undo is enough", bench.Get_module().components == before.components && bench.Get_module().wires == before.wires);

        // Of a group, everything is cut
        editor.Select({{left, right}, {}});
        editor.Make_group();
        Check_equal("The group is there", bench.Get_module().components.size(), 4);
        Check_equal("Group and content", editor.Cut_selected().components.size(), 3);
        Check("Nothing of it is left", bench.Get_module().components.size() == 1 && bench.Get_module().components.contains(outside));
        editor.Select({});
        editor.Make_group();
        Check_equal("No group around nothing", bench.Get_module().components.size(), 1);

        // Placing the same several times
        editor.Start_floating(cut);
        editor.Mouse_move({100, 100});
        bench.Click({100, 100}, true);
        bench.Click({100, 120}, true);
        Check("It still hangs on the mouse", editor.Get_mode() == Mode::FLOATING);
        bench.Click({100, 140}, false);
        Check("Now it does not", editor.Get_mode() == Mode::IDLE);
        Check("3 copies", bench.Get_module().components.size() == 7 && bench.Get_module().wires.size() == 3);
        Check_equal("The last one is selected", editor.Get_selection().components.size(), 2);
        editor.Start_floating({});
        Check("Nothing can not be placed", editor.Get_mode() == Mode::IDLE);
        editor.Place_floating(false);
        Check_equal("Placing nothing", bench.Get_module().components.size(), 7);

        // Rotating what hangs on the mouse. The middle stays at the mouse.
        editor.Start_floating(cut);
        editor.Mouse_move({200, 200});
        for (int i = 0; i < 4; i++) {
            const std::uint64_t revision = editor.Get_floating_revision();
            editor.Rotate();
            Check("It looks different now", editor.Get_floating_revision() != revision);
            const GridPos middle = editor::Get_fragment_middle(bench.project, editor.Get_floating());
            Check("The middle is at the mouse", GridPos{middle.x + editor.Get_floating_offset().x, middle.y + editor.Get_floating_offset().y} == GridPos{200, 200});
        }
        Check("After 4 rotations it is like before", editor.Get_floating().components == cut.components);
    }

    void Test_component_changes() {
        Bench bench;
        editor::ModuleEditor& editor = bench.editor;
        const ComponentId gate = bench.Add(ComponentType::AND, {0, 0});
        const ComponentId source = bench.Add(ComponentType::SWITCH, {-20, 0});
        bench.Connect(Output_pin(source), Input_pin(gate, 1));
        const Module before = bench.Get_module();
        const auto check_refused = [&](const std::string& what, const dCircuit::Component& component) {
            Check(what, !editor.Change_component(component) && bench.Get_module() == before && !editor.Can_undo());
        };
        dCircuit::Component component = before.components.at(gate);
        component.id = 999;
        check_refused("This component does not exist", component);
        component = before.components.at(gate);
        component.type = ComponentType::OR;
        check_refused("The type can not change", component);
        component = before.components.at(gate);
        component.settings = dCircuit::GateSettings{99, 2};
        check_refused("99 bits are too many", component);
        Check("The user can see why", editor.Get_message().contains("99"));

        component.settings = dCircuit::GateSettings{1, 2};
        component.label = "My Gate";
        Check("A new name", editor.Change_component(component) && bench.Get_module().components.at(gate).label == "My Gate");
        Check("The message is gone and the wire is still there", editor.Get_message().empty() && bench.Get_module().wires.size() == 1);

        // Another type, with the same wires
        const ComponentId lamp = bench.Add(ComponentType::LAMP, {20, 0});
        bench.Connect(Output_pin(gate), Input_pin(lamp));
        editor.Select({{gate}, {}});
        Check("A gate can become another gate", editor::Get_type_changes(bench.Get_module(), {gate})
            == std::vector<ComponentType>{ComponentType::OR, ComponentType::XOR, ComponentType::NAND, ComponentType::NOR, ComponentType::XNOR, ComponentType::NOT, ComponentType::BUFFER});
        Check("A gate and a lamp do not fit together", editor::Get_type_changes(bench.Get_module(), {gate, lamp}).empty());
        editor.Change_type(ComponentType::XOR);
        Check("Now it is a XOR", bench.Get_module().components.at(gate).type == ComponentType::XOR && bench.Get_module().wires.size() == 2);
        editor.Change_type(ComponentType::NOT);
        Check("A NOT has only one input, the wire moves there because the other input was free", bench.Get_module().components.at(gate).type == ComponentType::NOT
            && bench.Get_module().wires.size() == 2 && std::get<dCircuit::GateSettings>(bench.Get_module().components.at(gate).settings).input_count == 1
            && std::any_of(bench.Get_module().wires.begin(), bench.Get_module().wires.end(), [&](const auto& entry) { return entry.second.to == Input_pin(gate, 0); }));
        editor.Change_type(ComponentType::LAMP);
        Check("A gate can not become a lamp", bench.Get_module().components.at(gate).type == ComponentType::NOT);
        editor.Undo();
        Check("Undo brings the XOR and its wire back", bench.Get_module().components.at(gate).type == ComponentType::XOR && bench.Get_module().wires.size() == 2);
        editor.Undo();

        dCircuit::Component color_lamp = bench.Get_module().components.at(lamp);
        color_lamp.settings = dCircuit::InteractionSettings{dCircuit::COLOR_LAMP_BITS, true, true};
        const dCircuit::Component display = editor::Convert_component(color_lamp, ComponentType::NUMBER_DISPLAY);
        Check("Only a lamp has a color", circuit::Check_settings(display).empty() && std::get<dCircuit::InteractionSettings>(display.settings).bit_width == dCircuit::COLOR_LAMP_BITS);
        dCircuit::Component wide_switch = bench.Get_module().components.at(source);
        wide_switch.settings = dCircuit::InteractionSettings{8};
        Module changed = bench.Get_module();
        changed.components.at(source) = wide_switch;
        Check("A button has only 1 bit", editor::Get_type_changes(changed, {source}).empty());

        // Splitter and Merger
        const ComponentId splitter = bench.Add(ComponentType::SPLITTER, {0, 20});
        editor.Remove_cable_part(splitter, 2);
        editor.Remove_cable_part(gate, 0);
        editor.Remove_cable_part(999, 0);
        Check("These parts do not exist", bench.Get_module().components.at(splitter).settings == circuit::Get_default_settings(ComponentType::SPLITTER));
        editor.Remove_cable_part(splitter, 0);
        editor.Remove_cable_part(splitter, 0);
        Check("One part always stays", std::get<dCircuit::CableSettings>(bench.Get_module().components.at(splitter).settings).part_widths.size() == 1);

        // The module itself
        editor.Rename_module("New Name");
        Check_text("Name", bench.Get_module().name, "New Name");
        editor.Undo();
        Check_text("Name after undo", bench.Get_module().name, "Module");
        editor.Set_tests({{"Test", 5, {}}});
        Check("It has a test", bench.Get_module().tests.size() == 1 && bench.Get_module().tests[0].ticks_per_step == 5);
        editor.Undo();
        Check("The test is gone", bench.Get_module().tests.empty());
    }

    void Test_port_order() {
        Bench bench;
        editor::ModuleEditor& editor = bench.editor;
        const ComponentId bottom = bench.Add(ComponentType::MODULE_INPUT, {0, 20});
        const ComponentId top_right = bench.Add(ComponentType::MODULE_INPUT, {10, 0});
        const ComponentId top_left = bench.Add(ComponentType::MODULE_INPUT, {0, 0});
        const ComponentId output = bench.Add(ComponentType::MODULE_OUTPUT, {50, 0});
        const auto get_order = [&] {
            std::vector<ComponentId> ids;
            for (const dCircuit::Component* port : circuit::Get_ports(bench.Get_module(), dCircuit::PinDirection::INPUT)) {
                ids.push_back(port->id);
            }
            return ids;
        };
        editor.Sort_ports_by_position(dCircuit::PinDirection::INPUT);
        Check("From top to bottom, and then from left to right", get_order() == std::vector{top_left, top_right, bottom});
        Check("The output did not change", std::get<dCircuit::PortSettings>(bench.Get_module().components.at(output).settings).order == 0);
        editor.Set_port_order({bottom, top_left, top_right});
        Check("The order of the user", get_order() == std::vector{bottom, top_left, top_right});
        editor.Undo();
        Check("Undo", get_order() == std::vector{top_left, top_right, bottom});
    }

    void Test_selection() {
        Bench bench;
        editor::ModuleEditor& editor = bench.editor;
        const ComponentId left = bench.Add(ComponentType::NOT, {0, 0});
        const ComponentId right = bench.Add(ComponentType::NOT, {20, 0});
        const ComponentId bottom = bench.Add(ComponentType::NOT, {0, 20});
        const dCircuit::WireId wire = bench.Connect(Output_pin(left), Input_pin(right));
        const auto is_selected = [&](const dEditor::Selection& expected) { return editor.Get_selection() == expected; };

        bench.Click({12, 2});
        Check("The wire", is_selected({{}, {wire}}));
        bench.Click({2, 2}, true);
        Check("And a gate", is_selected({{left}, {wire}}));
        bench.Click({12, 2}, true);
        Check("Without the wire", is_selected({{left}, {}}));
        bench.Drag({-5, 15}, {10, 30}, true);
        Check("Shift and a box add something", is_selected({{left, bottom}, {}}));
        bench.Drag({-5, 15}, {10, 30});
        Check("Without shift it replaces the selection", is_selected({{bottom}, {}}));
        bench.Click({100, 100}, true);
        Check("Shift and a click on nothing keep it", is_selected({{bottom}, {}}));

        // Dragging something that is not selected selects and moves only this one
        bench.Drag({22, 2}, {25, 10});
        Check("Only the right one", is_selected({{right}, {}}) && bench.Get_module().components.at(right).pos == GridPos{23, 8}
            && bench.Get_module().components.at(bottom).pos == GridPos{0, 20});
        editor.Select({{left, bottom}, {}});
        bench.Click({2, 2});
        Check("A click on one of them selects only this one", is_selected({{left}, {}}));
        const std::uint64_t revision = editor.Get_selection_revision();
        bench.Click({2, 22});
        Check("The window notices it", editor.Get_selection_revision() != revision);
        editor.Delete_selected();
        Check("What is deleted is not selected", editor.Get_selection().Is_empty() && !bench.Get_module().components.contains(bottom));
        const std::uint64_t edit_count = editor.Get_edit_count();
        editor.Delete_selected();
        editor.Rotate();
        editor.Move_selected({1, 1});
        Check("Without a selection, nothing happens", editor.Get_edit_count() == edit_count);
    }

    void Test_hovering() {
        Bench bench;
        editor::ModuleEditor& editor = bench.editor;
        const ComponentId gate = bench.Add(ComponentType::NOT, {0, 0});
        const ComponentId group = bench.Add(ComponentType::GROUP, {-10, -10});
        editor.Mouse_move({4.2, 2.2});
        Check("The output", editor.Get_hovered_pin().has_value() && editor.Get_hovered_pin()->ref == Output_pin(gate));
        editor.Mouse_move({2, 2});
        Check("The middle of the gate is no pin", !editor.Get_hovered_pin().has_value());
        editor.Mouse_move({0, -9});
        Check("The title of the group", editor.Get_hovered_group().has_value() && editor.Get_hovered_group()->id == group);
        bench.Add(ComponentType::NOT, {-2, -11});
        editor.Mouse_move({0, -9.5});
        Check("A gate is in front of the title", !editor.Get_hovered_group().has_value());
        editor.Start_floating(editor::Create_fragment(bench.Get_module(), ComponentType::AND));
        editor.Mouse_move({4.2, 2.2});
        Check("Not while something is placed", !editor.Get_hovered_pin().has_value() && !editor.Get_hovered_group().has_value());
    }
}


std::vector<Test> Get_module_editor_tests() {
    return {
        {"Undo and redo", Test_undo},
        {"Cancelling everything", Test_cancel},
        {"Actions while dragging", Test_actions_while_dragging},
        {"New wire from a wire", Test_wire_from_wire},
        {"Undo in a huge module", Test_undo_memory},
        {"Preview of a wire", Test_wire_preview},
        {"Copy, cut and place", Test_copy_and_cut},
        {"Changing components", Test_component_changes},
        {"Order of the pins", Test_port_order},
        {"Selection", Test_selection},
        {"What is below the mouse", Test_hovering}
    };
}
