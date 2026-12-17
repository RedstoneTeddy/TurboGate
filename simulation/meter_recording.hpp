#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <vector>

#include "../data_classes/data_sim_control.hpp"

namespace sim {

    /**
     * @brief Everything one signal meter has seen: when the signal changed, and to which value.
     */
    class MeterRecording {
    public:
        MeterRecording(dSim::NodeIndex node, std::size_t max_samples) : node(node), max_samples(max_samples) {}

        void Add(std::uint64_t tick, std::uint64_t value); // Forgets the oldest sample if there are too many

        dSim::NodeIndex Get_node() const { return this->node; }
        const std::deque<dSim::MeterSample>& Get_samples() const { return this->samples; } // Sorted by tick
        dSim::MeterView Get_view(std::uint64_t first_tick, std::uint64_t end_tick, double ticks_per_column) const;

    private:
        std::deque<dSim::MeterSample> samples;
        dSim::NodeIndex node;
        std::size_t max_samples;
    };

    // What the window wants to see. "tick" is the current one, so everything before it is known.
    std::vector<dSim::MeterView> Get_meter_views(const dSim::MeterRequest& request, std::uint64_t tick,
                                                 const std::function<const MeterRecording&(dSim::NodeIndex)>& get_recording);
}
