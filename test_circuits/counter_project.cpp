#include "counter_project.hpp"

#include "../circuit/editing.hpp"

using circuit::Add_component;
using circuit::Add_module;
using circuit::Add_wire;
using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GateSettings;
using dCircuit::Module;
using dCircuit::ModuleSettings;
using dCircuit::PortSettings;
using Bends = std::vector<dCircuit::GridPos>;

namespace circuits {

    CounterProject Create_counter_project() {
        CounterProject result;
        dCircuit::Project& project = result.project;
        project.name = "Counter";

        // Half Adder
        Module& half_adder = Add_module(project, "Half Adder");
        const ComponentId half_a = Add_component(half_adder, ComponentType::MODULE_INPUT, {0, 1}, PortSettings{1, 0}, "A");
        const ComponentId half_b = Add_component(half_adder, ComponentType::MODULE_INPUT, {0, 7}, PortSettings{1, 1}, "B");
        const ComponentId half_sum = Add_component(half_adder, ComponentType::MODULE_OUTPUT, {18, 1}, PortSettings{1, 0}, "Sum");
        const ComponentId half_carry = Add_component(half_adder, ComponentType::MODULE_OUTPUT, {18, 7}, PortSettings{1, 1}, "Carry");
        const ComponentId half_xor = Add_component(half_adder, ComponentType::XOR, {10, 0}, GateSettings{1, 2});
        const ComponentId half_and = Add_component(half_adder, ComponentType::AND, {10, 6}, GateSettings{1, 2});
        Add_wire(project, half_adder, Output_pin(half_a), Input_pin(half_xor, 0), {{6, 2}, {6, 1}});
        Add_wire(project, half_adder, Output_pin(half_b), Input_pin(half_xor, 1), {{8, 8}, {8, 3}});
        Add_wire(project, half_adder, Output_pin(half_a), Input_pin(half_and, 0), {{6, 2}, {6, 7}});
        Add_wire(project, half_adder, Output_pin(half_b), Input_pin(half_and, 1), {{8, 8}, {8, 9}});
        Add_wire(project, half_adder, Output_pin(half_xor), Input_pin(half_sum));
        Add_wire(project, half_adder, Output_pin(half_and), Input_pin(half_carry));

        // Flip-Flop: the classic edge-triggered one out of 6 NAND gates
        Module& flip_flop = Add_module(project, "Flip-Flop");
        const ComponentId flip_d = Add_component(flip_flop, ComponentType::MODULE_INPUT, {0, 19}, PortSettings{1, 0}, "D");
        const ComponentId flip_clock = Add_component(flip_flop, ComponentType::MODULE_INPUT, {0, 10}, PortSettings{1, 1}, "Clock");
        const ComponentId flip_q = Add_component(flip_flop, ComponentType::MODULE_OUTPUT, {36, 7}, PortSettings{1, 0}, "Q");
        const ComponentId hold_gate = Add_component(flip_flop, ComponentType::NAND, {10, 0}, GateSettings{1, 2});
        const ComponentId set_gate = Add_component(flip_flop, ComponentType::NAND, {18, 6}, GateSettings{1, 2});
        const ComponentId reset_gate = Add_component(flip_flop, ComponentType::NAND, {18, 12}, GateSettings{1, 3});
        const ComponentId data_gate = Add_component(flip_flop, ComponentType::NAND, {10, 18}, GateSettings{1, 2});
        const ComponentId q_gate = Add_component(flip_flop, ComponentType::NAND, {28, 6}, GateSettings{1, 2});
        const ComponentId not_q_gate = Add_component(flip_flop, ComponentType::NAND, {28, 12}, GateSettings{1, 2});
        Add_wire(project, flip_flop, Output_pin(data_gate), Input_pin(hold_gate, 0), {{16, 20}, {16, 16}, {7, 16}, {7, 1}});
        Add_wire(project, flip_flop, Output_pin(set_gate), Input_pin(hold_gate, 1), {{24, 8}, {24, 5}, {9, 5}, {9, 3}});
        Add_wire(project, flip_flop, Output_pin(hold_gate), Input_pin(set_gate, 0), {{16, 2}, {16, 7}});
        Add_wire(project, flip_flop, Output_pin(flip_clock), Input_pin(set_gate, 1), {{12, 11}, {12, 9}});
        Add_wire(project, flip_flop, Output_pin(set_gate), Input_pin(reset_gate, 0), {{24, 8}, {24, 11}, {15, 11}, {15, 13}});
        Add_wire(project, flip_flop, Output_pin(flip_clock), Input_pin(reset_gate, 1), {{12, 11}, {12, 14}});
        Add_wire(project, flip_flop, Output_pin(data_gate), Input_pin(reset_gate, 2), {{16, 20}, {16, 15}});
        Add_wire(project, flip_flop, Output_pin(reset_gate), Input_pin(data_gate, 0), {{24, 14}, {24, 17}, {8, 17}, {8, 19}});
        Add_wire(project, flip_flop, Output_pin(flip_d), Input_pin(data_gate, 1));
        Add_wire(project, flip_flop, Output_pin(set_gate), Input_pin(q_gate, 0), {{24, 8}, {24, 7}});
        Add_wire(project, flip_flop, Output_pin(not_q_gate), Input_pin(q_gate, 1), {{33, 14}, {33, 11}, {26, 11}, {26, 9}});
        Add_wire(project, flip_flop, Output_pin(q_gate), Input_pin(not_q_gate, 0), {{34, 8}, {34, 10}, {27, 10}, {27, 13}});
        Add_wire(project, flip_flop, Output_pin(reset_gate), Input_pin(not_q_gate, 1), {{24, 14}, {24, 15}});
        Add_wire(project, flip_flop, Output_pin(q_gate), Input_pin(flip_q));

        // Counter Bit: flips on the rising edge if "Carry In" is 1
        Module& counter_bit = Add_module(project, "Counter Bit");
        const ComponentId bit_carry_in = Add_component(counter_bit, ComponentType::MODULE_INPUT, {0, 1}, PortSettings{1, 0}, "Carry In");
        const ComponentId bit_keep = Add_component(counter_bit, ComponentType::MODULE_INPUT, {0, 4}, PortSettings{1, 1}, "Not Reset");
        const ComponentId bit_clock = Add_component(counter_bit, ComponentType::MODULE_INPUT, {0, 8}, PortSettings{1, 2}, "Clock");
        const ComponentId bit_q = Add_component(counter_bit, ComponentType::MODULE_OUTPUT, {46, 0}, PortSettings{1, 0}, "Q");
        const ComponentId bit_carry_out = Add_component(counter_bit, ComponentType::MODULE_OUTPUT, {46, 4}, PortSettings{1, 1}, "Carry Out");
        const ComponentId bit_adder = Add_component(counter_bit, ComponentType::MODULE, {10, 0}, ModuleSettings{half_adder.id});
        const ComponentId bit_and = Add_component(counter_bit, ComponentType::AND, {22, 0}, GateSettings{1, 2});
        const ComponentId bit_flip_flop = Add_component(counter_bit, ComponentType::MODULE, {32, 0}, ModuleSettings{flip_flop.id});
        Add_wire(project, counter_bit, Output_pin(bit_flip_flop, flip_q), Input_pin(bit_adder, half_a), {{42, 1}, {42, -3}, {8, -3}, {8, 1}});
        Add_wire(project, counter_bit, Output_pin(bit_carry_in), Input_pin(bit_adder, half_b));
        Add_wire(project, counter_bit, Output_pin(bit_adder, half_sum), Input_pin(bit_and, 0));
        Add_wire(project, counter_bit, Output_pin(bit_keep), Input_pin(bit_and, 1), {{20, 5}, {20, 3}});
        Add_wire(project, counter_bit, Output_pin(bit_and), Input_pin(bit_flip_flop, flip_d), {{28, 2}, {28, 1}});
        Add_wire(project, counter_bit, Output_pin(bit_clock), Input_pin(bit_flip_flop, flip_clock), {{30, 9}, {30, 2}});
        Add_wire(project, counter_bit, Output_pin(bit_flip_flop, flip_q), Input_pin(bit_q));
        Add_wire(project, counter_bit, Output_pin(bit_adder, half_carry), Input_pin(bit_carry_out), {{19, 2}, {19, 7}, {44, 7}, {44, 5}});

        // Counter
        Module& counter = Add_module(project, "Counter");
        const ComponentId counter_reset = Add_component(counter, ComponentType::MODULE_INPUT, {0, 0}, PortSettings{1, 0}, "Reset");
        const ComponentId counter_clock = Add_component(counter, ComponentType::MODULE_INPUT, {0, 6}, PortSettings{1, 1}, "Clock");
        const ComponentId counter_output = Add_component(counter, ComponentType::MODULE_OUTPUT, {46, 0}, PortSettings{8, 0}, "Number");
        const ComponentId counter_not = Add_component(counter, ComponentType::NOT, {8, 0}, GateSettings{1, 1});
        const ComponentId counter_one = Add_component(counter, ComponentType::CONSTANT, {8, -4}, dCircuit::ConstantSettings{1, 1});
        const ComponentId merger = Add_component(counter, ComponentType::MERGER, {40, 0}, dCircuit::CableSettings{{1, 1, 1, 1, 1, 1, 1, 1}});
        dCircuit::PinRef carry = Output_pin(counter_one);
        for (int i = 0; i < 8; i++) {
            const int y = 6 * i;
            const ComponentId bit = Add_component(counter, ComponentType::MODULE, {20, y}, ModuleSettings{counter_bit.id});
            Add_wire(project, counter, carry, Input_pin(bit, bit_carry_in), i == 0 ? Bends{{18, -3}, {18, 1}} : Bends{});
            Add_wire(project, counter, Output_pin(counter_not), Input_pin(bit, bit_keep), {{16, 2}, {16, y + 2}});
            Add_wire(project, counter, Output_pin(counter_clock), Input_pin(bit, bit_clock), {{14, 7}, {14, y + 3}});
            Add_wire(project, counter, Output_pin(bit, bit_q), Input_pin(merger, static_cast<std::uint32_t>(i)), {{30 + i, y + 1}, {30 + i, 1 + i}});
            carry = Output_pin(bit, bit_carry_out);
        }
        Add_wire(project, counter, Output_pin(counter_reset), Input_pin(counter_not));
        Add_wire(project, counter, Output_pin(merger), Input_pin(counter_output));

        // Main
        Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        result.reset_switch = Add_component(main, ComponentType::SWITCH, {0, 0}, dCircuit::InteractionSettings{1}, "Reset");
        const ComponentId clock = Add_component(main, ComponentType::CLOCK, {0, 4}, dCircuit::ClockSettings{COUNTER_HALF_PERIOD});
        result.counter = Add_component(main, ComponentType::MODULE, {10, 0}, ModuleSettings{counter.id});
        result.display = Add_component(main, ComponentType::NUMBER_DISPLAY, {24, 0}, dCircuit::InteractionSettings{8});
        Add_wire(project, main, Output_pin(result.reset_switch), Input_pin(result.counter, counter_reset));
        Add_wire(project, main, Output_pin(clock), Input_pin(result.counter, counter_clock), {{7, 5}, {7, 2}});
        Add_wire(project, main, Output_pin(result.counter, counter_output), Input_pin(result.display));
        return result;
    }
}
