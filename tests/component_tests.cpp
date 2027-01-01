#include "test_tools.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <set>

#include "../circuit/editing.hpp"
#include "../circuit/hints.hpp"
#include "../circuit/instances.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../editor/geometry.hpp"
#include "../simulation/compiler.hpp"
#include "../simulation/event_simulator.hpp"
#include "../simulation/module_tests.hpp"
#include "../utilities/file_handler.hpp"

// Tests for every type of component: its settings, its pins, and what it does in the simulation

using circuit::Add_component;
using circuit::Add_module;
using circuit::Add_wire;
using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::Component;
using dCircuit::ComponentId;
using dCircuit::ComponentSettings;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::PinDirection;
using dCircuit::PinInfo;
using dCircuit::Project;

namespace {

    std::vector<ComponentType> Get_all_types() {
        std::vector<ComponentType> types;
        for (int i = 0; i < static_cast<int>(ComponentType::COUNT); i++) {
            types.push_back(static_cast<ComponentType>(i));
        }
        return types;
    }

    std::string Get_name(ComponentType type) {
        return std::string(dCircuit::component_type_names[std::to_underlying(type)]);
    }

    /**
     * @brief A project with only the main module, which can be compiled and simulated.
     */
    struct Bench {
        Project project;
        Module& main;
        sim::Compiler compiler;
        sim::EventSimulator simulator;

        Bench() : main(Add_module(this->project, "Main")) { this->project.main_module = this->main.id; }

        ComponentId Add(ComponentType type, const ComponentSettings& settings) { return Add_component(this->main, type, {}, settings); }
        ComponentId Add_switch(int bit_width) { return this->Add(ComponentType::SWITCH, dCircuit::InteractionSettings{bit_width}); }
        void Connect(const dCircuit::PinRef& from, const dCircuit::PinRef& to) { Add_wire(this->project, this->main, from, to); }

        void Start() {
            const bool can_run = this->compiler.Compile(this->project, "");
            Check("It can run" + (can_run ? "" : ": " + this->compiler.Get_problems().front().message), can_run);
            this->simulator.Load(this->compiler.Get_circuit());
        }
        void Set(ComponentId source, std::uint64_t value) { this->simulator.Set_source(this->compiler.Get_node(sim::MAIN_INSTANCE, source).value(), value); }
        std::uint64_t Read(const dCircuit::PinRef& pin) {
            return this->compiler.Get_signal(sim::MAIN_INSTANCE, circuit::Find_pin(this->project, this->main, pin).value()).Read(this->simulator.Get_values().data());
        }
    };



    void Test_settings() {
        // What a new component gets is always valid, and settings of another type never are
        for (const ComponentType type : Get_all_types()) {
            for (const ComponentType other_type : Get_all_types()) {
                Component component;
                component.type = type;
                component.settings = circuit::Get_default_settings(other_type);
                const bool is_same_kind = component.settings.index() == circuit::Get_default_settings(type).index();
                if (type == other_type) {
                    Check("The default settings are valid: " + Get_name(type), circuit::Check_settings(component).empty());
                } else if (!is_same_kind) {
                    Check_text(Get_name(type) + " with the settings of " + Get_name(other_type), circuit::Check_settings(component), "The settings do not fit to the type of the component");
                }
            }
        }

        // The limits. An empty text = this is allowed
        struct Case {
            ComponentType type;
            ComponentSettings settings;
            std::string error;
        };
        using namespace dCircuit;
        const std::uint64_t biggest = ~std::uint64_t{0};
        const std::vector<Case> cases = {
            {ComponentType::AND, GateSettings{64, 2}, ""},
            {ComponentType::AND, GateSettings{0, 2}, "bit width is 0"},
            {ComponentType::AND, GateSettings{65, 2}, "bit width is 65"},
            {ComponentType::XOR, GateSettings{1, MAX_INPUT_COUNT}, ""},
            {ComponentType::XOR, GateSettings{1, MAX_INPUT_COUNT + 1}, "number of inputs"},
            {ComponentType::XOR, GateSettings{1, 1}, "number of inputs"},
            {ComponentType::NOT, GateSettings{1, 2}, "only have 1 input"},
            {ComponentType::BUFFER, GateSettings{1, 2}, "only have 1 input"},
            {ComponentType::BUFFER, GateSettings{1, 1, MAX_DELAY}, ""},
            {ComponentType::BUFFER, GateSettings{1, 1, MAX_DELAY + 1}, "The delay"},
            {ComponentType::OR, GateSettings{1, 2, 2}, "Only a Buffer"},
            {ComponentType::SPLITTER, CableSettings{{}}, "at least one part"},
            {ComponentType::SPLITTER, CableSettings{{4, 0}}, "bit width is 0"},
            {ComponentType::MERGER, CableSettings{{32, 32}}, ""},
            {ComponentType::MERGER, CableSettings{{32, 33}}, "total bit width is 65"},
            {ComponentType::MERGER, CableSettings{{-1, 4}}, "bit width is -1"},
            {ComponentType::CONSTANT, ConstantSettings{4, 15}, ""},
            {ComponentType::CONSTANT, ConstantSettings{4, 16}, "more than 4 bits"},
            {ComponentType::CONSTANT, ConstantSettings{64, biggest}, ""},
            {ComponentType::CONSTANT, ConstantSettings{0, 0}, "bit width is 0"},
            {ComponentType::CONSTANT, ConstantSettings{4, 5, false, false, true}, ""},
            {ComponentType::CONSTANT, ConstantSettings{4, 5, true, false, true}, "hex or in binary"},
            {ComponentType::CLOCK, ClockSettings{0}, "half period"},
            {ComponentType::CLOCK, ClockSettings{biggest}, ""},
            {ComponentType::RAM, MemorySettings{MAX_ADDRESS_BITS, 64, ""}, ""},
            {ComponentType::RAM, MemorySettings{MAX_ADDRESS_BITS + 1, 8, ""}, "address bits"},
            {ComponentType::ROM, MemorySettings{0, 8, ""}, "address bits"},
            {ComponentType::ROM, MemorySettings{8, 65, ""}, "bit width is 65"},
            {ComponentType::SWITCH, InteractionSettings{64}, ""},
            {ComponentType::LAMP, InteractionSettings{65}, "bit width is 65"},
            {ComponentType::METER, InteractionSettings{0}, "bit width is 0"},
            {ComponentType::BUTTON, InteractionSettings{2}, "always has 1 bit"},
            {ComponentType::SCREEN, dCircuit::ScreenSettings{1, dCircuit::MAX_SCREEN_BITS, dCircuit::ScreenColor::TRUE_COLOR, dCircuit::MIN_SCREEN_SIZE}, ""},
            {ComponentType::SCREEN, dCircuit::ScreenSettings{0, 6, dCircuit::ScreenColor::TRUE_COLOR, 16}, "x bits is 0"},
            {ComponentType::SCREEN, dCircuit::ScreenSettings{6, dCircuit::MAX_SCREEN_BITS + 1, dCircuit::ScreenColor::TRUE_COLOR, 16}, "y bits"},
            {ComponentType::SCREEN, dCircuit::ScreenSettings{6, 6, dCircuit::ScreenColor::TRUE_COLOR, dCircuit::MIN_SCREEN_SIZE - 1}, "The size"},
            {ComponentType::MODULE_INPUT, PortSettings{0, 0}, "bit width is 0"},
            {ComponentType::MODULE_OUTPUT, PortSettings{8, -5}, ""},
            {ComponentType::GROUP, GroupSettings{MIN_GROUP_SIZE, MIN_GROUP_SIZE, CableColor::NONE}, ""},
            {ComponentType::GROUP, GroupSettings{MIN_GROUP_SIZE - 1, 10, CableColor::RED}, "The width"},
            {ComponentType::GROUP, GroupSettings{10, MAX_GROUP_SIZE + 1, CableColor::RED}, "The height"}
        };
        for (std::size_t i = 0; i < cases.size(); i++) {
            Component component;
            component.type = cases[i].type;
            component.settings = cases[i].settings;
            const std::string error = circuit::Check_settings(component);
            const bool is_right = cases[i].error.empty() ? error.empty() : error.contains(cases[i].error);
            Check("Case " + std::to_string(i) + " (" + Get_name(cases[i].type) + ") gives \"" + cases[i].error + "\" and not \"" + error + "\"", is_right);
        }
    }

