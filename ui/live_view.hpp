#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../data_classes/data_editor.hpp"
#include "../renderer/canvas_renderer.hpp"
#include "../renderer/live_scene.hpp"
#include "../simulation/simulation.hpp"

namespace ui {

    /**
     * @brief Shows the running simulation in one tab: the colors of the wires, and switches to click on.
     *
     * A module can be used several times, so this also knows which instance of it is visible.
     */
    class LiveView {
    public:
        void Show_instance(const sim::Simulation& simulation, sim::InstanceIndex new_instance);

        // Call these in this order in every frame. Update returns false if there is nothing to simulate in this tab.
        bool Update(const sim::Simulation& simulation, const dCircuit::Module& new_module);
        std::optional<sim::InstanceIndex> Draw_path(const sim::Simulation& simulation, const dCircuit::Project& project); // Returns what the user clicked
        void Handle_mouse(sim::Simulation& simulation, const dEditor::Geometry& geometry, const dEditor::Point& mouse, double reach, bool is_hovered);
        void Draw_popup(sim::Simulation& simulation); // To type the value of a switch with more than 1 bit
        void Update_colors(sim::Simulation& simulation, const dEditor::Geometry& geometry, const std::vector<dCircuit::PinInfo>& scene_signals);
        void Draw(const sim::Simulation& simulation, render::CanvasRenderer& renderer, const render::CanvasMesh& circuit_mesh,
                  const render::Camera& camera, const render::Framebuffer& target);

        void Release_button(sim::Simulation& simulation);
        std::optional<sim::InstanceIndex> Get_double_clicked_instance() const { return this->double_clicked_instance; }
        bool Can_click() const { return this->can_click; } // The mouse is on a switch, button or module

    private:
        struct LiveSignal {
            sim::Signal signal;
            int bit_width = 1;
        };
        struct LiveItem {
            render::LiveComponent component;
            sim::Signal signal;
        };

        void Draw_tooltip(sim::Simulation& simulation, const dEditor::Geometry& geometry, const dEditor::Point& mouse, double reach);

        std::optional<sim::InstanceIndex> instance; // Nothing if the main module does not use this module
        const dCircuit::Module* module = nullptr;   // Only valid while the simulation is active, because nothing can be edited then
        std::uint64_t seen_start_count = 0;
        std::uint64_t seen_values_revision = 0;
        bool is_prepared = false; // The lists below belong to this instance

        std::vector<LiveSignal> signals; // One per signal of the scene
        std::vector<render::Color> colors;
        render::SignalColors signal_colors;
        std::vector<LiveItem> items; // Switches, lamps...
        render::CanvasMesh items_mesh;

        std::optional<sim::InstanceIndex> double_clicked_instance;
        std::optional<dSim::NodeIndex> held_button;
        bool can_click = false;

        // The popup
        bool open_popup = false;
        dSim::NodeIndex edited_node = dSim::ZERO_NODE;
        int edited_width = 1;
        std::string value_text;
        std::string value_error;
    };
}
