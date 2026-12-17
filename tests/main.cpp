#include <algorithm>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "../simulation/circuit_builder.hpp"
#include "../simulation/event_simulator.hpp"
#include "../simulation/memory_file.hpp"
#include "../simulation/node_order.hpp"
#include "../test_circuits/mini_cpu.hpp"
#include "../test_circuits/parts.hpp"
#include "test_tools.hpp"

// Run with "make tests". This file tests the simulator itself, test_tools.hpp lists all other files.
// "./build/tests Groups" only runs the tests with "Groups" in their name.

using circuits::Parts;
using dSim::NodeKind;
using sim::Signal;

namespace {

    void Set(sim::Simulator& simulator, const Signal& source, std::uint64_t value) {
        simulator.Set_source(source.parts[0].node, value);
    }

    std::uint64_t Read(const sim::Simulator& simulator, const Signal& signal) {
        return signal.Read(simulator.Get_values().data());
    }



    void Test_gates() {
        sim::CircuitBuilder builder;
        const Signal a = builder.Add_source(4);
        const Signal b = builder.Add_source(4);
        const Signal c = builder.Add_source(4);
        struct GateTest {
            std::string name;
            Signal output;
            std::function<std::uint64_t(std::uint64_t, std::uint64_t, std::uint64_t)> expected;
        };
        const std::vector<Signal> abc = {a, b, c};
        const std::vector<GateTest> gates = {
            {"AND",    builder.Add_gate(NodeKind::AND, false, 4, abc), [](auto x, auto y, auto z) { return x & y & z; }},
            {"OR",     builder.Add_gate(NodeKind::OR,  false, 4, abc), [](auto x, auto y, auto z) { return x | y | z; }},
            {"XOR",    builder.Add_gate(NodeKind::XOR, false, 4, abc), [](auto x, auto y, auto z) { return x ^ y ^ z; }},
            {"NAND",   builder.Add_gate(NodeKind::AND, true,  4, abc), [](auto x, auto y, auto z) { return ~(x & y & z) & 15; }},
            {"NOR",    builder.Add_gate(NodeKind::OR,  true,  4, abc), [](auto x, auto y, auto z) { return ~(x | y | z) & 15; }},
            {"XNOR",   builder.Add_gate(NodeKind::XOR, true,  4, abc), [](auto x, auto y, auto z) { return ~(x ^ y ^ z) & 15; }},
            {"NOT",    builder.Add_gate(NodeKind::OR,  true,  4, {a}), [](auto x, auto, auto) { return ~x & 15; }},
            {"BUFFER", builder.Add_gate(NodeKind::OR,  false, 4, {a}), [](auto x, auto, auto) { return x; }}
        };

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        for (std::uint64_t i = 0; i < 4096; i++) {
            const std::uint64_t x = i & 15;
            const std::uint64_t y = (i >> 4) & 15;
            const std::uint64_t z = i >> 8;
            Set(simulator, a, x);
            Set(simulator, b, y);
            Set(simulator, c, z);
            simulator.Run_ticks(1);
            for (const GateTest& gate : gates) {
                Check_equal(gate.name, Read(simulator, gate.output), gate.expected(x, y, z));
            }
        }
    }

    void Test_delay() {
        // 10 buffers in a row: the signal needs exactly 10 ticks
        sim::CircuitBuilder builder;
        const Signal input = builder.Add_source(1);
        Signal output = input;
        for (int i = 0; i < 10; i++) {
            output = builder.Add_gate(NodeKind::OR, false, 1, {output});
        }
        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        Set(simulator, input, 1);
        simulator.Run_ticks(9);
        Check_equal("Output after 9 ticks", Read(simulator, output), 0);
        simulator.Run_ticks(1);
        Check_equal("Output after 10 ticks", Read(simulator, output), 1);
    }