    // In every rotation, all pins are on the border, and none of them is on top of another one
    void Test_all_pins() {
        Project project;
        Module& inner = Add_module(project, "Inner");
        for (int i = 0; i < 5; i++) {
            Add_component(inner, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{i + 1, i}, "In");
        }
        Add_component(inner, ComponentType::MODULE_OUTPUT, {}, dCircuit::PortSettings{3, 0}, "Out");

        std::vector<std::pair<ComponentType, ComponentSettings>> components;
        for (const ComponentType type : Get_all_types()) {
            components.emplace_back(type, circuit::Get_default_settings(type));
        }
        components.emplace_back(ComponentType::MODULE, dCircuit::ModuleSettings{inner.id});
        components.emplace_back(ComponentType::SPLITTER, dCircuit::CableSettings{{1, 2, 3, 4, 5, 6}});
        components.emplace_back(ComponentType::SCREEN, dCircuit::ScreenSettings{8, 3, dCircuit::ScreenColor::GRAYSCALE, 2}); // Very small
        components.emplace_back(ComponentType::SCREEN, dCircuit::ScreenSettings{1, 10, dCircuit::ScreenColor::TRUE_COLOR, 100});
        for (int input_count = 2; input_count <= dCircuit::MAX_INPUT_COUNT; input_count++) {
            components.emplace_back(ComponentType::NOR, dCircuit::GateSettings{8, input_count});
        }

        for (const auto& [type, settings] : components) {
            Component component;
            component.id = 7;
            component.type = type;
            component.pos = {100, -50};
            component.settings = settings;
            const GridPos size = circuit::Get_size(project, component);
            for (int rotation = 0; rotation < 4; rotation++) {
                component.rotation = static_cast<dCircuit::Rotation>(rotation);
                const bool is_turned = rotation % 2 == 1;
                const int width = is_turned ? size.y : size.x;
                std::set<std::pair<int, int>> positions;
                bool was_output = false;
                for (const PinInfo& pin : circuit::Get_pins(project, component)) {
                    const std::string name = Get_name(type) + " in rotation " + std::to_string(rotation);
                    const bool is_output = pin.ref.direction == PinDirection::OUTPUT;
                    Check(name + ": inputs come first", is_output || !was_output);
                    was_output = is_output;
                    Check(name + ": it belongs to the component", pin.ref.component == 7);
                    Check(name + ": no pin is on top of another one", positions.insert({pin.pos.x, pin.pos.y}).second);

                    // Inputs are on the left side, and this side turns clockwise
                    const GridPos inside = {pin.pos.x - 100, pin.pos.y + 50};
                    const int side = (rotation + (is_output ? 2 : 0)) % 4; // Left, top, right, bottom
                    const std::vector<bool> is_on_side = {inside.x == 0, inside.y == 0, inside.x == width, inside.y == (is_turned ? size.x : size.y)};
                    Check(name + ": the pin is on the right side", is_on_side[static_cast<std::size_t>(side)]);
                }
            }
        }
    }

    void Test_finding_pins() {
        Project project;
        Module& inner = Add_module(project, "Inner");
        const ComponentId second = Add_component(inner, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{1, 5}, "B");
        const ComponentId first = Add_component(inner, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{2, 1}, "A");
        const ComponentId also_second = Add_component(inner, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{1, 5}, "C");
        const ComponentId output = Add_component(inner, ComponentType::MODULE_OUTPUT, {}, dCircuit::PortSettings{4, 0}, "Out");
        Module& outer = Add_module(project, "Outer");
        const ComponentId instance = Add_component(outer, ComponentType::MODULE, {10, 10}, dCircuit::ModuleSettings{inner.id});
        const ComponentId lost = Add_component(outer, ComponentType::MODULE, {}, dCircuit::ModuleSettings{12345});

        const auto ports = circuit::Get_ports(inner, PinDirection::INPUT);
        Check("Sorted by order, and then by id", ports.size() == 3 && ports[0]->id == first && ports[1]->id == second && ports[2]->id == also_second);
        const auto pin = circuit::Find_pin(project, outer, Input_pin(instance, first));
        Check("The pin has the name and width of the port", pin.has_value() && pin->name == "A" && pin->bit_width == 2 && pin->pos == GridPos{10, 11});
        Check("The output is found", circuit::Find_pin(project, outer, Output_pin(instance, output)).has_value());
        Check("An output is not an input", !circuit::Find_pin(project, outer, Input_pin(instance, output)).has_value());
        Check("This component does not exist", !circuit::Find_pin(project, outer, Input_pin(999)).has_value());
        Check("A lost module has no pins", circuit::Get_pins(project, outer.components.at(lost)).empty());

        // Names of the bits
        Component merger;
        merger.type = ComponentType::MERGER;
        merger.settings = dCircuit::CableSettings{{4, 1, 3}};
        const std::vector<PinInfo> pins = circuit::Get_pins(project, merger);
        Check("The parts are called 0-3, 4 and 5-7", pins.size() == 4 && pins[0].name == "0-3" && pins[1].name == "4" && pins[2].name == "5-7" && pins[3].bit_width == 8);
    }



    // Every gate, with every number of inputs and several widths
    void Test_all_gates() {
        std::mt19937_64 random(1);
        const std::vector<ComponentType> gates = {ComponentType::AND, ComponentType::OR, ComponentType::XOR, ComponentType::NAND,
                                                  ComponentType::NOR, ComponentType::XNOR, ComponentType::NOT, ComponentType::BUFFER};
        for (const ComponentType type : gates) {
            const bool has_one_input = type == ComponentType::NOT || type == ComponentType::BUFFER;
            for (int input_count = has_one_input ? 1 : 2; input_count <= (has_one_input ? 1 : dCircuit::MAX_INPUT_COUNT); input_count++) {
                for (const int bit_width : {1, 5, 64}) {
                    Bench bench;
                    const ComponentId gate = bench.Add(type, dCircuit::GateSettings{bit_width, input_count});
                    std::vector<ComponentId> inputs;
                    for (int i = 0; i < input_count; i++) {
                        inputs.push_back(bench.Add_switch(bit_width));
                        bench.Connect(Output_pin(inputs.back()), Input_pin(gate, static_cast<std::uint32_t>(i)));
                    }
                    bench.Start();
                    std::uint64_t last_output = bench.Read(Output_pin(gate));
                    for (int step = 0; step < 20; step++) {
                        std::uint64_t all = ~std::uint64_t{0};
                        std::uint64_t any = 0;
                        std::uint64_t odd = 0;
                        for (const ComponentId input : inputs) {
                            const std::uint64_t value = (step == 0 ? ~std::uint64_t{0} : random()) & dSim::Get_bit_mask(bit_width);
                            bench.Set(input, value);
                            all &= value;
                            any |= value;
                            odd ^= value;
                        }
                        std::uint64_t expected = 0;
                        switch (type) {
                            case ComponentType::AND: expected = all; break;
                            case ComponentType::OR: case ComponentType::BUFFER: expected = any; break;
                            case ComponentType::XOR: expected = odd; break;
                            case ComponentType::NAND: expected = ~all; break;
                            case ComponentType::XNOR: expected = ~odd; break;
                            default: expected = ~any; break;
                        }
                        const std::string name = Get_name(type) + " with " + std::to_string(input_count) + " inputs and " + std::to_string(bit_width) + " bits";
                        Check_equal(name + ", before the tick", bench.Read(Output_pin(gate)), last_output);
                        bench.simulator.Run_ticks(1);
                        last_output = bench.Read(Output_pin(gate));
                        Check_equal(name, last_output, expected & dSim::Get_bit_mask(bit_width));
                    }
                }
            }
        }
    }

