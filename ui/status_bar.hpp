#pragma once

#include "../editor/module_editor.hpp"
#include "../simulation/simulation.hpp"
#include "canvas_tab.hpp"
#include "simulation_controls.hpp"
#include "status_message.hpp"

namespace ui {
    // The line at the bottom of the window. "tab" and "module_editor" are what the user is working on, or nullptr.
    // "is_keyboard_captured": the keyboard presses the keys of keypads.
    void Draw_status_bar(const CanvasTab* tab, const editor::ModuleEditor* module_editor, const sim::Simulation& simulation,
                         const SimulationControls& controls, const StatusMessage& message, bool is_keyboard_captured);
}
