#include "simulation.hpp"

#include <algorithm>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

#include "../circuit/instances.hpp"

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
            return node.kind != dSim::NodeKind::SOURCE && node.kind != dSim::NodeKind::MEMORY && node.kind != dSim::NodeKind::METER;
        }));
        const auto values = finished->simulator->Get_values();
        this->snapshot = dSim::Snapshot{.values = {values.begin(), values.end()}, .memories = {}, .meters = {}};
        this->Forget_meters(); // The ones of the last simulation
        this->Find_meters(finished->project);
        this->Report_unsettled(finished->simulator->Get_unsettled_nodes());
        this->thread = std::make_unique<SimulationThread>(std::move(finished->simulator));
        this->state = RunState::PAUSED;
        this->start_count++;
        this->values_revision++;
        this->Set_speed(this->speed);
        if (this->run_when_ready) {
            this->Run();
        }
    }

    void Simulation::Report_unsettled(const std::vector<dSim::NodeIndex>& nodes) {
        if (nodes.empty()) {
            return;
        }
        std::map<dCircuit::ModuleId, std::set<dCircuit::ComponentId>> components;
        for (const ModuleInstance& instance : this->compiler.Get_instances()) {
            for (const auto& [component, node] : instance.nodes) {
                if (std::binary_search(nodes.begin(), nodes.end(), node)) {
                    components[instance.module_id].insert(component);
                }
            }
        }
        for (const auto& [module_id, ids] : components) {
            this->problems.push_back(dCircuit::Problem{
                dCircuit::ProblemLevel::WARNING, "These signals never settle at the start, for example because a NOT is connected to itself",
                module_id, *ids.begin(), 0, {std::next(ids.begin()), ids.end()}
            });
        }
    }

    double Simulation::Get_start_seconds() const {
        return this->startup == nullptr ? this->start_seconds : std::chrono::duration<double>(SteadyClock::now() - this->start_time).count();
    }



    // Controls
    void Simulation::Stop() {
        this->startup.reset();
        if (this->thread != nullptr) { // Keep the recordings, so the user can look at them
            const std::unique_ptr<Simulator> simulator = this->thread->Stop();
            this->recorded_ticks = simulator->Get_tick();
            for (MeterRecording& recording : simulator->Take_meters()) {
                const dSim::NodeIndex node = recording.Get_node();
                this->recordings.emplace(node, std::move(recording));
            }
            this->watched_meters = {}; // So the next request is not ignored
            this->thread.reset();
        }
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



    // Signal meters
    void Simulation::Find_meters(const dCircuit::Project& project) {
        if (this->compiler.Get_circuit().meters.empty()) {
            return; // Nobody needs all these names
        }
        const std::vector<ModuleInstance>& instances = this->compiler.Get_instances();
        std::unordered_map<InstanceIndex, std::string> places = {{MAIN_INSTANCE, ""}};
        const std::function<const std::string&(InstanceIndex)> get_place = [&](InstanceIndex index) -> const std::string& {
            if (const auto known = places.find(index); known != places.end()) {
                return known->second;
            }
            const ModuleInstance& instance = instances[index];
            const dCircuit::Module& parent = project.modules.at(instances[instance.parent].module_id);
            const auto numbers = circuit::Get_instance_numbers(parent);
            const auto number = numbers.find(instance.component);
            const std::string title = circuit::Get_instance_title(project, parent.components.at(instance.component), number == numbers.end() ? 0 : number->second);
            return places[index] = get_place(instance.parent) + title + " > ";
        };

        std::unordered_map<dCircuit::ModuleId, std::vector<const dCircuit::Component*>> module_meters;
        for (const auto& [id, module] : project.modules) {
            std::vector<const dCircuit::Component*>& found = module_meters[id];
            for (const auto& [component_id, component] : module.components) {
                if (component.type == ComponentType::METER) {
                    found.push_back(&component);
                }
            }
            std::sort(found.begin(), found.end(), [](const dCircuit::Component* left, const dCircuit::Component* right) {
                return std::tie(left->pos.y, left->pos.x, left->id) < std::tie(right->pos.y, right->pos.x, right->id);
            });
        }
        const auto get_name = [](const dCircuit::Module& module, const dCircuit::Component& meter) -> std::string {
            if (!meter.label.empty()) {
                return meter.label;
            }
            for (const auto& [id, wire] : module.wires) { // Maybe at least the cable has a name
                if (wire.to.component == meter.id && !wire.label.empty()) {
                    return wire.label;
                }
            }
            return "Meter";
        };
        for (InstanceIndex i = 0; i < instances.size(); i++) {
            for (const dCircuit::Component* meter : module_meters.at(instances[i].module_id)) {
                const int bit_width = std::get<dCircuit::InteractionSettings>(meter->settings).bit_width;
                this->meters.push_back(MeterInfo{instances[i].nodes.at(meter->id), bit_width, get_name(project.modules.at(instances[i].module_id), *meter), get_place(i)});
            }
        }
    }

    void Simulation::Forget_meters() {
        this->meters.clear();
        this->watched_meters = {};
        this->recordings.clear();
        this->recorded_views.clear();
        this->recorded_ticks = 0;
    }

    void Simulation::Watch_meters(const dSim::MeterRequest& request) {
        if (request == this->watched_meters) {
            return;
        }
        this->watched_meters = request;
        if (this->thread != nullptr) {
            this->Send(dSim::CommandWatchMeters{request});
        } else {
            this->recorded_views = Get_meter_views(request, this->recorded_ticks, [this](dSim::NodeIndex node) -> const MeterRecording& { return this->recordings.at(node); });
        }
    }

    const dSim::MeterView* Simulation::Get_meter_view(dSim::NodeIndex node) const {
        const std::vector<dSim::MeterView>& views = this->thread != nullptr ? this->snapshot.meters : this->recorded_views;
        const auto found = std::find_if(views.begin(), views.end(), [node](const dSim::MeterView& view) { return view.node == node; });
        return found == views.end() ? nullptr : &*found;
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