    // An input without a wire is 0
    void Test_unconnected_inputs() {
        const std::map<ComponentType, std::uint64_t> expected = {
            {ComponentType::AND, 0}, {ComponentType::OR, 0}, {ComponentType::XOR, 0}, {ComponentType::BUFFER, 0},
            {ComponentType::NAND, 0xF}, {ComponentType::NOR, 0xF}, {ComponentType::XNOR, 0xF}, {ComponentType::NOT, 0xF}
        };
        for (const auto& [type, value] : expected) {
            Bench bench;
            const bool has_one_input = type == ComponentType::NOT || type == ComponentType::BUFFER;
            const ComponentId gate = bench.Add(type, dCircuit::GateSettings{4, has_one_input ? 1 : 2});
            const ComponentId lamp = bench.Add(ComponentType::LAMP, dCircuit::InteractionSettings{4});
            bench.Connect(Output_pin(gate), Input_pin(lamp));
            bench.Start();
            bench.simulator.Run_ticks(3);
            Check_equal(Get_name(type), bench.Read(Input_pin(lamp)), value);
        }
    }

    void Test_sources() {
        for (const std::uint64_t half_period : {1, 2, 7, 100}) {
            Bench bench;
            const ComponentId clock = bench.Add(ComponentType::CLOCK, dCircuit::ClockSettings{half_period});
            const ComponentId constant = bench.Add(ComponentType::CONSTANT, dCircuit::ConstantSettings{64, 0xFEDCBA9876543210});
            bench.Start();
            for (std::uint64_t tick = 1; tick <= 300; tick++) {
                bench.simulator.Run_ticks(1);
                Check_equal("Clock with " + std::to_string(half_period) + " in tick " + std::to_string(tick), bench.Read(Output_pin(clock)), (tick / half_period) % 2);
                Check_equal("Constant", bench.Read(Output_pin(constant)), 0xFEDCBA9876543210);
            }
        }

        Bench bench;
        const ComponentId input = bench.Add_switch(4);
        const ComponentId gate = bench.Add(ComponentType::BUFFER, dCircuit::GateSettings{4, 1});
        bench.Connect(Output_pin(input), Input_pin(gate));
        bench.Start();
        bench.Set(input, 0xFF);
        Check_equal("A switch only has its own bits", bench.Read(Output_pin(input)), 0xF);
        Check_error("A gate is not a switch", "not a source", [&] { bench.Set(gate, 1); });
    }

    // A constant is normally on already in the settle phase. With "Start at 0" it turns on in tick 0 like a switch,
    // so the circuit sees an edge. The circuit is a pulse maker: XOR(input 2 ticks later, OR(input, input 1 tick later))
    void Test_constant_start() {
        for (const bool starts_at_zero : {false, true}) {
            const std::string mode = starts_at_zero ? "Start at 0: " : "Always on: ";
            Bench bench;
            const ComponentId constant = bench.Add(ComponentType::CONSTANT, dCircuit::ConstantSettings{1, 1, false, starts_at_zero});
            const ComponentId slow = bench.Add(ComponentType::BUFFER, dCircuit::GateSettings{1, 1, 2});
            const ComponentId fast = bench.Add(ComponentType::BUFFER, dCircuit::GateSettings{1, 1, 1});
            const ComponentId either = bench.Add(ComponentType::OR, dCircuit::GateSettings{1, 2});
            const ComponentId pulse = bench.Add(ComponentType::XOR, dCircuit::GateSettings{1, 2});
            bench.Connect(Output_pin(constant), Input_pin(slow));
            bench.Connect(Output_pin(constant), Input_pin(fast));
            bench.Connect(Output_pin(constant), Input_pin(either, 0));
            bench.Connect(Output_pin(fast), Input_pin(either, 1));
            bench.Connect(Output_pin(slow), Input_pin(pulse, 0));
            bench.Connect(Output_pin(either), Input_pin(pulse, 1));
            bench.Start();

            Check_equal(mode + "the constant has its value in tick 0", bench.Read(Output_pin(constant)), 1);
            Check_equal(mode + "the slow buffer in tick 0", bench.Read(Output_pin(slow)), starts_at_zero ? 0 : 1);
            std::string pulse_ticks;
            for (int tick = 1; tick <= 6; tick++) {
                bench.simulator.Run_ticks(1);
                if (bench.Read(Output_pin(pulse)) == 1) {
                    pulse_ticks += std::to_string(tick) + " ";
                }
            }
            Check_text(mode + "ticks with a pulse", pulse_ticks, starts_at_zero ? "2 " : "");
        }

        // Wide constants and the order of the nodes
        Bench bench;
        const ComponentId constant = bench.Add(ComponentType::CONSTANT, dCircuit::ConstantSettings{64, 0xFEDCBA9876543210, true, true});
        const ComponentId delay = bench.Add(ComponentType::BUFFER, dCircuit::GateSettings{64, 1, 3});
        bench.Connect(Output_pin(constant), Input_pin(delay));
        bench.Start();
        for (std::uint64_t tick = 1; tick <= 4; tick++) {
            bench.simulator.Run_ticks(1);
            Check_equal("A 3-tick buffer in tick " + std::to_string(tick), bench.Read(Output_pin(delay)), tick >= 3 ? 0xFEDCBA9876543210 : 0);
        }
    }

    // A cable node passes its signal on without any delay, to as many cables as wanted. The simulation does not see it.
    void Test_cable_node() {
        Bench bench;
        const ComponentId input = bench.Add_switch(8);
        const ComponentId first = bench.Add(ComponentType::CABLE_NODE, dCircuit::InteractionSettings{8});
        const ComponentId second = bench.Add(ComponentType::CABLE_NODE, dCircuit::InteractionSettings{8});
        const ComponentId splitter = bench.Add(ComponentType::SPLITTER, dCircuit::CableSettings{{4, 4}});
        const ComponentId display = bench.Add(ComponentType::NUMBER_DISPLAY, dCircuit::InteractionSettings{8});
        const ComponentId high = bench.Add(ComponentType::NUMBER_DISPLAY, dCircuit::InteractionSettings{4});
        bench.Connect(Output_pin(input), Input_pin(first));
        bench.Connect(Output_pin(first), Input_pin(second)); // Two nodes in a row
        bench.Connect(Output_pin(second), Input_pin(display));
        bench.Connect(Output_pin(first), Input_pin(splitter)); // And a second cable from the first node
        bench.Connect(Output_pin(splitter, 1), Input_pin(high));
        bench.Start();
        Check_equal("No nodes in the simulation, only the switch", bench.compiler.Get_circuit().nodes.size() - 1, 1); // Node 0 is always 0
        bench.Set(input, 0xA5);
        Check_equal("Through two nodes without a tick", bench.Read(Input_pin(display)), 0xA5);
        Check_equal("Also on the second cable", bench.Read(Input_pin(high)), 0xA);
        Check_equal("The value at the node itself", bench.Read(Output_pin(first)), 0xA5);

        Bench loop;
        const ComponentId lonely = loop.Add(ComponentType::CABLE_NODE, dCircuit::InteractionSettings{1});
        const ComponentId reader = loop.Add(ComponentType::BUFFER, dCircuit::GateSettings{1, 1});
        loop.Connect(Output_pin(lonely), Input_pin(lonely));
        loop.Connect(Output_pin(lonely), Input_pin(reader)); // Only a cable that somebody reads is followed
        Check("A node connected to itself is a loop", !loop.compiler.Compile(loop.project, "")
              && loop.compiler.Get_problems().front().message.contains("loop without any gate"));
    }

