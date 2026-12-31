#include "module_tests.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "compiler.hpp"
#include "event_simulator.hpp"

using dCircuit::ComponentId;
using dCircuit::PinDirection;

// "Library-private" functions
namespace {
    const std::uint64_t MAX_TICKS_PER_STEP = 10000; // If it did not settle until then, it probably never does
    const std::uint64_t TICKS_PER_CHECK = 100;      // For should_stop

    std::string Get_port_name(const dCircuit::Component& port) {
        return port.label.empty() ? "?" : port.label;
    }

    /**
     * @brief One module alone in a new main module, with a switch at every input.
     */
    class TestBench {
    public:
        TestBench(const dCircuit::Project& original, const std::filesystem::path& project_folder, dCircuit::ModuleId module_id) : project(original) {
            dCircuit::Module& main = circuit::Add_module(this->project, "Test");
            this->project.main_module = main.id;
            const ComponentId instance = circuit::Add_component(main, dCircuit::ComponentType::MODULE, {}, dCircuit::ModuleSettings{module_id});

            const dCircuit::Module& module = this->project.modules.at(module_id);
            std::map<ComponentId, ComponentId> switches; // MODULE_INPUT -> its switch
            for (const dCircuit::Component* port : circuit::Get_ports(module, PinDirection::INPUT)) {
                const int bit_width = std::get<dCircuit::PortSettings>(port->settings).bit_width;
                switches[port->id] = circuit::Add_component(main, dCircuit::ComponentType::SWITCH, {}, dCircuit::InteractionSettings{bit_width});
                circuit::Add_wire(this->project, main, circuit::Output_pin(switches[port->id]), circuit::Input_pin(instance, port->id));
            }

            if (!this->compiler.Compile(this->project, project_folder)) {
                for (const dCircuit::Problem& problem : this->compiler.Get_problems()) {
                    if (problem.level == dCircuit::ProblemLevel::CRITICAL) {
                        throw std::runtime_error(problem.message);
                    }
                }
            }
            for (const auto& [port, component] : switches) {
                this->inputs[port] = this->compiler.Get_node(sim::MAIN_INSTANCE, component).value();
            }
            for (const dCircuit::Component* port : circuit::Get_ports(module, PinDirection::OUTPUT)) {
                const dCircuit::PinInfo pin = {{instance, PinDirection::OUTPUT, port->id}, {}, std::get<dCircuit::PortSettings>(port->settings).bit_width, ""};
                this->outputs.push_back({port->id, Get_port_name(*port), this->compiler.Get_signal(sim::MAIN_INSTANCE, pin)});
            }
        }

        std::vector<sim::TestStepResult> Run(const dCircuit::ModuleTest& test, const std::atomic<bool>& should_stop) {
            std::vector<sim::TestStepResult> results;
            sim::EventSimulator simulator;
            simulator.Load(this->compiler.Get_circuit());
            for (const dCircuit::TestStep& step : test.steps) {
                sim::TestStepResult result;
                if (step.Is_wait()) { // The inputs stay as they are
                    Run_step(simulator, step.wait_ticks, should_stop);
                    if (should_stop) {
                        break;
                    }
                    result.tick = simulator.Get_tick();
                    results.push_back(std::move(result));
                    continue;
                }
                for (const auto& [port, node] : this->inputs) {
                    const auto value = step.values.find(port);
                    const std::uint64_t wanted = value == step.values.end() ? 0 : value->second;
                    if (wanted > this->compiler.Get_circuit().nodes.at(node).output_mask) {
                        result.error = std::format("The input value {} has too many bits", wanted);
                    }
                    simulator.Set_source(node, wanted);
                }
                const bool is_ready = Run_step(simulator, test.ticks_per_step, should_stop);
                if (should_stop) {
                    break;
                }
                if (!is_ready && result.error.empty()) {
                    result.error = std::format("Still changing after {} ticks. Choose how many ticks a step takes", MAX_TICKS_PER_STEP);
                }
                result.tick = simulator.Get_tick();
                for (const Output& output : this->outputs) {
                    const std::uint64_t actual = output.signal.Read(simulator.Get_values().data());
                    result.outputs[output.port] = actual;
                    const auto expected = step.values.find(output.port);
                    if (result.error.empty() && expected != step.values.end() && expected->second != actual) {
                        result.error = std::format("{} is {}, expected {}", output.name, actual, expected->second);
                    }
                }
                results.push_back(std::move(result));
            }
            return results;
        }

    private:
        struct Output {
            ComponentId port = 0;
            std::string name;
            sim::Signal signal;
        };

        // wanted_ticks = 0: until nothing changes anymore. Returns false if that never happens.
        // Otherwise exactly so many ticks, so the tick numbers in the results are right. Ticks without changes cost nothing.
        static bool Run_step(sim::EventSimulator& simulator, std::uint64_t wanted_ticks, const std::atomic<bool>& should_stop) {
            const std::uint64_t start = simulator.Get_tick();
            const std::uint64_t max_ticks = wanted_ticks == 0 ? MAX_TICKS_PER_STEP : wanted_ticks;
            while (simulator.Get_tick() - start < max_ticks && !should_stop) {
                if (wanted_ticks == 0 && simulator.Is_settled()) {
                    return true; // More ticks would not change anything either
                }
                const std::uint64_t remaining = max_ticks - (simulator.Get_tick() - start);
                simulator.Run_ticks(simulator.Is_settled() ? remaining : std::min(TICKS_PER_CHECK, remaining)); // Settled: it jumps to the end at once
            }
            return wanted_ticks != 0 || simulator.Is_settled();
        }

        dCircuit::Project project;
        sim::Compiler compiler;
        std::map<ComponentId, dSim::NodeIndex> inputs; // MODULE_INPUT -> the node of its switch
        std::vector<Output> outputs;
    };
}


namespace sim {

    bool ModuleTestResult::Has_passed() const {
        return this->error.empty() && std::all_of(this->steps.begin(), this->steps.end(), [](const TestStepResult& step) { return step.error.empty(); });
    }

    std::vector<ModuleTestResult> Run_module_tests(const dCircuit::Project& project, const std::filesystem::path& project_folder,
                                                   const std::vector<dCircuit::ModuleId>& module_ids, const std::atomic<bool>& should_stop) {
        std::vector<ModuleTestResult> results;
        for (const dCircuit::ModuleId module_id : module_ids) {
            const std::vector<dCircuit::ModuleTest>& tests = project.modules.at(module_id).tests;
            if (tests.empty()) {
                continue;
            }
            std::vector<ModuleTestResult> module_results(tests.size());
            for (std::size_t i = 0; i < tests.size(); i++) {
                module_results[i].module_id = module_id;
                module_results[i].test = i;
            }
            try {
                TestBench bench(project, project_folder, module_id);
                for (std::size_t i = 0; i < tests.size(); i++) {
                    module_results[i].steps = bench.Run(tests[i], should_stop);
                }
            } catch (const std::exception& e) { // The module is broken, so this is true for all of its tests
                for (ModuleTestResult& result : module_results) {
                    result.error = e.what();
                }
            }
            if (should_stop) {
                break; // The last results are not complete
            }
            results.insert(results.end(), module_results.begin(), module_results.end());
        }
        return results;
    }
}
