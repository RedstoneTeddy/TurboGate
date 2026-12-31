#pragma once

#include <cstdint>
#include <optional>

#include "imgui/imgui.h"

#include "../simulation/simulation.hpp"
#include "widgets.hpp"

namespace ui {

    /**
     * @brief What the signal meters have recorded: one row per meter, with the time from left to right.
     *
     * Also works after the simulation was stopped, until it is started again.
     */
    class MetersPanel {
    public:
        void Draw(const char* title, sim::Simulation& simulation);
        void Reset() { *this = MetersPanel(); } // For another project

    private:
        struct Area { // A part of the window, for example where the waves are drawn
            float left = 0.0f;
            float width = 1.0f;
            float top = 0.0f;
            float bottom = 0.0f;
        };

        void Draw_toolbar(const sim::Simulation& simulation, float wave_width);
        void Draw_time_axis(const Area& area) const;
        void Draw_rows(sim::Simulation& simulation, float names_width, float wave_width);
        void Draw_name(const sim::MeterInfo& meter, const dSim::MeterSegment* segment, const Area& area) const;
        void Draw_value_tooltip(const sim::MeterInfo& meter, const dSim::MeterSegment* segment, std::uint64_t tick) const;
        void Draw_wave(const Area& area, const dSim::MeterView& view, int bit_width) const;
        static void Draw_number(const Area& area, float left, float right, const std::string& text, bool has_start);
        void Handle_mouse(const Area& area, std::uint64_t end_tick);
        std::optional<std::uint64_t> Find_hovered_tick(const Area& area, const dSim::MeterView* hovered_view, std::uint64_t end_tick) const;

        float Get_x(const Area& area, double tick) const;

        double start_tick = 0.0; // At the left border
        double ticks_per_pixel = 0.25;
        bool follow = true;      // Always show the newest ticks
        std::optional<std::uint64_t> marker_tick;
        std::optional<std::uint64_t> hovered_tick;
        NumberFormat format = NumberFormat::HEXADECIMAL;
        std::uint64_t seen_start_count = 0;
        float longest_name = 0.0f; // Width of the longest name of all meters
    };
}
