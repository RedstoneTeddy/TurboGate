#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_sim_control.hpp"
#include "compiler.hpp"
#include "simulation_thread.hpp"

namespace sim {

    /**
     * @brief The simulation of the open project, how the window uses it: start, stop, flip switches, read values.
     */
    class Simulation {
    public:
        // Compiles the main module. It is paused then. Returns false if the circuit can not run, see Get_problems().
        bool Start(const dCircuit::Project& project, const std::filesystem::path& project_folder);
        void Stop();
        void Run();
        void Pause();
        void Step(std::uint64_t ticks = 1); // Also pauses
        void Set_speed(std::uint64_t ticks_per_second);

        bool Update(); // Call this once per frame. Returns true if there are new values.

        dSim::RunState Get_state() const { return this->state; }
        bool Is_active() const { return this->state != dSim::RunState::STOPPED; }
        std::uint64_t Get_speed() const { return this->speed; }
        std::uint64_t Get_tick() const { return this->snapshot.tick; }
        double Get_measured_speed() const { return this->snapshot.ticks_per_second; }
        const std::vector<dCircuit::Problem>& Get_problems() const { return this->problems; } // Of the last start
        std::uint64_t Get_values_revision() const { return this->values_revision; } // Changes with every new value
        std::uint64_t Get_start_count() const { return this->start_count; } // Changes with every start, so old InstanceIndexes can be thrown away

        // Values. Only use these while it is active.
        Signal Get_signal(InstanceIndex instance, const dCircuit::PinInfo& pin) { return this->compiler.Get_signal(instance, pin); }
        std::uint64_t Read(const Signal& signal) const { return signal.Read(this->snapshot.values.data()); }

        // Switches, buttons and the inputs of the main module. Returns nothing for everything else.
        std::optional<dSim::NodeIndex> Get_source(InstanceIndex instance, const dCircuit::Component& component) const;
        std::uint64_t Get_source_value(dSim::NodeIndex node) const; // What the user wants. The simulation may need a moment to see it.
        void Set_source(dSim::NodeIndex node, std::uint64_t value, bool wait_for_tick = false);

        // Instances
        const ModuleInstance& Get_instance(InstanceIndex instance) const { return this->compiler.Get_instances().at(instance); }
        std::optional<InstanceIndex> Get_child(InstanceIndex instance, dCircuit::ComponentId component) const { return this->compiler.Get_child(instance, component); }
        std::optional<InstanceIndex> Find_instance(dCircuit::ModuleId module_id) const; // The first one, or nothing if the main module does not use it

    private:
        void Send(const dSim::Command& command);

        Compiler compiler;
        std::unique_ptr<SimulationThread> thread; // nullptr = stopped
        dSim::Snapshot snapshot;
        dSim::RunState state = dSim::RunState::STOPPED;
        std::uint64_t speed = 1000;
        std::uint64_t start_count = 0;
        std::uint64_t values_revision = 1;
        std::unordered_map<dSim::NodeIndex, std::uint64_t> source_values; // Only the ones the user has changed
        std::vector<dCircuit::Problem> problems;
    };
}