    // Has to know every change of a signal, with the exact tick
    void Test_meter() {
        sim::CircuitBuilder builder;
        const Signal clock = builder.Add_clock(7);
        const Signal input = builder.Add_source(4, 3);
        const Signal clock_meter = builder.Add_meter(1, {clock});
        const Signal both_meter = builder.Add_meter(6, {sim::Merge({clock, input, clock})}); // Bits from several places
        sim::EventSimulator simulator;
        simulator.Load(builder.Build());

        std::mt19937_64 random(1);
        std::vector<std::uint64_t> clock_values; // The correct value in every tick
        std::vector<std::uint64_t> both_values;
        for (int tick = 0; tick < 1000; tick++) {
            if (random() % 5 == 0) {
                Set(simulator, input, random() & 0xF);
            }
            clock_values.push_back(Read(simulator, clock));
            both_values.push_back(Read(simulator, clock) * 0b100001 + (Read(simulator, input) << 1));
            simulator.Run_ticks(1);
        }

        const auto check = [&](const Signal& meter, const std::vector<std::uint64_t>& expected) {
            const sim::MeterRecording& recording = simulator.Get_meter(meter.parts[0].node);
            const std::deque<dSim::MeterSample>& samples = recording.Get_samples();
            std::size_t change_count = 1;
            for (std::size_t tick = 1; tick < expected.size(); tick++) {
                change_count += expected[tick] != expected[tick - 1];
            }
            Check_equal("Number of samples", samples.size(), change_count);
            for (std::size_t i = 0; i < samples.size(); i++) {
                const std::uint64_t end = i + 1 < samples.size() ? samples[i + 1].tick : expected.size();
                for (std::uint64_t tick = samples[i].tick; tick < end; tick++) {
                    Check_equal("Recorded value in tick " + std::to_string(tick), samples[i].value, expected[tick]);
                }
            }

            // What the window shows has to fit to it too, at every zoom
            for (const double ticks_per_column : {0.1, 1.0, 3.0, 10.0, 200.0}) {
                const dSim::MeterView view = recording.Get_view(100, 900, ticks_per_column);
                Check_equal("Start of the view", view.segments.front().tick, 100);
                Check("Not more than it can show", ticks_per_column <= 1.0 || static_cast<double>(view.segments.size()) <= 2.0 * 800.0 / ticks_per_column + 2.0);
                for (std::size_t i = 0; i < view.segments.size(); i++) {
                    const dSim::MeterSegment& segment = view.segments[i];
                    const std::uint64_t end = i + 1 < view.segments.size() ? view.segments[i + 1].tick : view.end_tick;
                    Check("The segments are sorted", segment.tick < end);
                    Check("Everything is exact when it is big enough", !segment.is_busy || ticks_per_column > 1.0);
                    for (std::uint64_t tick = segment.tick; tick < end && !segment.is_busy; tick++) {
                        Check_equal("Shown value in tick " + std::to_string(tick), segment.value, expected[tick]);
                    }
                }
            }
        };
        check(clock_meter, clock_values);
        check(both_meter, both_values);

        // It only keeps the newest samples
        sim::MeterRecording small(1, 10);
        for (std::uint64_t tick = 0; tick < 100; tick++) {
            small.Add(tick, tick % 2);
        }
        const dSim::MeterView view = small.Get_view(0, 100, 1.0);
        Check_equal("Forgotten ticks", view.known_from, 90);
        Check_equal("Kept samples", view.segments.size(), 10);
    }

    // One buffer with a delay has to do exactly the same as many buffers in a row
    void Test_long_delay() {
        std::mt19937_64 random(1);
        for (const int delay : {1, 2, 3, 10, 50}) {
            sim::CircuitBuilder builder;
            const Signal input = builder.Add_source(8);
            const Signal single = builder.Add_delay(8, delay, {input});
            Signal row = input;
            for (int i = 0; i < delay; i++) {
                row = builder.Add_gate(NodeKind::OR, false, 8, {row});
            }
            sim::EventSimulator simulator;
            simulator.Load(builder.Build());
            for (int tick = 0; tick < 500; tick++) {
                if (random() % 4 == 0) { // Often faster than the delay, so many changes are on the way at once
                    Set(simulator, input, random() & 0xFF);
                }
                simulator.Run_ticks(1);
                Check_equal("Delay " + std::to_string(delay) + ", tick " + std::to_string(tick), Read(simulator, single), Read(simulator, row));
            }
            simulator.Run_ticks(static_cast<std::uint64_t>(delay));
            Check("Nothing is on the way anymore", simulator.Is_settled());
        }

        // A short pulse is not lost, also when many ticks are done at once
        sim::CircuitBuilder builder;
        const Signal input = builder.Add_source(1);
        const Signal output = builder.Add_delay(1, dSim::MAX_DELAY, {input});
        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        Set(simulator, input, 1);
        simulator.Run_ticks(1);
        Set(simulator, input, 0);
        simulator.Run_ticks(dSim::MAX_DELAY - 2);
        Check_equal("Just before the pulse", Read(simulator, output), 0);
        Check("The pulse is still on the way", !simulator.Is_settled());
        simulator.Run_ticks(1);
        Check_equal("The pulse", Read(simulator, output), 1);
        simulator.Run_ticks(1);
        Check_equal("After the pulse", Read(simulator, output), 0);
        Check("Everything arrived", simulator.Is_settled());
    }

