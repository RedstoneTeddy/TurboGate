#include "test_tools.hpp"

#include <chrono>
#include <thread>

#include "../circuit/editing.hpp"
#include "../circuit/instances.hpp"
#include "../circuit/pins.hpp"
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
        simulation.Pause();
        Wait(simulation, 50);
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
        simulation.Pause();
        Wait(simulation, 50);
        const std::uint64_t rest = 2 * circuits::COUNTER_HALF_PERIOD - simulation.Get_tick() % (2 * circuits::COUNTER_HALF_PERIOD);
        simulation.Step(rest + 2 * circuits::COUNTER_HALF_PERIOD - 1); // Shortly before a rising edge, so nothing is moving
        Wait(simulation, 50);
        const sim::Signal display = Get_signal(simulation, counter.project, Input_pin(counter.display));
        const std::uint64_t value = simulation.Read(display);
        simulation.Step(2 * circuits::COUNTER_HALF_PERIOD * 10);
        Wait(simulation, 50);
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
        {"Instance numbers", Test_instance_numbers},
        {"Simulation: broken circuit", Test_broken_circuit}
    };
}
