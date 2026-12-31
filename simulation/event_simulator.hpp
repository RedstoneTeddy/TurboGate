#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <queue>
#include <span>
#include <utility>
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
        void Press_key(dSim::NodeIndex node, std::uint64_t code) override;

        std::span<const std::uint64_t> Get_values() const override { return this->values; }
        const dSim::MemoryBlock& Get_memory(dSim::NodeIndex node) const override;
        const MeterRecording& Get_meter(dSim::NodeIndex node) const override;
        std::vector<MeterRecording> Take_meters() override { return std::move(this->meters); }
        const std::vector<dSim::ScreenImage>& Get_screens() const override { return this->screens; }
        std::uint64_t Get_tick() const override { return this->tick; }
        bool Is_settled() const { return this->dirty_count == 0 && this->circuit.clocks.empty() && this->delayed_changes.empty(); } // Nothing can change anymore without Set_source
        const std::vector<dSim::NodeIndex>& Get_unsettled_nodes() const { return this->unsettled_nodes; } // They never stopped changing in the settle phase
        std::uint64_t Get_evaluation_count() const override { return this->evaluation_count; }
        std::vector<std::string> Save_disks() override;

    private:
        struct Change {
            std::uint64_t value;
            dSim::NodeIndex node;
        };

        struct DelayedChange {
            std::uint64_t tick; // When the output changes
            std::uint64_t value;
            dSim::NodeIndex node;
            bool operator>(const DelayedChange& other) const { return this->tick > other.tick; }
        };

        void Settle();
        void Run_one_tick();
        void Handle_events(); // Clocks and delays whose time has come
        void Flip_clocks();
        std::uint64_t Evaluate_special(dSim::NodeIndex node); // MEMORY, DELAY, METER, SCREEN and KEYPAD
        std::uint64_t Evaluate_memory(dSim::NodeIndex node, bool allow_write);
        std::uint64_t Evaluate_disk(dSim::MemoryBlock& disk, const dSim::InputPart* part, dSim::NodeIndex node);
        void Draw_on_screen(dSim::NodeIndex node);
        std::uint64_t Read_keypad(dSim::NodeIndex node);
        void Make_dirty(dSim::NodeIndex node); // Evaluates it in the next tick
        void Set_value(dSim::NodeIndex node, std::uint64_t value); // Also puts the readers in the dirty list

        dSim::CompiledCircuit circuit;
        std::vector<std::uint64_t> values;       // One per node
        std::vector<std::uint32_t> special_index; // One per node. MEMORY: index in circuit.memories, DELAY: index in circuit.delays, METER: index in meters, SCREEN: index in screens, KEYPAD: index in keypad_buffers
        std::vector<MeterRecording> meters;
        std::vector<dSim::ScreenImage> screens;
        std::vector<std::uint64_t> keypad_buffers; // The key that was pressed and not read yet, in the same form as the output. 0 = none

        // The dirty list: nodes which have to be evaluated in the next tick
        std::vector<dSim::NodeIndex> dirty_nodes; // Always has space for all nodes
        std::size_t dirty_count = 0;
        std::vector<std::uint8_t> is_dirty; // One per node, so no node is in the list twice
        std::vector<Change> changes;        // Always has space for all nodes

        std::vector<dSim::NodeIndex> unsettled_nodes; // Sorted
        std::uint64_t tick = 0;
        std::uint64_t next_clock_flip = 0; // The earliest flip of all clocks
        std::uint64_t next_event = 0;      // The earliest clock flip or delayed change
        std::priority_queue<DelayedChange, std::vector<DelayedChange>, std::greater<>> delayed_changes; // The earliest one is on top
        std::uint64_t evaluation_count = 0;
    };
}