    void Test_cables() {
        sim::CircuitBuilder builder;
        const Signal input = builder.Add_source(8);
        const Signal low = sim::Split(input, 0, 4);
        const Signal high = sim::Split(input, 4, 4);
        const Signal swapped = builder.Add_gate(NodeKind::OR, false, 8, {sim::Merge({high, low})});
        const Signal repeated = builder.Add_gate(NodeKind::OR, false, 64, {sim::Repeat(sim::Split(input, 7), 64)});
        const Signal nested = builder.Add_gate(NodeKind::OR, false, 2, {sim::Split(sim::Merge({high, low}), 3, 2)});

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        for (std::uint64_t i = 0; i < 256; i++) {
            const std::uint64_t expected_swapped = (i >> 4) | ((i & 15) << 4);
            Set(simulator, input, i);
            simulator.Run_ticks(1);
            Check_equal("Swapped halves", Read(simulator, swapped), expected_swapped);
            Check_equal("Repeated bit", Read(simulator, repeated), (i & 128) != 0 ? ~std::uint64_t{0} : 0);
            Check_equal("Split of a merge", Read(simulator, nested), (expected_swapped >> 3) & 3);
        }
    }

    void Test_adder(bool bus_wide) {
        sim::CircuitBuilder builder;
        Parts parts(builder, bus_wide);
        const Signal a = builder.Add_source(32);
        const Signal b = builder.Add_source(32);
        const Signal carry_in = builder.Add_source(1);
        const circuits::AdderOutput adder = parts.Adder(a, b, carry_in);

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        std::mt19937_64 random(1);
        for (int i = 0; i < 1000; i++) {
            const std::uint64_t x = random() & 0xFFFFFFFF;
            const std::uint64_t y = random() & 0xFFFFFFFF;
            const std::uint64_t c = random() & 1;
            Set(simulator, a, x);
            Set(simulator, b, y);
            Set(simulator, carry_in, c);
            simulator.Run_ticks(70);
            Check_equal("Sum", Read(simulator, sim::Merge({adder.sum, adder.carry})), x + y + c);
        }
    }

    void Test_sr_latch() {
        sim::CircuitBuilder builder;
        Parts parts(builder, true);
        const Signal set = builder.Add_source(1);
        const Signal reset = builder.Add_source(1);
        const circuits::LatchOutput latch = parts.Sr_latch(set, reset);

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        const std::uint64_t start = Read(simulator, latch.q);
        Check_equal("not_q at the start", Read(simulator, latch.not_q), 1 - start);
        simulator.Run_ticks(100);
        Check_equal("Evaluations of a settled latch", simulator.Get_evaluation_count(), 0);

        for (int i = 0; i < 3; i++) {
            for (const std::uint64_t value : {1, 0}) {
                const Signal& input = value == 1 ? set : reset;
                Set(simulator, input, 1);
                simulator.Run_ticks(5);
                Set(simulator, input, 0);
                simulator.Run_ticks(5);
                Check_equal("q", Read(simulator, latch.q), value);
                Check_equal("not_q", Read(simulator, latch.not_q), 1 - value);
            }
        }
    }

