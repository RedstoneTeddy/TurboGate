#pragma once

#include <cstdint>
#include <variant>
#include <vector>

#include "data_simulation.hpp"

// What the window and the simulation thread tell each other.
// See docs/PLAN.md, chapter 6.

namespace dSim {

    enum class RunState : std::uint8_t {
        STOPPED,  // There is no simulation, and the circuit can be edited
        STARTING, // The circuit is compiled in the background
        PAUSED,
        RUNNING
    };

    const std::uint64_t UNLIMITED_SPEED = 0;

    // Window -> simulation
    struct CommandRun {};
    struct CommandPause {}; // Also cancels steps that are not done yet
    struct CommandStep { std::uint64_t ticks = 1; };
    struct CommandSetSpeed { std::uint64_t ticks_per_second = UNLIMITED_SPEED; };
    struct CommandSetSource {
        NodeIndex node = ZERO_NODE;
        std::uint64_t value = 0;
        bool wait_for_tick = false; // Keep the old value for at least one tick, so even the shortest click on a button is seen
    };

    using Command = std::variant<CommandRun, CommandPause, CommandStep, CommandSetSpeed, CommandSetSource>;

    // Simulation -> window
    struct Snapshot {
        std::vector<std::uint64_t> values; // One per node
        std::uint64_t tick = 0;
        double ticks_per_second = 0.0; // Measured, not the setting
    };
}
