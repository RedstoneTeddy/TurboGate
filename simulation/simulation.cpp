#include "simulation.hpp"

#include <algorithm>
#include <stdexcept>

using dCircuit::ComponentType;
using dSim::RunState;

namespace sim {

    // Starting
    void Simulation::Start(const dCircuit::Project& project, const std::filesystem::path& project_folder) {
        this->Stop();
        this->state = RunState::STARTING;
        this->start_time = SteadyClock::now();
        this->run_when_ready = false;
        this->startup = std::make_unique<Startup>();
        this->startup->project = project;
        this->startup->folder = project_folder;
        this->startup->thread = std::thread([startup = this->startup.get()] { startup->Run(); });
    }

    void Simulation::Startup::Run() { // In the background
        const SteadyClock::time_point start = SteadyClock::now();
        struct Stopped {};
        this->compiler.Set_progress_function([this](double new_progress) {
            this->progress = new_progress;
            if (this->should_stop) {
                throw Stopped();
            }
        });
        try {
            if (this->compiler.Compile(this->project, this->folder)) {
                auto new_simulator = std::make_unique<EventSimulator>();
                new_simulator->Load(this->compiler.Get_circuit());
                this->simulator = std::move(new_simulator);
            }
        } catch (const Stopped&) {
            // Nobody is interested in the result
        } catch (const std::exception& e) { // For example not enough memory
            this->error = e.what();
        }
        this->seconds = std::chrono::duration<double>(SteadyClock::now() - start).count();
        this->is_done = true; // From now on, this thread does not touch anything anymore
    }

    Simulation::Startup::~Startup() {
        this->should_stop = true;
        if (this->thread.joinable()) {
            this->thread.join();
        }
    }

    void Simulation::Finish_start() {
        const std::unique_ptr<Startup> finished = std::move(this->startup);
        finished->thread.join();
        this->start_seconds = finished->seconds;
        this->compiler = std::move(finished->compiler);
        this->compiler.Set_progress_function(nullptr);

        this->problems = this->compiler.Get_problems();
        if (finished->simulator == nullptr) {
            if (!finished->error.empty()) {
                this->problems.push_back(dCircuit::Problem{.message = finished->error, .module_id = finished->project.main_module});
            }
            std::stable_partition(this->problems.begin(), this->problems.end(), [](const dCircuit::Problem& problem) {
                return problem.level == dCircuit::ProblemLevel::CRITICAL; // Real errors first
            });
            this->state = RunState::STOPPED;
            return;
        }

        const std::vector<dSim::Node>& nodes = this->compiler.Get_circuit().nodes;
        this->gate_count = static_cast<std::size_t>(std::count_if(nodes.begin(), nodes.end(), [](const dSim::Node& node) {
            return node.kind != dSim::NodeKind::SOURCE && node.kind != dSim::NodeKind::MEMORY;
        }));
        const auto values = finished->simulator->Get_values();
        this->snapshot = dSim::Snapshot{.values = {values.begin(), values.end()}, .memories = {}};
        this->thread = std::make_unique<SimulationThread>(std::move(finished->simulator));
        this->state = RunState::PAUSED;
        this->start_count++;
        this->values_revision++;
        this->Set_speed(this->speed);
        if (this->run_when_ready) {
            this->Run();
        }
    }

    double Simulation::Get_start_seconds() const {
        return this->startup == nullptr ? this->start_seconds : std::chrono::duration<double>(SteadyClock::now() - this->start_time).count();
    }



    // Controls
    void Simulation::Stop() {
        this->startup.reset();
        this->thread.reset();
        this->source_values.clear();
        this->watched_memories.clear();
        this->state = RunState::STOPPED;
    }

    void Simulation::Run() {
        if (this->state == RunState::STARTING) {
            this->run_when_ready = true;
        } else if (this->state == RunState::PAUSED) {
            this->state = RunState::RUNNING;
            this->Send(dSim::CommandRun{});
        }
    }

    void Simulation::Pause() {
        this->run_when_ready = false;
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
        if (this->startup != nullptr && this->startup->is_done) {
            this->Finish_start();
        }
        if (this->thread == nullptr || !this->thread->Take_snapshot(this->snapshot)) {
            return false;
        }
        this->values_revision++;
        return true;
    }

    void Simulation::Send(const dSim::Command& command) const {
        if (this->thread != nullptr) {
            this->thread->Send(command);
        }
    }



    // Sources
    std::optional<dSim::NodeIndex> Simulation::Get_source(InstanceIndex instance, const dCircuit::Component& component) const {
        const bool is_source = component.type == ComponentType::SWITCH || component.type == ComponentType::BUTTON;
        return is_source ? this->compiler.Get_node(instance, component.id) : std::nullopt;
    }

    std::uint64_t Simulation::Get_source_value(dSim::NodeIndex node) const {
        const auto value = this->source_values.find(node);
        return value == this->source_values.end() ? this->compiler.Get_circuit().start_values.at(node) : value->second;
    }

    void Simulation::Set_source(dSim::NodeIndex node, std::uint64_t value, bool wait_for_tick) {
        this->source_values[node] = value;
        this->Send(dSim::CommandSetSource{node, value, wait_for_tick});
    }



    // RAM and ROM
    std::optional<dSim::NodeIndex> Simulation::Get_memory_node(InstanceIndex instance, const dCircuit::Component& component) const {
        const bool is_memory = component.type == ComponentType::RAM || component.type == ComponentType::ROM;
        return is_memory ? this->compiler.Get_node(instance, component.id) : std::nullopt;
    }

    void Simulation::Watch_memories(const std::vector<dSim::MemoryRange>& ranges) {
        if (this->thread != nullptr && ranges != this->watched_memories) {
            this->watched_memories = ranges;
            this->Send(dSim::CommandWatchMemories{ranges});
        }
    }

    const dSim::MemoryView* Simulation::Get_memory_view(dSim::NodeIndex node) const {
        const auto found = std::find_if(this->snapshot.memories.begin(), this->snapshot.memories.end(), [node](const dSim::MemoryView& view) {
            return view.node == node;
        });
        return found == this->snapshot.memories.end() ? nullptr : &*found;
    }

    dSim::MemoryBlock Simulation::Copy_memory(dSim::NodeIndex node) const {
        if (this->thread == nullptr) {
            throw std::logic_error("Copy_memory: the simulation is not active");
        }
        const auto result = std::make_shared<std::promise<dSim::MemoryBlock>>();
        std::future<dSim::MemoryBlock> memory = result->get_future();
        this->Send(dSim::CommandCopyMemory{node, result});
        return memory.get();
    }



    std::vector<InstanceIndex> Simulation::Find_instances(dCircuit::ModuleId module_id) const {
        std::vector<InstanceIndex> found;
        const std::vector<ModuleInstance>& instances = this->compiler.Get_instances();
        for (InstanceIndex i = 0; i < instances.size(); i++) {
            if (instances[i].module_id == module_id) {
                found.push_back(i);
            }
        }
        return found;
    }
}