    void Test_endless_loop() {
        // A NOT connected to itself never settles, it has to blink every tick
        sim::CircuitBuilder builder;
        const Signal gate = builder.Add_gate(NodeKind::OR, true, 1);
        builder.Connect(gate, {gate});
        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        std::uint64_t last_value = Read(simulator, gate);
        for (int i = 0; i < 10; i++) {
            simulator.Run_ticks(1);
            Check_equal("Blinking NOT", Read(simulator, gate), 1 - last_value);
            last_value = 1 - last_value;
        }
    }

    void Test_flip_flop(bool bus_wide) {
        sim::CircuitBuilder builder;
        Parts parts(builder, bus_wide);
        const Signal data = builder.Add_source(8);
        const Signal clock = builder.Add_source(1);
        const Signal q = parts.Flip_flop(data, clock);

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        std::mt19937_64 random(2);
        for (int i = 0; i < 500; i++) {
            const std::uint64_t value = random() & 0xFF;
            Set(simulator, data, value);
            simulator.Run_ticks(10);
            Set(simulator, clock, 1);
            simulator.Run_ticks(10);
            Check_equal("q after the rising edge", Read(simulator, q), value);

            Set(simulator, data, random()); // Must be ignored
            simulator.Run_ticks(10);
            Check_equal("q while the clock is 1", Read(simulator, q), value);
            Set(simulator, clock, 0);
            simulator.Run_ticks(10);
            Check_equal("q after the falling edge", Read(simulator, q), value);
        }
    }

    void Test_counter(bool bus_wide) {
        sim::CircuitBuilder builder;
        Parts parts(builder, bus_wide);
        const Signal reset = builder.Add_source(1, 1);
        const Signal clock = builder.Add_clock(50);
        const Signal counter = parts.Counter(8, reset, clock);

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        simulator.Run_ticks(200);
        Set(simulator, reset, 0);
        for (std::uint64_t i = 1; i < 600; i++) {
            simulator.Run_ticks(100);
            Check_equal("Counter", Read(simulator, counter), i % 256);
        }
        Check_equal("Tick", simulator.Get_tick(), 200 + 599 * 100);
    }

    void Test_ram() {
        sim::CircuitBuilder builder;
        const Signal address = builder.Add_source(4);
        const Signal data_in = builder.Add_source(12);
        const Signal write_enable = builder.Add_source(1);
        const Signal data_out = builder.Add_ram(4, 12, address, data_in, write_enable);

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        std::vector<std::uint64_t> expected(16, 0);
        std::mt19937_64 random(3);
        const auto random_step = [&]() {
            const std::uint64_t new_address = random() & 15;
            const std::uint64_t new_data = random() & 0xFFF;
            const std::uint64_t enable = random() & 1;
            Set(simulator, address, new_address);
            Set(simulator, data_in, new_data);
            simulator.Run_ticks(1);
            Check_equal("Read", Read(simulator, data_out), expected[new_address]);

            Set(simulator, write_enable, enable);
            simulator.Run_ticks(1);
            expected[new_address] = enable == 1 ? new_data : expected[new_address];
            Check_equal("Read after writing", Read(simulator, data_out), expected[new_address]);

            const std::uint64_t other_data = random() & 0xFFF; // While "write" stays on, every change is written
            Set(simulator, data_in, other_data);
            simulator.Run_ticks(1);
            expected[new_address] = enable == 1 ? other_data : expected[new_address];
            Check_equal("Read after new data", Read(simulator, data_out), expected[new_address]);

            Set(simulator, write_enable, 0);
            simulator.Run_ticks(1);
            Set(simulator, data_in, random());
            simulator.Run_ticks(1);
            Check_equal("Read after write is off", Read(simulator, data_out), expected[new_address]);
        };
        for (int i = 0; i < 1000; i++) {
            random_step();
        }

        Check("Size in bytes", sim::Get_memory_size_text(5, 8) == "32 x 8 bits = 32 B");
        Check("Size in KiB", sim::Get_memory_size_text(16, 12) == "65536 x 12 bits = 96 KiB");
        Check("Size in bits", sim::Get_memory_size_text(1, 1) == "2 x 1 bit = 2 bits");
        Check_equal("Biggest file", sim::Get_memory_file_size(4, 12), 32);

        // If "write" is on from the beginning, the data is written in the first tick
        sim::CircuitBuilder early_builder;
        const Signal early_output = early_builder.Add_ram(1, 4, early_builder.Add_source(1, 1), early_builder.Add_source(4, 9), early_builder.Add_source(1, 1));
        sim::EventSimulator early_simulator;
        early_simulator.Load(early_builder.Build());
        early_simulator.Run_ticks(1);
        Check_equal("Written in the first tick", Read(early_simulator, early_output), 9);

        // Save the content and load it again
        const std::string file_path = (std::filesystem::temp_directory_path() / "logic_gate_simulator_test.bin").string();
        const dSim::MemoryBlock& memory = simulator.Get_memory(data_out.parts[0].node);
        sim::Save_memory_file(file_path, memory);
        Check_equal("File size", std::filesystem::file_size(file_path), 32);
        const std::vector<std::uint64_t> loaded = sim::Load_memory_file(file_path, 4, 12);
        std::filesystem::remove(file_path);
        for (std::size_t i = 0; i < 16; i++) {
            Check_equal("RAM content", memory.words[i], expected[i]);
            Check_equal("Loaded content", loaded[i], expected[i]);
        }
    }

