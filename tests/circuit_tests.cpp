#include "test_tools.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <set>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/project_file.hpp"
#include "../circuit/validation.hpp"
#include "../editor/module_extraction.hpp"
#include "../circuit/wire_path.hpp"
#include "../simulation/compiler.hpp"
#include "../simulation/event_simulator.hpp"
#include "../simulation/memory_file.hpp"
#include "../test_circuits/counter_project.hpp"

// Tests for circuit/ and for the compiler

using circuit::Add_component;
using circuit::Add_module;
using circuit::Add_wire;
using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::Component;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GateSettings;
using dCircuit::GridPos;
using dCircuit::InteractionSettings;
using dCircuit::Module;
using dCircuit::ModuleSettings;
using dCircuit::PinInfo;
using dCircuit::PortSettings;
using dCircuit::Project;

namespace {

    // An empty folder which is deleted at the end of the test
    struct TemporaryFolder {
        std::filesystem::path path = std::filesystem::temp_directory_path() / ("logic_gate_simulator_test_" + std::to_string(std::random_device{}()));
        TemporaryFolder() { std::filesystem::create_directories(this->path); }
        ~TemporaryFolder() {
            std::error_code ignored;
            std::filesystem::remove_all(this->path, ignored);
        }
        TemporaryFolder(const TemporaryFolder&) = delete;
        TemporaryFolder& operator=(const TemporaryFolder&) = delete;
    };

    void Write_file(const std::filesystem::path& path, const std::string& text) {
        std::ofstream(path, std::ios::binary) << text;
    }

    Module& Add_main(Project& project) {
        Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        return main;
    }

    // Returns the error message, or an empty string if there was no error
    std::string Get_error(const std::function<void()>& function) {
        try {
            function();
        } catch (const std::exception& e) {
            return e.what();
        }
        return "";
    }

    bool Has_problem(const std::vector<dCircuit::Problem>& problems, dCircuit::ProblemLevel level, const std::string& text) {
        return std::any_of(problems.begin(), problems.end(), [&](const dCircuit::Problem& problem) {
            return problem.level == level && problem.message.contains(text);
        });
    }

    void Compile_or_throw(sim::Compiler& compiler, const Project& project, const std::filesystem::path& folder = "") {
        if (!compiler.Compile(project, folder)) {
            std::string message = "Failed to compile:";
            for (const dCircuit::Problem& problem : compiler.Get_problems()) {
                message += " " + problem.message + ".";
            }
            throw std::runtime_error(message);
        }
    }



    void Test_pins() {
        Project project;
        Module& main = Add_main(project);
        const auto check_positions = [&](ComponentId id, const std::vector<GridPos>& expected) {
            const std::vector<PinInfo> pins = circuit::Get_pins(project, main.components.at(id));
            Check_equal("Number of pins", pins.size(), expected.size());
            for (std::size_t i = 0; i < pins.size(); i++) {
                Check("Pin " + std::to_string(i) + " is at " + std::to_string(expected[i].x) + ", " + std::to_string(expected[i].y), pins[i].pos == expected[i]);
            }
        };

        // These positions have to fit to the sprites
        check_positions(Add_component(main, ComponentType::NOT, {0, 0}, GateSettings{1, 1}), {{0, 2}, {4, 2}});
        check_positions(Add_component(main, ComponentType::AND, {0, 0}, GateSettings{1, 3}), {{0, 1}, {0, 2}, {0, 3}, {4, 2}});
        check_positions(Add_component(main, ComponentType::AND, {0, 0}, GateSettings{1, 4}), {{0, 0}, {0, 1}, {0, 3}, {0, 4}, {4, 2}});
        const ComponentId gate = Add_component(main, ComponentType::AND, {10, 20}, GateSettings{1, 2});
        check_positions(gate, {{10, 21}, {10, 23}, {14, 22}});
        main.components.at(gate).rotation = dCircuit::Rotation::down; // The inputs are now at the top
        check_positions(gate, {{13, 20}, {11, 20}, {12, 24}});
        main.components.at(gate).rotation = dCircuit::Rotation::left;
        check_positions(gate, {{14, 23}, {14, 21}, {10, 22}});
        main.components.at(gate).rotation = dCircuit::Rotation::up;
        check_positions(gate, {{11, 24}, {13, 24}, {12, 20}});

        const ComponentId splitter = Add_component(main, ComponentType::SPLITTER, {0, 0}, dCircuit::CableSettings{{1, 4, 3}});
        const std::vector<PinInfo> pins = circuit::Get_pins(project, main.components.at(splitter));
        Check_equal("Width of the splitter input", static_cast<std::uint64_t>(pins[0].bit_width), 8);
        Check("The second part is called 1-4", pins[2].name == "1-4" && pins[2].bit_width == 4);
    }

