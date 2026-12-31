#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../data_classes/data_sim_control.hpp"
#include "circuit_builder.hpp"
#include "simulator.hpp"

namespace sim {

    /**
     * @brief Runs a simulator in its own thread, so a slow circuit never blocks the window.
     *
     * It starts paused. The destructor stops the thread.
     * Breakpoints are signals: when one of them changes from 0 to something else, the thread pauses itself right after that tick.
     */
    class SimulationThread {
    public:
        explicit SimulationThread(std::unique_ptr<Simulator> new_simulator, std::vector<Signal> new_breakpoints = {}); // With a loaded circuit
        ~SimulationThread();
        SimulationThread(const SimulationThread&) = delete;
        SimulationThread& operator=(const SimulationThread&) = delete;

        std::unique_ptr<Simulator> Stop(); // Ends the thread and gives you the simulator. Nothing else works after this.

        void Send(const dSim::Command& command); // Never waits for the simulation

        // Gives you the newest values and asks for the next ones. Never waits for the simulation.
        // Returns false if there is nothing new, "snapshot" does not change then.
        bool Take_snapshot(dSim::Snapshot& snapshot);

    private:
        using Clock = std::chrono::steady_clock;

        // Only used by the simulation thread
        void Run();
        bool Wait_for_work(std::vector<dSim::Command>& new_commands); // Until there are commands or the next tick has to be done. Returns false if the thread should stop
        void Do_command(const dSim::Command& command);
        void Run_batch();       // A few ticks, if there are any to do
        void Update_snapshot(); // Only if the window wants one and there is something new
        std::uint64_t Get_due_ticks(Clock::time_point now); // How many ticks have to be done right now
        void Run_ticks(std::uint64_t count);
        void Run_checked_ticks(std::uint64_t count); // Tick by tick if there are breakpoints
        bool Check_breakpoints();                    // After a tick. Returns true if it has paused
        void Copy_watched_memories(std::vector<dSim::MemoryView>& views) const;
        void Copy_screens(std::vector<dSim::ScreenImage>& images) const;
        void Measure_speed(Clock::time_point now);
        void Restart_timing();
        void Save_disks(Clock::time_point now); // When it is paused, and at most once a second while it runs

        std::unique_ptr<Simulator> simulator;
        bool is_running = false;
        std::uint64_t speed = dSim::UNLIMITED_SPEED;
        std::uint64_t steps_left = 0;
        bool has_new_values = false; // Since the last snapshot
        std::vector<dSim::CommandSetSource> waiting_sources; // They change after the next tick
        std::vector<Signal> breakpoints;
        std::vector<bool> breakpoint_was_on;                 // One per breakpoint, after the last tick
        std::uint64_t breakpoint_hits = 0;
        std::size_t last_breakpoint = 0;
        std::vector<dSim::MemoryRange> watched_memories;
        dSim::MeterRequest watched_meters;
        std::uint64_t batch_size = 1;                        // The most ticks until we look at the commands again
        Clock::time_point next_wake_up;                      // When the next ticks have to be done
        Clock::time_point timing_start;                      // For limited speed: when we started counting...
        std::uint64_t timing_ticks = 0;                      // ...and how many ticks we did since then
        Clock::time_point measure_start;
        std::uint64_t measure_start_tick = 0;
        double measured_speed = 0.0;
        Clock::time_point last_disk_save;
        std::uint64_t disk_errors = 0;
        std::string last_disk_error;

        // Shared, only use them with the mutex
        std::mutex mutex;
        std::condition_variable wake_up;
        std::vector<dSim::Command> commands;
        dSim::Snapshot shared_snapshot;
        bool snapshot_is_wanted = true;
        bool snapshot_is_ready = false;
        bool should_stop = false;

        std::thread thread; // The last one, so everything else exists when it starts
    };
}
