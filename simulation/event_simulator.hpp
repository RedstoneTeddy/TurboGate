#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "simulator.hpp"

namespace sim {

    /**
     * @brief Only evaluates the nodes whose inputs changed in the last tick.
     */
    class EventSimulator : public Simulator {
    public:
        void Load(dSim::CompiledCircuit new_circuit) override;
        void Run_ticks(std::uint64_t count) override;
        void Set_source(dSim::NodeIndex node, std::uint64_t value) override;

        std::span<const std::uint64_t> Get_values() const override { return this->values; }
        const dSim::MemoryBlock& Get_memory(dSim::NodeIndex node) const override;
        std::uint64_t Get_tick() const override { return this->tick; }
        std::uint64_t Get_evaluation_count() const override { return this->evaluation_count; }

    private:
        struct Change {
            std::uint64_t value;
            dSim::NodeIndex node;
        };

        void Settle();
        void Run_one_tick();
        void Flip_clocks(); // Flips every clock whose time has come
        std::uint64_t Evaluate_memory(dSim::NodeIndex node, bool allow_write);
        void Set_value(dSim::NodeIndex node, std::uint64_t value); // Also puts the readers in the dirty list

        dSim::CompiledCircuit circuit;
        std::vector<std::uint64_t> values;       // One per node
        std::vector<std::uint32_t> memory_index; // One per node, only used for NodeKind::MEMORY

        // The dirty list: nodes which have to be evaluated in the next tick
        std::vector<dSim::NodeIndex> dirty_nodes; // Always has space for all nodes
        std::size_t dirty_count = 0;
        std::vector<std::uint8_t> is_dirty; // One per node, so no node is in the list twice
        std::vector<Change> changes;        // Always has space for all nodes

        std::uint64_t tick = 0;
        std::uint64_t next_clock_flip = 0; // The earliest flip of all clocks
        std::uint64_t evaluation_count = 0;
    };
}