    void Test_mini_cpu(bool bus_wide) {
        const circuits::MiniCpuSettings settings{3, 16};
        const std::vector<std::uint64_t> program = circuits::Create_random_program(settings, 4);
        const std::uint64_t half_period = circuits::Get_half_period(settings);

        sim::CircuitBuilder builder;
        const Signal reset = builder.Add_source(1, 1);
        const Signal clock = builder.Add_clock(half_period);
        const circuits::MiniCpu cpu = circuits::Build_mini_cpu(builder, bus_wide, settings, program, reset, clock);

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        simulator.Run_ticks(4 * half_period);
        Set(simulator, reset, 0);
        for (int i = 1; i <= 1000; i++) {
            simulator.Run_ticks(2 * half_period);
            const std::vector<std::uint64_t> expected = circuits::Run_cpu_model(settings, program, i);
            for (std::size_t r = 0; r < expected.size(); r++) {
                Check_equal("Register " + std::to_string(r) + " after " + std::to_string(i) + " instructions", Read(simulator, cpu.registers[r]), expected[r]);
            }
        }
    }



    /**
     * The most important test: builds completely random circuits (with loops, cables and memories) and compares the
     * simulator after every tick with the simplest possible one, which just calculates everything every tick.
     */
    struct RandomGate {
        NodeKind kind = NodeKind::AND;
        bool inverted = false;
        Signal output;
        std::vector<Signal> inputs;
    };

    struct RandomDelay {
        Signal output;
        Signal input;
        std::deque<std::uint64_t> on_the_way; // The next output is in front
    };

    struct RandomRam {
        Signal output;
        std::vector<Signal> inputs; // address, data_in, write_enable
        std::vector<std::uint64_t> words;
    };

