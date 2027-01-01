#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "../simulation/simulation.hpp"
#include "widgets.hpp"

namespace ui {

    /**
     * @brief Windows that show the content of a RAM or ROM while the simulation is active. Every memory has its own one.
     *
     * They are only hidden while the simulation is stopped, so they are still there after the next start.
     */
    class MemoryPanel {
    public:
        void Open(const sim::Simulation& simulation, sim::InstanceIndex instance, dCircuit::ComponentId component);
        void Show_in_front(); // All of them
        void Close_all() { this->windows.clear(); } // For another project
        void Draw(sim::Simulation& simulation, const dCircuit::Project& project);

        struct SaveRequest {
            dSim::NodeIndex node = dSim::ZERO_NODE;
            std::string name; // For the file
        };
        const std::optional<SaveRequest>& Get_save_request() const { return this->save_request; } // The user wants to save this one

    private:
        struct MemoryWindow {
            std::vector<dCircuit::ComponentId> path; // From the main module to the memory. Still correct after the simulation was started again
            NumberFormat format = NumberFormat::HEXADECIMAL;
            std::string address_text;
            std::optional<std::uint64_t> wanted_address; // Scroll there in the next frame
            std::uint64_t marked_address = 0;            // The one the user looked up. Its value is shown below the toolbar
            bool is_marked = false;
            bool follow_address = false; // Always show the word which is used right now
            bool is_open = true;
            bool focus_next_frame = true;
        };
        struct FoundMemory { // Where this memory is in the running circuit
            dSim::NodeIndex node = dSim::ZERO_NODE;
            const dCircuit::Component* component = nullptr;
            std::string title;
            std::uint64_t current_address = 0;
        };

        static std::optional<FoundMemory> Find_memory(sim::Simulation& simulation, const dCircuit::Project& project, const MemoryWindow& window);
        void Draw_window(const sim::Simulation& simulation, MemoryWindow& window, const FoundMemory& memory);
        void Draw_toolbar(MemoryWindow& window, const FoundMemory& memory);
        void Draw_looked_up_word(const sim::Simulation& simulation, const MemoryWindow& window, const FoundMemory& memory);
        void Draw_words(const sim::Simulation& simulation, MemoryWindow& window, const FoundMemory& memory);
        static void Draw_word(const MemoryWindow& window, const FoundMemory& memory, const dSim::MemoryView* view, std::uint64_t address); // "view" can be nullptr

        std::vector<MemoryWindow> windows;
        std::vector<dSim::MemoryRange> visible_ranges; // Of this frame
        std::optional<SaveRequest> save_request;
    };
}
