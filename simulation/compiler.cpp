#include "compiler.hpp"

#include <algorithm>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>

#include "../circuit/editing.hpp"
#include "../circuit/keypad.hpp"
#include "../circuit/sorting.hpp"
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
}


namespace sim {

    bool Compiler::Compile(dCircuit::Project new_project, const std::filesystem::path& project_folder) {
        this->Reset();
        this->project = std::move(new_project);
        this->folder = project_folder;

        // Check everything first, so the rest of the compiler can trust the data
        this->Check_modules();
        if (!this->Can_run()) {
            return false;
        }

        // First create all nodes, then connect them. Because of loops this can not be done in one step.
        this->total_steps = std::max<std::uint64_t>(this->Count_components(this->project.main_module) * 2, 1);
        this->Add_instance(this->project.main_module, MAIN_INSTANCE, 0);
        for (InstanceIndex i = 0; i < this->instances.size(); i++) {
            this->Connect_nodes(i);
        }
        if (!this->Can_run()) {
            return false;
        }

        // The simulator is faster with another order of the nodes, so they all get new numbers
        this->circuit = this->builder.Build();
        const std::vector<dSim::NodeIndex> new_numbers = Improve_node_order(this->circuit);
        for (ModuleInstance& instance : this->instances) {
            for (auto& [component, node] : instance.nodes) {
                node = new_numbers[node];
            }
        }
        return true;
    }

    void Compiler::Reset() {
        this->wire_lookups.clear();
        this->underground_entrances.clear();
        this->component_counts.clear();
        this->sorted_components.clear();
        this->done_steps = 0;
        this->builder = CircuitBuilder();
        this->instances.clear();
        this->open_outputs.clear();
        this->problems.clear();
        this->disk_files.clear();
        this->circuit = dSim::CompiledCircuit();
    }

    void Compiler::Check_modules() {
        if (!this->project.modules.contains(this->project.main_module)) {
            this->problems.push_back(dCircuit::Problem{.message = "The main module does not exist"});
            return;
        }
        const std::vector<dCircuit::ModuleId> used_modules = circuit::Get_used_modules(this->project, this->project.main_module);
        for (std::size_t i = 0; i < used_modules.size(); i++) {
            if (this->progress_function) {
                this->progress_function(CHECK_PROGRESS * static_cast<double>(i) / static_cast<double>(used_modules.size()));
            }
            const dCircuit::Module& module = this->project.modules.at(used_modules[i]);
            const std::vector<dCircuit::Problem> found = circuit::Find_problems(this->project, module);
            this->problems.insert(this->problems.end(), found.begin(), found.end());

            WireLookup& lookup = this->wire_lookups[module.id];
            for (const auto& [id, wire] : module.wires) {
                lookup[dCircuit::Get_pin_key(wire.to)] = wire.from;
            }
            auto& entrances = this->underground_entrances[module.id];
            for (const auto& [id, component] : module.components) {
                if (component.type == ComponentType::UNDERGROUND_IN) {
                    entrances[component.label] = id; // The validation makes sure that every name is there only once
                }
            }
        }
    }

