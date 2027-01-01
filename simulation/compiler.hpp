#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_simulation.hpp"
#include "circuit_builder.hpp"

namespace sim {

    using InstanceIndex = std::uint32_t;
    const InstanceIndex MAIN_INSTANCE = 0;

    /**
     * @brief One placed module. If the ALU is used twice, there is one Module but there are two ModuleInstances.
     */
    struct ModuleInstance {
        dCircuit::ModuleId module_id = 0;
        InstanceIndex parent = MAIN_INSTANCE;  // The instance where this one is placed
        dCircuit::ComponentId component = 0;   // Which component it is in the parent
        std::unordered_map<dCircuit::ComponentId, dSim::NodeIndex> nodes;  // Gates, memories, sources, meters, screens and keypads
        std::unordered_map<dCircuit::ComponentId, InstanceIndex> children; // Modules inside this one
    };

    /**
     * @brief Converts a project to a CompiledCircuit, which the simulator can run.
     *
     * Keep this object while the simulation runs. It knows which node belongs to which wire.
     */
    class Compiler {
    public:
        // Returns false if the circuit can not run. The reasons are in Get_problems().
        // The paths of the memory files are relative to the project folder.
        bool Compile(dCircuit::Project new_project, const std::filesystem::path& project_folder);

        // Is called from time to time while compiling, with a number from 0 to 1. If it throws something, the compiler stops.
        void Set_progress_function(const std::function<void(double)>& function) { this->progress_function = function; }

        const std::vector<dCircuit::Problem>& Get_problems() const { return this->problems; } // Also contains warnings
        const dSim::CompiledCircuit& Get_circuit() const { return this->circuit; }
        const dCircuit::Project& Get_project() const { return this->project; } // The copy that belongs to this circuit

        // To look inside of the running circuit
        const std::vector<ModuleInstance>& Get_instances() const { return this->instances; }
        std::optional<InstanceIndex> Get_child(InstanceIndex instance, dCircuit::ComponentId component) const;
        std::optional<dSim::NodeIndex> Get_node(InstanceIndex instance, dCircuit::ComponentId component) const;
        Signal Get_signal(InstanceIndex instance, const dCircuit::PinInfo& pin); // Read it with Signal::Read(values)

    private:
        struct PinBits { // Some neighbouring bits of one pin in one instance
            InstanceIndex instance = MAIN_INSTANCE;
            dCircuit::ComponentId component = 0;
            std::uint32_t pin = 0;
            int first_bit = 0;
            int bit_width = 1;
            bool operator==(const PinBits& other) const = default;
        };

        // Key of an input pin -> the output pin at the other end of its wire
        using WireLookup = std::unordered_map<std::uint64_t, dCircuit::PinRef>;

        void Reset();
        void Check_modules(); // Fills "problems", "wire_lookups" and "underground_entrances"
        bool Can_run() const; // There is no critical problem

        std::uint64_t Count_components(dCircuit::ModuleId module_id); // With everything inside, and for every instance
        const std::vector<const dCircuit::Component*>& Get_sorted_components(dCircuit::ModuleId module_id); // Sorted once per module, not per instance
        void Report_progress();                                         // One more component is done

        void Add_instance(dCircuit::ModuleId module_id, InstanceIndex parent, dCircuit::ComponentId component);
        void Add_node(InstanceIndex instance, const dCircuit::Component& component);
        void Connect_nodes(InstanceIndex instance);

        // Both go backwards through wires, splitters, mergers and modules until they find the real nodes, and add them to "signal".
        // They call each other: an input is where its wire comes from, and the output of a splitter is a part of its input.
        void Follow_input(const PinBits& input, Signal& signal);
        void Follow_output(const PinBits& output, Signal& signal);

        const dCircuit::Component& Get_component(InstanceIndex instance, dCircuit::ComponentId component) const;
        void Add_problem(InstanceIndex instance, dCircuit::ComponentId component, const std::string& message, dCircuit::QuickFix fix = dCircuit::QuickFix::NONE);

        dCircuit::Project project; // A copy, so the editor can not change it while the simulation runs
        std::filesystem::path folder;
        std::unordered_map<dCircuit::ModuleId, WireLookup> wire_lookups; // One per module, not per instance
        std::unordered_map<dCircuit::ModuleId, std::unordered_map<std::string, dCircuit::ComponentId>> underground_entrances; // Name -> UNDERGROUND_IN

        std::function<void(double)> progress_function;
        std::unordered_map<dCircuit::ModuleId, std::uint64_t> component_counts; // See Count_components
        std::unordered_map<dCircuit::ModuleId, std::vector<const dCircuit::Component*>> sorted_components;
        std::uint64_t done_steps = 0;
        std::uint64_t total_steps = 1;

        CircuitBuilder builder;
        std::vector<ModuleInstance> instances;
        std::vector<PinBits> open_outputs; // Where Follow_output currently is, to find loops
        std::vector<dCircuit::Problem> problems;
        struct DiskUser {
            InstanceIndex instance = MAIN_INSTANCE;
            dCircuit::ComponentId component = 0;
        };
        std::map<std::filesystem::path, DiskUser> disk_files; // Two disks with the same file would overwrite each other
        dSim::CompiledCircuit circuit;
    };
}
