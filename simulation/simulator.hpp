#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "../data_classes/data_simulation.hpp"
#include "meter_recording.hpp"

namespace sim {

    /**
     * @brief Interface of all simulators, so we can try a second one without changing the rest.
     *
     * Get_values() is always the state at the time Get_tick().
     */
    class Simulator {
    public:
        virtual ~Simulator() = default;

        virtual void Load(dSim::CompiledCircuit new_circuit) = 0; // Also does the settle phase
        virtual void Run_ticks(std::uint64_t count) = 0;
        virtual void Set_source(dSim::NodeIndex node, std::uint64_t value) = 0; // Switches and buttons
        virtual void Press_key(dSim::NodeIndex node, std::uint64_t code) = 0;    // Puts the code into the buffer of a keypad

        virtual std::span<const std::uint64_t> Get_values() const = 0;
        virtual const dSim::MemoryBlock& Get_memory(dSim::NodeIndex node) const = 0;
        virtual const MeterRecording& Get_meter(dSim::NodeIndex node) const = 0;
        virtual std::vector<MeterRecording> Take_meters() = 0; // Do not use the simulator anymore after this
        virtual const std::vector<dSim::ScreenImage>& Get_screens() const = 0;
        virtual std::uint64_t Get_tick() const = 0;
        virtual std::uint64_t Get_evaluation_count() const = 0; // For the benchmark
        virtual std::vector<std::string> Save_disks() = 0;       // Writes the files of the disks that changed. Returns the errors
    };
}