    bool Compiler::Can_run() const {
        return std::none_of(this->problems.begin(), this->problems.end(), [](const dCircuit::Problem& problem) {
            return problem.level == dCircuit::ProblemLevel::CRITICAL;
        });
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

    const std::vector<const dCircuit::Component*>& Compiler::Get_sorted_components(dCircuit::ModuleId module_id) {
        auto [sorted, is_new] = this->sorted_components.try_emplace(module_id);
        if (is_new) { // The project does not change while compiling, so the pointers stay valid
            sorted->second = circuit::Sort_by_id(this->project.modules.at(module_id).components);
        }
        return sorted->second;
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

        for (const dCircuit::Component* inner : this->Get_sorted_components(module_id)) { // Sorted, so the same project always gives exactly the same circuit
            this->Report_progress();
            if (inner->type == ComponentType::MODULE) {
                this->Add_instance(std::get<dCircuit::ModuleSettings>(inner->settings).module_id, index, inner->id);
            } else {
                this->Add_node(index, *inner);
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
                output = settings.starts_at_zero ? this->builder.Add_late_source(settings.bit_width, settings.value)
                                                 : this->builder.Add_source(settings.bit_width, settings.value);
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
            case ComponentType::DISK: {
                const auto& settings = std::get<dCircuit::MemorySettings>(component.settings);
                const std::filesystem::path path = std::filesystem::absolute(this->folder / util::Text_to_path(settings.file_path)).lexically_normal();
                if (const auto [other, is_new] = this->disk_files.emplace(path, DiskUser{instance, component.id}); !is_new) {
                    const bool is_same_disk = other->second.component == component.id && this->instances[other->second.instance].module_id == this->instances[instance].module_id;
                    if (is_same_disk) { // Another file would not help, every copy of the module has the same settings
                        this->Add_problem(instance, component.id, "This Disk is in another copy of the module too, and all copies use the same file. "
                                                                  "Every Disk needs its own file, so use the module only once.");
                    } else {
                        this->Add_problem(instance, component.id, other->second.instance == instance
                            ? "Another Disk in this module uses the same file. Every Disk needs its own file."
                            : "Another Disk in another module uses the same file. Every Disk needs its own file.",
                            dCircuit::QuickFix::NEW_DISK_FILE);
                    }
                }
                std::vector<std::uint64_t> words;
                std::error_code ignored;
                if (std::filesystem::exists(path, ignored)) { // Otherwise it is a new disk, and the file is created when something is written
                    try {
                        words = Load_memory_file(path, settings.address_bits, settings.data_bits);
                    } catch (const std::runtime_error& e) {
                        this->Add_problem(instance, component.id, e.what());
                    }
                }
                output = this->builder.Add_disk(settings.address_bits, settings.data_bits, settings.seek_ticks, settings.next_ticks, std::move(words), util::Path_to_text(path));
                break;
            }
            case ComponentType::SWITCH:
            case ComponentType::BUTTON:
                output = this->builder.Add_source(std::get<dCircuit::InteractionSettings>(component.settings).bit_width);
                break;
            case ComponentType::KEYPAD:
                output = this->builder.Add_keypad(circuit::Get_code_bits(std::get<dCircuit::KeypadSettings>(component.settings)));
                break;
            case ComponentType::METER:
                output = this->builder.Add_meter(std::get<dCircuit::InteractionSettings>(component.settings).bit_width);
                break;
            case ComponentType::SCREEN: {
                const auto& settings = std::get<dCircuit::ScreenSettings>(component.settings);
                output = this->builder.Add_screen(settings.x_bits, settings.y_bits, settings.Get_color_bits());
                break;
            }
            case ComponentType::SPLITTER: // These are no nodes. Follow_output goes through them, or nobody reads them
            case ComponentType::MERGER:
            case ComponentType::CABLE_NODE:
            case ComponentType::UNDERGROUND_IN:
            case ComponentType::UNDERGROUND_OUT:
            case ComponentType::LAMP:
            case ComponentType::NUMBER_DISPLAY:
            case ComponentType::NULL_OUTPUT:
            case ComponentType::MODULE_INPUT:
            case ComponentType::MODULE_OUTPUT:
            case ComponentType::MODULE:
            case ComponentType::GROUP:
            case ComponentType::COMMENT:
            case ComponentType::COUNT:
                return;
        }
        this->instances[instance].nodes[component.id] = output.parts[0].node;
    }

    void Compiler::Connect_nodes(InstanceIndex instance) {
        for (const dCircuit::Component* sorted_component : this->Get_sorted_components(this->instances[instance].module_id)) {
            const dCircuit::Component& component = *sorted_component;
            this->Report_progress();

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
                } else if (component.type == ComponentType::DISK) {
                    input_widths.insert(input_widths.end(), {memory->data_bits, 1, 1});
                }
                output_width = memory->data_bits + (component.type == ComponentType::DISK ? 2 : 0); // busy and done
            } else if (component.type == ComponentType::METER) {
                output_width = std::get<dCircuit::InteractionSettings>(component.settings).bit_width;
                input_widths = {output_width};
            } else if (const auto* screen = std::get_if<dCircuit::ScreenSettings>(&component.settings)) {
                input_widths = {screen->x_bits, screen->y_bits, screen->Get_color_bits(), 1, 1};
            } else if (const auto* keypad = std::get_if<dCircuit::KeypadSettings>(&component.settings)) {
                input_widths = {1};
                output_width = circuit::Get_code_bits(*keypad) + 1;
            } else {
                continue;
            }

            std::vector<Signal> inputs(input_widths.size());
            for (std::size_t i = 0; i < inputs.size(); i++) {
                this->Follow_input({instance, component.id, static_cast<std::uint32_t>(i), 0, input_widths[i]}, inputs[i]);
            }
            const dSim::NodeIndex node = this->instances[instance].nodes.at(component.id);
            this->builder.Connect(Signal{{SignalPart{node, 0, output_width}}}, inputs);
        }
    }



    // Following the cables
    void Compiler::Follow_input(const PinBits& input, Signal& signal) {
        const WireLookup& lookup = this->wire_lookups.at(this->instances[input.instance].module_id);
        const auto wire = lookup.find(dCircuit::Get_pin_key(circuit::Input_pin(input.component, input.pin)));
        if (wire == lookup.end()) {
            signal.parts.push_back(SignalPart{dSim::ZERO_NODE, 0, input.bit_width}); // Not connected
            return;
        }
        const dCircuit::PinRef& source = wire->second;
        this->Follow_output({input.instance, source.component, source.pin, input.first_bit, input.bit_width}, signal);
    }