    // An Underground Cable: the signal goes from the entrance to every exit with the same name, without a wire
    void Test_underground() {
        const dCircuit::InteractionSettings width8{8};
        Bench bench;
        const ComponentId input = bench.Add_switch(8);
        const ComponentId entrance = Add_component(bench.main, ComponentType::UNDERGROUND_IN, {}, width8, "data");
        const ComponentId exit = Add_component(bench.main, ComponentType::UNDERGROUND_OUT, {}, width8, "data");
        const ComponentId second_exit = Add_component(bench.main, ComponentType::UNDERGROUND_OUT, {}, width8, "data");
        const ComponentId splitter = bench.Add(ComponentType::SPLITTER, dCircuit::CableSettings{{4, 4}});
        const ComponentId display = bench.Add(ComponentType::NUMBER_DISPLAY, width8);
        const ComponentId high = bench.Add(ComponentType::NUMBER_DISPLAY, dCircuit::InteractionSettings{4});
        bench.Connect(Output_pin(input), Input_pin(entrance));
        bench.Connect(Output_pin(exit), Input_pin(display));
        bench.Connect(Output_pin(second_exit), Input_pin(splitter));
        bench.Connect(Output_pin(splitter, 1), Input_pin(high));
        Check("No problems", circuit::Find_problems(bench.project, bench.main).empty());
        bench.Start();
        Check_equal("No nodes in the simulation, only the switch", bench.compiler.Get_circuit().nodes.size() - 1, 1);
        bench.Set(input, 0xA5);
        Check_equal("At the first exit without a tick", bench.Read(Input_pin(display)), 0xA5);
        Check_equal("At the second exit, through a splitter", bench.Read(Input_pin(high)), 0xA);
        Check_equal("The value at the exit itself", bench.Read(Output_pin(second_exit)), 0xA5);

        // Sizes and pins
        const std::vector<PinInfo> entrance_pins = circuit::Get_pins(bench.project, bench.main.components.at(entrance));
        const std::vector<PinInfo> exit_pins = circuit::Get_pins(bench.project, bench.main.components.at(exit));
        Check("The entrance has only an input", entrance_pins.size() == 1 && entrance_pins[0].ref.direction == PinDirection::INPUT && entrance_pins[0].bit_width == 8);
        Check("The exit has only an output", exit_pins.size() == 1 && exit_pins[0].ref.direction == PinDirection::OUTPUT);
        Check("Both are small", circuit::Get_size(bench.project, bench.main.components.at(entrance)) == GridPos{2, 2});

        // The exits take the width of their entrance
        std::get<dCircuit::InteractionSettings>(bench.main.components.at(entrance).settings).bit_width = 4;
        Check("Syncing changes the exits", circuit::Sync_underground_widths(bench.main));
        Check_equal("The exit has 4 bits now", std::get<dCircuit::InteractionSettings>(bench.main.components.at(second_exit).settings).bit_width, 4);
        Check("Nothing to do the second time", !circuit::Sync_underground_widths(bench.main));

        // Inside of a module, every copy has its own cable
        Project project;
        Module& inner = Add_module(project, "Inner");
        Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        const ComponentId port_in = Add_component(inner, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{8, 0}, "in");
        const ComponentId port_out = Add_component(inner, ComponentType::MODULE_OUTPUT, {}, dCircuit::PortSettings{8, 0}, "out");
        const ComponentId inner_entrance = Add_component(inner, ComponentType::UNDERGROUND_IN, {}, width8, "x");
        const ComponentId inner_exit = Add_component(inner, ComponentType::UNDERGROUND_OUT, {}, width8, "x");
        Add_wire(project, inner, Output_pin(port_in), Input_pin(inner_entrance));
        Add_wire(project, inner, Output_pin(inner_exit), Input_pin(port_out));
        std::vector<ComponentId> switches;
        std::vector<ComponentId> displays;
        for (int i = 0; i < 2; i++) {
            const ComponentId copy = Add_component(main, ComponentType::MODULE, {}, dCircuit::ModuleSettings{inner.id});
            switches.push_back(Add_component(main, ComponentType::SWITCH, {}, width8));
            displays.push_back(Add_component(main, ComponentType::NUMBER_DISPLAY, {}, width8));
            Add_wire(project, main, Output_pin(switches.back()), Input_pin(copy, port_in));
            Add_wire(project, main, Output_pin(copy, port_out), Input_pin(displays.back()));
        }
        sim::Compiler compiler;
        Check("The modules can run", compiler.Compile(project, ""));
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, switches[0]).value(), 12);
        simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, switches[1]).value(), 34);
        const auto read = [&](ComponentId display) {
            return compiler.Get_signal(sim::MAIN_INSTANCE, circuit::Find_pin(project, main, Input_pin(display)).value()).Read(simulator.Get_values().data());
        };
        Check("Each copy has its own value", read(displays[0]) == 12 && read(displays[1]) == 34);

        // Problems
        Bench broken;
        const auto add = [&broken](ComponentType type, int bit_width, const std::string& name) {
            return Add_component(broken.main, type, {}, dCircuit::InteractionSettings{bit_width}, name);
        };
        const ComponentId nameless = add(ComponentType::UNDERGROUND_IN, 1, "");
        const ComponentId twin = add(ComponentType::UNDERGROUND_IN, 1, "twin");
        const ComponentId other_twin = add(ComponentType::UNDERGROUND_IN, 1, "twin");
        const ComponentId lost = add(ComponentType::UNDERGROUND_OUT, 1, "nowhere");
        add(ComponentType::UNDERGROUND_IN, 4, "wide");
        const ComponentId narrow = add(ComponentType::UNDERGROUND_OUT, 1, "wide");
        const ComponentId lonely = add(ComponentType::UNDERGROUND_IN, 1, "lonely");
        const std::vector<dCircuit::Problem> problems = circuit::Find_problems(broken.project, broken.main);
        const auto has_problem = [&problems](ComponentId id, const std::string& text) {
            return std::any_of(problems.begin(), problems.end(), [&](const dCircuit::Problem& problem) {
                return problem.component == id && problem.level == dCircuit::ProblemLevel::CRITICAL && problem.message.contains(text);
            });
        };
        Check("An entrance needs a name", has_problem(nameless, "needs a name"));
        Check("A name only once", has_problem(twin, "2 Underground Entrances have the name \"twin\""));
        const auto twins = std::find_if(problems.begin(), problems.end(), [twin](const dCircuit::Problem& problem) { return problem.component == twin && problem.message.contains("twin"); });
        Check("Both twins are in one problem", twins != problems.end() && twins->more_components == std::vector<ComponentId>{other_twin});
        Check("An exit needs an entrance", has_problem(lost, "There is no Underground Entrance \"nowhere\""));
        Check("The same bit width", has_problem(narrow, "has 4 bit, but this exit has 1 bit"));
        Check("The compiler stops", !broken.compiler.Compile(broken.project, ""));
        const std::vector<dCircuit::Problem> hints = circuit::Find_hints(broken.project, broken.main);
        Check("A hint for an entrance without exits", std::any_of(hints.begin(), hints.end(), [lonely](const dCircuit::Problem& hint) {
            return hint.component == lonely && hint.message.contains("has no exit");
        }));

        // A cable into itself
        Bench loop;
        const ComponentId loop_entrance = Add_component(loop.main, ComponentType::UNDERGROUND_IN, {}, dCircuit::InteractionSettings{1}, "round");
        const ComponentId loop_exit = Add_component(loop.main, ComponentType::UNDERGROUND_OUT, {}, dCircuit::InteractionSettings{1}, "round");
        const ComponentId reader = loop.Add(ComponentType::BUFFER, dCircuit::GateSettings{1, 1});
        loop.Connect(Output_pin(loop_exit), Input_pin(loop_entrance));
        loop.Connect(Output_pin(loop_exit), Input_pin(reader));
        Check("An exit connected to its entrance is a loop", !loop.compiler.Compile(loop.project, "")
              && loop.compiler.Get_problems().front().message.contains("loop without any gate"));
    }

    // A disk: a request takes some ticks, then "done" is on for one tick. Writes end up in its file.
    struct DiskBench : Bench {
        ComponentId disk = 0, address = 0, data = 0, read = 0, write = 0;
        explicit DiskBench(const std::filesystem::path& file) {
            this->disk = this->Add(ComponentType::DISK, dCircuit::MemorySettings{4, 8, util::Path_to_text(file), 5, 2});
            this->address = this->Add_switch(4);
            this->data = this->Add_switch(8);
            this->read = this->Add_switch(1);
            this->write = this->Add_switch(1);
            const ComponentId inputs[] = {this->address, this->data, this->read, this->write};
            for (std::size_t pin = 0; pin < 4; pin++) {
                this->Connect(Output_pin(inputs[pin]), Input_pin(this->disk, pin));
            }
            for (std::size_t pin = 0; pin < 3; pin++) {
                this->Connect(Output_pin(this->disk, pin), Input_pin(this->Add(ComponentType::NULL_OUTPUT, dCircuit::InteractionSettings{pin == 0 ? 8 : 1})));
            }
        }
        std::string State() { // "data busy done"
            return std::format("{} {} {}", this->Read(Output_pin(this->disk, 0)), this->Read(Output_pin(this->disk, 1)), this->Read(Output_pin(this->disk, 2)));
        }
        std::string Trace(std::uint64_t ticks) {
            std::string text;
            for (std::uint64_t i = 0; i < ticks; i++) {
                this->simulator.Run_ticks(1);
                text += (i == 0 ? "" : ", ") + this->State();
            }
            return text;
        }
    };

    void Test_disk() {
        TemporaryFolder folder;
        const std::filesystem::path file = folder.path / "disks" / "a.bin";
        {
            DiskBench bench(file); // The file does not exist yet: it starts with 0
            bench.Start();
            Check_text("Idle", bench.State(), "0 0 0");
            bench.Set(bench.address, 3);
            bench.Set(bench.data, 0x42);
            bench.Set(bench.write, 1);
            Check_text("The first access is a seek, then done for 1 tick. Held on, it does not start again.",
                       bench.Trace(8), "0 1 0, 0 1 0, 0 1 0, 0 1 0, 0 0 1, 0 0 0, 0 0 0, 0 0 0");
            bench.Set(bench.write, 0);
            bench.Set(bench.read, 1);
            Check_text("The same address again is fast", bench.Trace(4), "0 1 0, 66 0 1, 66 0 0, 66 0 0");
            bench.Set(bench.read, 0);
            bench.Set(bench.address, 4);
            bench.simulator.Run_ticks(1);
            bench.Set(bench.read, 1);
            Check_text("The next address is fast", bench.Trace(3), "66 1 0, 0 0 1, 0 0 0");
            bench.Set(bench.read, 0);
            bench.Set(bench.address, 9);
            bench.simulator.Run_ticks(1);
            bench.Set(bench.read, 1);
            Check_text("Somewhere else is a seek", bench.Trace(5), "0 1 0, 0 1 0, 0 1 0, 0 1 0, 0 0 1");
            bench.Set(bench.read, 0);
            bench.Set(bench.address, 0);
            bench.simulator.Run_ticks(1);
            bench.Set(bench.read, 1);
            bench.simulator.Run_ticks(1);
            bench.Set(bench.read, 0);
            bench.Set(bench.write, 1);
            Check_text("While it is busy, nothing else starts", bench.Trace(6), "0 1 0, 0 1 0, 0 1 0, 0 0 1, 0 0 0, 0 0 0");

            Check("Saved", bench.simulator.Save_disks().empty());
            Check("Only up to the last word that is not 0", util::Try_read_file(file).value_or("") == std::string("\0\0\0\x42", 4));
            std::filesystem::remove(file);
            Check("Nothing new to save", bench.simulator.Save_disks().empty() && !std::filesystem::exists(file));
        }
        {
            DiskBench bench(file); // Writing the same value again is no change
            Write_file(file, std::string("\0\0\0\x42", 4));
            bench.Start();
            bench.Set(bench.address, 3);
            bench.Set(bench.read, 1);
            Check_text("The content of the file is there at the start", bench.Trace(5), "0 1 0, 0 1 0, 0 1 0, 0 1 0, 66 0 1");
            bench.Set(bench.read, 0);
            bench.Set(bench.data, 0x42);
            bench.simulator.Run_ticks(1);
            bench.Set(bench.write, 1);
            bench.simulator.Run_ticks(3);
            std::filesystem::remove(file);
            Check("The same value is no change", bench.simulator.Save_disks().empty() && !std::filesystem::exists(file));
        }

        DiskBench twice(file);
        twice.Add(ComponentType::DISK, dCircuit::MemorySettings{4, 8, util::Path_to_text(folder.path / "disks" / "." / "a.bin"), 5, 2});
        const bool twice_runs = twice.compiler.Compile(twice.project, "");
        Check("Two disks can not share a file", !twice_runs
              && std::ranges::any_of(twice.compiler.Get_problems(), [](const dCircuit::Problem& problem) { return problem.message.contains("same file"); }));

        DiskBench too_big(file);
        Write_file(file, std::string(17, 'x'));
        Check("A file that is too big", !too_big.compiler.Compile(too_big.project, ""));

        Component component;
        component.type = ComponentType::DISK;
        component.settings = dCircuit::MemorySettings{4, 8, "", 5, 2};
        Check("A disk needs a file", circuit::Check_settings(component).contains("needs a file"));
        component.settings = dCircuit::MemorySettings{4, 63, "a.bin", 5, 2};
        Check("Room for busy and done", circuit::Check_settings(component).contains("data bits"));
        component.settings = dCircuit::MemorySettings{4, 8, "a.bin", 5, 0};
        Check("An access takes time", circuit::Check_settings(component).contains("at least 1 tick"));

        // In a module: a test of the module writes, but never saves. And two copies of the module would share the file.
        Project project;
        Module& drive = Add_module(project, "Drive");
        const std::filesystem::path module_file = folder.path / "drive.bin";
        const ComponentId write = Add_component(drive, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{1, 0}, "write");
        const ComponentId data = Add_component(drive, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{8, 1}, "data");
        const ComponentId done = Add_component(drive, ComponentType::MODULE_OUTPUT, {}, dCircuit::PortSettings{1, 0}, "done");
        const ComponentId disk = Add_component(drive, ComponentType::DISK, {}, dCircuit::MemorySettings{4, 8, util::Path_to_text(module_file), 5, 2});
        Add_wire(project, drive, Output_pin(data), Input_pin(disk, 1));
        Add_wire(project, drive, Output_pin(write), Input_pin(disk, 3));
        Add_wire(project, drive, Output_pin(disk, 2), Input_pin(done));
        dCircuit::ModuleTest test{"Write", 1, {}};
        test.steps.push_back(dCircuit::TestStep{{{data, 0x42}, {write, 1}}, 0});
        test.steps.push_back(dCircuit::TestStep{{}, 3});
        test.steps.push_back(dCircuit::TestStep{{{data, 0x42}, {write, 1}, {done, 1}}, 0}); // It starts in tick 0 and takes 5 ticks
        drive.tests.push_back(test);
        const std::atomic<bool> should_stop = false;
        const std::vector<sim::ModuleTestResult> results = sim::Run_module_tests(project, "", {drive.id}, should_stop);
        Check("The module test passes" + (results.empty() || results[0].steps.empty() ? "" : ": " + results[0].steps.back().error),
              results.size() == 1 && results[0].Has_passed());
        Check("A module test never saves a disk", !std::filesystem::exists(module_file));

        Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        Add_component(main, ComponentType::MODULE, {}, dCircuit::ModuleSettings{drive.id});
        sim::Compiler once;
        Check("One copy can run", once.Compile(project, ""));
        Add_component(main, ComponentType::MODULE, {0, 20}, dCircuit::ModuleSettings{drive.id});
        sim::Compiler twice_placed;
        Check("Two copies share the file", !twice_placed.Compile(project, "") && std::ranges::any_of(twice_placed.Get_problems(), [](const dCircuit::Problem& problem) {
            return problem.message.contains("another copy of the module") && problem.fix == dCircuit::QuickFix::NONE;
        }));
    }

    // Splitting a cable and merging it again gives the same value, and takes no time
    void Test_split_and_merge() {
        std::mt19937_64 random(1);
        for (int round = 0; round < 200; round++) {
            std::vector<int> widths;
            int total_width = 0;
            while (widths.empty() || (random() % 4 != 0 && total_width < 64)) {
                widths.push_back(1 + static_cast<int>(random() % static_cast<std::uint64_t>(std::min(64 - total_width, 20))));
                total_width += widths.back();
            }
            Bench bench;
            const ComponentId input = bench.Add_switch(total_width);
            const ComponentId splitter = bench.Add(ComponentType::SPLITTER, dCircuit::CableSettings{widths});
            const ComponentId merger = bench.Add(ComponentType::MERGER, dCircuit::CableSettings{widths});
            bench.Connect(Output_pin(input), Input_pin(splitter));
            for (std::uint32_t i = 0; i < widths.size(); i++) {
                bench.Connect(Output_pin(splitter, i), Input_pin(merger, i));
            }
            bench.Start();
            const std::uint64_t value = random() & dSim::Get_bit_mask(total_width);
            bench.Set(input, value);
            int first_bit = 0;
            for (std::uint32_t i = 0; i < widths.size(); i++) {
                Check_equal("Part " + std::to_string(i), bench.Read(Output_pin(splitter, i)), (value >> first_bit) & dSim::Get_bit_mask(widths[i]));
                first_bit += widths[i];
            }
            Check_equal("The merged cable", bench.Read(Output_pin(merger)), value);
        }
    }

    // Two NOR gates, like a user would build it
    void Test_latch() {
        Bench bench;
        const ComponentId set = bench.Add_switch(1);
        const ComponentId reset = bench.Add_switch(1);
        const ComponentId q = bench.Add(ComponentType::NOR, dCircuit::GateSettings{1, 2});
        const ComponentId not_q = bench.Add(ComponentType::NOR, dCircuit::GateSettings{1, 2});
        bench.Connect(Output_pin(reset), Input_pin(q, 0));
        bench.Connect(Output_pin(not_q), Input_pin(q, 1));
        bench.Connect(Output_pin(set), Input_pin(not_q, 0));
        bench.Connect(Output_pin(q), Input_pin(not_q, 1));
        const auto read_both = [&] { return bench.Read(Output_pin(q)) * 10 + bench.Read(Output_pin(not_q)); };

        bench.Start();
        const std::uint64_t start = read_both();
        Check("It settles at the start", start == 10 || start == 1);
        bench.simulator.Run_ticks(50);
        Check_equal("It does not blink", read_both(), start);
        bench.Start();
        Check_equal("It always starts in the same way", read_both(), start);

        const auto press = [&](ComponentId input) {
            bench.Set(input, 1);
            bench.simulator.Run_ticks(2);
            bench.Set(input, 0);
            bench.simulator.Run_ticks(20);
        };
        for (int i = 0; i < 3; i++) {
            press(set);
            Check_equal("After Set", read_both(), 10);
            press(set);
            Check_equal("After Set again", read_both(), 10);
            press(reset);
            Check_equal("After Reset", read_both(), 1);
        }

        // Forbidden: both at once. The one that stays on longer wins, and if both are released in the same tick, it blinks.
        bench.Set(set, 1);
        bench.Set(reset, 1);
        bench.simulator.Run_ticks(5);
        Check_equal("Both are forced off", read_both(), 0);
        bench.Set(reset, 0);
        bench.simulator.Run_ticks(1);
        bench.Set(set, 0);
        bench.simulator.Run_ticks(10);
        Check_equal("Set was released later", read_both(), 10);
        bench.Set(set, 1);
        bench.Set(reset, 1);
        bench.simulator.Run_ticks(5);
        bench.Set(set, 0);
        bench.Set(reset, 0);
        for (int i = 0; i < 10; i++) {
            bench.simulator.Run_ticks(1);
            Check_equal("Both blink together", read_both(), i % 2 == 0 ? 11 : 0);
        }
        press(reset);
        Check_equal("Reset repairs it", read_both(), 1);
    }



    void Test_problems() {
        using enum dCircuit::ProblemLevel;
        Project project;
        Module& inner = Add_module(project, "Inner");
        Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        const auto find = [&](const std::string& text) {
            const std::vector<dCircuit::Problem> problems = circuit::Find_problems(project, main);
            const auto found = std::find_if(problems.begin(), problems.end(), [&text](const auto& problem) { return problem.message.contains(text); });
            Check("There is a problem with \"" + text + "\"", found != problems.end());
            Check("It knows its module", found->module_id == main.id);
            return *found;
        };
        Check("An empty module has no problem", circuit::Find_problems(project, main).empty());

        const ComponentId lost = Add_component(main, ComponentType::MODULE, {}, dCircuit::ModuleSettings{12345});
        Check("The lost module is critical", find("does not exist anymore").level == CRITICAL && find("does not exist anymore").component == lost);
        main.components.erase(lost);

        const ComponentId source = Add_component(main, ComponentType::SWITCH, {}, dCircuit::InteractionSettings{1});
        const ComponentId ram = Add_component(main, ComponentType::RAM, {}, dCircuit::MemorySettings{1, 8, ""});
        const dCircuit::WireId wire = Add_wire(project, main, Output_pin(source), Input_pin(ram, 0));
        Check("The name of the pin is in the warning", find("\"data in\" is not connected").level == WARNING && find("\"write\"").component == ram);
        main.wires[500] = dCircuit::Wire{500, Output_pin(source), Input_pin(ram, 0), {}, "", dCircuit::CableColor::NONE};
        Check("The second wire is the problem", find("already connected").wire == std::max<dCircuit::WireId>(wire, 500));
        main.wires.at(500).to = Input_pin(999);
        Check("The wire ends nowhere", find("pin that does not exist").wire == 500 && find("pin that does not exist").level == CRITICAL);
        main.wires.erase(500);
        std::get<dCircuit::MemorySettings>(main.components.at(ram).settings).address_bits = 99;
        Check("The wire knows that the component is the problem", find("component with invalid settings").wire == wire);

        // Sorted by id, so the list does not jump around
        Project many;
        Module& many_gates = Add_module(many, "Many");
        for (int i = 0; i < 50; i++) {
            Add_component(many_gates, ComponentType::NOT, {}, dCircuit::GateSettings{1, 1});
        }
        const std::vector<dCircuit::Problem> problems = circuit::Find_problems(many, many_gates);
        Check_equal("Number of warnings", problems.size(), 50);
        Check("They are sorted", std::is_sorted(problems.begin(), problems.end(), [](const auto& left, const auto& right) { return left.component < right.component; }));

        Check_error("Add_wire checks the wire", "does not exist", [&] { Add_wire(project, inner, Output_pin(1), Input_pin(2)); });
    }

    void Test_comment_size() {
        const auto get_size = [](const std::string& text) {
            dCircuit::Component comment;
            comment.type = ComponentType::COMMENT;
            comment.settings = dCircuit::CommentSettings{};
            comment.label = text;
            return circuit::Get_size(Project{}, comment);
        };
        Check("No text", circuit::Split_lines("") == std::vector<std::string>{""});
        Check("Many lines", circuit::Split_lines("a\n\nb c\n") == std::vector<std::string>{"a", "", "b c", ""});
        Check("An empty one can still be seen", get_size("").x >= 4 && get_size("").y >= 2);
        Check("More lines are higher", get_size("a\nb").y > get_size("a").y && get_size("a\nb\n").y > get_size("a\nb").y);
        Check("The longest line counts", get_size("Short\nThis one is longer\nShort").x == get_size("This one is longer").x);
        Check("Longer is wider", get_size("This one is longer").x > get_size("This one").x);
        Check("Wide letters", get_size("WWWWWWWWWW").x > get_size("iiiiiiiiii").x);
        Check("One letter with many bytes is one letter", get_size("\u00e4\u00e4\u00e4\u00e4\u00e4\u00e4").x < get_size("aaaaaaaaaaaa").x);
        Check_equal("A very long one", static_cast<std::uint64_t>(get_size(std::string(1000, '\n')).y), 1502);
    }

    void Test_hints() {
        using enum dCircuit::ProblemLevel;
        Project project;
        Module& inner = Add_module(project, "Inner");
        Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        const auto count = [&](const Module& module, const std::string& text) {
            const std::vector<dCircuit::Problem> hints = circuit::Find_hints(project, module);
            return static_cast<std::uint64_t>(std::count_if(hints.begin(), hints.end(), [&text](const auto& hint) { return hint.message.contains(text); }));
        };
        const auto find = [&](const Module& module, const std::string& text) {
            Check_equal("Number of \"" + text + "\"", count(module, text), 1);
            const std::vector<dCircuit::Problem> hints = circuit::Find_hints(project, module);
            return *std::find_if(hints.begin(), hints.end(), [&text](const auto& hint) { return hint.message.contains(text); });
        };

        // Outputs
        const ComponentId source = Add_component(main, ComponentType::SWITCH, {0, 0}, dCircuit::InteractionSettings{1});
        const ComponentId lamp = Add_component(main, ComponentType::LAMP, {20, 0}, dCircuit::InteractionSettings{1});
        Check("The switch does nothing", find(main, "The output is not used").component == source && find(main, "The output is not used").level == INFO);
        const dCircuit::WireId wire = Add_wire(project, main, Output_pin(source), Input_pin(lamp));
        Check("Now everything is okay", circuit::Find_hints(project, main).empty());
        main.wires.erase(wire);
        const ComponentId null_output = Add_component(main, ComponentType::NULL_OUTPUT, {20, 10}, dCircuit::InteractionSettings{1});
        const dCircuit::WireId null_wire = Add_wire(project, main, Output_pin(source), Input_pin(null_output));
        Check("A null output also uses it, and it has no hint of its own", circuit::Find_hints(project, main).empty());
        main.wires.erase(null_wire);
        main.components.erase(null_output);
        Add_component(main, ComponentType::GROUP, {-5, -5}, dCircuit::GroupSettings{100, 100, dCircuit::CableColor::RED});
        Add_component(main, ComponentType::COMMENT, {0, 0}, dCircuit::CommentSettings{}, "A note");
        Add_component(main, ComponentType::COMMENT, {0, 0}, dCircuit::CommentSettings{}, "A note");
        Check_equal("Groups and comments are no components on top of others", circuit::Find_hints(project, main).size(), 1);

        const ComponentId splitter = Add_component(main, ComponentType::SPLITTER, {0, 20}, dCircuit::CableSettings{{1, 1, 1}});
        Check("All outputs of the splitter", find(main, "None of the outputs is used").component == splitter);
        const ComponentId other_lamp = Add_component(main, ComponentType::LAMP, {20, 20}, dCircuit::InteractionSettings{1});
        Add_wire(project, main, Output_pin(splitter, 1), Input_pin(other_lamp));
        Check_equal("One used output is enough", count(main, "None of the outputs"), 0);

        // Module pins
        const ComponentId input = Add_component(inner, ComponentType::MODULE_INPUT, {0, 0}, dCircuit::PortSettings{1, 0}, "A");
        Check("The input does nothing", find(inner, "The module input \"A\" does nothing").component == input);
        const ComponentId second = Add_component(inner, ComponentType::MODULE_INPUT, {0, 10}, dCircuit::PortSettings{1, 1}, "A");
        Add_component(inner, ComponentType::MODULE_OUTPUT, {20, 0}, dCircuit::PortSettings{1, 0}, "A");
        const dCircuit::Problem same = find(inner, "the same name");
        Check_text("An output with this name is okay", same.message, "2 inputs have the same name \"A\"");
        Check("Both are in it", same.level == WARNING && same.component == input && same.more_components == std::vector{second});
        inner.components.at(input).label = "";
        Check_text("Message", find(inner, "no name").message, "A module pin has no name");
        inner.components.at(second).label = "  ";
        const dCircuit::Problem nameless = find(inner, "no name");
        Check("Two in one line, and they do not have the same name", nameless.message == "2 module pins have no name" && nameless.level == INFO
            && nameless.more_components.size() == 1 && count(inner, "same name") == 0);
        Add_component(main, ComponentType::MODULE_INPUT, {60, 0}, dCircuit::PortSettings{1, 0}, "");
        Check_equal("In the main module, the pin itself is the problem", count(main, "no name"), 0);

        // Memory
        const ComponentId rom = Add_component(main, ComponentType::ROM, {60, 20}, dCircuit::MemorySettings{4, 8, ""});
        Add_component(main, ComponentType::RAM, {60, 40}, dCircuit::MemorySettings{4, 8, ""});
        Check("Only the ROM needs a file", find(main, "no file").component == rom && find(main, "no file").level == WARNING);
    }

    // Compares the fast search with the simplest possible one
    void Test_piles() {
        Project project;
        Module& module = Add_module(project, "Main");
        project.main_module = module.id;
        const auto find_piles = [&project](const Module& searched) {
            std::set<std::set<ComponentId>> piles;
            for (const dCircuit::Problem& hint : circuit::Find_hints(project, searched)) {
                if (hint.message.contains("on top of each other")) {
                    std::set<ComponentId> pile(hint.more_components.begin(), hint.more_components.end());
                    pile.insert(hint.component);
                    Check_text("Message", hint.message, std::to_string(pile.size()) + " components are on top of each other");
                    piles.insert(pile);
                }
            }
            return piles;
        };
        const auto add = [&module](int x, int y) { return Add_component(module, ComponentType::LAMP, {x, y}, dCircuit::InteractionSettings{1}); }; // 4 x 2
        for (int i = 0; i < 10; i++) {
            add(0, 0);
        }
        Check("10 at the same place are only one line", find_piles(module).size() == 1 && find_piles(module).begin()->size() == 10);
        module.components.clear();
        add(0, 0);
        add(4, 0);
        add(0, 2);
        Check("Touching is okay", find_piles(module).empty());
        add(3, 1);
        Check("The last one connects all of them", find_piles(module).size() == 1 && find_piles(module).begin()->size() == 4);

        std::mt19937 random(1);
        for (int round = 0; round < 200; round++) {
            Module& other = Add_module(project, "Random");
            const auto random_int = [&random](int min, int max) { return min + static_cast<int>(random() % static_cast<unsigned int>(max - min + 1)); };
            for (int i = 0; i < 25; i++) {
                const bool is_big = random_int(0, 5) == 0;
                const ComponentId id = Add_component(other, ComponentType::AND, {random_int(-50, 50), random_int(-50, 50)}, dCircuit::GateSettings{1, is_big ? 40 : 2});
                other.components.at(id).rotation = static_cast<dCircuit::Rotation>(random_int(0, 3));
            }
            const std::vector<dEditor::ComponentShape> shapes = editor::Build_geometry(project, other).components;
            std::map<ComponentId, std::set<ComponentId>> piles;
            for (const dEditor::ComponentShape& shape : shapes) {
                piles[shape.id] = {shape.id};
            }
            for (const dEditor::ComponentShape& a : shapes) {
                for (const dEditor::ComponentShape& b : shapes) {
                    if (a.min.x < b.max.x && b.min.x < a.max.x && a.min.y < b.max.y && b.min.y < a.max.y) {
                        std::set<ComponentId> both = piles[a.id];
                        both.insert(piles[b.id].begin(), piles[b.id].end());
                        for (const ComponentId id : both) {
                            piles[id] = both;
                        }
                    }
                }
            }
            std::set<std::set<ComponentId>> expected;
            for (const auto& [id, pile] : piles) {
                if (pile.size() > 1) {
                    expected.insert(pile);
                }
            }
            Check("Round " + std::to_string(round), find_piles(other) == expected);
        }
    }

    // A -> B -> D and A -> C -> D
    void Test_nested_modules() {
        Project project;
        const auto add = [&project](const std::string& name) { return Add_module(project, name).id; };
        const dCircuit::ModuleId a = add("A");
        const dCircuit::ModuleId b = add("B");
        const dCircuit::ModuleId c = add("C");
        const dCircuit::ModuleId d = add("D");
        const dCircuit::ModuleId unused = add("Unused");
        const auto place = [&project](dCircuit::ModuleId outer, dCircuit::ModuleId inner) {
            return Add_component(project.modules.at(outer), ComponentType::MODULE, {}, dCircuit::ModuleSettings{inner});
        };
        place(a, b);
        place(a, c);
        place(b, d);
        place(c, d);
        place(c, d);

        Check("A contains D", circuit::Contains_module(project, a, d));
        Check("D does not contain A", !circuit::Contains_module(project, d, a));
        Check("A contains A", circuit::Contains_module(project, a, a));
        std::vector<dCircuit::ModuleId> expected = {a, b, c, d};
        std::sort(expected.begin(), expected.end());
        Check("Every module is there once", circuit::Get_used_modules(project, a) == expected);
        Check("Only D needs nothing else", circuit::Get_used_modules(project, d) == std::vector{d});

        const std::vector<circuit::ModuleUser> users = circuit::Find_users(project, d);
        Check("B and C use D", users.size() == 2 && users[0].module_id == b && users[0].instance_count == 1 && users[1].module_id == c && users[1].instance_count == 2);
        Check("Nobody uses this one", circuit::Find_users(project, unused).empty());

        // For the Module Uses panel
        project.main_module = a;
        Check_equal("Copies of D in the circuit: once in B, twice in C", circuit::Count_copies(project, d), 3);
        Check_equal("The main module is there once", circuit::Count_copies(project, a), 1);
        Check_equal("Not in the circuit", circuit::Count_copies(project, unused), 0);
        const std::vector<circuit::ModuleUse> uses = circuit::Find_uses(project, d);
        Check_equal("Every instance of D", uses.size(), 3);
        Check("Sorted by module, then by number", uses.size() == 3 && uses[0].module_id == b && uses[1].module_id == c && uses[2].module_id == c);
        Check("Titles like on the canvas", uses.size() == 3 && uses[0].title == "D" && uses[1].title == "D #1" && uses[2].title == "D #2");
        Check("Copies of the place", std::all_of(uses.begin(), uses.end(), [](const circuit::ModuleUse& use) { return use.copies == 1; }));
        std::vector<dCircuit::ModuleId> users_of_d = {a, b, c};
        Check("Everything that contains D", circuit::Find_all_users(project, d) == users_of_d);
        Check("Nothing contains A", circuit::Find_all_users(project, a).empty() && circuit::Find_uses(project, a).empty());
        project.main_module = 0;

        const ComponentId lost = place(a, 12345);
        Check_text("Title of a lost module", circuit::Get_instance_title(project, project.modules.at(a).components.at(lost), 0), "Missing module");

        // Recursion over several modules
        place(d, a);
        Check("D contains itself now", circuit::Contains_module(project, d, d) && circuit::Contains_module(project, d, b));
        project.main_module = unused;
        Check_equal("A loop does not hang, and is not in the circuit", circuit::Count_copies(project, d), 0);
        users_of_d = {a, b, c};
        Check("Users in a loop, without D itself", circuit::Find_all_users(project, d) == users_of_d);
        project.main_module = a;
        sim::Compiler compiler;
        Check("This can not run", !compiler.Compile(project, ""));
    }

    void Test_compiler() {
        sim::Compiler compiler;
        Project project;
        Check("A project without a main module can not run", !compiler.Compile(project, "") && compiler.Get_problems().size() == 1);

        Module& inner = Add_module(project, "Inner");
        for (int i = 0; i < 100; i++) {
            Add_component(inner, ComponentType::NOT, {}, dCircuit::GateSettings{1, 1});
        }
        const ComponentId rom = Add_component(inner, ComponentType::ROM, {}, dCircuit::MemorySettings{4, 4, "missing.bin"});
        Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        for (int i = 0; i < 300; i++) {
            Add_component(main, ComponentType::MODULE, {}, dCircuit::ModuleSettings{inner.id});
        }
        Check("The file is missing", !compiler.Compile(project, ""));
        const auto& problems = compiler.Get_problems();
        Check("It is only in the list once", std::count_if(problems.begin(), problems.end(), [](const auto& problem) { return problem.level == dCircuit::ProblemLevel::CRITICAL; }) == 1);
        project.modules.at(inner.id).components.erase(rom);

        // The progress only goes up, and the compiler can be stopped there
        double last_progress = 0.0;
        int report_count = 0;
        compiler.Set_progress_function([&](double progress) {
            Check("The progress goes up", progress >= last_progress && progress <= 1.0);
            last_progress = progress;
            report_count++;
        });
        Check("The same compiler works again", compiler.Compile(project, ""));
        Check_equal("Nodes", compiler.Get_circuit().nodes.size(), 1 + 300 * 100);
        Check("There were some reports", report_count > 5);
        Check("This component does not exist", !compiler.Get_node(sim::MAIN_INSTANCE, 99999).has_value());
        compiler.Set_progress_function([](double) { throw std::runtime_error("stop"); });
        Check_error("Stopping", "stop", [&] { compiler.Compile(project, ""); });
    }
}


std::vector<Test> Get_component_tests() {
    return {
        {"Settings of all components", Test_settings},
        {"Pins of all components", Test_all_pins},
        {"Finding pins", Test_finding_pins},
        {"All gates with all sizes", Test_all_gates},
        {"Inputs without a wire", Test_unconnected_inputs},
        {"Clocks, constants and switches", Test_sources},
        {"Constants that start at 0", Test_constant_start},
        {"Cable nodes", Test_cable_node},
        {"Underground Cables", Test_underground},
        {"Disk: timing, saving and loading", Test_disk},
        {"Splitting and merging cables", Test_split_and_merge},
        {"SR latch out of components", Test_latch},
        {"List of problems", Test_problems},
        {"Components: size of a comment", Test_comment_size},
        {"Tips for the user", Test_hints},
        {"Components on top of each other", Test_piles},
        {"Modules inside of modules", Test_nested_modules},
        {"Compiler", Test_compiler}
    };
}
