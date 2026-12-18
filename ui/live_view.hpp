#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../data_classes/data_editor.hpp"
#include "../renderer/canvas_renderer.hpp"
#include "../renderer/component_painter.hpp"
#include "../renderer/live_scene.hpp"
#include "../renderer/screen_texture.hpp"
#include "../simulation/simulation.hpp"
#include "keyboard_capture.hpp"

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
        void Update_colors(sim::Simulation& simulation, const dCircuit::Project& project, const dEditor::Geometry& geometry,
                           const std::vector<render::SceneSignal>& scene_signals);
        void Draw(const sim::Simulation& simulation, render::CanvasRenderer& renderer, const render::CanvasMesh& circuit_mesh,
                  const render::Camera& camera, const render::Framebuffer& target);

        std::optional<sim::InstanceIndex> Get_instance() const { return this->instance; }
        void Release_button(sim::Simulation& simulation);
        void Show_pressed_keys(const std::vector<PressedKey>& keys) { this->keyboard_keys = keys; } // From the real keyboard, in all instances
        std::optional<sim::InstanceIndex> Get_double_clicked_instance() const { return this->double_clicked_instance; }
        std::optional<dCircuit::ComponentId> Get_double_clicked_memory() const { return this->double_clicked_memory; } // A RAM or ROM in the visible instance
        bool Can_click() const { return this->can_click; } // The mouse is on a switch, button, key, memory or module

    private:
        struct LiveSignal {
            sim::Signal signal;
            bool is_blue = false; // When it is off. Otherwise gray.
        };
        struct LiveItem {
            render::LiveComponent component;
            sim::Signal signal;
        };

        struct LiveScreen {
            const dCircuit::Component* component = nullptr;
            render::CanvasArea area;
            std::unique_ptr<render::ScreenTexture> texture;
        };

        void Handle_keypad(sim::Simulation& simulation, const dCircuit::Component& keypad, dSim::NodeIndex node, const dEditor::Point& mouse, bool is_active);
        void Draw_tooltip(sim::Simulation& simulation, const dEditor::Geometry& geometry, const dEditor::Point& mouse, double reach);

        struct PathPart {
            sim::InstanceIndex instance = sim::MAIN_INSTANCE;
            std::string title; // With its number, for example "Counter Bit #3"
        };
        // From the main module to this instance
        static std::vector<PathPart> Get_path(const sim::Simulation& simulation, const dCircuit::Project& project, sim::InstanceIndex last);
        std::optional<sim::InstanceIndex> Draw_instance_list(const sim::Simulation& simulation, const dCircuit::Project& project);

        std::vector<sim::InstanceIndex> all_instances; // Of this module
        std::vector<PathPart> path;                    // Empty = not calculated yet
        std::optional<sim::InstanceIndex> instance;    // Nothing if the main module does not use this module
        const dCircuit::Module* module = nullptr;      // Only valid while the simulation is active, because nothing can be edited then
        std::uint64_t seen_start_count = 0;
        std::uint64_t seen_values_revision = 0;
        bool is_prepared = false; // The lists below belong to this instance

        std::vector<LiveSignal> signals; // One per signal of the scene
        std::vector<render::Color> colors;
        render::SignalColors signal_colors;
        std::vector<LiveItem> items; // Switches, lamps...
        std::vector<LiveScreen> screens;
        render::CanvasMesh items_mesh;

        std::optional<sim::InstanceIndex> double_clicked_instance;
        std::optional<dCircuit::ComponentId> double_clicked_memory;
        std::optional<dSim::NodeIndex> held_button;
        std::optional<render::CanvasArea> held_key; // Only to show it pressed
        std::vector<PressedKey> keyboard_keys;
        bool can_click = false;

        // The popup
        bool open_popup = false;
        dSim::NodeIndex edited_node = dSim::ZERO_NODE;
        int edited_width = 1;
        std::string value_text;
        std::string value_error;
    };
}