    void Test_random_circuit(unsigned int seed) {
        std::mt19937_64 random(seed);
        const auto random_int = [&](int min, int max) { // Both included
            return min + static_cast<int>(random() % static_cast<std::uint64_t>(max - min + 1));
        };

        sim::CircuitBuilder builder;
        std::vector<Signal> outputs;
        std::vector<Signal> switches;
        std::vector<Signal> clocks;
        std::vector<std::uint64_t> half_periods;
        std::vector<RandomGate> gates;
        std::vector<RandomRam> rams;
        std::vector<RandomDelay> delays;

        for (int i = 0; i < 4; i++) {
            switches.push_back(builder.Add_source(random_int(1, 64), random()));
            outputs.push_back(switches.back());
        }
        for (int i = 0; i < 2; i++) {
            half_periods.push_back(static_cast<std::uint64_t>(random_int(1, 20)));
            clocks.push_back(builder.Add_clock(half_periods.back()));
            outputs.push_back(clocks.back());
        }
        const int gate_count = random_int(1, 60);
        for (int i = 0; i < gate_count; i++) {
            RandomGate gate;
            gate.kind = static_cast<NodeKind>(random_int(0, 2));
            gate.inverted = random_int(0, 1) == 1;
            gate.output = builder.Add_gate(gate.kind, gate.inverted, random_int(0, 1) == 1 ? 1 : random_int(1, 64));
            outputs.push_back(gate.output);
            gates.push_back(gate);
        }

        for (int i = 0; i < 4; i++) {
            RandomDelay delay;
            const int ticks = random_int(2, 30);
            delay.output = builder.Add_delay(random_int(1, 64), ticks);
            delay.on_the_way.resize(static_cast<std::size_t>(ticks - 1));
            outputs.push_back(delay.output);
            delays.push_back(delay);
        }

        // A cable with bits from random places
        const auto random_signal = [&](int width) {
            std::vector<Signal> parts;
            while (width > 0) {
                const Signal& source = outputs[static_cast<std::size_t>(random_int(0, static_cast<int>(outputs.size()) - 1))];
                const int part_width = random_int(1, std::min(width, source.Get_width()));
                const Signal part = sim::Split(source, random_int(0, source.Get_width() - part_width), part_width);
                const int count = random_int(1, width / part_width); // Sometimes the same bits several times
                for (int i = 0; i < count; i++) {
                    parts.push_back(part);
                }
                width -= part_width * count;
            }
            return sim::Merge(parts);
        };

        for (int i = 0; i < 2; i++) {
            RandomRam ram;
            const int data_bits = random_int(1, 64);
            ram.inputs = {random_signal(3), random_signal(data_bits), random_signal(1)};
            ram.output = builder.Add_ram(3, data_bits, ram.inputs[0], ram.inputs[1], ram.inputs[2]);
            ram.words.assign(8, 0);
            outputs.push_back(ram.output);
            rams.push_back(ram);
        }
        for (RandomGate& gate : gates) {
            const int input_count = random_int(1, 4);
            for (int i = 0; i < input_count; i++) {
                gate.inputs.push_back(random_signal(gate.output.Get_width()));
            }
            builder.Connect(gate.output, gate.inputs);
        }
        for (RandomDelay& delay : delays) {
            delay.input = random_signal(delay.output.Get_width());
            builder.Connect(delay.output, {delay.input});
        }

        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        sim::EventSimulator big_steps; // Runs many ticks at once, has to give the same result
        big_steps.Load(builder.Build());

        // The same circuit with other numbers. Twice, because an improved one can be improved again.
        dSim::CompiledCircuit improved_circuit = builder.Build();
        const std::vector<dSim::NodeIndex> first_numbers = sim::Improve_node_order(improved_circuit);
        const std::vector<dSim::NodeIndex> second_numbers = sim::Improve_node_order(improved_circuit);
        const auto get_new_number = [&](std::size_t node) { return second_numbers[first_numbers[node]]; };
        Check_equal("The number of ZERO_NODE", get_new_number(dSim::ZERO_NODE), dSim::ZERO_NODE);
        sim::EventSimulator improved;
        improved.Load(improved_circuit);
        for (std::size_t i = 0; i < simulator.Get_values().size(); i++) {
            Check_equal("Circuit " + std::to_string(seed) + ", start value with the improved order", improved.Get_values()[get_new_number(i)], simulator.Get_values()[i]);
        }

        // The simple simulator continues where the settle phase ended
        std::vector<std::uint64_t> values(simulator.Get_values().begin(), simulator.Get_values().end());
        for (RandomDelay& delay : delays) {
            std::fill(delay.on_the_way.begin(), delay.on_the_way.end(), delay.output.Read(values.data()));
        }

        for (std::uint64_t tick = 1; tick <= 200; tick++) {
            if (tick % 50 == 1) { // Change a switch
                const Signal& changed = switches[static_cast<std::size_t>(random_int(0, 3))];
                const std::uint64_t new_value = random() & dSim::Get_bit_mask(changed.Get_width());
                Set(simulator, changed, new_value);
                Set(big_steps, changed, new_value);
                improved.Set_source(get_new_number(changed.parts[0].node), new_value);
                values[changed.parts[0].node] = new_value;
            }

            std::vector<std::uint64_t> next_values = values;
            for (const RandomGate& gate : gates) {
                std::uint64_t result = gate.inputs[0].Read(values.data());
                for (std::size_t i = 1; i < gate.inputs.size(); i++) {
                    const std::uint64_t input = gate.inputs[i].Read(values.data());
                    if (gate.kind == NodeKind::AND) result &= input;
                    if (gate.kind == NodeKind::OR) result |= input;
                    if (gate.kind == NodeKind::XOR) result ^= input;
                }
                if (gate.inverted) {
                    result = ~result & dSim::Get_bit_mask(gate.output.Get_width());
                }
                next_values[gate.output.parts[0].node] = result;
            }
            for (RandomDelay& delay : delays) {
                delay.on_the_way.push_back(delay.input.Read(values.data()));
                next_values[delay.output.parts[0].node] = delay.on_the_way.front();
                delay.on_the_way.pop_front();
            }
            for (RandomRam& ram : rams) {
                std::uint64_t& word = ram.words[ram.inputs[0].Read(values.data())];
                if (ram.inputs[2].Read(values.data()) != 0) {
                    word = ram.inputs[1].Read(values.data());
                }
                next_values[ram.output.parts[0].node] = word;
            }
            for (std::size_t i = 0; i < clocks.size(); i++) {
                next_values[clocks[i].parts[0].node] = (tick / half_periods[i]) % 2;
            }
            values = next_values;

            simulator.Run_ticks(1);
            improved.Run_ticks(1);
            if (tick % 50 == 0) {
                big_steps.Run_ticks(50);
            }
            for (std::size_t i = 0; i < values.size(); i++) {
                const std::string name = "Circuit " + std::to_string(seed) + ", tick " + std::to_string(tick) + ", node " + std::to_string(i);
                Check_equal(name, simulator.Get_values()[i], values[i]);
                Check_equal(name + " (improved order)", improved.Get_values()[get_new_number(i)], values[i]);
                if (tick % 50 == 0) {
                    Check_equal(name + " (big steps)", big_steps.Get_values()[i], values[i]);
                }
            }
        }
    }

