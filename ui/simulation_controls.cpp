#include "simulation_controls.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h" // For ClearActiveID

#include "widgets.hpp"

using dSim::RunState;

// "Library-private" functions
namespace {
    const char* const STEP_POPUP = "step_size";
    const std::uint64_t MAX_STEP_SIZE = 1'000'000;
    const double READY_MESSAGE_SECONDS = 4.0;
    const double MIN_PROGRESS_SECONDS = 0.1; // Small circuits are ready before anybody could see the progress bar
    const std::vector<std::uint64_t> speeds = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 100000, 1000000, dSim::UNLIMITED_SPEED}; // Ticks per second

    const std::uint64_t EASY_MAX_SPEED = 1000; // Ticks per second. Faster is too fast to watch, and the Easy Mode is for learning

    std::string Format_speed(std::uint64_t speed) {
        return speed == dSim::UNLIMITED_SPEED ? "Unlimited" : ui::Format_number(speed) + " ticks/s";
    }

    // A button with an icon in the menu bar. The shortcut is only shown, not handled.
    bool Icon_button(const std::string& name, const char* shortcut, const render::Icon& icon, bool is_enabled) {
        const float size = ImGui::GetFontSize(); // The icons have 16 pixels, like the font
        ImGui::BeginDisabled(!is_enabled);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        const bool is_clicked = ImGui::ImageButton(std::format("icon_{}", icon.Get_texture()).c_str(), static_cast<ImTextureID>(icon.Get_texture()), ImVec2(size, size));
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s (%s)", name.c_str(), shortcut);
        }
        return is_clicked;
    }
}


namespace ui {

    bool SimulationControls::Update(bool has_tab) {
        this->has_open_tab = has_tab;
        const bool was_starting = this->simulation.Get_state() == RunState::STARTING;
        this->simulation.Update();
        if (!was_starting || this->simulation.Get_state() == RunState::STARTING) {
            return false;
        }
        this->started_revision = this->document.Get_revision();
        const bool wants_full_window = std::exchange(this->full_window_when_ready, false);
        if (this->simulation.Is_active()) {
            this->is_full_window = wants_full_window && this->has_open_tab;
            this->ready_end_time = ImGui::GetTime() + READY_MESSAGE_SECONDS;
        } else {
            this->failed_revision = this->document.Get_revision();
        }
        return true;
    }

    void SimulationControls::Reset() {
        this->Stop();
        this->failed_revision = 0;
        this->started_revision = 0;
    }

    bool SimulationControls::Is_start_current() const {
        return this->started_revision == this->document.Get_revision();
    }

    bool SimulationControls::Has_start_failed() const {
        return this->failed_revision == this->document.Get_revision();
    }

    bool SimulationControls::Is_just_ready() const {
        return ImGui::GetTime() < this->ready_end_time;
    }



    // Actions
    void SimulationControls::Start() {
        this->document.Stop_everything();
        this->failed_revision = 0;
        this->full_window_when_ready = false;
        this->simulation.Start(this->document.Get_project(), this->document.Get_folder());
    }

    void SimulationControls::Do_requested_action() {
        if (const std::function<void()> action = std::exchange(this->requested_action, nullptr)) {
            action();
        }
    }

    void SimulationControls::Toggle_run() {
        this->requested_action = [this] {
            if (this->simulation.Get_state() == RunState::RUNNING) {
                this->simulation.Pause();
                return;
            }
            if (this->simulation.Can_edit()) {
                this->Start();
            }
            this->simulation.Run();
        };
    }

    void SimulationControls::Step() {
        this->requested_action = [this] {
            if (this->simulation.Can_edit()) {
                this->Start(); // The first click only starts it, so you can set the switches before anything happens
            } else if (this->simulation.Is_active()) {
                this->simulation.Step(this->step_size);
            }
        };
    }

    void SimulationControls::Stop() {
        this->simulation.Stop();
        this->full_window_when_ready = false;
        this->is_full_window = false;
    }

    void SimulationControls::Toggle_full_window() {
        if (this->is_full_window) {
            this->is_full_window = false;
            return;
        }
        this->requested_action = [this] {
            if (!this->has_open_tab) {
                return;
            }
            if (this->simulation.Is_active()) {
                this->is_full_window = true;
                return;
            }
            if (this->simulation.Can_edit()) {
                this->Start();
            }
            this->simulation.Run();
            this->full_window_when_ready = true;
        };
    }

