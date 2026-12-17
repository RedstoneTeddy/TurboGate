#include "compiler.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "../circuit/validation.hpp"
#include "../utilities/file_handler.hpp"
#include "memory_file.hpp"
#include "node_order.hpp"

using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::PinDirection;
using dSim::NodeKind;

static_assert(dCircuit::MAX_BIT_WIDTH == dSim::MAX_BIT_WIDTH);
static_assert(dCircuit::MAX_ADDRESS_BITS == dSim::MAX_ADDRESS_BITS);
static_assert(dCircuit::MAX_DELAY == dSim::MAX_DELAY);

// "Library-private" functions
namespace {
    // How much of the progress bar every part gets. The rest is for the builder.
    const double CHECK_PROGRESS = 0.3;
    const double NODES_PROGRESS = 0.6;
    const std::uint64_t STEPS_PER_REPORT = 1000;

    std::uint64_t Get_pin_key(ComponentId component, std::uint32_t pin) {
        return (static_cast<std::uint64_t>(component) << 32) | pin;
    }

    // Sorted, so the same project always gives exactly the same circuit
    std::vector<ComponentId> Get_sorted_ids(const dCircuit::Module& module) {
        std::vector<ComponentId> ids;
        for (const auto& [id, component] : module.components) {
            ids.push_back(id);
        }
        std::sort(ids.begin(), ids.end());
        return ids;
    }
}


namespace sim {

    bool Compiler::Compile(const dCircuit::Project& new_project, const std::filesystem::path& project_folder) {
        this->project = new_project;
        this->folder = project_folder;
        this->wire_lookups.clear();
        this->builder = CircuitBuilder();
        this->instances.clear();
        this->open_requests.clear();
        this->problems.clear();
        this->circuit = dSim::CompiledCircuit();
        this->component_counts.clear();
        this->done_steps = 0;

        const auto can_run = [this]() {
            return std::none_of(this->problems.begin(), this->problems.end(), [](const dCircuit::Problem& problem) {
                return problem.level == dCircuit::ProblemLevel::CRITICAL;
            });
        };

        // Check everything first, so the rest of the compiler can trust the data
        if (!this->project.modules.contains(this->project.main_module)) {
            this->problems.push_back(dCircuit::Problem{.message = "The main module does not exist"});
            return false;
        }
        const auto used_modules = circuit::Get_used_modules(this->project, this->project.main_module);
        std::size_t checked_modules = 0;
        for (const dCircuit::ModuleId module_id : used_modules) {
            if (this->progress_function) {
                this->progress_function(CHECK_PROGRESS * static_cast<double>(checked_modules++) / static_cast<double>(used_modules.size()));
            }
            const dCircuit::Module& module = this->project.modules.at(module_id);
            const std::vector<dCircuit::Problem> found = circuit::Find_problems(this->project, module);
            this->problems.insert(this->problems.end(), found.begin(), found.end());

            WireLookup& lookup = this->wire_lookups[module_id];
            for (const auto& [id, wire] : module.wires) {
                lookup[Get_pin_key(wire.to.component, wire.to.pin)] = wire.from;
            }
        }
        if (!can_run()) {
            return false;
        }

        // First create all nodes, then connect them. Because of loops this can not be done in one step.
        this->total_steps = std::max<std::uint64_t>(this->Count_components(this->project.main_module) * 2, 1);
        this->Add_instance(this->project.main_module, MAIN_INSTANCE, 0);
        for (InstanceIndex i = 0; i < this->instances.size(); i++) {
            this->Connect_nodes(i);
        }
        if (!can_run()) {
            return false;
        }
        this->circuit = this->builder.Build();
        const std::vector<dSim::NodeIndex> new_numbers = Improve_node_order(this->circuit);
        for (ModuleInstance& instance : this->instances) {
            for (auto& [component, node] : instance.nodes) {
                node = new_numbers[node];
            }
        }
        return true;
    }