    void Test_random_circuits() {
        for (unsigned int seed = 0; seed < 500; seed++) {
            Test_random_circuit(seed);
        }
    }
}


int main(int argc, char** argv) {
    std::vector<Test> tests = {
        {"Gates", Test_gates},
        {"Delay", Test_delay},
        {"Buffer with a longer delay", Test_long_delay},
        {"Signal meter", Test_meter},
        {"Splitter and Merger", Test_cables},
        {"Adder", [] { Test_adder(false); }},
        {"Adder, bus-wide gates", [] { Test_adder(true); }},
        {"SR latch", Test_sr_latch},
        {"Endless loop", Test_endless_loop},
        {"Flip-flop", [] { Test_flip_flop(false); }},
        {"Flip-flop, bus-wide gates", [] { Test_flip_flop(true); }},
        {"Counter", [] { Test_counter(false); }},
        {"Counter, bus-wide gates", [] { Test_counter(true); }},
        {"RAM and memory files", Test_ram},
        {"Mini CPU", [] { Test_mini_cpu(false); }},
        {"Mini CPU, bus-wide gates", [] { Test_mini_cpu(true); }},
        {"Random circuits", Test_random_circuits}
    };
    for (const std::vector<Test>& more_tests : {
        Get_utility_tests(), Get_circuit_tests(), Get_component_tests(), Get_file_tests(), Get_geometry_tests(),
        Get_editor_tests(), Get_module_editor_tests(), Get_document_tests(), Get_scene_tests(), Get_simulation_tests()
    }) {
        tests.insert(tests.end(), more_tests.begin(), more_tests.end());
    }

    if (argc > 1) {
        std::erase_if(tests, [&](const Test& test) { return !test.name.contains(argv[1]); });
        if (tests.empty()) {
            std::cout << "There is no test with \"" << argv[1] << "\" in its name" << std::endl;
            return 1;
        }
    }

    int failed_count = 0;
    for (const Test& test : tests) {
        try {
            test.function();
            std::cout << "[ok]     " << test.name << std::endl;
        } catch (const std::exception& e) {
            failed_count++;
            std::cout << "[FAILED] " << test.name << ": " << e.what() << std::endl;
        }
    }
    std::cout << tests.size() - static_cast<std::size_t>(failed_count) << " of " << tests.size() << " tests passed" << std::endl;
    return failed_count == 0 ? 0 : 1;
}