    bool SimulationControls::Handle_shortcuts(bool can_use_escape) {
        if (ImGui::IsKeyPressed(ImGuiKey_F10, this->step_size == 1)) { // Keep it pressed to do many single steps
            this->Step();
        } else if (ImGui::IsKeyChordPressed(ImGuiKey_F5)) {
            this->Toggle_run();
        } else if (ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiKey_F5)) {
            this->Stop();
        } else if (ImGui::IsKeyChordPressed(ImGuiKey_F11) || (this->is_full_window && can_use_escape && ImGui::IsKeyChordPressed(ImGuiKey_Escape))) {
            this->Toggle_full_window();
        } else {
            return false;
        }
        ImGui::ClearActiveID(); // If the user is typing something, it belongs to the project too
        return true;
    }



    // Drawing
    void SimulationControls::Set_advanced_mode(bool is_on) {
        this->is_advanced = is_on;
        if (!is_on && this->simulation.Get_speed() > EASY_MAX_SPEED) {
            this->simulation.Set_speed(EASY_MAX_SPEED);
        }
    }

    void SimulationControls::Draw_toolbar() {
        const RunState state = this->simulation.Get_state();
        const bool is_running = state == RunState::RUNNING;
        ImGui::Separator();
        if (Icon_button("Run", "F5", this->start_icon, !is_running)) {
            this->Toggle_run();
        }
        if (Icon_button("Pause", "F5", this->pause_icon, is_running)) {
            this->Toggle_run();
        }
        const std::string step_text = Format_number(this->step_size) + (this->step_size == 1 ? " tick" : " ticks");
        if (Icon_button("Step: " + step_text, "F10, right-click to change it", this->step_icon, state != RunState::STARTING)) {
            this->Step();
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            ImGui::OpenPopup(STEP_POPUP);
        }
        if (this->step_size != 1) { // The icon says 1
            ImGui::TextUnformatted(step_text.c_str());
        }
        this->Draw_step_popup();
        if (Icon_button("Stop", "Shift+F5", this->stop_icon, state != RunState::STOPPED)) {
            this->Stop();
        }

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
        if (ImGui::BeginCombo("##speed", Format_speed(this->simulation.Get_speed()).c_str(), ImGuiComboFlags_HeightLargest)) {
            for (const std::uint64_t speed : speeds) {
                if (!this->is_advanced && speed > EASY_MAX_SPEED) {
                    break; // The list is sorted
                }
                if (ImGui::Selectable(Format_speed(speed).c_str(), speed == this->simulation.Get_speed())) {
                    this->simulation.Set_speed(speed);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("%s", this->is_advanced ? "Speed. Every gate needs 1 tick." : "Speed. Every gate needs 1 tick.\nFaster speeds are in the Advanced Mode (File > Advanced Mode).");
        if (ImGui::Button(this->is_full_window ? "Back (Esc)" : "Full Window")) {
            this->Toggle_full_window();
        }
        if (!this->is_full_window) {
            ImGui::SetItemTooltip("Shows only the circuit and starts the simulation (F11)");
        } else {
            ImGui::TextDisabled("Tick %s", Format_number(this->simulation.Get_tick()).c_str()); // There is no status bar
        }
    }

    void SimulationControls::Draw_step_popup() {
        if (!ImGui::BeginPopup(STEP_POPUP)) {
            return;
        }
        ImGui::TextUnformatted("Ticks per step:");
        for (const std::uint64_t size : {1, 10, 100, 1000, 10000}) {
            if (ImGui::Selectable(Format_number(size).c_str(), size == this->step_size)) { // Also closes the popup
                this->step_size = size;
            }
        }
        ImGui::Separator();
        std::uint64_t new_size = this->step_size;
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        const bool pressed_enter = ImGui::InputScalar("##step_size", ImGuiDataType_U64, &new_size, nullptr, nullptr, nullptr, ImGuiInputTextFlags_EnterReturnsTrue);
        if (pressed_enter || ImGui::IsItemDeactivatedAfterEdit()) {
            this->step_size = std::clamp<std::uint64_t>(new_size, 1, MAX_STEP_SIZE);
        }
        if (pressed_enter) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void SimulationControls::Draw_start_progress() {
        if (this->simulation.Get_state() != RunState::STARTING || this->simulation.Get_start_seconds() < MIN_PROGRESS_SECONDS) {
            return;
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Preparing the Simulation", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking
                                                                  | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
            ImGui::TextUnformatted("Translating the circuit for the simulator...");
            ImGui::ProgressBar(static_cast<float>(this->simulation.Get_start_progress()), ImVec2(ImGui::GetFontSize() * 22.0f, 0.0f));
            if (ImGui::Button("Cancel")) {
                this->Stop();
            }
        }
        ImGui::End();
    }
}
