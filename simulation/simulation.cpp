#include "simulation.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "../circuit/keypad.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"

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
            if (this->compiler.Compile(std::move(this->project), this->folder)) {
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
                this->problems.push_back(dCircuit::Problem{.message = finished->error, .module_id = this->compiler.Get_project().main_module});
            }
            circuit::Sort_by_level(this->problems);
            this->state = RunState::STOPPED;
            return;
        }

        this->gate_count = Count_gates(this->compiler.Get_circuit());
        const auto values = finished->simulator->Get_values();
        this->snapshot = dSim::Snapshot{.values = {values.begin(), values.end()}, .memories = {}, .meters = {}, .screens = {}};
        this->Forget_meters(); // The ones of the last simulation
        if (!this->compiler.Get_circuit().meters.empty()) { // Otherwise nobody needs all these names
            this->meters = Find_meters(this->compiler.Get_project(), this->compiler.Get_instances());
        }
        this->Report_unsettled(finished->simulator->Get_unsettled_nodes());

        // Lamps with "pause when on", in every instance
        this->breakpoints.clear();
        this->breakpoint_hits = 0;
        this->disk_errors = 0;
        this->last_breakpoint.reset();
        std::vector<Signal> breakpoint_signals;
        const dCircuit::Project& project = this->compiler.Get_project();
        for (InstanceIndex instance = 0; instance < this->compiler.Get_instances().size(); instance++) {
            const dCircuit::Module& module = project.modules.at(this->compiler.Get_instances()[instance].module_id);
            for (const auto& [id, component] : module.components) {
                const auto* lamp = std::get_if<dCircuit::InteractionSettings>(&component.settings);
                if (component.type == ComponentType::LAMP && lamp != nullptr && lamp->pauses) {
                    this->breakpoints.push_back({instance, id, 0});
                    breakpoint_signals.push_back(this->compiler.Get_signal(instance, circuit::Get_pins(project, component).at(0)));
                }
            }
        }
        this->thread = std::make_unique<SimulationThread>(std::move(finished->simulator), std::move(breakpoint_signals));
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
            if (const std::vector<std::string> errors = simulator->Save_disks(); !errors.empty()) { // Usually the thread has already saved everything
                this->disk_error = errors.front();
            }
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
        if (this->snapshot.breakpoint_hits != this->breakpoint_hits) { // The thread has paused by itself
            this->breakpoint_hits = this->snapshot.breakpoint_hits;
            this->last_breakpoint = this->breakpoints.at(this->snapshot.last_breakpoint);
            this->last_breakpoint->tick = this->snapshot.tick;
            if (this->state == RunState::RUNNING) {
                this->state = RunState::PAUSED;
            }
        }
        if (this->snapshot.disk_errors != this->disk_errors) {
            this->disk_errors = this->snapshot.disk_errors;
            this->disk_error = this->snapshot.last_disk_error;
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



    // Keypads
    std::optional<dSim::NodeIndex> Simulation::Get_keypad_node(InstanceIndex instance, const dCircuit::Component& component) const {
        return component.type == ComponentType::KEYPAD ? this->compiler.Get_node(instance, component.id) : std::nullopt;
    }

    void Simulation::Press_key(dSim::NodeIndex node, std::uint64_t code) {
        this->Send(dSim::CommandPressKey{node, code});
    }

    std::vector<KeyboardKeypad> Simulation::Find_keyboard_keypads(const dCircuit::Project& project) const {
        std::vector<KeyboardKeypad> found;
        if (!this->Is_active()) {
            return found;
        }
        for (const auto& [module_id, module] : project.modules) {
            for (const auto& [component_id, component] : module.components) {
                const auto* settings = std::get_if<dCircuit::KeypadSettings>(&component.settings);
                if (settings == nullptr || !settings->use_keyboard) {
                    continue;
                }
                for (const InstanceIndex instance : this->Find_instances(module_id)) {
                    if (const auto node = this->Get_keypad_node(instance, component)) {
                        found.push_back({instance, component_id, *node, circuit::Get_key_labels(*settings), circuit::Get_key_codes(*settings)});
                    }
                }
            }
        }
        return found;
    }



    // RAM and ROM
    std::optional<dSim::NodeIndex> Simulation::Get_memory_node(InstanceIndex instance, const dCircuit::Component& component) const {
        return dCircuit::Is_memory(component.type) ? this->compiler.Get_node(instance, component.id) : std::nullopt;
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

    std::optional<std::uint64_t> Simulation::Get_memory_word(dSim::NodeIndex node, std::uint64_t address) const {
        for (const dSim::MemoryView& view : this->snapshot.memories) {
            if (view.node == node && address >= view.first_address && address - view.first_address < view.words.size()) {
                return view.words[address - view.first_address];
            }
        }
        return std::nullopt;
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



    const dSim::ScreenImage* Simulation::Get_screen(InstanceIndex instance, const dCircuit::Component& component) const {
        if (component.type != ComponentType::SCREEN) {
            return nullptr;
        }
        const dSim::NodeIndex node = this->compiler.Get_node(instance, component.id).value_or(dSim::ZERO_NODE); // ZERO_NODE is never a screen
        const auto found = std::find_if(this->snapshot.screens.begin(), this->snapshot.screens.end(), [node](const dSim::ScreenImage& screen) { return screen.node == node; });
        return found == this->snapshot.screens.end() ? nullptr : &*found;
    }



    // Signal meters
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



    // Instances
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
