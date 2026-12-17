#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <iostream>
#include <string>
#include <vector>

#include "../circuit/editing.hpp"
#include "../simulation/circuit_builder.hpp"
#include "../simulation/compiler.hpp"
#include "../simulation/event_simulator.hpp"
#include "../test_circuits/counter_project.hpp"
#include "../test_circuits/mini_cpu.hpp"

// Run with "make benchmark". Measures how fast the simulator runs the mini CPU in different sizes.

namespace {
    const double SECONDS_PER_RUN = 0.5;
    const int RUN_COUNT = 3; // The best run counts, because other programs can only make it slower

    void Measure(const std::string& name, sim::EventSimulator& simulator, int gate_count, std::uint64_t half_period) {
        double best_ticks_per_second = 0.0;
        double evaluations_per_tick = 0.0;
        for (int run = 0; run < RUN_COUNT; run++) {
            const std::uint64_t start_tick = simulator.Get_tick();
            const std::uint64_t start_evaluations = simulator.Get_evaluation_count();
            const auto start_time = std::chrono::steady_clock::now();
            double seconds = 0.0;
            while (seconds < SECONDS_PER_RUN) {
                simulator.Run_ticks(20 * half_period);
                seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count();
            }
            const double ticks = static_cast<double>(simulator.Get_tick() - start_tick);
            evaluations_per_tick = static_cast<double>(simulator.Get_evaluation_count() - start_evaluations) / ticks;
            best_ticks_per_second = std::max(best_ticks_per_second, ticks / seconds);
        }

        std::cout << std::format("{:<34}{:>9}{:>9.2f}%{:>13.0f}{:>15.0f}{:>14.1f}",
            name,
            gate_count,
            100.0 * evaluations_per_tick / gate_count,
            best_ticks_per_second,
            best_ticks_per_second / static_cast<double>(2 * half_period),
            best_ticks_per_second * evaluations_per_tick / 1e6
        ) << std::endl;
    }

    void Run_benchmark(const std::string& name, bool bus_wide, int cpu_count, const circuits::MiniCpuSettings& settings) {
        // Build the circuit. All CPUs share the clock, but every CPU has its own program.
        const std::uint64_t half_period = circuits::Get_half_period(settings);
        sim::CircuitBuilder builder;
        const sim::Signal reset = builder.Add_source(1, 1);
        const sim::Signal clock = builder.Add_clock(half_period);
        for (int i = 0; i < cpu_count; i++) {
            const std::vector<std::uint64_t> program = circuits::Create_random_program(settings, static_cast<unsigned int>(i));
            circuits::Build_mini_cpu(builder, bus_wide, settings, program, reset, clock);
        }

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        simulator.Run_ticks(4 * half_period);
        simulator.Set_source(reset.parts[0].node, 0);
        simulator.Run_ticks(200 * half_period); // Warm up
        Measure(name, simulator, builder.Get_gate_count(), half_period);
    }

    // Many 8-bit counters, built from nested modules like in the editor. They all have the same clock.
    void Run_module_benchmark(const std::string& name, int counter_count) {
        circuits::CounterProject counter = circuits::Create_counter_project();
        dCircuit::Module& main = counter.project.modules.at(counter.project.main_module);
        const dCircuit::ComponentSettings settings = main.components.at(counter.counter).settings;
        std::vector<dCircuit::Wire> inputs;
        for (const auto& [id, wire] : main.wires) {
            if (wire.to.component == counter.counter) {
                inputs.push_back(wire);
            }
        }
        for (int i = 1; i < counter_count; i++) {
            const dCircuit::ComponentId id = circuit::Add_component(main, dCircuit::ComponentType::MODULE, {0, 10 * i}, settings);
            for (const dCircuit::Wire& wire : inputs) {
                circuit::Add_wire(counter.project, main, wire.from, circuit::Input_pin(id, wire.to.pin));
            }
        }

        sim::Compiler compiler;
        compiler.Compile(counter.project, "");
        const std::vector<dSim::Node>& nodes = compiler.Get_circuit().nodes;
        const auto gate_count = std::count_if(nodes.begin(), nodes.end(), [](const dSim::Node& node) { return node.kind != dSim::NodeKind::SOURCE && node.kind != dSim::NodeKind::METER; });
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        simulator.Run_ticks(40 * circuits::COUNTER_HALF_PERIOD); // Warm up
        Measure(name, simulator, static_cast<int>(gate_count), circuits::COUNTER_HALF_PERIOD);
    }
}


int main() {
    std::cout << std::format("{:<34}{:>9}{:>10}{:>13}{:>15}{:>14}", "Circuit", "Gates", "Active", "Ticks/s", "CPU cycles/s", "M evals/s") << std::endl;

    std::cout << "Every gate has 1 bit:" << std::endl;
    Run_benchmark("  1 CPU, 8 registers, 16 bit", false, 1, {3, 16});
    Run_benchmark("  1 CPU, 16 registers, 32 bit", false, 1, {4, 32});
    Run_benchmark("  1 CPU, 256 registers, 32 bit", false, 1, {8, 32});
    Run_benchmark("  16 CPUs, 16 registers, 32 bit", false, 16, {4, 32});

    std::cout << "Gates work on whole cables:" << std::endl;
    Run_benchmark("  1 CPU, 8 registers, 16 bit", true, 1, {3, 16});
    Run_benchmark("  1 CPU, 16 registers, 32 bit", true, 1, {4, 32});
    Run_benchmark("  1 CPU, 256 registers, 32 bit", true, 1, {8, 32});
    Run_benchmark("  16 CPUs, 16 registers, 32 bit", true, 16, {4, 32});

    std::cout << "Built from nested modules:" << std::endl;
    Run_module_benchmark("  100 counters, 8 bit", 100);
    Run_module_benchmark("  1000 counters, 8 bit", 1000);
    Run_module_benchmark("  3000 counters, 8 bit", 3000);
    return 0;
}