    std::uint64_t Compiler::Count_components(dCircuit::ModuleId module_id) {
        const auto known_count = this->component_counts.find(module_id);
        if (known_count != this->component_counts.end()) {
            return known_count->second;
        }
        std::uint64_t count = 0;
        for (const auto& [id, component] : this->project.modules.at(module_id).components) {
            count++;
            if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings)) {
                count += this->Count_components(settings->module_id);
            }
        }
        return this->component_counts[module_id] = count;
    }

    void Compiler::Report_progress() {
        this->done_steps++;
        if (this->progress_function && this->done_steps % STEPS_PER_REPORT == 0) {
            this->progress_function(CHECK_PROGRESS + NODES_PROGRESS * static_cast<double>(this->done_steps) / static_cast<double>(this->total_steps));
        }
    }

    void Compiler::Add_instance(dCircuit::ModuleId module_id, InstanceIndex parent, ComponentId component) {
        const InstanceIndex index = static_cast<InstanceIndex>(this->instances.size());
        this->instances.push_back(ModuleInstance{module_id, parent, component, {}, {}});
        if (component != 0) {
            this->instances[parent].children[component] = index;
        }

        const dCircuit::Module& module = this->project.modules.at(module_id);
        for (const ComponentId id : Get_sorted_ids(module)) {
            this->Report_progress();
            const dCircuit::Component& inner = module.components.at(id);
            if (inner.type == ComponentType::MODULE) {
                this->Add_instance(std::get<dCircuit::ModuleSettings>(inner.settings).module_id, index, id);
            } else {
                this->Add_node(index, inner);
            }
        }
    }

    void Compiler::Add_node(InstanceIndex instance, const dCircuit::Component& component) {
        const auto add_gate = [&](NodeKind kind, bool inverted) {
            return this->builder.Add_gate(kind, inverted, std::get<dCircuit::GateSettings>(component.settings).bit_width);
        };

        Signal output;
        switch (component.type) {
            case ComponentType::AND: output = add_gate(NodeKind::AND, false); break;
            case ComponentType::OR: output = add_gate(NodeKind::OR, false); break;
            case ComponentType::XOR: output = add_gate(NodeKind::XOR, false); break;
            case ComponentType::NAND: output = add_gate(NodeKind::AND, true); break;
            case ComponentType::NOR: output = add_gate(NodeKind::OR, true); break;
            case ComponentType::XNOR: output = add_gate(NodeKind::XOR, true); break;
            case ComponentType::NOT: output = add_gate(NodeKind::OR, true); break;
            case ComponentType::BUFFER: {
                const auto& settings = std::get<dCircuit::GateSettings>(component.settings);
                output = this->builder.Add_delay(settings.bit_width, settings.delay);
                break;
            }
            case ComponentType::CONSTANT: {
                const auto& settings = std::get<dCircuit::ConstantSettings>(component.settings);
                output = this->builder.Add_source(settings.bit_width, settings.value);
                break;
            }
            case ComponentType::CLOCK:
                output = this->builder.Add_clock(std::get<dCircuit::ClockSettings>(component.settings).half_period);
                break;
            case ComponentType::RAM:
            case ComponentType::ROM: {
                const auto& settings = std::get<dCircuit::MemorySettings>(component.settings);
                std::vector<std::uint64_t> words;
                if (!settings.file_path.empty()) {
                    try {
                        words = Load_memory_file(this->folder / util::Text_to_path(settings.file_path), settings.address_bits, settings.data_bits);
                    } catch (const std::runtime_error& e) {
                        this->Add_problem(instance, component.id, e.what());
                    }
                }
                output = this->builder.Add_memory(component.type == ComponentType::RAM, settings.address_bits, settings.data_bits, std::move(words));
                break;
            }
            case ComponentType::SWITCH:
            case ComponentType::BUTTON:
                output = this->builder.Add_source(std::get<dCircuit::InteractionSettings>(component.settings).bit_width);
                break;
            case ComponentType::METER:
                output = this->builder.Add_meter(std::get<dCircuit::InteractionSettings>(component.settings).bit_width);
                break;
            default:
                return; // Splitters, lamps, module pins... are no nodes
        }
        this->instances[instance].nodes[component.id] = output.parts[0].node;
    }

    void Compiler::Connect_nodes(InstanceIndex instance) {
        const dCircuit::Module& module = this->project.modules.at(this->instances[instance].module_id);
        for (const ComponentId id : Get_sorted_ids(module)) {
            this->Report_progress();
            const dCircuit::Component& component = module.components.at(id);

            // Which inputs does it have? This is faster than Get_pins
            std::vector<int> input_widths;
            int output_width = 1;
            if (const auto* gate = std::get_if<dCircuit::GateSettings>(&component.settings)) {
                input_widths.assign(static_cast<std::size_t>(gate->input_count), gate->bit_width);
                output_width = gate->bit_width;
            } else if (const auto* memory = std::get_if<dCircuit::MemorySettings>(&component.settings)) {
                input_widths = {memory->address_bits};
                if (component.type == ComponentType::RAM) {
                    input_widths.insert(input_widths.end(), {memory->data_bits, 1});
                }
                output_width = memory->data_bits;
            } else if (component.type == ComponentType::METER) {
                output_width = std::get<dCircuit::InteractionSettings>(component.settings).bit_width;
                input_widths = {output_width};
            } else {
                continue;
            }

            std::vector<Signal> inputs(input_widths.size());
            for (std::size_t i = 0; i < inputs.size(); i++) {
                this->Follow_input(instance, id, static_cast<std::uint32_t>(i), 0, input_widths[i], inputs[i]);
            }
            const dSim::NodeIndex node = this->instances[instance].nodes.at(id);
            this->builder.Connect(Signal{{SignalPart{node, 0, output_width}}}, inputs);
        }
    }



    // Following the cables
    void Compiler::Follow_input(InstanceIndex instance, ComponentId component, std::uint32_t pin, int first_bit, int bit_width, Signal& signal) {
        const WireLookup& lookup = this->wire_lookups.at(this->instances[instance].module_id);
        const auto wire = lookup.find(Get_pin_key(component, pin));
        if (wire == lookup.end()) {
            signal.parts.push_back(SignalPart{dSim::ZERO_NODE, 0, bit_width}); // Not connected
            return;
        }
        this->Follow_output(instance, wire->second.component, wire->second.pin, first_bit, bit_width, signal);
    }

    void Compiler::Follow_output(InstanceIndex instance, ComponentId component, std::uint32_t pin, int first_bit, int bit_width, Signal& signal) {
        const ModuleInstance& current = this->instances[instance];
        const auto node = current.nodes.find(component);
        if (node != current.nodes.end()) {
            signal.parts.push_back(SignalPart{node->second, first_bit, bit_width});
            return;
        }

        // Did we already come here on the way? Then the cable is a loop without any gate, and has no value.
        const Request request{instance, component, PinDirection::OUTPUT, pin, first_bit, bit_width};
        if (std::find(this->open_requests.begin(), this->open_requests.end(), request) != this->open_requests.end()) {
            this->Add_problem(instance, component, "This cable is a loop without any gate in it");
            signal.parts.push_back(SignalPart{dSim::ZERO_NODE, 0, bit_width});
            return;
        }
        this->open_requests.push_back(request);

        const dCircuit::Component& target = this->Get_component(instance, component);
        switch (target.type) {
            case ComponentType::SPLITTER: {
                // Skip the parts before this pin
                const auto& part_widths = std::get<dCircuit::CableSettings>(target.settings).part_widths;
                int offset = 0;
                for (std::uint32_t i = 0; i < pin; i++) {
                    offset += part_widths[i];
                }
                this->Follow_input(instance, component, 0, offset + first_bit, bit_width, signal);
                break;
            }
            case ComponentType::MERGER: {
                // The bits we need can come from several inputs
                const auto& part_widths = std::get<dCircuit::CableSettings>(target.settings).part_widths;
                int part_start = 0;
                for (std::uint32_t i = 0; i < part_widths.size(); i++) {
                    const int start = std::max(first_bit, part_start);
                    const int end = std::min(first_bit + bit_width, part_start + part_widths[i]);
                    if (start < end) {
                        this->Follow_input(instance, component, i, start - part_start, end - start, signal);
                    }
                    part_start += part_widths[i];
                }
                break;
            }
            case ComponentType::MODULE: // Go into the module. The pin is the id of the MODULE_OUTPUT inside.
                this->Follow_input(current.children.at(component), pin, 0, first_bit, bit_width, signal);
                break;
            case ComponentType::MODULE_INPUT: // Go out of the module
                this->Follow_input(current.parent, current.component, component, first_bit, bit_width, signal);
                break;
            default:
                throw std::logic_error("Follow_output: this component has no output");
        }
        this->open_requests.pop_back();
    }



    // Looking inside of the circuit
    std::optional<InstanceIndex> Compiler::Get_child(InstanceIndex instance, ComponentId component) const {
        const auto& children = this->instances.at(instance).children;
        const auto child = children.find(component);
        return child == children.end() ? std::nullopt : std::optional(child->second);
    }

    std::optional<dSim::NodeIndex> Compiler::Get_node(InstanceIndex instance, ComponentId component) const {
        const auto& nodes = this->instances.at(instance).nodes;
        const auto node = nodes.find(component);
        return node == nodes.end() ? std::nullopt : std::optional(node->second);
    }

    Signal Compiler::Get_signal(InstanceIndex instance, const dCircuit::PinInfo& pin) {
        Signal signal;
        if (pin.ref.direction == PinDirection::INPUT) {
            this->Follow_input(instance, pin.ref.component, pin.ref.pin, 0, pin.bit_width, signal);
        } else {
            this->Follow_output(instance, pin.ref.component, pin.ref.pin, 0, pin.bit_width, signal);
        }
        return signal;
    }

    const dCircuit::Component& Compiler::Get_component(InstanceIndex instance, ComponentId component) const {
        return this->project.modules.at(this->instances[instance].module_id).components.at(component);
    }

    void Compiler::Add_problem(InstanceIndex instance, ComponentId component, const std::string& message) {
        // Every instance of a module has the same problem, but it should only be in the list once
        const dCircuit::ModuleId module_id = this->instances[instance].module_id;
        const bool is_known = std::any_of(this->problems.begin(), this->problems.end(), [&](const dCircuit::Problem& problem) {
            return problem.module_id == module_id && problem.component == component && problem.message == message;
        });
        if (!is_known) {
            this->problems.push_back(dCircuit::Problem{dCircuit::ProblemLevel::CRITICAL, message, module_id, component, 0});
        }
    }
}
