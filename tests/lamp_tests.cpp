#include "test_tools.hpp"

#include <chrono>
#include <thread>

#include "../circuit/editing.hpp"
#include "../circuit/module_json.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../renderer/live_scene.hpp"
#include "../simulation/simulation.hpp"

// Tests for lamps: color lamps and breakpoints

using circuit::Add_component;
using circuit::Add_module;
using circuit::Add_wire;
using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::InteractionSettings;

namespace {

    std::string Check_component(ComponentType type, const InteractionSettings& settings) {
        dCircuit::Component component;
        component.type = type;
        component.settings = settings;
        return circuit::Check_settings(component);
    }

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

    void Test_rules() {
        Check("A color lamp with 12 bits", Check_component(ComponentType::LAMP, {12, true, false}).empty());
        Check("A color lamp needs 12 bits", Check_component(ComponentType::LAMP, {8, true, false}).contains("12 bits"));
        Check("A breakpoint lamp", Check_component(ComponentType::LAMP, {1, false, true}).empty() && Check_component(ComponentType::LAMP, {12, true, true}).empty());
        Check("Only lamps show colors", Check_component(ComponentType::SWITCH, {12, true, false}).contains("Only a Lamp"));
        Check("Only number displays show hex", Check_component(ComponentType::NUMBER_DISPLAY, {8, false, false, true}).empty()
              && Check_component(ComponentType::LAMP, {8, false, false, true}).contains("Only a Number Display"));
        Check("Only lamps pause", Check_component(ComponentType::NUMBER_DISPLAY, {1, false, true}).contains("Only a Lamp"));
        dCircuit::Component lamp;
        lamp.type = ComponentType::LAMP;
        lamp.settings = InteractionSettings{12, true, false};
        const dCircuit::Project project;
        Check_equal("The pin of a color lamp", static_cast<std::uint64_t>(circuit::Get_pins(project, lamp).at(0).bit_width), 12);
    }

    void Test_colors() {
        const auto is = [](std::uint64_t value, int r, int g, int b) {
            const render::Color color = render::Get_lamp_color(value);
            return color.r == r && color.g == g && color.b == b && color.a == 255;
        };
        Check("Black", is(0x000, 0, 0, 0));
        Check("White", is(0xFFF, 255, 255, 255));
        Check("Red, green and blue", is(0xF00, 255, 0, 0) && is(0x0F0, 0, 255, 0) && is(0x00F, 0, 0, 255));
        Check("Between", is(0x8A1, 136, 170, 17));
    }

    void Test_saving() {
        dCircuit::Module module;
        module.id = 1;
        module.name = "Main";
        const ComponentId color = Add_component(module, ComponentType::LAMP, {0, 0}, InteractionSettings{12, true, true});
        const ComponentId normal = Add_component(module, ComponentType::LAMP, {0, 5}, InteractionSettings{1});
        const dCircuit::Module loaded = circuit::Text_to_module(circuit::Module_to_text(module));
        Check("Color and breakpoint are saved", loaded.components.at(color).settings == module.components.at(color).settings);
        Check("A normal lamp", loaded.components.at(normal).settings == module.components.at(normal).settings);
        module.components.erase(color);
        Check("Normal lamps stay short", !circuit::Module_to_text(module).contains("is_color") && !circuit::Module_to_text(module).contains("pauses"));
    }

