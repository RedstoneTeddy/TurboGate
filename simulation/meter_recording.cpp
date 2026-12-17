#include "meter_recording.hpp"

#include <algorithm>

namespace sim {

    void MeterRecording::Add(std::uint64_t tick, std::uint64_t value) {
        if (!this->samples.empty() && this->samples.back().tick == tick) { // Only in tick 0: the user has changed a switch before the first tick
            this->samples.back().value = value;
            return;
        }
        this->samples.push_back(dSim::MeterSample{tick, value});
        if (this->samples.size() > this->max_samples) {
            this->samples.pop_front();
        }
    }

    dSim::MeterView MeterRecording::Get_view(std::uint64_t first_tick, std::uint64_t end_tick, double ticks_per_column) const {
        dSim::MeterView view;
        view.node = this->node;
        view.end_tick = end_tick;
        if (this->samples.empty()) {
            view.known_from = end_tick;
            return view;
        }
        view.known_from = this->samples.front().tick;
        first_tick = std::max(first_tick, view.known_from);

        const auto is_before = [](std::uint64_t tick, const dSim::MeterSample& sample) { return tick < sample.tick; };
        auto sample = std::upper_bound(this->samples.begin(), this->samples.end(), first_tick, is_before) - 1; // The value at the start of the view
        while (sample != this->samples.end() && sample->tick < end_tick) {
            const auto next = sample + 1;
            const std::uint64_t visible_tick = std::max(sample->tick, first_tick);
            const bool is_short = next != this->samples.end() && static_cast<double>(next->tick - sample->tick) < ticks_per_column;
            if (!is_short) {
                view.segments.push_back(dSim::MeterSegment{visible_tick, sample->value, false});
                sample = next;
                continue;
            }
            // Several changes in one column of pixels. Nobody could see them, so they are skipped all at once.
            if (view.segments.empty() || !view.segments.back().is_busy) {
                view.segments.push_back(dSim::MeterSegment{visible_tick, sample->value, true});
            }
            const std::uint64_t last_tick = sample->tick + static_cast<std::uint64_t>(ticks_per_column);
            sample = std::max(next, std::upper_bound(next, this->samples.end(), last_tick, is_before) - 1);
        }
        return view;
    }

    std::vector<dSim::MeterView> Get_meter_views(const dSim::MeterRequest& request, std::uint64_t tick,
                                                 const std::function<const MeterRecording&(dSim::NodeIndex)>& get_recording) {
        const std::uint64_t newest_start = tick > request.tick_count ? tick - request.tick_count : 0;
        const std::uint64_t first_tick = request.follow ? newest_start : std::min(request.first_tick, tick);
        const std::uint64_t end_tick = first_tick + std::min(request.tick_count, tick - first_tick);
        std::vector<dSim::MeterView> views;
        views.reserve(request.nodes.size());
        for (const dSim::NodeIndex node : request.nodes) {
            views.push_back(get_recording(node).Get_view(first_tick, end_tick, request.ticks_per_column));
        }
        return views;
    }
}
