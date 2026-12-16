#include "simulation.hpp"

#include <algorithm>

#include "event_simulator.hpp"

using dCircuit::ComponentType;
using dSim::RunState;

namespace sim {

    bool Simulation::Start(const dCircuit::Project& project, const std::filesystem::path& project_folder) {
        this->Stop();
        const bool can_run = this->compiler.Compile(project, project_folder);
        this->problems = this->compiler.Get_problems();
        if (!can_run) {
            std::stable_partition(this->problems.begin(), this->problems.end(), [](const dCircuit::Problem& problem) {
                return problem.level == dCircuit::ProblemLevel::CRITICAL; // Real errors first
            });
            return false;
        }
        auto simulator = std::make_unique<EventSimulator>();
        simulator->Load(this->compiler.Get_circuit());

        this->snapshot = dSim::Snapshot{.values = {simulator->Get_values().begin(), simulator->Get_values().end()}};
        this->thread = std::make_unique<SimulationThread>(std::move(simulator));
        this->state = RunState::PAUSED;
        this->start_count++;
        this->values_revision++;
        this->Set_speed(this->speed);
        return true;
    }

    void Simulation::Stop() {
        this->thread.reset();
        this->source_values.clear();
        this->state = RunState::STOPPED;
    }

    void Simulation::Run() {
        if (this->state == RunState::PAUSED) {
            this->state = RunState::RUNNING;
            this->Send(dSim::CommandRun{});
        }
    }

    void Simulation::Pause() {
        if (this->state == RunState::RUNNING) {
            this->state = RunState::PAUSED;
            this->Send(dSim::CommandPause{});
        }
    }

    void Simulation::Step(std::uint64_t ticks) {
        this->Pause();
        this->Send(dSim::CommandStep{ticks});
    }

    void Simulation::Set_speed(std::uint64_t ticks_per_second) {
        this->speed = ticks_per_second;
        this->Send(dSim::CommandSetSpeed{ticks_per_second});
    }

    bool Simulation::Update() {
        if (this->thread == nullptr || !this->thread->Take_snapshot(this->snapshot)) {
            return false;
        }
        this->values_revision++;
        return true;
    }

    void Simulation::Send(const dSim::Command& command) {
        if (this->thread != nullptr) {
            this->thread->Send(command);
        }
    }



    // Sources
    std::optional<dSim::NodeIndex> Simulation::Get_source(InstanceIndex instance, const dCircuit::Component& component) const {
        const bool is_source = component.type == ComponentType::SWITCH || component.type == ComponentType::BUTTON || component.type == ComponentType::MODULE_INPUT;
        return is_source ? this->compiler.Get_node(instance, component.id) : std::nullopt; // Other MODULE_INPUTs have no node
    }

    std::uint64_t Simulation::Get_source_value(dSim::NodeIndex node) const {
        const auto value = this->source_values.find(node);
        return value == this->source_values.end() ? this->compiler.Get_circuit().start_values.at(node) : value->second;
    }

    void Simulation::Set_source(dSim::NodeIndex node, std::uint64_t value, bool wait_for_tick) {
        this->source_values[node] = value;
        this->Send(dSim::CommandSetSource{node, value, wait_for_tick});
    }



    std::optional<InstanceIndex> Simulation::Find_instance(dCircuit::ModuleId module_id) const {
        const std::vector<ModuleInstance>& instances = this->compiler.Get_instances();
        const auto found = std::find_if(instances.begin(), instances.end(), [module_id](const ModuleInstance& instance) {
            return instance.module_id == module_id;
        });
        return found == instances.end() ? std::nullopt : std::optional(static_cast<InstanceIndex>(found - instances.begin()));
    }
}
