#include "status_bar.hpp"

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h" // For BeginViewportSideBar

#include "widgets.hpp"

using dEditor::Mode;

// "Library-private" functions
namespace {
    // What the user can do right now
    const char* Get_hint(const editor::ModuleEditor* module_editor) {
        if (module_editor == nullptr) {
            return "Click on a module in the library to open it";
        }
        switch (module_editor->Get_mode()) {
            case Mode::FLOATING: return "Click: place    Shift+Click: place more than one    R, Shift+R: rotate    Esc: cancel";
            case Mode::WIRE:
                return module_editor->Is_advanced() ? "Click on a pin: connect    Ctrl+Click: connect the next pins too    Click somewhere else: add a corner    Esc: cancel"
                                                    : "Click on a pin: connect    Click somewhere else: add a corner    Esc: cancel";
            default: break; // It depends on the selection
        }
        const dEditor::Selection& selection = module_editor->Get_selection();
        if (selection.components.empty() && selection.wires.size() == 1) {
            return "Drag the wire: move it    Right-click: label and color    Del: delete";
        }
        if (selection.components.size() > 1) {
            return "Drag: move    R: rotate    Del: delete    Ctrl+C, Ctrl+V: copy    Ctrl+G: make a module";
        }
        if (!selection.Is_empty()) {
            return "Drag: move    R: rotate    Del: delete    Ctrl+C, Ctrl+V: copy";
        }
        return module_editor->Is_advanced() ? "Drag from a pin or a wire: new wire    Space: place something    Right mouse button: move    Mouse wheel: zoom    F1: all shortcuts"
                                            : "Drag from a pin or a wire: new wire    Right mouse button: move    Mouse wheel: zoom    F1: all shortcuts";
    }

    void Draw_simulation_status(const sim::Simulation& simulation, const ui::SimulationControls& controls, bool is_keyboard_captured) {
        const bool is_running = simulation.Get_state() == dSim::RunState::RUNNING;
        ImGui::Text("%s", is_running ? "Running" : "Paused");
        ImGui::Separator();
        ImGui::Text("Tick %s", ui::Format_number(simulation.Get_tick()).c_str());
        ImGui::Separator();
        if (is_running) {
            ImGui::Text("%s ticks/s", ui::Format_number(static_cast<std::uint64_t>(simulation.Get_measured_speed() + 0.5)).c_str());
            ImGui::Separator();
        }
        if (is_keyboard_captured) {
            ImGui::TextColored(ui::READY_TEXT_COLOR, "Keyboard: keypads");
            ImGui::SetItemTooltip("The keyboard presses the keys of keypads with \"Use the keyboard\". Click outside the canvas to stop it");
            ImGui::Separator();
        }
        if (controls.Is_just_ready()) { // Like a receipt for the click on "Run"
            ImGui::TextColored(ui::READY_TEXT_COLOR, "Ready: %s gates, translated in %.1f ms",
                               ui::Format_number(simulation.Get_gate_count()).c_str(), simulation.Get_start_seconds() * 1000.0);
            ImGui::Separator();
        }
        ImGui::TextDisabled("Click on switches and buttons    Double-click on a module or memory: look inside    F10: 1 tick    Shift+F5: stop and edit");
    }

    void Draw_editor_status(const editor::ModuleEditor* module_editor, const ui::SimulationControls& controls) {
        if (controls.Has_start_failed()) {
            ImGui::TextColored(ui::ERROR_TEXT_COLOR, "The simulation can not start, look at the problems");
            ImGui::Separator();
        }
        if (module_editor != nullptr && !module_editor->Get_message().empty()) {
            ImGui::TextColored(ui::ERROR_TEXT_COLOR, "%s", module_editor->Get_message().c_str());
            ImGui::Separator();
        }
        ImGui::TextDisabled("%s", Get_hint(module_editor));
    }
}


namespace ui {

    void Draw_status_bar(const CanvasTab* tab, const editor::ModuleEditor* module_editor, const sim::Simulation& simulation,
                         const SimulationControls& controls, const StatusMessage& message, bool is_keyboard_captured) {
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
        if (ImGui::BeginViewportSideBar("##status_bar", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), flags) && ImGui::BeginMenuBar()) {
            ImGui::Text("%.0f fps", ImGui::GetIO().Framerate);
            ImGui::Separator();
            if (tab != nullptr) {
                ImGui::Text("Zoom: %.0f %%", tab->Get_camera().zoom / render::Camera{}.zoom * 100.0);
                ImGui::Separator();
            }
            if (message.Is_visible()) {
                ImGui::TextColored(message.Is_error() ? ERROR_TEXT_COLOR : READY_TEXT_COLOR, "%s", message.Get_text().c_str());
                ImGui::Separator();
            }
            if (simulation.Is_active()) {
                Draw_simulation_status(simulation, controls, is_keyboard_captured);
            } else {
                Draw_editor_status(module_editor, controls);
            }
            ImGui::EndMenuBar();
        }
        ImGui::End();
    }
}
