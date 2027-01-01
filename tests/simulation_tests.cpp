#include "test_tools.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <random>
#include <thread>

#include "../circuit/editing.hpp"
#include "../circuit/instances.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/project_file.hpp"
#include "../editor/document.hpp"
#include "../simulation/module_tests.hpp"
#include "../simulation/simulation.hpp"
#include "../test_circuits/counter_project.hpp"

// Tests for the simulation thread, how the window uses it

using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dSim::RunState;

namespace {

    // Like the main loop of the window, until something is true
    void Wait_until(const std::string& what, sim::Simulation& simulation, const std::function<bool()>& is_done) {
        const auto start = std::chrono::steady_clock::now();
        while (!is_done()) {
            simulation.Update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (std::chrono::steady_clock::now() - start > std::chrono::seconds(10)) {
                throw std::runtime_error("Waited too long for: " + what);
            }
        }
    }

    void Wait(sim::Simulation& simulation, int milliseconds) {
        const auto start = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(milliseconds)) {
            simulation.Update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    // Without waiting a fixed time, because a busy computer can need longer.
    // The simulation thread does all commands in their order, so if it has answered the second one, the pause is done too.
    void Pause_and_wait(sim::Simulation& simulation) {
        simulation.Pause();
        Get_error([&] { simulation.Copy_memory(dSim::ZERO_NODE); }); // The answer is an error, but this does not matter

        // The next values can still be from before the pause, but not the ones after them.
        // Every new request for the signal meters gives new values, also while it is paused.
        for (std::uint64_t i = 1; i <= 2; i++) {
            simulation.Watch_meters(dSim::MeterRequest{});
            simulation.Watch_meters(dSim::MeterRequest{.nodes = {}, .tick_count = i});
            Wait_until("the values after the pause", simulation, [&, old_revision = simulation.Get_values_revision()] {
                return simulation.Get_values_revision() != old_revision;
            });
        }
    }

    // Returns false if the circuit can not run
    bool Start(sim::Simulation& simulation, const dCircuit::Project& project) {
        simulation.Start(project, "");
        Check("it is starting", simulation.Get_state() == RunState::STARTING && !simulation.Is_active() && !simulation.Can_edit());
        Wait_until("the start", simulation, [&] { return simulation.Get_state() != RunState::STARTING; });
        return simulation.Is_active();
    }

    sim::Signal Get_signal(sim::Simulation& simulation, const dCircuit::Project& project, const dCircuit::PinRef& pin) {
        return simulation.Get_signal(sim::MAIN_INSTANCE, *circuit::Find_pin(project, project.modules.at(project.main_module), pin));
    }

    dSim::NodeIndex Get_source(const sim::Simulation& simulation, const dCircuit::Project& project, ComponentId component) {
        return simulation.Get_source(sim::MAIN_INSTANCE, project.modules.at(project.main_module).components.at(component)).value();
    }

    // source -> buffer -> buffer -> buffer -> lamp
    struct BufferProject {
        dCircuit::Project project;
        ComponentId source = 0;
        ComponentId buffers[3] = {};
        ComponentId lamp = 0;

        explicit BufferProject(ComponentType source_type) {
            dCircuit::Module& main = circuit::Add_module(this->project, "Main");
            this->project.main_module = main.id;
            const auto add = [&main](ComponentType type) { return circuit::Add_component(main, type, {}, circuit::Get_default_settings(type)); };
            this->source = add(source_type);
            ComponentId last = this->source;
            for (ComponentId& buffer : this->buffers) {
                buffer = add(ComponentType::BUFFER);
                circuit::Add_wire(this->project, main, Output_pin(last), Input_pin(buffer));
                last = buffer;
            }
            this->lamp = add(ComponentType::LAMP);
            circuit::Add_wire(this->project, main, Output_pin(last), Input_pin(this->lamp));
        }
    };

    // The goal of milestone 5: flip a switch and see the signal travel, one gate per tick
    void Test_steps() {
        const BufferProject test(ComponentType::SWITCH);
        sim::Simulation simulation;
        Check("it is stopped at first", !simulation.Is_active());
        Check("the circuit can run", Start(simulation, test.project));
        Check("it starts paused", simulation.Get_state() == RunState::PAUSED);

        const dSim::NodeIndex node = Get_source(simulation, test.project, test.source);
        const sim::Signal source = Get_signal(simulation, test.project, Output_pin(test.source));
        simulation.Set_source(node, 1);
        Check_equal("wanted value", simulation.Get_source_value(node), 1);
        Wait_until("the switch", simulation, [&] { return simulation.Read(source) == 1; });
        Check_equal("tick after the switch", simulation.Get_tick(), 0);

        for (std::uint64_t tick = 1; tick <= 3; tick++) {
            simulation.Step();
            Wait_until("the step", simulation, [&] { return simulation.Get_tick() >= tick; });
            Check_equal("tick", simulation.Get_tick(), tick);
            for (std::uint64_t i = 0; i < 3; i++) {
                const sim::Signal signal = Get_signal(simulation, test.project, Output_pin(test.buffers[i]));
                Check_equal("buffer " + std::to_string(i), simulation.Read(signal), i < tick ? 1 : 0);
            }
        }
        Check_equal("lamp", simulation.Read(Get_signal(simulation, test.project, Input_pin(test.lamp))), 1);

        simulation.Step(100000);
        Wait_until("many steps", simulation, [&] { return simulation.Get_tick() >= 100003; });
        Wait(simulation, 20);
        Check_equal("tick", simulation.Get_tick(), 100003);
        Check("nothing new while it is paused", !simulation.Update());

        simulation.Stop();
        Check("it is stopped", !simulation.Is_active() && !simulation.Update());
        Check("it can start again", Start(simulation, test.project));
        Check_equal("the switch is off again", simulation.Get_source_value(node), 0);
        Check_equal("tick after the new start", simulation.Get_tick(), 0);
    }

    // Even if a button is pressed and released between two ticks, the circuit sees it for one tick
    void Test_short_click() {
        const BufferProject test(ComponentType::BUTTON);
        sim::Simulation simulation;
        Check("the circuit can run", Start(simulation, test.project));
        const dSim::NodeIndex node = Get_source(simulation, test.project, test.source);
        simulation.Set_source(node, 1);
        simulation.Set_source(node, 0, true);
        for (std::uint64_t tick = 1; tick <= 4; tick++) {
            simulation.Step();
            Wait_until("the step", simulation, [&] { return simulation.Get_tick() >= tick; });
            for (std::uint64_t i = 0; i < 3; i++) {
                const sim::Signal signal = Get_signal(simulation, test.project, Output_pin(test.buffers[i]));
                Check_equal("buffer " + std::to_string(i) + " in tick " + std::to_string(tick), simulation.Read(signal), tick == i + 1 ? 1 : 0);
            }
        }
    }

    void Test_speed() {
        const circuits::CounterProject counter = circuits::Create_counter_project();
        sim::Simulation simulation;
        simulation.Set_speed(2000);
        Check("the circuit can run", Start(simulation, counter.project));
        Check_equal("speed", simulation.Get_speed(), 2000);

        // A slow computer can be behind, but it must never be too fast
        const auto start = std::chrono::steady_clock::now();
        simulation.Run();
        Wait(simulation, 700);
        Pause_and_wait(simulation);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        const std::uint64_t tick = simulation.Get_tick();
        Check("not too fast: " + std::to_string(tick), static_cast<double>(tick) <= seconds * 2000.0 + 1.0);
        Check("not too slow: " + std::to_string(tick), tick >= 700);
        Wait(simulation, 50);
        Check_equal("tick while it is paused", simulation.Get_tick(), tick);

        // Unlimited: the counter has to count much faster than before, and stay correct
        simulation.Set_speed(dSim::UNLIMITED_SPEED);
        simulation.Run();
        Wait_until("a lot of ticks", simulation, [&] { return simulation.Get_tick() > 1'000'000; });
        Pause_and_wait(simulation);
        const std::uint64_t rest = 2 * circuits::COUNTER_HALF_PERIOD - simulation.Get_tick() % (2 * circuits::COUNTER_HALF_PERIOD);
        const auto step_and_wait = [&simulation](std::uint64_t ticks) {
            const std::uint64_t target = simulation.Get_tick() + ticks;
            simulation.Step(ticks);
            Wait_until("the steps", simulation, [&] { return simulation.Get_tick() == target; });
        };
        step_and_wait(rest + 2 * circuits::COUNTER_HALF_PERIOD - 1); // Shortly before a rising edge, so nothing is moving
        const sim::Signal display = Get_signal(simulation, counter.project, Input_pin(counter.display));
        const std::uint64_t value = simulation.Read(display);
        step_and_wait(2 * circuits::COUNTER_HALF_PERIOD * 10);
        Check_equal("counter after 10 clocks", simulation.Read(display), (value + 10) % 256);
    }

    void Test_instances() {
        const circuits::CounterProject counter = circuits::Create_counter_project();
        sim::Simulation simulation;
        Check("the circuit can run", Start(simulation, counter.project));
        const sim::InstanceIndex child = simulation.Get_child(sim::MAIN_INSTANCE, counter.counter).value();
        Check_equal("parent", simulation.Get_instance(child).parent, sim::MAIN_INSTANCE);
        Check("instances of the counter", simulation.Find_instances(simulation.Get_instance(child).module_id) == std::vector{child});
        Check("a module that is not used", simulation.Find_instances(12345).empty());

        // The inputs of a module inside are just cables, only the ones of the main module can be changed
        const dCircuit::Module& module = counter.project.modules.at(simulation.Get_instance(child).module_id);
        for (const dCircuit::Component* port : circuit::Get_ports(module, dCircuit::PinDirection::INPUT)) {
            Check("not a source", !simulation.Get_source(child, *port).has_value());
        }
    }

    // The start can be stopped, and what the user wants in the meantime is remembered
    void Test_start() {
        dCircuit::Project project;
        dCircuit::Module& main = circuit::Add_module(project, "Main");
        project.main_module = main.id;
        const int gate_count = 30000;
        for (int i = 0; i < gate_count; i++) {
            circuit::Add_component(main, ComponentType::NOT, {i * 8, 0}, circuit::Get_default_settings(ComponentType::NOT));
        }
        sim::Simulation simulation;
        simulation.Start(project, "");
        simulation.Stop();
        Check("it is stopped", simulation.Can_edit());
        Wait(simulation, 20);
        Check("it stays stopped", simulation.Can_edit());

        simulation.Start(project, "");
        simulation.Run();
        double last_progress = 0.0;
        Wait_until("the start", simulation, [&] {
            const double progress = simulation.Get_start_progress();
            Check("the progress only goes up to 1", progress >= last_progress && progress <= 1.0);
            last_progress = progress;
            return simulation.Get_state() != RunState::STARTING;
        });
        Check("it runs immediately", simulation.Get_state() == RunState::RUNNING);
        Check_equal("gates", simulation.Get_gate_count(), gate_count);

        simulation.Start(project, ""); // The destructor has to stop this one
    }

    void Test_instance_numbers() {
        dCircuit::Project project;
        dCircuit::Module& main = circuit::Add_module(project, "Main");
        const dCircuit::ModuleId adder = circuit::Add_module(project, "Adder").id;
        const dCircuit::ModuleId memory = circuit::Add_module(project, "Memory").id;
        const auto add = [&main](dCircuit::ModuleId id, const std::string& label) {
            return circuit::Add_component(main, ComponentType::MODULE, {}, dCircuit::ModuleSettings{id}, label);
        };
        const ComponentId first = add(adder, "");
        const ComponentId single = add(memory, "");
        const ComponentId second = add(adder, "Low");
        const auto numbers = circuit::Get_instance_numbers(main);
        Check_equal("numbered instances", numbers.size(), 2);
        Check_equal("first", static_cast<std::uint64_t>(numbers.at(first)), 1);
        Check_equal("second", static_cast<std::uint64_t>(numbers.at(second)), 2);
        Check("title", circuit::Get_instance_title(project, main.components.at(first), 1) == "Adder #1");
        Check("title with label", circuit::Get_instance_title(project, main.components.at(second), 2) == "Low (Adder) #2");
        Check("title without number", circuit::Get_instance_title(project, main.components.at(single), 0) == "Memory");
    }

    // Write something into a RAM, look at a part of it, and copy all of it
    void Test_memory() {
        dCircuit::Project project;
        dCircuit::Module& main = circuit::Add_module(project, "Main");
        project.main_module = main.id;
        const auto add_switch = [&main](int bit_width) { return circuit::Add_component(main, ComponentType::SWITCH, {}, dCircuit::InteractionSettings{bit_width}); };
        const ComponentId address = add_switch(4);
        const ComponentId data = add_switch(8);
        const ComponentId write = add_switch(1);
        const ComponentId ram = circuit::Add_component(main, ComponentType::RAM, {}, dCircuit::MemorySettings{4, 8, ""});
        circuit::Add_wire(project, main, Output_pin(address), Input_pin(ram, 0));
        circuit::Add_wire(project, main, Output_pin(data), Input_pin(ram, 1));
        circuit::Add_wire(project, main, Output_pin(write), Input_pin(ram, 2));

        sim::Simulation simulation;
        Check("the circuit can run", Start(simulation, project));
        const dSim::NodeIndex node = simulation.Get_memory_node(sim::MAIN_INSTANCE, main.components.at(ram)).value();
        Check("a switch is no memory", !simulation.Get_memory_node(sim::MAIN_INSTANCE, main.components.at(data)).has_value());
        Check("nothing is watched", simulation.Get_memory_view(node) == nullptr);
        simulation.Watch_memories({{node, 14, 100}}); // Too many, so the rest is missing
        Wait_until("the memory", simulation, [&] { return simulation.Get_memory_view(node) != nullptr; });
        Check("only the words that exist", simulation.Get_memory_view(node)->words == std::vector<std::uint64_t>{0, 0});

        simulation.Set_source(Get_source(simulation, project, address), 15);
        simulation.Set_source(Get_source(simulation, project, data), 200);
        simulation.Set_source(Get_source(simulation, project, write), 1);
        simulation.Step();
        Wait_until("the step", simulation, [&] { return simulation.Get_tick() == 1; });
        Check("the new word is visible", simulation.Get_memory_view(node)->words == std::vector<std::uint64_t>{0, 200});
        Check("one word: in the range", simulation.Get_memory_word(node, 15) == std::optional<std::uint64_t>{200});
        Check("one word: outside of the range", !simulation.Get_memory_word(node, 3).has_value());
        simulation.Watch_memories({{node, 14, 2}, {node, 3, 1}}); // Like the memory window: the table and the looked up word
        Wait_until("the second range", simulation, [&] { return simulation.Get_memory_word(node, 3).has_value(); });
        Check("one word: from the second range", simulation.Get_memory_word(node, 3) == std::optional<std::uint64_t>{0}
            && simulation.Get_memory_word(node, 15) == std::optional<std::uint64_t>{200});

        simulation.Run();
        const dSim::MemoryBlock memory = simulation.Copy_memory(node);
        Check_equal("number of words", memory.words.size(), 16);
        Check_equal("word 15", memory.words[15], 200);
        bool has_failed = false;
        try {
            simulation.Copy_memory(Get_source(simulation, project, data));
        } catch (const std::exception&) {
            has_failed = true;
        }
        Check("a switch can not be copied", has_failed);
        simulation.Watch_memories({});
        Wait_until("nothing is watched", simulation, [&] { return simulation.Get_memory_view(node) == nullptr; });
    }

    // Tests that the user writes for a module: a latch, so the steps depend on each other
    // The same screen in the editor and in the simulation, with switches at all inputs
    void Test_screen() {
        dCircuit::Project project;
        dCircuit::Module& main = circuit::Add_module(project, "Main");
        project.main_module = main.id;
        const ComponentId screen = circuit::Add_component(main, ComponentType::SCREEN, {20, 0}, dCircuit::ScreenSettings{3, 2, dCircuit::ScreenColor::SIMPLE_COLOR, 16});
        std::vector<ComponentId> switches;
        for (const int bit_width : {3, 2, 12, 1, 1}) {
            const std::uint32_t pin = static_cast<std::uint32_t>(switches.size());
            switches.push_back(circuit::Add_component(main, ComponentType::SWITCH, {0, static_cast<int>(pin) * 4}, dCircuit::InteractionSettings{bit_width}));
            circuit::Add_wire(project, main, circuit::Output_pin(switches.back()), circuit::Input_pin(screen, pin));
        }

        sim::Simulation simulation;
        simulation.Start(project, "");
        Wait_until("the start", simulation, [&] { return simulation.Is_active(); });
        const auto find_screen = [&] { return simulation.Get_screen(sim::MAIN_INSTANCE, main.components.at(screen)); };
        const auto set = [&](std::size_t pin, std::uint64_t value) { simulation.Set_source(*simulation.Get_source(sim::MAIN_INSTANCE, main.components.at(switches[pin])), value); };
        const auto step = [&] { // Two ticks for the switches and the screen
            const std::uint64_t tick = simulation.Get_tick();
            simulation.Step(2);
            Wait_until("the step", simulation, [&] { return simulation.Get_tick() == tick + 2; });
        };
        step();
        Check("It starts black", find_screen() != nullptr && find_screen()->width == 8 && find_screen()->height == 4 && find_screen()->pixels == std::vector<std::uint32_t>(32, 0));
        Check("A switch is not a screen", simulation.Get_screen(sim::MAIN_INSTANCE, main.components.at(switches[0])) == nullptr);

        set(0, 5);
        set(1, 2);
        set(2, 0xF80);
        step();
        Check("Nothing happens without \"set\"", find_screen()->pixels == std::vector<std::uint32_t>(32, 0));
        set(3, 1);
        step();
        std::vector<std::uint32_t> expected(32, 0);
        expected[2 * 8 + 5] = 0xF80;
        Check("One pixel", find_screen()->pixels == expected);
        const std::uint64_t revision = find_screen()->revision;
        step();
        Check("The same picture keeps its revision", find_screen()->revision == revision);
        set(0, 7); // "set" is still on
        step();
        expected[2 * 8 + 7] = 0xF80;
        Check("It draws as long as \"set\" is on", find_screen()->pixels == expected);

        set(3, 0);
        set(2, 0x00F);
        set(4, 1);
        step();
        Check("Fill", find_screen()->pixels == std::vector<std::uint32_t>(32, 0x00F));
        set(2, 0x0F0);
        set(3, 1);
        step();
        Check("Fill with another color, and with both", find_screen()->pixels == std::vector<std::uint32_t>(32, 0x0F0));
        Check_equal("A screen is not a gate", simulation.Get_gate_count(), 0);
        simulation.Stop();

        simulation.Start(project, "");
        Wait_until("the second start", simulation, [&] { return simulation.Is_active(); });
        step();
        Check("A new start is black again", find_screen()->pixels == std::vector<std::uint32_t>(32, 0));
    }

    // "Fill" is on from the beginning, and the screen is inside of a module that is used twice
    void Test_screen_in_module() {
        dCircuit::Project project;
        const dCircuit::ModuleId main_id = circuit::Add_module(project, "Main").id;
        const dCircuit::ModuleId inner_id = circuit::Add_module(project, "Inner").id;
        project.main_module = main_id;
        dCircuit::Module& inner = project.modules.at(inner_id);
        const ComponentId screen = circuit::Add_component(inner, ComponentType::SCREEN, {20, 0}, dCircuit::ScreenSettings{1, 1, dCircuit::ScreenColor::BLACK_WHITE, 4});
        const ComponentId port = circuit::Add_component(inner, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{1, 0}, "White");
        const ComponentId one = circuit::Add_component(inner, ComponentType::CONSTANT, {0, 8}, dCircuit::ConstantSettings{1, 1});
        circuit::Add_wire(project, inner, circuit::Output_pin(port), circuit::Input_pin(screen, 2));
        circuit::Add_wire(project, inner, circuit::Output_pin(one), circuit::Input_pin(screen, 4));
        dCircuit::Module& main = project.modules.at(main_id);
        const ComponentId white = circuit::Add_component(main, ComponentType::CONSTANT, {}, dCircuit::ConstantSettings{1, 1});
        const ComponentId first = circuit::Add_component(main, ComponentType::MODULE, {10, 0}, dCircuit::ModuleSettings{inner_id});
        const ComponentId second = circuit::Add_component(main, ComponentType::MODULE, {10, 10}, dCircuit::ModuleSettings{inner_id});
        circuit::Add_wire(project, main, circuit::Output_pin(white), circuit::Input_pin(first, port));

        sim::Simulation simulation;
        simulation.Start(project, "");
        Wait_until("the start", simulation, [&] { return simulation.Is_active(); });
        simulation.Step(1);
        Wait_until("the step", simulation, [&] { return simulation.Get_tick() == 1; });
        const auto get_pixels = [&](ComponentId instance) { return simulation.Get_screen(*simulation.Get_child(sim::MAIN_INSTANCE, instance), inner.components.at(screen))->pixels; };
        Check("The first one is white", get_pixels(first) == std::vector<std::uint32_t>(4, 1));
        Check("The second one is black", get_pixels(second) == std::vector<std::uint32_t>(4, 0));
    }

    void Test_meters() {
        // Two instances of a module with a meter inside, and one meter in the main module
        dCircuit::Project project;
        const dCircuit::ModuleId inner_id = circuit::Add_module(project, "Inner").id;
        const dCircuit::ModuleId main_id = circuit::Add_module(project, "Main").id;
        project.main_module = main_id;
        dCircuit::Module& inner = project.modules.at(inner_id);
        dCircuit::Module& main = project.modules.at(main_id);
        const ComponentId port = circuit::Add_component(inner, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{8, 0}, "In");
        const ComponentId inner_meter = circuit::Add_component(inner, ComponentType::METER, {}, dCircuit::InteractionSettings{8}, "Inside");
        circuit::Add_wire(project, inner, Output_pin(port), Input_pin(inner_meter));
        const ComponentId source = circuit::Add_component(main, ComponentType::SWITCH, {}, dCircuit::InteractionSettings{8});
        const ComponentId main_meter = circuit::Add_component(main, ComponentType::METER, {}, dCircuit::InteractionSettings{8});
        main.wires.at(circuit::Add_wire(project, main, Output_pin(source), Input_pin(main_meter))).label = "Bus";
        for (int i = 0; i < 2; i++) {
            const ComponentId instance = circuit::Add_component(main, ComponentType::MODULE, {}, dCircuit::ModuleSettings{inner_id});
            circuit::Add_wire(project, main, Output_pin(source), Input_pin(instance, port));
        }

        sim::Simulation simulation;
        Check("the circuit can run", Start(simulation, project));
        const std::vector<sim::MeterInfo> meters = simulation.Get_meters();
        Check_equal("number of meters", meters.size(), 3);
        Check("the name of the cable is used", meters[0].place + meters[0].name == "Bus");
        Check("the instance is in the name", meters[1].place + meters[1].name == "Inner #1 > Inside" && meters[2].place + meters[2].name == "Inner #2 > Inside");
        Check_equal("gates", simulation.Get_gate_count(), 0);

        const dSim::NodeIndex node = Get_source(simulation, project, source);
        for (std::uint64_t i = 1; i <= 3; i++) { // The value is i from tick 10 * i on
            simulation.Step(10);
            Wait_until("the steps", simulation, [&] { return simulation.Get_tick() >= 10 * i; });
            simulation.Set_source(node, i);
        }
        simulation.Step(10);
        Wait_until("the last steps", simulation, [&] { return simulation.Get_tick() >= 40; });

        const auto check_view = [&](const std::string& when) {
            for (const sim::MeterInfo& meter : meters) {
                const dSim::MeterView* view = simulation.Get_meter_view(meter.node);
                Check(when + ": the view is there", view != nullptr);
                Check_equal(when + ": segments", view->segments.size(), 4);
                for (std::uint64_t i = 0; i < 4; i++) {
                    Check_equal(when + ": value", view->segments[i].value, i);
                    Check_equal(when + ": tick", view->segments[i].tick, 10 * i);
                }
            }
        };
        dSim::MeterRequest request;
        for (const sim::MeterInfo& meter : meters) {
            request.nodes.push_back(meter.node);
        }
        request.follow = true;
        request.tick_count = 100;
        simulation.Watch_meters(request);
        Wait_until("the views", simulation, [&] { return simulation.Get_meter_view(meters[0].node) != nullptr; });
        check_view("paused");

        simulation.Stop();
        Check_equal("ticks after stopping", simulation.Get_recorded_ticks(), 40);
        simulation.Watch_meters(request);
        check_view("stopped");

        Check("it can start again", Start(simulation, project));
        simulation.Step(15);
        Wait_until("the steps of the second run", simulation, [&] { return simulation.Get_tick() >= 15; });
        simulation.Stop();
        simulation.Watch_meters(request);
        for (const sim::MeterInfo& meter : simulation.Get_meters()) {
            Check_equal("nothing of the first run is left", simulation.Get_meter_view(meter.node)->segments.size(), 1);
        }
        Check("it can start a third time", Start(simulation, project));
        Check_equal("number of meters after the new start", simulation.Get_meters().size(), 3);
        simulation.Watch_meters(request);
        Wait_until("the new views", simulation, [&] { return simulation.Get_meter_view(meters[0].node) != nullptr; });
        Check("the old changes are forgotten", simulation.Get_meter_view(meters[0].node)->segments.empty());
    }

    void Test_module_tests() {
        dCircuit::Project project;
        project.main_module = circuit::Add_module(project, "Main").id;
        dCircuit::Module& latch = circuit::Add_module(project, "Latch");
        const ComponentId set = circuit::Add_component(latch, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{1, 0}, "S");
        const ComponentId reset = circuit::Add_component(latch, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{1, 1}, "R");
        const ComponentId output = circuit::Add_component(latch, ComponentType::MODULE_OUTPUT, {}, dCircuit::PortSettings{1, 0}, "Q");
        const ComponentId nor = circuit::Add_component(latch, ComponentType::NOR, {}, dCircuit::GateSettings{1, 2});
        const ComponentId other_nor = circuit::Add_component(latch, ComponentType::NOR, {}, dCircuit::GateSettings{1, 2});
        circuit::Add_wire(project, latch, Output_pin(reset), Input_pin(nor, 0));
        circuit::Add_wire(project, latch, Output_pin(other_nor), Input_pin(nor, 1));
        circuit::Add_wire(project, latch, Output_pin(set), Input_pin(other_nor, 0));
        circuit::Add_wire(project, latch, Output_pin(nor), Input_pin(other_nor, 1));
        circuit::Add_wire(project, latch, Output_pin(nor), Input_pin(output));
        latch.tests = {
            {"Remembers", 0, {{{{set, 1}, {output, 1}}}, {{{output, 1}}}, {{{reset, 1}, {output, 0}}}, {{{set, 0}}}}}, // The last one checks nothing
            {"Wrong", 0, {{{{set, 1}, {output, 1}}}, {{{output, 0}}}}},
            {"Too fast", 1, {{{{reset, 1}}}, {}, {{{set, 1}, {output, 1}}}}}, // The last step needs 2 ticks
            {"Too big", 0, {{{{set, 2}}}}},
            {"", 0, {}}
        };

        const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("turbogate_test_" + std::to_string(std::random_device{}()));
        circuit::Save_project(project, folder);
        const dCircuit::Project loaded = circuit::Load_project(folder);
        std::filesystem::remove_all(folder);
        Check("Saving keeps the tests", loaded == project);

        std::atomic<bool> should_stop = false;
        std::vector<sim::ModuleTestResult> results = sim::Run_module_tests(loaded, "", {loaded.main_module, latch.id}, should_stop);
        Check_equal("Number of results", results.size(), 5);
        Check("Remembers: " + results[0].steps[0].error, results[0].Has_passed());
        Check_equal("Output in the last step", results[0].steps[3].outputs.at(output), 0);
        Check("Wrong: " + results[1].steps[1].error, results[1].steps[0].error.empty() && results[1].steps[1].error == "Q is 1, expected 0");
        Check("Too fast", !results[2].Has_passed());
        Check("Too big", !results[3].Has_passed());
        Check("Nothing to do", results[4].Has_passed());

        // A circuit that never settles needs a number of ticks
        circuit::Add_component(latch, ComponentType::CLOCK, {}, dCircuit::ClockSettings{10});
        latch.tests = {{"Automatic", 0, {{{{set, 1}, {output, 1}}}}}, {"5 ticks", 5, {{{{set, 1}, {output, 1}}}}}};
        results = sim::Run_module_tests(project, "", {latch.id}, should_stop);
        Check("It never settles", !results[0].Has_passed());
        Check("With a number of ticks it works", results[1].Has_passed());

        std::get<dCircuit::GateSettings>(latch.components.at(nor).settings).bit_width = 4;
        results = sim::Run_module_tests(project, "", {latch.id}, should_stop);
        Check("A broken module fails", results.size() == 2 && !results[0].error.empty() && !results[1].Has_passed());

        should_stop = true;
        Check("It can be stopped", sim::Run_module_tests(loaded, "", {latch.id}, should_stop).empty());
    }

    void Test_edit_tests() {
        editor::Document document;
        editor::ModuleEditor& module_editor = document.Get_editor(document.Add_module("New"));
        module_editor.Set_tests({{"First", 0, {}}});
        Check("It is changed", document.Is_modified() && module_editor.Get_module().tests.size() == 1);
        module_editor.Undo();
        Check("Undo removes the test", module_editor.Get_module().tests.empty());
        module_editor.Redo();
        Check("Redo brings it back", module_editor.Get_module().tests.at(0).name == "First");
    }

    // The thread has to calculate exactly the same as the simulator alone, whatever the user does
    void Test_random_control() {
        const circuits::CounterProject counter = circuits::Create_counter_project();
        std::mt19937 random(1);
        sim::Simulation simulation;
        Check("the circuit can run", Start(simulation, counter.project));
        sim::Compiler compiler;
        Check("the compiler works", compiler.Compile(counter.project, ""));
        sim::EventSimulator expected;
        expected.Load(compiler.Get_circuit());
        const dSim::NodeIndex reset = Get_source(simulation, counter.project, counter.reset_switch);
        const dCircuit::Module& main = counter.project.modules.at(counter.project.main_module);
        const sim::Signal number = simulation.Get_signal(sim::MAIN_INSTANCE, circuit::Get_pins(counter.project, main.components.at(counter.display)).at(0));

        for (int round = 0; round < 40; round++) {
            const std::uint64_t reset_value = random() % 4 == 0 ? 1 : 0;
            simulation.Set_source(reset, reset_value);
            expected.Set_source(reset, reset_value);
            if (random() % 2 == 0) {
                const std::uint64_t ticks = random() % 3000 + 1;
                const std::uint64_t target = simulation.Get_tick() + ticks;
                simulation.Step(ticks);
                Wait_until("the steps", simulation, [&] { return simulation.Get_tick() >= target; });
                Check_equal("tick after the steps", simulation.Get_tick(), target);
            } else {
                const std::uint64_t start = simulation.Get_tick();
                simulation.Set_speed(random() % 2 == 0 ? dSim::UNLIMITED_SPEED : 20000);
                simulation.Run();
                Wait_until("some ticks", simulation, [&] { return simulation.Get_tick() > start; });
                Pause_and_wait(simulation);
            }
            expected.Run_ticks(simulation.Get_tick() - expected.Get_tick());
            Check_equal("tick", expected.Get_tick(), simulation.Get_tick());
            Check_equal("number after " + std::to_string(round) + " rounds", simulation.Read(number), number.Read(expected.Get_values().data()));
        }
    }

    void Test_unsettled() {
        const auto find = [](const sim::Simulation& simulation) {
            std::vector<dCircuit::Problem> found;
            std::copy_if(simulation.Get_problems().begin(), simulation.Get_problems().end(), std::back_inserter(found), [](const auto& problem) {
                return problem.message.contains("never settle");
            });
            return found;
        };
        sim::Simulation simulation;
        Check("the circuit can run", Start(simulation, circuits::Create_counter_project().project));
        Check("the counter settles", find(simulation).empty());

        // A module with a NOT connected to itself, twice. And a lot of normal gates around it
        dCircuit::Project project;
        dCircuit::Module& inner = circuit::Add_module(project, "Inner");
        const ComponentId loop = circuit::Add_component(inner, ComponentType::NOT, {}, dCircuit::GateSettings{1, 1});
        circuit::Add_wire(project, inner, Output_pin(loop), Input_pin(loop));
        circuit::Add_component(inner, ComponentType::NOT, {}, dCircuit::GateSettings{1, 1});
        dCircuit::Module& main = circuit::Add_module(project, "Main");
        project.main_module = main.id;
        circuit::Add_component(main, ComponentType::MODULE, {}, dCircuit::ModuleSettings{inner.id});
        circuit::Add_component(main, ComponentType::MODULE, {}, dCircuit::ModuleSettings{inner.id});
        ComponentId last = circuit::Add_component(main, ComponentType::SWITCH, {}, dCircuit::InteractionSettings{1});
        for (int i = 0; i < 1000; i++) {
            const ComponentId gate = circuit::Add_component(main, ComponentType::NOT, {}, dCircuit::GateSettings{1, 1});
            circuit::Add_wire(project, main, Output_pin(last), Input_pin(gate));
            last = gate;
        }
        Check("it still runs", Start(simulation, project));
        Check("only one line, with the right gate", find(simulation).size() == 1 && find(simulation)[0].module_id == inner.id
            && find(simulation)[0].component == loop && find(simulation)[0].more_components.empty());
        Check("it is only a warning", find(simulation)[0].level == dCircuit::ProblemLevel::WARNING);

        // All gates of a longer loop
        std::vector<ComponentId> gates;
        for (int i = 0; i < 5; i++) {
            gates.push_back(circuit::Add_component(main, ComponentType::NOT, {}, dCircuit::GateSettings{1, 1}));
        }
        for (std::size_t i = 0; i < gates.size(); i++) {
            circuit::Add_wire(project, main, Output_pin(gates[i]), Input_pin(gates[(i + 1) % gates.size()]));
        }
        Check("it still runs", Start(simulation, project));
        const std::vector<dCircuit::Problem> found = find(simulation);
        Check("one line for each module", found.size() == 2);
        const dCircuit::Problem& big_loop = found[0].module_id == main.id ? found[0] : found[1];
        Check("all 5 gates", big_loop.component == gates[0] && big_loop.more_components == std::vector<ComponentId>(gates.begin() + 1, gates.end()));
    }

    void Test_wrong_use() {
        sim::Simulation simulation;
        Check_error("there is no memory", "not active", [&] { simulation.Copy_memory(1); });
        Check("nothing happens without a circuit", !simulation.Update() && simulation.Get_start_progress() == 1.0);
        simulation.Run();
        simulation.Pause();
        simulation.Step();
        simulation.Stop();
        Check("it is still stopped", simulation.Can_edit());

        Check("a project without modules can not run", !Start(simulation, dCircuit::Project{}));
        Check("the user sees why", !simulation.Get_problems().empty());

        // Starting again while it is running
        const BufferProject test(ComponentType::SWITCH);
        Check("the circuit can run", Start(simulation, test.project));
        const std::uint64_t start_count = simulation.Get_start_count();
        simulation.Run();
        Check("it can be started again", Start(simulation, test.project));
        Check("the window notices it", simulation.Get_start_count() != start_count);
        Check("it took some time", simulation.Get_start_seconds() >= 0.0);
        Check_equal("tick", simulation.Get_tick(), 0);
    }

    // What the user wrote in a test can be wrong in many ways
    void Test_module_test_results() {
        dCircuit::Project project;
        project.main_module = circuit::Add_module(project, "Main").id;
        dCircuit::Module& module = circuit::Add_module(project, "Delay");
        const ComponentId input = circuit::Add_component(module, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{4, 0}, "In");
        const ComponentId output = circuit::Add_component(module, ComponentType::MODULE_OUTPUT, {}, dCircuit::PortSettings{4, 0}, "");
        const ComponentId buffer = circuit::Add_component(module, ComponentType::BUFFER, {}, dCircuit::GateSettings{4, 1, 5});
        circuit::Add_wire(project, module, Output_pin(input), Input_pin(buffer));
        circuit::Add_wire(project, module, Output_pin(buffer), Input_pin(output));
        const auto run = [&](const dCircuit::ModuleTest& test) {
            module.tests = {test};
            const std::atomic<bool> should_stop = false;
            return sim::Run_module_tests(project, "", {module.id}, should_stop).at(0);
        };
        Check("it waits for the buffer", run({"", 0, {{{{input, 9}, {output, 9}}}}}).Has_passed());
        Check("5 ticks are enough", run({"", 5, {{{{input, 9}, {output, 9}}}}}).Has_passed());
        Check("4 ticks are not", !run({"", 4, {{{{input, 9}, {output, 9}}}}}).Has_passed());
        const sim::ModuleTestResult wrong = run({"", 0, {{{{input, 9}, {output, 8}}}, {{{output, 0}}}}});
        Check_text("message", wrong.steps[0].error, "? is 9, expected 8");
        Check("the next step is still done, and a missing input is 0", wrong.steps.size() == 2 && wrong.steps[1].error.empty());
        Check("too many bits", run({"", 0, {{{{input, 16}}}}}).steps[0].error.contains("too many bits"));
        Check("no steps are okay", run({"", 0, {}}).Has_passed());

        // Waiting: 1 tick, then 10, then the check in tick 12. The input is missing there, but the buffer still shows the 9 from tick 7
        const dCircuit::TestStep wait{{}, 10};
        const sim::ModuleTestResult waited = run({"", 1, {dCircuit::TestStep{{{input, 9}}}, wait, dCircuit::TestStep{{{output, 9}}}}});
        Check("the inputs stay during a wait: " + (waited.steps.empty() ? "" : waited.steps.back().error), waited.Has_passed());
        Check("the ticks of the steps", waited.steps.size() == 3 && waited.steps[0].tick == 1 && waited.steps[1].tick == 11 && waited.steps[2].tick == 12);
        Check("a wait checks nothing", waited.steps.size() == 3 && waited.steps[1].outputs.empty());
        Check("without the wait it is too early", !run({"", 1, {dCircuit::TestStep{{{input, 9}}}, dCircuit::TestStep{{{output, 9}}}}}).Has_passed());
        const sim::ModuleTestResult settled = run({"", 0, {dCircuit::TestStep{{{input, 3}}}, dCircuit::TestStep{{}, 1000000000}, dCircuit::TestStep{{{input, 3}, {output, 3}}}}});
        Check("a long wait is no problem when nothing changes", settled.Has_passed() && settled.steps[1].tick == settled.steps[0].tick + 1000000000);
        const std::atomic<bool> should_stop = false;
        module.tests.clear();
        Check("modules without tests have no results", sim::Run_module_tests(project, "", {module.id}, should_stop).empty());
    }

    void Test_broken_circuit() {
        BufferProject test(ComponentType::SWITCH);
        dCircuit::Module& main = test.project.modules.at(test.project.main_module);
        std::get<dCircuit::GateSettings>(main.components.at(test.buffers[1]).settings).bit_width = 4;
        sim::Simulation simulation;
        Check("the circuit can not run", !Start(simulation, test.project));
        Check("it is still stopped", !simulation.Is_active());
        Check("there is a reason", !simulation.Get_problems().empty());
        simulation.Run(); // Nothing happens
        simulation.Step();
        Check("it is still stopped", !simulation.Is_active());
    }
}


std::vector<Test> Get_simulation_tests() {
    return {
        {"Simulation: single steps", Test_steps},
        {"Simulation: short click on a button", Test_short_click},
        {"Simulation: speed", Test_speed},
        {"Simulation: instances", Test_instances},
        {"Simulation: start and stop", Test_start},
        {"Simulation: memory", Test_memory},
        {"Simulation: signal meters", Test_meters},
        {"Simulation: screen", Test_screen},
        {"Simulation: screens in modules", Test_screen_in_module},
        {"Tests of a module", Test_module_tests},
        {"Changing the tests of a module", Test_edit_tests},
        {"Instance numbers", Test_instance_numbers},
        {"Simulation: random control", Test_random_control},
        {"Simulation: circuit that never settles", Test_unsettled},
        {"Simulation: wrong use", Test_wrong_use},
        {"Results of the tests of a module", Test_module_test_results},
        {"Simulation: broken circuit", Test_broken_circuit}
    };
}