    // Clock -> lamp with a breakpoint. Also counts the breakpoints in a module that is used twice.
    struct BreakpointProject {
        dCircuit::Project project;
        ComponentId lamp = 0;
        dCircuit::ModuleId main_id = 0;
    };
    BreakpointProject Make_project(bool pauses) {
        BreakpointProject result;
        dCircuit::Module& main = Add_module(result.project, "Main");
        result.main_id = main.id;
        result.project.main_module = main.id;
        const ComponentId clock = Add_component(main, ComponentType::CLOCK, {0, 0}, dCircuit::ClockSettings{5});
        result.lamp = Add_component(main, ComponentType::LAMP, {10, 0}, InteractionSettings{1, false, pauses});
        Add_wire(result.project, main, Output_pin(clock), Input_pin(result.lamp));

        dCircuit::Module& inner = Add_module(result.project, "Inner");
        const ComponentId input = Add_component(inner, ComponentType::MODULE_INPUT, {0, 0}, dCircuit::PortSettings{1, 0}, "in");
        const ComponentId inner_lamp = Add_component(inner, ComponentType::LAMP, {10, 0}, InteractionSettings{1, false, pauses});
        Add_wire(result.project, inner, Output_pin(input), Input_pin(inner_lamp));
        dCircuit::Module& main_again = result.project.modules.at(result.main_id);
        for (int i = 0; i < 2; i++) {
            const ComponentId module = Add_component(main_again, ComponentType::MODULE, {20, i * 10}, dCircuit::ModuleSettings{inner.id});
            Add_wire(result.project, main_again, Output_pin(clock), Input_pin(module, input));
        }
        return result;
    }

    void Start(sim::Simulation& simulation, const dCircuit::Project& project) {
        simulation.Start(project, "");
        Wait_until("the start", simulation, [&] { return simulation.Is_active(); });
        simulation.Set_speed(dSim::UNLIMITED_SPEED);
    }

    void Test_breakpoint() {
        BreakpointProject breakpoints = Make_project(true);
        sim::Simulation simulation;
        Start(simulation, breakpoints.project);
        Check_equal("Every lamp in every instance", simulation.Get_breakpoint_count(), 3);
        const dCircuit::Module& main = breakpoints.project.modules.at(breakpoints.main_id);
        const sim::Signal lamp = simulation.Get_signal(sim::MAIN_INSTANCE, circuit::Get_pins(breakpoints.project, main.components.at(breakpoints.lamp)).at(0));

        simulation.Run();
        Wait_until("the breakpoint", simulation, [&] { return simulation.Get_breakpoint_hits() == 1; });
        const std::uint64_t first_tick = simulation.Get_tick();
        Check("It is paused", simulation.Get_state() == dSim::RunState::PAUSED);
        Check_equal("The lamp is on", simulation.Read(lamp), 1);
        Check("It knows the tick", simulation.Get_last_breakpoint() && simulation.Get_last_breakpoint()->tick == first_tick);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        simulation.Update();
        Check_equal("It stays paused", simulation.Get_tick(), first_tick);

        simulation.Run(); // The lamp stays on for a while: only the next time it turns on counts
        Wait_until("the second breakpoint", simulation, [&] { return simulation.Get_breakpoint_hits() == 2; });
        Check_equal("One period later", simulation.Get_tick() - first_tick, 10);

        simulation.Step(1000); // Also a long step stops there
        Wait_until("the third breakpoint", simulation, [&] { return simulation.Get_breakpoint_hits() == 3; });
        Check_equal("The step stopped", simulation.Get_tick() - first_tick, 20);
        simulation.Stop();

        // Without breakpoints, the tick before was still off
        sim::Simulation without;
        Start(without, Make_project(false).project);
        Check_equal("No breakpoints", without.Get_breakpoint_count(), 0);
        const std::uint64_t before = first_tick - 1;
        without.Step(before);
        Wait_until("the steps", without, [&] { return without.Get_tick() == before; });
        Check_equal("The tick before, the lamp was off", without.Read(without.Get_signal(sim::MAIN_INSTANCE,
            circuit::Get_pins(breakpoints.project, main.components.at(breakpoints.lamp)).at(0))), 0);
        without.Stop();
    }
}


std::vector<Test> Get_lamp_tests() {
    return {
        {"Lamp: rules", Test_rules},
        {"Lamp: colors", Test_colors},
        {"Lamp: saving", Test_saving},
        {"Lamp: breakpoints", Test_breakpoint}
    };
}
