#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <tuple>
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
        std::unordered_map<dCircuit::ComponentId, dSim::NodeIndex> nodes;  // Gates, memories and sources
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
        bool Compile(const dCircuit::Project& new_project, const std::filesystem::path& project_folder);

        const std::vector<dCircuit::Problem>& Get_problems() const { return this->problems; } // Also contains warnings
        const dSim::CompiledCircuit& Get_circuit() const { return this->circuit; }

        // To look inside of the running circuit
        const std::vector<ModuleInstance>& Get_instances() const { return this->instances; }
        std::optional<InstanceIndex> Get_child(InstanceIndex instance, dCircuit::ComponentId component) const;
        std::optional<dSim::NodeIndex> Get_node(InstanceIndex instance, dCircuit::ComponentId component) const;
        Signal Get_signal(InstanceIndex instance, const dCircuit::PinInfo& pin); // Read it with Signal::Read(values)

    private:
        // One pin of one instance, and which bits of it: instance, component, direction, pin, first bit, width
        using Request = std::tuple<InstanceIndex, dCircuit::ComponentId, dCircuit::PinDirection, std::uint32_t, int, int>;

        // input pin -> output pin, for every module
        using WireLookup = std::unordered_map<std::uint64_t, dCircuit::PinRef>;

        void Add_instance(dCircuit::ModuleId module_id, InstanceIndex parent, dCircuit::ComponentId component);
        void Add_node(InstanceIndex instance, const dCircuit::Component& component);
        void Connect_nodes(InstanceIndex instance);

        // Follows the wire backwards until a real node is found, and adds the result to "signal"
        void Follow_input(InstanceIndex instance, dCircuit::ComponentId component, std::uint32_t pin, int first_bit, int bit_width, Signal& signal);
        void Follow_output(InstanceIndex instance, dCircuit::ComponentId component, std::uint32_t pin, int first_bit, int bit_width, Signal& signal);

        const dCircuit::Component& Get_component(InstanceIndex instance, dCircuit::ComponentId component) const;
        void Add_problem(InstanceIndex instance, dCircuit::ComponentId component, const std::string& message);

        dCircuit::Project project; // A copy, so the editor can not change it while the simulation runs
        std::filesystem::path folder;
        std::unordered_map<dCircuit::ModuleId, WireLookup> wire_lookups;

        CircuitBuilder builder;
        std::vector<ModuleInstance> instances;
        std::vector<Request> open_requests; // Where Follow_output currently is, to find loops
        std::vector<dCircuit::Problem> problems;
        dSim::CompiledCircuit circuit;
    };
}
