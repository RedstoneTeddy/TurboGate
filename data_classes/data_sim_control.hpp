#pragma once

#include <cstdint>
#include <string>
#include <future>
#include <memory>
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

    // Some neighbouring words of a RAM or ROM, which the window wants to see
    struct MemoryRange {
        NodeIndex node = ZERO_NODE;
        std::uint64_t first_address = 0;
        std::uint64_t word_count = 0;
        bool operator==(const MemoryRange& other) const = default;
    };

    struct MemoryView { // The content of such a range
        NodeIndex node = ZERO_NODE;
        std::uint64_t first_address = 0;
        std::vector<std::uint64_t> words;
    };

    // Signal meters
    struct MeterSample {
        std::uint64_t tick = 0; // Since then, the signal has this value
        std::uint64_t value = 0;
    };

    struct MeterRequest { // Which part of which recordings the window wants to see
        std::vector<NodeIndex> nodes;
        bool follow = false;          // Always the newest ticks, then first_tick is not used
        std::uint64_t first_tick = 0;
        std::uint64_t tick_count = 0;
        double ticks_per_column = 1.0; // Ticks per pixel. Changes that are closer together are not listed one by one
        bool operator==(const MeterRequest& other) const = default;
    };

    struct MeterSegment { // Until the next segment starts
        std::uint64_t tick = 0;
        std::uint64_t value = 0;
        bool is_busy = false; // The signal changes faster than the window can show
    };

    struct MeterView {
        NodeIndex node = ZERO_NODE;
        std::uint64_t known_from = 0; // Older changes were forgotten, because there were too many
        std::uint64_t end_tick = 0;   // Where the last segment ends
        std::vector<MeterSegment> segments;
    };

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
    struct CommandPressKey { // Puts the code into the buffer of a keypad
        NodeIndex node = ZERO_NODE;
        std::uint64_t code = 0;
    };
    struct CommandWatchMemories { std::vector<MemoryRange> ranges; }; // From now on, every snapshot contains these
    struct CommandWatchMeters { MeterRequest request; };
    struct CommandCopyMemory { // The whole memory, at one moment
        NodeIndex node = ZERO_NODE;
        std::shared_ptr<std::promise<MemoryBlock>> result; // shared_ptr, because commands are copied
    };

    using Command = std::variant<CommandRun, CommandPause, CommandStep, CommandSetSpeed, CommandSetSource, CommandPressKey, CommandWatchMemories, CommandWatchMeters, CommandCopyMemory>;

    // Simulation -> window
    struct Snapshot {
        std::vector<std::uint64_t> values; // One per node
        std::vector<MemoryView> memories;  // See CommandWatchMemories
        std::vector<MeterView> meters;     // See CommandWatchMeters
        std::vector<ScreenImage> screens;  // All of them
        std::uint64_t tick = 0;
        double ticks_per_second = 0.0; // Measured, not the setting
        std::uint64_t breakpoint_hits = 0; // How often a breakpoint has paused the simulation. It only grows
        std::size_t last_breakpoint = 0;   // Which one did it the last time, in the list that SimulationThread got
        std::uint64_t disk_errors = 0;     // How often saving a disk has failed. It only grows
        std::string last_disk_error{};
    };
}
