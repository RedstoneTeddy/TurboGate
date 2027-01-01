#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_sim_control.hpp"
#include "compiler.hpp"
#include "event_simulator.hpp"
#include "meter_list.hpp"
#include "simulation_thread.hpp"

namespace sim {

    // A keypad that the real keyboard presses, see Simulation::Find_keyboard_keypads
    struct KeyboardKeypad {
        InstanceIndex instance = MAIN_INSTANCE;
        dCircuit::ComponentId component = 0;
        dSim::NodeIndex node = dSim::ZERO_NODE;
        std::vector<std::string> labels;
        std::vector<std::optional<std::uint64_t>> codes; // One per label
    };

    // A lamp with "pause when on" in one instance
    struct Breakpoint {
        InstanceIndex instance = MAIN_INSTANCE;
        dCircuit::ComponentId lamp = 0;
        std::uint64_t tick = 0; // When it paused the simulation, see Simulation::Get_last_breakpoint
    };

    /**
     * @brief The simulation of the open project, how the window uses it: start, stop, flip switches, read values.
     */
    class Simulation {
    public:
        // Compiles the main module in the background. Update() notices when it is done. Then the simulation is paused,
        // or stopped again if the circuit can not run, see Get_problems().
        void Start(const dCircuit::Project& project, const std::filesystem::path& project_folder);
        void Stop(); // Also works while it is starting
        void Run();  // While it is starting: runs as soon as it is ready
        void Pause();
        void Step(std::uint64_t ticks = 1); // Also pauses
        void Set_speed(std::uint64_t ticks_per_second);

        bool Update(); // Call this once per frame. Returns true if there are new values.

        dSim::RunState Get_state() const { return this->state; }
        bool Is_active() const { return this->state == dSim::RunState::PAUSED || this->state == dSim::RunState::RUNNING; }
        bool Can_edit() const { return this->state == dSim::RunState::STOPPED; }
        double Get_start_progress() const { return this->startup == nullptr ? 1.0 : this->startup->progress.load(); } // From 0 to 1
        double Get_start_seconds() const; // How long the last start took, or how long it takes already
        std::size_t Get_gate_count() const { return this->gate_count; }
        std::uint64_t Get_speed() const { return this->speed; }
        std::uint64_t Get_tick() const { return this->snapshot.tick; }
        double Get_measured_speed() const { return this->snapshot.ticks_per_second; }
        const std::vector<dCircuit::Problem>& Get_problems() const { return this->problems; } // Of the last start
        std::uint64_t Get_values_revision() const { return this->values_revision; } // Changes with every new value
        std::uint64_t Get_start_count() const { return this->start_count; } // Changes with every start, so old InstanceIndexes can be thrown away

        // Values. Only use these while it is active.
        Signal Get_signal(InstanceIndex instance, const dCircuit::PinInfo& pin) { return this->compiler.Get_signal(instance, pin); }
        std::uint64_t Read(const Signal& signal) const { return signal.Read(this->snapshot.values.data()); }

        // What the user can click on: switches and buttons. Returns nothing for everything else.
        std::optional<dSim::NodeIndex> Get_source(InstanceIndex instance, const dCircuit::Component& component) const;
        std::uint64_t Get_source_value(dSim::NodeIndex node) const; // What the user wants. The simulation may need a moment to see it.
        void Set_source(dSim::NodeIndex node, std::uint64_t value, bool wait_for_tick = false);

        // Keypads. The code comes from circuit::Get_key_codes
        std::optional<dSim::NodeIndex> Get_keypad_node(InstanceIndex instance, const dCircuit::Component& component) const; // Nothing for everything else
        void Press_key(dSim::NodeIndex node, std::uint64_t code);
        // The keypads with "use the keyboard", in every instance of their module. The project must be the one that was started.
        std::vector<KeyboardKeypad> Find_keyboard_keypads(const dCircuit::Project& project) const;

        // RAM and ROM
        std::optional<dSim::NodeIndex> Get_memory_node(InstanceIndex instance, const dCircuit::Component& component) const; // Nothing for everything else
        void Watch_memories(const std::vector<dSim::MemoryRange>& ranges); // Call it as often as you want. It takes a moment until the new words are there
        const dSim::MemoryView* Get_memory_view(dSim::NodeIndex node) const; // The first watched range of this memory. nullptr = not watched, or not there yet
        std::optional<std::uint64_t> Get_memory_word(dSim::NodeIndex node, std::uint64_t address) const; // From any watched range. Nothing = not watched, or not there yet
        dSim::MemoryBlock Copy_memory(dSim::NodeIndex node) const;           // Everything. Waits for the simulation, usually a few ms

