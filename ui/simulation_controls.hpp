#pragma once

#include <cstdint>
#include <functional>

#include "../editor/document.hpp"
#include "../renderer/image.hpp"
#include "../simulation/simulation.hpp"

namespace ui {

    /**
     * @brief The buttons and shortcuts to run, pause, step and stop the simulation, and the full window mode.
     *
     * Starting waits until the end of the frame. So if the user is still typing a text, it is used first.
     */
    class SimulationControls {
    public:
        SimulationControls(editor::Document& document, sim::Simulation& simulation) : document(document), simulation(simulation) {}

        // Call these once per frame, in this order
        bool Update(bool has_open_tab); // Returns true if a start has just finished, no matter if it worked
        bool Handle_shortcuts(bool can_use_escape); // Returns true if one was pressed. Escape can belong to a keypad
        void Draw_toolbar();            // Into the menu bar
        void Set_advanced_mode(bool is_on); // The Easy Mode is never faster than EASY_MAX_SPEED
        void Do_requested_action();
        void Draw_start_progress();

        void Stop();
        void Reset(); // For another project

        bool Is_full_window() const { return this->is_full_window; } // Only the circuit, without the panels
        bool Is_start_current() const; // Nothing was changed since the last start, so its problems are still true
        bool Has_start_failed() const; // The circuit can not run how it is right now
        bool Is_just_ready() const;    // For a few seconds after the start

    private:
        void Start();      // In the background, Update notices when it is ready
        void Toggle_run();
        void Step();
        void Toggle_full_window();
        void Draw_step_popup();

        editor::Document& document;
        sim::Simulation& simulation;
        std::function<void()> requested_action;

        std::uint64_t failed_revision = 0;  // The simulation could not start with this revision of the project
        std::uint64_t started_revision = 0; // The last start was with this one, no matter if it worked
        std::uint64_t step_size = 1;        // Ticks per click on "Step"
        double ready_end_time = 0.0;

        bool has_open_tab = false; // The full window mode has something to show
        bool is_full_window = false;
        bool is_advanced = true;
        bool full_window_when_ready = false;

        render::Icon start_icon{"icons/start.png"};
        render::Icon pause_icon{"icons/pause.png"};
        render::Icon step_icon{"icons/step.png"};
        render::Icon stop_icon{"icons/stop.png"};
    };
}