    void Test_validation() {
        using enum dCircuit::ProblemLevel;
        Project project;
        Module& inner = Add_module(project, "Inner");
        const ComponentId inner_input = Add_component(inner, ComponentType::MODULE_INPUT, {}, PortSettings{1, 0}, "A");
        Module& main = Add_main(project);
        const ComponentId small = Add_component(main, ComponentType::SWITCH, {}, InteractionSettings{1});
        const ComponentId big = Add_component(main, ComponentType::SWITCH, {}, InteractionSettings{8});
        const ComponentId gate = Add_component(main, ComponentType::AND, {}, GateSettings{1, 2});
        const ComponentId instance = Add_component(main, ComponentType::MODULE, {}, ModuleSettings{inner.id});

        // Wires which are not allowed
        Check("Different widths are not allowed", !circuit::Check_wire(project, main, Output_pin(big), Input_pin(gate, 0)).empty());
        Check("The pin has to exist", !circuit::Check_wire(project, main, Output_pin(small), Input_pin(gate, 2)).empty());
        Check("Input to input is not allowed", !circuit::Check_wire(project, main, Input_pin(gate, 0), Input_pin(gate, 1)).empty());
        Add_wire(project, main, Output_pin(small), Input_pin(gate, 0));
        Check("Two wires to one input are not allowed", !Get_error([&] { Add_wire(project, main, Output_pin(small), Input_pin(gate, 0)); }).empty());
        Add_wire(project, main, Output_pin(small), Input_pin(instance, inner_input));
        std::vector<dCircuit::Problem> problems = circuit::Find_problems(project, main);
        Check("There is only the warning about the second input", problems.size() == 1 && Has_problem(problems, WARNING, "not connected"));

        // A wire breaks, because a pin of the module gets wider
        std::get<PortSettings>(inner.components.at(inner_input).settings).bit_width = 4;
        Check("The broken wire is found", Has_problem(circuit::Find_problems(project, main), CRITICAL, "4 bit"));
        std::get<PortSettings>(inner.components.at(inner_input).settings).bit_width = 1;

        // Not allowed in the main module, and not for a button
        const ComponentId main_pin = Add_component(main, ComponentType::MODULE_INPUT, {}, PortSettings{1, 0}, "B");
        Check("The main module has no pins", Has_problem(circuit::Find_problems(project, main), CRITICAL, "outside of the main module"));
        circuit::Remove_component(main, main_pin);
        const ComponentId button = Add_component(main, ComponentType::BUTTON, {}, InteractionSettings{2});
        Check("A button has 1 bit", Has_problem(circuit::Find_problems(project, main), CRITICAL, "1 bit"));
        circuit::Remove_component(main, button);

        // Invalid settings
        std::get<GateSettings>(main.components.at(gate).settings).bit_width = 65;
        Check("65 bits are too many", Has_problem(circuit::Find_problems(project, main), CRITICAL, "between 1 and 64"));
        std::get<GateSettings>(main.components.at(gate).settings).bit_width = 1;

        // A module inside of itself
        const ComponentId recursive = Add_component(inner, ComponentType::MODULE, {}, ModuleSettings{main.id});
        Check("Inner contains Main", circuit::Contains_module(project, inner.id, main.id));
        Check("The recursion is found", Has_problem(circuit::Find_problems(project, main), CRITICAL, "contain itself"));
        sim::Compiler compiler;
        Check("This does not compile", !compiler.Compile(project, ""));
        circuit::Remove_component(inner, recursive);
        Check("Now it compiles", compiler.Compile(project, ""));

        // Removing a component also removes its wires
        circuit::Remove_component(main, small);
        Check_equal("Number of wires", main.wires.size(), 0);
    }

    void Test_project_files() {
        const TemporaryFolder folder;
        Project project = circuits::Create_counter_project().project;
        Module& extra = Add_module(project, "ALU: 1/2 \"test\" \xC3\xA4"); // Not possible as a file name
        Module& lower_case = Add_module(project, "main"); // The same file as "Main" on Windows
        lower_case.name = "main";

        // One component of every type
        for (int i = 0; i < static_cast<int>(ComponentType::COUNT); i++) {
            const ComponentType type = static_cast<ComponentType>(i);
            const ComponentId id = Add_component(extra, type, {-i, i}, circuit::Get_default_settings(type), "Label " + std::to_string(i));
            extra.components.at(id).rotation = static_cast<dCircuit::Rotation>(i % 4);
        }
        Add_component(extra, ComponentType::CONSTANT, {}, dCircuit::ConstantSettings{64, ~std::uint64_t{0}});

        extra.wires[1000] = dCircuit::Wire{1000, Output_pin(1), Input_pin(2), {{1, 2}}, "Addr\xC3\xA4ss \"bus\"", dCircuit::CableColor::DARK_RED};
        extra.next_id = 1001;

        circuit::Save_project(project, folder.path);
        Check("The loaded project is the same", circuit::Load_project(folder.path) == project);
        circuit::Save_project(project, folder.path); // Over the old files
        Check("The loaded project is still the same", circuit::Load_project(folder.path) == project);

        // Rename one module and delete another one. Files from somewhere else stay there.
        const std::filesystem::path modules = folder.path / "modules";
        Write_file(modules / "Not from us.json", "{}");
        for (auto& [id, module] : project.modules) {
            if (module.name == "Counter Bit") {
                module.name = "Single Bit";
            }
        }
        project.modules.erase(extra.id);
        circuit::Save_project(project, folder.path);
        Check("The renamed project is the same", circuit::Load_project(folder.path) == project);
        Check("The old file is gone", !std::filesystem::exists(modules / "Counter Bit.json"));
        Check("The new file exists", std::filesystem::exists(modules / "Single Bit.json"));
        Check("The unknown file still exists", std::filesystem::exists(modules / "Not from us.json"));

        // Broken files give a useful message
        Write_file(modules / "Half Adder.json", "{ broken");
        Check("The message contains the file name", Get_error([&] { circuit::Load_project(folder.path); }).contains("Half Adder.json"));
        Check("A missing project is an error", !Get_error([&] { circuit::Load_project(folder.path / "nothing"); }).empty());
        Write_file(folder.path / "project.json", R"({"format_version": 1, "name": "", "main_module": "0000000000000001", "module_files": ["../project.json"]})");
        Check("Other folders are not allowed", Get_error([&] { circuit::Load_project(folder.path); }).contains("Invalid name"));
        Write_file(folder.path / "project.json", R"({"format_version": 999})");
        Check("Newer versions are not allowed", Get_error([&] { circuit::Load_project(folder.path); }).contains("newer version"));
    }