    void Compiler::Follow_output(const PinBits& output, Signal& signal) {
        const ModuleInstance& current = this->instances[output.instance];
        const auto node = current.nodes.find(output.component);
        if (node != current.nodes.end()) {
            // Only a keypad and a disk have more outputs on their node: "valid" is the bit above the code, "busy" and "done" are above the data
            int offset = 0;
            if (output.pin != 0) {
                const dCircuit::Component& component = this->Get_component(output.instance, output.component);
                offset = component.type == ComponentType::DISK ? std::get<dCircuit::MemorySettings>(component.settings).data_bits + static_cast<int>(output.pin) - 1
                                                              : circuit::Get_code_bits(std::get<dCircuit::KeypadSettings>(component.settings));
            }
            signal.parts.push_back(SignalPart{node->second, offset + output.first_bit, output.bit_width});
            return;
        }

        // Did we already come here on the way? Then the cable is a loop without any gate, and has no value.
        if (std::find(this->open_outputs.begin(), this->open_outputs.end(), output) != this->open_outputs.end()) {
            this->Add_problem(output.instance, output.component, "This cable is a loop without any gate in it");
            signal.parts.push_back(SignalPart{dSim::ZERO_NODE, 0, output.bit_width});
            return;
        }
        this->open_outputs.push_back(output);

        const dCircuit::Component& target = this->Get_component(output.instance, output.component);
        switch (target.type) {
            case ComponentType::SPLITTER: {
                // Skip the parts before this pin
                const std::vector<int>& part_widths = std::get<dCircuit::CableSettings>(target.settings).part_widths;
                const int offset = std::accumulate(part_widths.begin(), part_widths.begin() + output.pin, 0);
                this->Follow_input({output.instance, output.component, 0, offset + output.first_bit, output.bit_width}, signal);
                break;
            }
            case ComponentType::MERGER: {
                // The bits we need can come from several inputs
                const std::vector<int>& part_widths = std::get<dCircuit::CableSettings>(target.settings).part_widths;
                int part_start = 0;
                for (std::uint32_t i = 0; i < part_widths.size(); i++) {
                    const int start = std::max(output.first_bit, part_start);
                    const int end = std::min(output.first_bit + output.bit_width, part_start + part_widths[i]);
                    if (start < end) {
                        this->Follow_input({output.instance, output.component, i, start - part_start, end - start}, signal);
                    }
                    part_start += part_widths[i];
                }
                break;
            }
            case ComponentType::CABLE_NODE: // The same bits as at its input
                this->Follow_input({output.instance, output.component, 0, output.first_bit, output.bit_width}, signal);
                break;
            case ComponentType::UNDERGROUND_OUT: { // The same bits as at the input of the entrance with the same name
                const dCircuit::ComponentId entrance = this->underground_entrances.at(current.module_id).at(target.label);
                this->Follow_input({output.instance, entrance, 0, output.first_bit, output.bit_width}, signal);
                break;
            }
            case ComponentType::MODULE: // Go into the module. The pin is the id of the MODULE_OUTPUT inside.
                this->Follow_input({current.children.at(output.component), output.pin, 0, output.first_bit, output.bit_width}, signal);
                break;
            case ComponentType::MODULE_INPUT: // Go out of the module. From outside, the id of the MODULE_INPUT is the pin.
                this->Follow_input({current.parent, current.component, output.component, output.first_bit, output.bit_width}, signal);
                break;
            default:
                throw std::logic_error("Follow_output: this component has no output");
        }
        this->open_outputs.pop_back();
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
        const PinBits bits{instance, pin.ref.component, pin.ref.pin, 0, pin.bit_width};
        if (pin.ref.direction == PinDirection::INPUT) {
            this->Follow_input(bits, signal);
        } else {
            this->Follow_output(bits, signal);
        }
        return signal;
    }

    const dCircuit::Component& Compiler::Get_component(InstanceIndex instance, ComponentId component) const {
        return this->project.modules.at(this->instances[instance].module_id).components.at(component);
    }

    void Compiler::Add_problem(InstanceIndex instance, ComponentId component, const std::string& message, dCircuit::QuickFix fix) {
        // Every instance of a module has the same problem, but it should only be in the list once
        const dCircuit::ModuleId module_id = this->instances[instance].module_id;
        const bool is_known = std::any_of(this->problems.begin(), this->problems.end(), [&](const dCircuit::Problem& problem) {
            return problem.module_id == module_id && problem.component == component && problem.message == message;
        });
        if (!is_known) {
            this->problems.push_back(dCircuit::Problem{dCircuit::ProblemLevel::CRITICAL, message, module_id, component, 0, {}, fix});
        }
    }
}