        // What a screen shows. nullptr = not a screen, or not there yet
        const dSim::ScreenImage* Get_screen(InstanceIndex instance, const dCircuit::Component& component) const;

        // Signal meters. The recordings are still there after the simulation was stopped, until the next start.
        const std::vector<MeterInfo>& Get_meters() const { return this->meters; }
        std::uint64_t Get_recorded_ticks() const { return this->Is_active() ? this->snapshot.tick : this->recorded_ticks; } // Everything before this tick is known
        void Watch_meters(const dSim::MeterRequest& request); // Like Watch_memories
        const dSim::MeterView* Get_meter_view(dSim::NodeIndex node) const; // nullptr = not watched, or not there yet
        void Forget_meters(); // For another project

        // Breakpoints: lamps with "pause when on". Then the simulation pauses by itself.
        std::size_t Get_breakpoint_count() const { return this->breakpoints.size(); } // In all instances
        std::uint64_t Get_breakpoint_hits() const { return this->breakpoint_hits; } // Grows each time one pauses the simulation
        std::optional<Breakpoint> Get_last_breakpoint() const { return this->last_breakpoint; }

        // Disks are saved by the simulation. If that fails, you get the error once.
        std::optional<std::string> Take_disk_error() { return std::exchange(this->disk_error, std::nullopt); }

        // Instances
        const ModuleInstance& Get_instance(InstanceIndex instance) const { return this->compiler.Get_instances().at(instance); }
        std::optional<InstanceIndex> Get_child(InstanceIndex instance, dCircuit::ComponentId component) const { return this->compiler.Get_child(instance, component); }
        std::vector<InstanceIndex> Find_instances(dCircuit::ModuleId module_id) const; // All of them. Empty if the main module does not use it

    private:
        using SteadyClock = std::chrono::steady_clock;

        struct Startup { // Everything the background thread needs. The destructor stops it.
            dCircuit::Project project; // A copy, because the user can already edit the original again after Stop()
            std::filesystem::path folder;
            Compiler compiler;
            std::unique_ptr<EventSimulator> simulator; // nullptr = the circuit can not run
            std::string error;
            double seconds = 0.0; // How long it took
            std::atomic<double> progress = 0.0;
            std::atomic<bool> should_stop = false;
            std::atomic<bool> is_done = false;
            std::thread thread;

            void Run();
            ~Startup();
        };

        void Finish_start();
        void Report_unsettled(const std::vector<dSim::NodeIndex>& nodes); // One problem for each module
        void Send(const dSim::Command& command) const;

        std::unique_ptr<Startup> startup; // Only while it is starting
        SteadyClock::time_point start_time;
        double start_seconds = 0.0;
        bool run_when_ready = false;
        std::size_t gate_count = 0;

        Compiler compiler;
        std::unique_ptr<SimulationThread> thread; // nullptr = stopped
        dSim::Snapshot snapshot;
        dSim::RunState state = dSim::RunState::STOPPED;
        std::uint64_t speed = 1000;
        std::uint64_t start_count = 0;
        std::uint64_t values_revision = 1;
        std::vector<dSim::MemoryRange> watched_memories;
        std::vector<MeterInfo> meters;
        dSim::MeterRequest watched_meters;
        std::unordered_map<dSim::NodeIndex, MeterRecording> recordings; // Only while it is stopped. Before that, the simulator has them.
        std::vector<dSim::MeterView> recorded_views;
        std::uint64_t recorded_ticks = 0;
        std::unordered_map<dSim::NodeIndex, std::uint64_t> source_values; // Only the ones the user has changed
        std::vector<dCircuit::Problem> problems;
        std::vector<Breakpoint> breakpoints; // In the same order as the thread has them
        std::uint64_t breakpoint_hits = 0;
        std::optional<Breakpoint> last_breakpoint;
        std::uint64_t disk_errors = 0; // As in the snapshot
        std::optional<std::string> disk_error;
    };
}