    // A project of version 1: the RAM had a clock, Buttons could have many bits, and the main module could have pins
    void Test_old_project() {
        const TemporaryFolder folder;
        Write_file(folder.path / "project.json", R"({"format_version": 1, "name": "Old", "main_module": "0000000000000001", "module_files": ["Main.json"]})");
        std::filesystem::create_directories(folder.path / "modules");
        Write_file(folder.path / "modules" / "Main.json", R"({"format_version": 1, "id": "0000000000000001", "name": "Main", "next_id": 10, "components": [
            {"id": 1, "type": "RAM", "pos": [10, 0], "rotation": "right", "label": "", "address_bits": 4, "data_bits": 8, "file_path": ""},
            {"id": 2, "type": "MODULE_INPUT", "pos": [0, 0], "rotation": "right", "label": "A", "bit_width": 4, "order": 0},
            {"id": 3, "type": "MODULE_OUTPUT", "pos": [30, 0], "rotation": "right", "label": "B", "bit_width": 8, "order": 0},
            {"id": 4, "type": "BUTTON", "pos": [0, 5], "rotation": "right", "label": "", "bit_width": 8},
            {"id": 5, "type": "CLOCK", "pos": [0, 9], "rotation": "right", "label": "", "half_period": 100}
        ], "wires": [
            {"id": 6, "from": [2, 0], "to": [1, 0], "bend_points": []},
            {"id": 7, "from": [5, 0], "to": [1, 3], "bend_points": []},
            {"id": 8, "from": [1, 0], "to": [3, 0], "bend_points": []},
            {"id": 9, "from": [5, 0], "to": [1, 2], "bend_points": []}
        ]})");
        const Project project = circuit::Load_project(folder.path);
        const Module& main = project.modules.at(1);
        Check("The input is a switch now", main.components.at(2).type == ComponentType::SWITCH && main.components.at(2).label == "A");
        Check("The output is a display now", main.components.at(3).type == ComponentType::NUMBER_DISPLAY);
        Check("Only the clock of the RAM is not connected anymore", main.wires.size() == 3 && !main.wires.contains(7));
        for (const dCircuit::Problem& problem : circuit::Find_problems(project, main)) {
            Check("There are no errors", problem.level == dCircuit::ProblemLevel::WARNING);
        }
        circuit::Save_project(project, folder.path);
        Check("The new version stays the same", circuit::Load_project(folder.path) == project);
    }

    // The goal of milestone 2: nested modules, saved, loaded, compiled and running
    void Test_counter_project() {
        const TemporaryFolder folder;
        const circuits::CounterProject counter = circuits::Create_counter_project();
        circuit::Save_project(counter.project, folder.path);
        const Project project = circuit::Load_project(folder.path);

        sim::Compiler compiler;
        Compile_or_throw(compiler, project);
        Check_equal("Number of problems", compiler.Get_problems().size(), 0);
        Check_equal("Number of instances", compiler.Get_instances().size(), 1 + 1 + 8 * 3);

        const Module& main = project.modules.at(project.main_module);
        const sim::Signal number = compiler.Get_signal(sim::MAIN_INSTANCE, circuit::Get_pins(project, main.components.at(counter.display)).at(0));

        // Look at the output Q inside of every single flip-flop: Main -> Counter -> Counter Bit -> Flip-Flop
        std::vector<sim::Signal> flip_flop_outputs;
        const sim::InstanceIndex counter_instance = compiler.Get_child(sim::MAIN_INSTANCE, counter.counter).value();
        const std::map<ComponentId, sim::InstanceIndex> bits(
            compiler.Get_instances()[counter_instance].children.begin(), compiler.Get_instances()[counter_instance].children.end()
        );
        for (const auto& [component, bit_instance] : bits) {
            for (const auto& [inner_component, inner_instance] : compiler.Get_instances()[bit_instance].children) {
                const Module& module = project.modules.at(compiler.Get_instances()[inner_instance].module_id);
                if (module.name == "Flip-Flop") {
                    const Component& q = *circuit::Get_ports(module, dCircuit::PinDirection::OUTPUT).at(0);
                    flip_flop_outputs.push_back(compiler.Get_signal(inner_instance, circuit::Get_pins(project, q).at(0)));
                }
            }
        }
        Check_equal("Number of flip-flops", flip_flop_outputs.size(), 8);

        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        const dSim::NodeIndex reset = compiler.Get_node(sim::MAIN_INSTANCE, counter.reset_switch).value();
        simulator.Set_source(reset, 1);
        simulator.Run_ticks(4 * circuits::COUNTER_HALF_PERIOD);
        simulator.Set_source(reset, 0);
        for (std::uint64_t i = 1; i < 600; i++) {
            simulator.Run_ticks(2 * circuits::COUNTER_HALF_PERIOD);
            const std::uint64_t* values = simulator.Get_values().data();
            Check_equal("The number", number.Read(values), i % 256);
            for (std::size_t bit = 0; bit < 8; bit++) {
                Check_equal("Flip-flop " + std::to_string(bit), flip_flop_outputs[bit].Read(values), (i >> bit) & 1);
            }
        }
    }

    void Test_reorder_module_pins() {
        // Reordering the pins of a module must not change how it is connected
        circuits::CounterProject counter = circuits::Create_counter_project();
        const auto check_first_input = [&](const std::string& expected_name) {
            for (const auto& [id, module] : counter.project.modules) {
                if (module.name == "Half Adder") {
                    Check("The first input is " + expected_name, circuit::Get_ports(module, dCircuit::PinDirection::INPUT).at(0)->label == expected_name);
                }
            }
        };
        check_first_input("A");
        for (auto& [module_id, module] : counter.project.modules) {
            for (auto& [id, component] : module.components) {
                if (auto* port = std::get_if<PortSettings>(&component.settings)) {
                    port->order = -port->order;
                }
            }
        }
        check_first_input("B");
        sim::Compiler original;
        sim::Compiler reordered;
        Compile_or_throw(original, circuits::Create_counter_project().project);
        Compile_or_throw(reordered, counter.project);
        const std::vector<dSim::InputPart>& inputs_1 = original.Get_circuit().inputs;
        const std::vector<dSim::InputPart>& inputs_2 = reordered.Get_circuit().inputs;
        Check("The wires are the same", std::equal(inputs_1.begin(), inputs_1.end(), inputs_2.begin(), inputs_2.end(), [](const auto& a, const auto& b) {
            return a.node == b.node && a.mask == b.mask && a.multiplier == b.multiplier && a.source_shift == b.source_shift;
        }));
    }

    void Test_buffer_delay() {
        const TemporaryFolder folder;
        Project project;
        Module& main = Add_main(project);
        const ComponentId input = Add_component(main, ComponentType::SWITCH, {}, InteractionSettings{1});
        const ComponentId buffer = Add_component(main, ComponentType::BUFFER, {}, GateSettings{1, 1, 10});
        const ComponentId normal = Add_component(main, ComponentType::BUFFER, {}, GateSettings{1, 1});
        Add_wire(project, main, Output_pin(input), Input_pin(buffer));

        circuit::Save_project(project, folder.path);
        Project loaded = circuit::Load_project(folder.path);
        Check("The delay is saved", loaded == project);

        sim::Compiler compiler;
        Compile_or_throw(compiler, loaded);
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, input).value(), 1);
        const dSim::NodeIndex output = compiler.Get_node(sim::MAIN_INSTANCE, buffer).value();
        simulator.Run_ticks(9);
        Check_equal("After 9 ticks", simulator.Get_values()[output], 0);
        simulator.Run_ticks(1);
        Check_equal("After 10 ticks", simulator.Get_values()[output], 1);

        dCircuit::Component component = main.components.at(normal);
        for (const int delay : {0, -1, dCircuit::MAX_DELAY + 1}) {
            std::get<GateSettings>(component.settings).delay = delay;
            Check("This delay is not possible", !circuit::Check_settings(component).empty());
        }
        component.type = ComponentType::NOT;
        std::get<GateSettings>(component.settings).delay = 2;
        Check("Only a buffer can have a delay", !circuit::Check_settings(component).empty());
    }

    void Test_cable_loops() {
        // Bit 0 comes from a switch. Bit 1 is bit 0 again, through the same Merger and Splitter. This is allowed.
        Project project;
        Module& main = Add_main(project);
        const ComponentId input = Add_component(main, ComponentType::SWITCH, {}, InteractionSettings{1});
        const ComponentId merger = Add_component(main, ComponentType::MERGER, {}, dCircuit::CableSettings{{1, 1}});
        const ComponentId splitter = Add_component(main, ComponentType::SPLITTER, {}, dCircuit::CableSettings{{1, 1}});
        const ComponentId gate = Add_component(main, ComponentType::BUFFER, {}, GateSettings{2, 1});
        const dCircuit::WireId first_wire = Add_wire(project, main, Output_pin(input), Input_pin(merger, 0));
        Add_wire(project, main, Output_pin(merger), Input_pin(splitter));
        Add_wire(project, main, Output_pin(splitter, 0), Input_pin(merger, 1));
        Add_wire(project, main, Output_pin(merger), Input_pin(gate));

        sim::Compiler compiler;
        Compile_or_throw(compiler, project);
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, input).value(), 1);
        simulator.Run_ticks(1);
        Check_equal("Both bits", simulator.Get_values()[compiler.Get_node(sim::MAIN_INSTANCE, gate).value()], 3);

        // Now bit 0 comes from bit 1 and bit 1 comes from bit 0. This has no value.
        main.wires.erase(first_wire);
        Add_wire(project, main, Output_pin(splitter, 1), Input_pin(merger, 0));
        Check("The loop does not compile", !compiler.Compile(project, ""));
        Check("The loop is reported", Has_problem(compiler.Get_problems(), dCircuit::ProblemLevel::CRITICAL, "loop"));
    }

    void Test_memory_components() {
        const TemporaryFolder folder;
        Write_file(folder.path / "pr\xC3\xB6gram.bin", "\x11\x22\x33");

        Project project;
        Module& main = Add_main(project);
        const ComponentId address = Add_component(main, ComponentType::SWITCH, {}, InteractionSettings{4});
        const ComponentId write = Add_component(main, ComponentType::SWITCH, {}, InteractionSettings{1});
        const ComponentId rom = Add_component(main, ComponentType::ROM, {}, dCircuit::MemorySettings{4, 8, "pr\xC3\xB6gram.bin"});
        const ComponentId ram = Add_component(main, ComponentType::RAM, {}, dCircuit::MemorySettings{4, 8, ""});
        const ComponentId data = Add_component(main, ComponentType::SWITCH, {}, InteractionSettings{8});
        Add_wire(project, main, Output_pin(address), Input_pin(rom));
        Add_wire(project, main, Output_pin(address), Input_pin(ram, 0));
        Add_wire(project, main, Output_pin(data), Input_pin(ram, 1));
        Add_wire(project, main, Output_pin(write), Input_pin(ram, 2));

        sim::Compiler compiler;
        Compile_or_throw(compiler, project, folder.path);
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        const auto get_node = [&](ComponentId id) { return compiler.Get_node(sim::MAIN_INSTANCE, id).value(); };

        const std::vector<std::uint64_t> expected = {0x11, 0x22, 0x33, 0};
        for (std::uint64_t i = 0; i < 4; i++) {
            simulator.Set_source(get_node(address), i);
            simulator.Run_ticks(2);
            Check_equal("ROM", simulator.Get_values()[get_node(rom)], expected[i]);
        }
        simulator.Set_source(get_node(write), 1);
        for (const std::uint64_t value : {0xFF, 0x12}) { // No clock is needed
            simulator.Set_source(get_node(data), value);
            simulator.Run_ticks(1);
            Check_equal("RAM", simulator.Get_values()[get_node(ram)], value);
            Check_equal("RAM content", simulator.Get_memory(get_node(ram)).words[3], value);
        }

        std::get<dCircuit::MemorySettings>(main.components.at(rom).settings).file_path = "missing.bin";
        Check("A missing file does not compile", !compiler.Compile(project, folder.path));
        Check("The missing file is reported", Has_problem(compiler.Get_problems(), dCircuit::ProblemLevel::CRITICAL, "missing.bin"));
    }



    /**
     * Creates random projects with nested modules, and compares the compiled circuit after every tick with a very
     * simple simulator. That one works directly on the project, without any compiling.
     */
    class SimpleInstance {
    public:
        SimpleInstance(const Project& project, dCircuit::ModuleId module_id, SimpleInstance* parent, ComponentId component)
            : project(project), module(project.modules.at(module_id)), parent(parent), component(component) {
            for (const auto& [id, inner] : this->module.components) {
                if (const auto* settings = std::get_if<ModuleSettings>(&inner.settings)) {
                    this->children[id] = std::make_unique<SimpleInstance>(project, settings->module_id, this, id);
                }
            }
        }

        std::uint64_t Read_input(ComponentId id, std::uint32_t pin) const {
            for (const auto& [wire_id, wire] : this->module.wires) {
                if (wire.to == Input_pin(id, pin)) {
                    return this->Read_output(wire.from.component, wire.from.pin);
                }
            }
            return 0;
        }

        std::uint64_t Read_output(ComponentId id, std::uint32_t pin) const {
            const Component& source = this->module.components.at(id);
            if (source.type == ComponentType::MODULE) {
                return this->children.at(id)->Read_input(pin, 0);
            }
            if (source.type == ComponentType::MODULE_INPUT) {
                return this->parent->Read_input(this->component, id);
            }
            if (source.type == ComponentType::SPLITTER) {
                const auto& widths = std::get<dCircuit::CableSettings>(source.settings).part_widths;
                std::uint64_t value = this->Read_input(id, 0);
                for (std::uint32_t i = 0; i < pin; i++) {
                    value >>= widths[i];
                }
                return value & dSim::Get_bit_mask(widths[pin]);
            }
            if (source.type == ComponentType::MERGER) {
                const auto& widths = std::get<dCircuit::CableSettings>(source.settings).part_widths;
                std::uint64_t value = 0;
                int shift = 0;
                for (std::uint32_t i = 0; i < widths.size(); i++) {
                    value |= this->Read_input(id, i) << shift;
                    shift += widths[i];
                }
                return value;
            }
            return this->values.at(id);
        }

        void Copy_values(const sim::Compiler& compiler, sim::InstanceIndex instance, const sim::Simulator& simulator) {
            for (const auto& [id, node] : compiler.Get_instances()[instance].nodes) {
                this->values[id] = simulator.Get_values()[node];
            }
            for (const auto& [id, child] : this->children) {
                child->Copy_values(compiler, compiler.Get_child(instance, id).value(), simulator);
            }
        }

        void Calculate_next_values() {
            this->next_values = this->values;
            for (const auto& [id, gate] : this->module.components) {
                const auto* settings = std::get_if<GateSettings>(&gate.settings);
                if (settings == nullptr) {
                    continue;
                }
                std::uint64_t result = this->Read_input(id, 0);
                for (int i = 1; i < settings->input_count; i++) {
                    const std::uint64_t input = this->Read_input(id, static_cast<std::uint32_t>(i));
                    switch (gate.type) {
                        case ComponentType::AND: case ComponentType::NAND: result &= input; break;
                        case ComponentType::OR: case ComponentType::NOR: result |= input; break;
                        default: result ^= input; break;
                    }
                }
                const std::vector<ComponentType> inverted = {ComponentType::NAND, ComponentType::NOR, ComponentType::XNOR, ComponentType::NOT};
                if (std::find(inverted.begin(), inverted.end(), gate.type) != inverted.end()) {
                    result = ~result & dSim::Get_bit_mask(settings->bit_width);
                }
                this->next_values[id] = result;
            }
            for (const auto& [id, child] : this->children) {
                child->Calculate_next_values();
            }
        }

        void Use_next_values() {
            this->values = this->next_values;
            for (const auto& [id, child] : this->children) {
                child->Use_next_values();
            }
        }

        void Check_values(const sim::Compiler& compiler, sim::InstanceIndex instance, const sim::Simulator& simulator, const std::string& name) const {
            Check_equal(name + ", number of nodes", compiler.Get_instances()[instance].nodes.size(), this->values.size());
            for (const auto& [id, value] : this->values) {
                const dSim::NodeIndex node = compiler.Get_node(instance, id).value();
                Check_equal(name + ", component " + std::to_string(id), simulator.Get_values()[node], value);
            }
            for (const auto& [id, child] : this->children) {
                child->Check_values(compiler, compiler.Get_child(instance, id).value(), simulator, name + " -> " + std::to_string(id));
            }
        }

        std::map<ComponentId, std::uint64_t> values;

    private:
        const Project& project;
        const Module& module;
        SimpleInstance* parent;
        ComponentId component;
        std::map<ComponentId, std::unique_ptr<SimpleInstance>> children;
        std::map<ComponentId, std::uint64_t> next_values;
    };

    // The main module only has switches and lamps as its inputs and outputs
    Project Create_random_project(std::mt19937& random) {
        const auto random_int = [&](int min, int max) { // Both included
            return min + static_cast<int>(random() % static_cast<unsigned int>(max - min + 1));
        };
        const auto random_width = [&]() { return 1 << random_int(0, 2); }; // Only a few widths, so pins fit together

        Project project;
        std::vector<dCircuit::ModuleId> module_ids;
        for (int m = 0; m < 4; m++) { // Every module can contain the modules before it. The last one is the main module.
            Module& module = Add_module(project, "Module " + std::to_string(m));
            project.main_module = module.id;

            std::vector<PinInfo> outputs;
            const auto connect = [&](const PinInfo& input) {
                std::vector<PinInfo> possible;
                std::copy_if(outputs.begin(), outputs.end(), std::back_inserter(possible), [&](const PinInfo& output) {
                    return output.bit_width == input.bit_width;
                });
                if (!possible.empty() && random_int(0, 19) != 0) { // Sometimes an input is not connected
                    Add_wire(project, module, possible[random() % possible.size()].ref, input.ref);
                }
            };
            const auto add = [&](ComponentType type, const dCircuit::ComponentSettings& settings) {
                return circuit::Get_pins(project, module.components.at(Add_component(module, type, {}, settings)));
            };

            const bool is_main = m == 3;
            const int input_count = random_int(1, 4);
            for (int i = 0; i < input_count; i++) {
                outputs.push_back(is_main ? add(ComponentType::SWITCH, InteractionSettings{random_width()}).at(0)
                                          : add(ComponentType::MODULE_INPUT, PortSettings{random_width(), random_int(0, 3)}).at(0));
            }

            // Gates can be in loops, so they are connected at the end
            std::vector<PinInfo> open_inputs;
            const int gate_count = random_int(1, 8);
            for (int i = 0; i < gate_count; i++) {
                const ComponentType type = static_cast<ComponentType>(random_int(0, 7));
                const bool one_input = type == ComponentType::NOT || type == ComponentType::BUFFER;
                for (const PinInfo& pin : add(type, GateSettings{random_width(), one_input ? 1 : random_int(2, 4)})) {
                    (pin.ref.direction == dCircuit::PinDirection::INPUT ? open_inputs : outputs).push_back(pin);
                }
            }

            // Cables and modules are only connected to things before them, so there is no cable loop
            const int cable_count = random_int(0, 8);
            for (int i = 0; i < cable_count; i++) {
                std::vector<PinInfo> pins;
                const int kind = random_int(0, 2);
                if (kind == 0 && !module_ids.empty()) {
                    pins = add(ComponentType::MODULE, ModuleSettings{module_ids[random() % module_ids.size()]});
                } else {
                    const std::vector<std::vector<int>> part_widths = {{1, 1}, {2, 2}, {1, 1, 2}, {1, 2, 1}, {1, 1, 1, 1}};
                    const ComponentType type = kind == 1 ? ComponentType::SPLITTER : ComponentType::MERGER;
                    pins = add(type, dCircuit::CableSettings{part_widths[random() % part_widths.size()]});
                }
                for (const PinInfo& pin : pins) {
                    if (pin.ref.direction == dCircuit::PinDirection::INPUT) {
                        connect(pin);
                    }
                }
                std::copy_if(pins.begin(), pins.end(), std::back_inserter(outputs), [](const PinInfo& pin) {
                    return pin.ref.direction == dCircuit::PinDirection::OUTPUT;
                });
            }

            const int output_count = random_int(1, 4);
            for (int i = 0; i < output_count; i++) {
                open_inputs.push_back(is_main ? add(ComponentType::LAMP, InteractionSettings{random_width()}).at(0)
                                              : add(ComponentType::MODULE_OUTPUT, PortSettings{random_width(), random_int(0, 3)}).at(0));
            }
            for (const PinInfo& pin : open_inputs) {
                connect(pin);
            }
            module_ids.push_back(module.id);
        }
        return project;
    }

    void Test_random_project(unsigned int seed) {
        std::mt19937 random(seed);
        const Project project = Create_random_project(random);

        sim::Compiler compiler;
        Compile_or_throw(compiler, project);
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        SimpleInstance simple(project, project.main_module, nullptr, 0);
        simple.Copy_values(compiler, sim::MAIN_INSTANCE, simulator);

        std::map<ComponentId, const Component*> inputs;
        for (const auto& [id, component] : project.modules.at(project.main_module).components) {
            if (component.type == ComponentType::SWITCH) {
                inputs[id] = &component;
            }
        }
        for (int tick = 0; tick < 50; tick++) {
            if (tick % 10 == 0) {
                for (const auto& [id, input] : inputs) {
                    const std::uint64_t value = random() & dSim::Get_bit_mask(std::get<InteractionSettings>(input->settings).bit_width);
                    simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, id).value(), value);
                    simple.values.at(id) = value;
                }
            }
            simulator.Run_ticks(1);
            simple.Calculate_next_values();
            simple.Use_next_values();
            simple.Check_values(compiler, sim::MAIN_INSTANCE, simulator, "Project " + std::to_string(seed) + ", tick " + std::to_string(tick) + ", main");
        }
    }

    void Test_random_projects() {
        for (unsigned int seed = 0; seed < 500; seed++) {
            Test_random_project(seed);
        }
    }

    using SourceBit = std::pair<std::string, int>; // Which component gives the signal, and which bit of it

    // Where does every single bit of every input in the circuit come from? Instances of "skipped_module" do not count as a level.
    std::map<std::string, std::vector<SourceBit>> Get_connections(const Project& project, dCircuit::ModuleId skipped_module) {
        sim::Compiler compiler;
        Compile_or_throw(compiler, project);
        const std::vector<sim::ModuleInstance>& instances = compiler.Get_instances();
        std::vector<std::string> paths(instances.size()); // Parents always come before their children
        std::map<dSim::NodeIndex, std::string> node_names = {{dSim::ZERO_NODE, "nothing"}};
        for (std::size_t i = 0; i < instances.size(); i++) {
            if (i != sim::MAIN_INSTANCE) {
                paths[i] = paths[instances[i].parent];
                if (instances[i].module_id != skipped_module) {
                    paths[i] += std::to_string(instances[i].component) + "/";
                }
            }
            for (const auto& [id, node] : instances[i].nodes) {
                node_names[node] = paths[i] + std::to_string(id);
            }
        }

        std::map<std::string, std::vector<SourceBit>> connections;
        for (std::size_t i = 0; i < instances.size(); i++) {
            for (const auto& [id, component] : project.modules.at(instances[i].module_id).components) {
                if (component.type != ComponentType::LAMP && !std::holds_alternative<GateSettings>(component.settings)) {
                    continue;
                }
                for (const PinInfo& pin : circuit::Get_pins(project, component)) {
                    if (pin.ref.direction == dCircuit::PinDirection::OUTPUT) {
                        continue;
                    }
                    std::vector<SourceBit>& bits = connections[paths[i] + std::to_string(id) + ":" + std::to_string(pin.ref.pin)];
                    for (const sim::SignalPart& part : compiler.Get_signal(static_cast<sim::InstanceIndex>(i), pin).parts) {
                        for (int bit = 0; bit < part.bit_width; bit++) {
                            bits.push_back({node_names.at(part.node), part.node == dSim::ZERO_NODE ? 0 : part.first_bit + bit});
                        }
                    }
                }
            }
        }
        return connections;
    }

    // Moving any part of any module into a new module must not change the circuit at all
    void Test_random_extractions() {
        int count = 0;
        for (unsigned int seed = 0; seed < 500; seed++) {
            std::mt19937 random(seed);
            Project project = Create_random_project(random);
            const auto before = Get_connections(project, 0);

            std::vector<dCircuit::ModuleId> used_modules = circuit::Get_used_modules(project, project.main_module);
            Module& module = project.modules.at(used_modules[random() % used_modules.size()]);
            std::vector<ComponentId> sorted_ids;
            for (const auto& [id, component] : module.components) {
                sorted_ids.push_back(id);
            }
            std::sort(sorted_ids.begin(), sorted_ids.end());
            std::unordered_set<ComponentId> selected;
            const unsigned int chance = random() % 4 + 1;
            for (const ComponentId id : sorted_ids) {
                if (random() % 4 < chance) {
                    selected.insert(id);
                }
            }
            const editor::ExtractedModule extracted = editor::Extract_module(project, module, selected);
            if (extracted.components.empty()) {
                Check("There is a reason", !extracted.error.empty());
                continue;
            }
            Check("It is possible: " + extracted.error, extracted.error.empty());
            count++;
            Module& new_module = Add_module(project, "Extracted");
            new_module.components = extracted.content.components;
            new_module.wires = extracted.content.wires;
            new_module.next_id = extracted.content.next_id;
            const ComponentId instance = editor::Insert_extracted_module(project, module, extracted, new_module.id);
            Check("The instance exists", module.components.at(instance).type == ComponentType::MODULE);
            for (const ComponentId id : extracted.components) {
                Check("The component has moved", !module.components.contains(id) && new_module.components.contains(id));
            }
            std::set<std::string> names;
            for (const auto& [id, component] : new_module.components) {
                Check("Every pin has its own name", !circuit::Is_module_pin(component.type) || (!component.label.empty() && names.insert(component.label).second));
            }
            Check("Project " + std::to_string(seed) + " has the same connections", Get_connections(project, new_module.id) == before);
        }
        Check("Most of them were possible", count > 400);
    }

    // Every wire has to start and end at its pins, and must never go diagonally
    void Test_wire_paths() {
        std::mt19937 random(1);
        const auto random_pos = [&random]() {
            return GridPos{static_cast<int>(random() % 21) - 10, static_cast<int>(random() % 21) - 10};
        };
        for (int i = 0; i < 20000; i++) {
            const GridPos from = random_pos();
            const GridPos to = random_pos();
            std::vector<GridPos> bend_points(random() % 4);
            for (GridPos& point : bend_points) {
                point = random_pos();
            }
            const std::vector<GridPos> path = circuit::Get_wire_path(from, to, bend_points);
            Check("path starts at the output", path.front() == from);
            Check("path ends at the input", path.back() == to);
            for (std::size_t k = 0; k + 1 < path.size(); k++) {
                Check("line is horizontal or vertical", (path[k].x == path[k + 1].x) != (path[k].y == path[k + 1].y));
            }
            for (const GridPos& point : bend_points) {
                bool is_on_path = path.front() == point;
                for (std::size_t k = 0; k + 1 < path.size(); k++) {
                    const auto [min_x, max_x] = std::minmax(path[k].x, path[k + 1].x);
                    const auto [min_y, max_y] = std::minmax(path[k].y, path[k + 1].y);
                    is_on_path = is_on_path || (point.x >= min_x && point.x <= max_x && point.y >= min_y && point.y <= max_y);
                }
                Check("path goes through the bend point", is_on_path);
            }
        }
    }
}


std::vector<Test> Get_circuit_tests() {
    return {
        {"Pins", Test_pins},
        {"Validation", Test_validation},
        {"Project files", Test_project_files},
        {"Project of an older version", Test_old_project},
        {"Counter out of nested modules", Test_counter_project},
        {"Reorder the pins of a module", Test_reorder_module_pins},
        {"Buffer with a delay", Test_buffer_delay},
        {"Cable loops", Test_cable_loops},
        {"RAM and ROM components", Test_memory_components},
        {"Random projects", Test_random_projects},
        {"Random parts as a new module", Test_random_extractions},
        {"Wire paths", Test_wire_paths}
    };
}
