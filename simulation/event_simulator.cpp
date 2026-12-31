#include "event_simulator.hpp"

#include <algorithm>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

#include "../utilities/file_handler.hpp"
#include "memory_file.hpp"

// "Library-private" functions
namespace {
    const std::uint64_t NEVER = std::numeric_limits<std::uint64_t>::max();
    const std::size_t MAX_SAMPLES_PER_METER = 1'000'000; // 16 MB
    const std::size_t MAX_SAMPLES = 16'000'000;          // Of all meters together
    const std::uint64_t SETTLE_ROUNDS = 100; // Average evaluations per node before the settle phase gives up

    // Reads one input pin and moves "part" to the first part of the next pin
    inline std::uint64_t Read_pin(const dSim::InputPart*& part, const std::uint64_t* values) {
        std::uint64_t pin = 0;
        bool ends_pin;
        do {
            pin |= ((values[part->node] >> part->source_shift) & part->mask) * part->multiplier;
            ends_pin = part->ends_pin;
            part++;
        } while (!ends_pin);
        return pin;
    }

    // Sources are never evaluated. Screens only draw and keypads only read in real ticks, so they start with nothing.
    inline bool Takes_part_in_settling(dSim::NodeKind kind) {
        return kind != dSim::NodeKind::SOURCE && kind != dSim::NodeKind::SCREEN && kind != dSim::NodeKind::KEYPAD;
    }

    // Calculates the output of an AND, OR or XOR node (also the inverted ones)
    inline std::uint64_t Evaluate_gate(const dSim::Node& node, const dSim::InputPart* inputs, const std::uint64_t* values) {
        const dSim::InputPart* part = inputs + node.first_input;
        const dSim::InputPart* end = part + node.input_count;

        std::uint64_t result = Read_pin(part, values);
        switch (node.kind) {
            case dSim::NodeKind::AND:
                while (part != end) {
                    result &= Read_pin(part, values);
                }
                break;
            case dSim::NodeKind::OR:
                while (part != end) {
                    result |= Read_pin(part, values);
                }
                break;
            default: // XOR
                while (part != end) {
                    result ^= Read_pin(part, values);
                }
                break;
        }
        return result ^ node.invert_mask;
    }
}


namespace sim {

    void EventSimulator::Load(dSim::CompiledCircuit new_circuit) {
        this->circuit = std::move(new_circuit);
        const std::size_t node_count = this->circuit.nodes.size();

        this->values = this->circuit.start_values;
        this->dirty_nodes.assign(node_count, dSim::ZERO_NODE);
        this->dirty_count = 0;
        this->is_dirty.assign(node_count, 0);
        this->changes.assign(node_count, Change{0, dSim::ZERO_NODE});

        this->special_index.assign(node_count, 0);
        for (std::size_t i = 0; i < this->circuit.memories.size(); i++) {
            this->special_index[this->circuit.memories[i].node] = static_cast<std::uint32_t>(i);
        }
        for (std::size_t i = 0; i < this->circuit.delays.size(); i++) {
            this->special_index[this->circuit.delays[i].node] = static_cast<std::uint32_t>(i);
        }

        this->screens.clear();
        for (const dSim::Screen& screen : this->circuit.screens) {
            this->special_index[screen.node] = static_cast<std::uint32_t>(this->screens.size());
            const std::size_t pixel_count = std::size_t{1} << (screen.x_bits + screen.y_bits);
            this->screens.push_back(dSim::ScreenImage{screen.node, 1 << screen.x_bits, 1 << screen.y_bits, 1, std::vector<std::uint32_t>(pixel_count, 0)});
        }

        this->keypad_buffers.assign(this->circuit.keypads.size(), 0);
        for (std::size_t i = 0; i < this->circuit.keypads.size(); i++) {
            this->special_index[this->circuit.keypads[i].node] = static_cast<std::uint32_t>(i);
        }

        this->tick = 0;
        this->evaluation_count = 0;
        this->next_clock_flip = NEVER;
        for (const dSim::Clock& clock : this->circuit.clocks) {
            this->next_clock_flip = std::min(this->next_clock_flip, clock.next_flip);
        }
        this->next_event = this->next_clock_flip;
        this->delayed_changes = {};

        this->Settle();

        this->meters.clear();
        for (const dSim::NodeIndex node : this->circuit.meters) {
            this->special_index[node] = static_cast<std::uint32_t>(this->meters.size());
            this->meters.emplace_back(node, std::min(MAX_SAMPLES_PER_METER, std::max<std::size_t>(MAX_SAMPLES / this->circuit.meters.size(), 1)));
            this->meters.back().Add(0, this->values[node]);
        }

        // Constants with "Start at 0": like a switch that is flipped in tick 0, so the change travels with the real delays
        for (const dSim::LateSource& source : this->circuit.late_sources) {
            this->Set_value(source.node, source.value);
        }
    }

    /**
     * Evaluates one node after the other, and every result is visible immediately.
     * So two gates never switch at the same time, and latches find a stable state.
     * Delays do not wait here, they are like normal buffers.
     */
    void EventSimulator::Settle() {
        const std::size_t node_count = this->circuit.nodes.size();

        // A ring buffer with space for every node once
        std::vector<dSim::NodeIndex> queue(node_count);
        std::size_t queue_start = 0;
        std::size_t queue_size = 0;
        for (std::size_t i = 0; i < node_count; i++) {
            const dSim::NodeIndex index = this->circuit.settle_order.empty() ? static_cast<dSim::NodeIndex>(i) : this->circuit.settle_order[i];
            if (Takes_part_in_settling(this->circuit.nodes[index].kind)) {
                queue[queue_size++] = index;
                this->is_dirty[index] = 1;
            }
        }

        this->unsettled_nodes.clear();
        std::uint64_t evaluations_left = node_count * SETTLE_ROUNDS;
        while (queue_size > 0 && evaluations_left > 0) {
            evaluations_left--;
            const dSim::NodeIndex index = queue[queue_start];
            queue_start = (queue_start + 1) % node_count;
            queue_size--;
            this->is_dirty[index] = 0;

            const dSim::Node& node = this->circuit.nodes[index];
            const std::uint64_t new_value = node.kind == dSim::NodeKind::MEMORY
                ? this->Evaluate_memory(index, false)
                : Evaluate_gate(node, this->circuit.inputs.data(), this->values.data()); // For a DELAY or METER this is just its input

            const std::uint64_t changed_bits = new_value ^ this->values[index];
            this->values[index] = new_value;
            if (evaluations_left < node_count && changed_bits != 0) {
                this->unsettled_nodes.push_back(index); // Still changing in the very last round
            }
            for (std::uint32_t i = 0; i < node.reader_count; i++) {
                const dSim::Reader& reader = this->circuit.readers[node.first_reader + i];
                if ((changed_bits & reader.mask) != 0 && !this->is_dirty[reader.node] && Takes_part_in_settling(this->circuit.nodes[reader.node].kind)) {
                    this->is_dirty[reader.node] = 1;
                    queue[(queue_start + queue_size) % node_count] = reader.node;
                    queue_size++;
                }
            }
        }

        if (queue_size == 0) {
            this->unsettled_nodes.clear(); // It was finished just in time
        }
        std::sort(this->unsettled_nodes.begin(), this->unsettled_nodes.end());
        this->unsettled_nodes.erase(std::unique(this->unsettled_nodes.begin(), this->unsettled_nodes.end()), this->unsettled_nodes.end());

        // Some circuits never settle (a NOT connected to itself). They just continue in tick 0.
        for (; queue_size > 0; queue_size--) {
            this->dirty_nodes[this->dirty_count++] = queue[queue_start];
            queue_start = (queue_start + 1) % node_count;
        }

        // Nothing was written until now. If "write" is already on, the RAM has to do it in the first tick. The same for screens.
        for (const dSim::MemoryBlock& memory : this->circuit.memories) {
            if (memory.writable && !this->is_dirty[memory.node]) {
                this->is_dirty[memory.node] = 1;
                this->dirty_nodes[this->dirty_count++] = memory.node;
            }
        }
        for (const dSim::Screen& screen : this->circuit.screens) {
            this->is_dirty[screen.node] = 1;
            this->dirty_nodes[this->dirty_count++] = screen.node;
        }
    }

    void EventSimulator::Run_ticks(std::uint64_t count) {
        const std::uint64_t end_tick = this->tick + count;
        while (this->tick < end_tick) {
            if (this->dirty_count == 0) {
                // Nothing can happen before the next event, so jump there directly
                this->tick = std::min(end_tick, this->next_event);
            } else {
                this->Run_one_tick();
            }
            if (this->tick == this->next_event) {
                this->Handle_events();
            }
        }
    }

    void EventSimulator::Run_one_tick() {
        // Local pointers, so the compiler can keep them in registers. This is the hottest code of the program.
        const dSim::Node* nodes = this->circuit.nodes.data();
        const dSim::InputPart* inputs = this->circuit.inputs.data();
        const dSim::Reader* readers = this->circuit.readers.data();
        std::uint64_t* node_values = this->values.data();
        std::uint8_t* dirty_flags = this->is_dirty.data();
        dSim::NodeIndex* dirty_list = this->dirty_nodes.data();
        Change* change_list = this->changes.data();

        // Evaluate: nobody writes to the values, so every node sees the state of the last tick
        const std::size_t evaluate_count = this->dirty_count;
        std::size_t change_count = 0;
        for (std::size_t i = 0; i < evaluate_count; i++) {
            const dSim::NodeIndex index = dirty_list[i];
            const dSim::Node& node = nodes[index];
            dirty_flags[index] = 0;

            const std::uint64_t new_value = node.kind >= dSim::NodeKind::MEMORY // A SOURCE is never in the list
                ? this->Evaluate_special(index)
                : Evaluate_gate(node, inputs, node_values);

            // Always write, but only count it if the value is different. This avoids a slow "if".
            change_list[change_count] = Change{new_value, index};
            change_count += new_value != node_values[index];
        }

        // Commit: write the changes and collect the nodes for the next tick
        std::size_t next_count = 0;
        for (std::size_t i = 0; i < change_count; i++) {
            const Change change = change_list[i];
            const dSim::Node& node = nodes[change.node];
            const std::uint64_t changed_bits = change.value ^ node_values[change.node];
            node_values[change.node] = change.value;

            const dSim::Reader* reader = readers + node.first_reader;
            const dSim::Reader* readers_end = reader + node.reader_count;
            for (; reader != readers_end; reader++) {
                if ((changed_bits & reader->mask) != 0 && !dirty_flags[reader->node]) {
                    dirty_flags[reader->node] = 1;
                    dirty_list[next_count++] = reader->node;
                }
            }
        }

        this->dirty_count = next_count;
        this->evaluation_count += evaluate_count;
        this->tick++;
    }

    void EventSimulator::Handle_events() {
        if (this->tick == this->next_clock_flip) {
            this->Flip_clocks();
        }
        while (!this->delayed_changes.empty() && this->delayed_changes.top().tick == this->tick) {
            const DelayedChange change = this->delayed_changes.top();
            this->delayed_changes.pop();
            this->Set_value(change.node, change.value);
            if (this->circuit.nodes[change.node].kind == dSim::NodeKind::MEMORY) {
                this->Make_dirty(change.node); // A disk is done: in the next tick "done" goes off again
            }
        }
        this->next_event = this->delayed_changes.empty() ? this->next_clock_flip : std::min(this->next_clock_flip, this->delayed_changes.top().tick);
    }

    void EventSimulator::Flip_clocks() {
        this->next_clock_flip = NEVER;
        for (dSim::Clock& clock : this->circuit.clocks) {
            if (clock.next_flip == this->tick) {
                this->Set_value(clock.node, this->values[clock.node] ^ 1);
                clock.next_flip += clock.half_period;
            }
            this->next_clock_flip = std::min(this->next_clock_flip, clock.next_flip);
        }
    }

    std::uint64_t EventSimulator::Evaluate_special(dSim::NodeIndex node) {
        if (this->circuit.nodes[node].kind == dSim::NodeKind::MEMORY) {
            return this->Evaluate_memory(node, true);
        }
        const dSim::InputPart* part = this->circuit.inputs.data() + this->circuit.nodes[node].first_input;
        if (this->circuit.nodes[node].kind == dSim::NodeKind::METER) {
            const std::uint64_t value = Read_pin(part, this->values.data());
            if (value != this->values[node]) {
                this->meters[this->special_index[node]].Add(this->tick, value); // The input has this value since the current tick
            }
            return value;
        }
        if (this->circuit.nodes[node].kind == dSim::NodeKind::SCREEN) {
            this->Draw_on_screen(node);
            return 0;
        }
        if (this->circuit.nodes[node].kind == dSim::NodeKind::KEYPAD) {
            return this->Read_keypad(node);
        }
        // DELAY: remember the new input for later. The output stays the same for now.
        const std::uint64_t change_tick = this->tick + this->circuit.delays[this->special_index[node]].ticks;
        this->delayed_changes.push(DelayedChange{change_tick, Read_pin(part, this->values.data()), node});
        this->next_event = std::min(this->next_event, change_tick);
        return this->values[node];
    }

    std::uint64_t EventSimulator::Evaluate_memory(dSim::NodeIndex node, bool allow_write) {
        dSim::MemoryBlock& memory = this->circuit.memories[this->special_index[node]];
        const dSim::InputPart* part = this->circuit.inputs.data() + this->circuit.nodes[node].first_input;

        if (memory.is_disk) {
            return allow_write ? this->Evaluate_disk(memory, part, node) : this->values[node]; // In the settle phase it does nothing
        }
        const std::uint64_t address = Read_pin(part, this->values.data());
        if (memory.writable) {
            const std::uint64_t data_in = Read_pin(part, this->values.data());
            const bool write_enable = Read_pin(part, this->values.data()) != 0;
            if (allow_write && write_enable) {
                memory.words[address] = data_in;
            }
        }
        return memory.words[address];
    }

    // An access starts in a tick in which the disk is not busy and "read" or "write" is on. "busy" is on from the next tick,
    // and when the time is over, "done" is on for one tick, with the word that was read at data_out.
    std::uint64_t EventSimulator::Evaluate_disk(dSim::MemoryBlock& disk, const dSim::InputPart* part, dSim::NodeIndex node) {
        const std::uint64_t address = Read_pin(part, this->values.data());
        const std::uint64_t data_in = Read_pin(part, this->values.data());
        const bool should_read = Read_pin(part, this->values.data()) != 0;
        const bool should_write = Read_pin(part, this->values.data()) != 0;
        const std::uint64_t data_out = this->values[node] & dSim::Get_bit_mask(disk.data_bits);
        const std::uint64_t busy_bit = std::uint64_t{1} << disk.data_bits;
        const std::uint64_t done_bit = busy_bit << 1;
        const bool is_new_request = (should_read && !disk.was_reading) || (should_write && !disk.was_writing);
        disk.was_reading = should_read; // So a request that stays on until "done" does not start again
        disk.was_writing = should_write;
        if (this->tick < disk.busy_until) {
            return this->values[node]; // It ignores everything until it is done
        }
        if (!is_new_request) {
            return data_out; // "done" is only on for one tick
        }

        // Like a real disk: the next word is close, everything else needs a long way
        const bool is_close = disk.last_address != dSim::NO_ADDRESS && (address == disk.last_address || address == disk.last_address + 1);
        disk.busy_until = this->tick + (is_close ? disk.next_ticks : disk.seek_ticks);
        disk.last_address = address;
        std::uint64_t result = data_out;
        if (should_write) { // If both are on, it writes
            disk.has_changes |= disk.words[address] != data_in;
            disk.words[address] = data_in;
        } else {
            result = disk.words[address];
        }
        this->delayed_changes.push(DelayedChange{disk.busy_until, result | done_bit, node});
        this->next_event = std::min(this->next_event, disk.busy_until);
        return data_out | busy_bit;
    }

    std::vector<std::string> EventSimulator::Save_disks() {
        std::vector<std::string> errors;
        for (dSim::MemoryBlock& disk : this->circuit.memories) {
            if (!disk.is_disk || !disk.has_changes) {
                continue;
            }
            try {
                const std::filesystem::path path = util::Text_to_path(disk.file_path);
                std::filesystem::create_directories(path.parent_path());
                std::size_t count = disk.words.size(); // The zeros at the end are not needed
                while (count > 0 && disk.words[count - 1] == 0) {
                    count--;
                }
                Save_memory_words(path, std::vector<std::uint64_t>(disk.words.begin(), disk.words.begin() + static_cast<std::ptrdiff_t>(count)), disk.data_bits);
                disk.has_changes = false;
            } catch (const std::exception& e) {
                errors.emplace_back(e.what());
            }
        }
        return errors;
    }

    void EventSimulator::Draw_on_screen(dSim::NodeIndex node) {
        const std::uint64_t* node_values = this->values.data();
        const dSim::InputPart* part = this->circuit.inputs.data() + this->circuit.nodes[node].first_input;
        const std::uint64_t x = Read_pin(part, node_values);
        const std::uint64_t y = Read_pin(part, node_values);
        const std::uint32_t color = static_cast<std::uint32_t>(Read_pin(part, node_values));
        const bool should_set = Read_pin(part, node_values) != 0;
        const bool should_fill = Read_pin(part, node_values) != 0;

        // If both are on, it is the same as only "fill", because there is only one color
        dSim::ScreenImage& screen = this->screens[this->special_index[node]];
        if (should_fill) {
            const auto first_other = std::find_if(screen.pixels.begin(), screen.pixels.end(), [color](std::uint32_t pixel) { return pixel != color; });
            if (first_other != screen.pixels.end()) { // Otherwise the whole screen already has this color
                std::fill(first_other, screen.pixels.end(), color);
                screen.revision++;
            }
        } else if (should_set) {
            std::uint32_t& pixel = screen.pixels[y * static_cast<std::uint64_t>(screen.width) + x];
            if (pixel != color) {
                pixel = color;
                screen.revision++;
            }
        }
    }

    // Gives out the key in every tick in which "read" is 1, and forgets it
    std::uint64_t EventSimulator::Read_keypad(dSim::NodeIndex node) {
        const dSim::InputPart* part = this->circuit.inputs.data() + this->circuit.nodes[node].first_input;
        if (Read_pin(part, this->values.data()) == 0) {
            return 0;
        }
        return std::exchange(this->keypad_buffers[this->special_index[node]], 0);
    }

    void EventSimulator::Set_value(dSim::NodeIndex node, std::uint64_t value) {
        const std::uint64_t changed_bits = value ^ this->values[node];
        this->values[node] = value;

        const dSim::Node& changed_node = this->circuit.nodes[node];
        for (std::uint32_t i = 0; i < changed_node.reader_count; i++) {
            const dSim::Reader& reader = this->circuit.readers[changed_node.first_reader + i];
            if ((changed_bits & reader.mask) != 0) {
                this->Make_dirty(reader.node);
            }
        }
    }

    void EventSimulator::Make_dirty(dSim::NodeIndex node) {
        if (!this->is_dirty[node]) {
            this->is_dirty[node] = 1;
            this->dirty_nodes[this->dirty_count++] = node;
        }
    }

    void EventSimulator::Set_source(dSim::NodeIndex node, std::uint64_t value) {
        if (node == dSim::ZERO_NODE || node >= this->values.size() || this->circuit.nodes[node].kind != dSim::NodeKind::SOURCE) {
            throw std::invalid_argument("Set_source: node " + std::to_string(node) + " is not a source");
        }
        this->Set_value(node, value & this->circuit.nodes[node].output_mask);
    }

    void EventSimulator::Press_key(dSim::NodeIndex node, std::uint64_t code) {
        if (node >= this->values.size() || this->circuit.nodes[node].kind != dSim::NodeKind::KEYPAD) {
            throw std::invalid_argument("Press_key: node " + std::to_string(node) + " is not a keypad");
        }
        const int code_bits = this->circuit.keypads[this->special_index[node]].code_bits;
        this->keypad_buffers[this->special_index[node]] = (code & dSim::Get_bit_mask(code_bits)) | (std::uint64_t{1} << code_bits); // With "valid"
        this->Make_dirty(node); // If "read" is already 1, the key is read in the next tick
    }

    const dSim::MemoryBlock& EventSimulator::Get_memory(dSim::NodeIndex node) const {
        if (node >= this->values.size() || this->circuit.nodes[node].kind != dSim::NodeKind::MEMORY) {
            throw std::invalid_argument("Get_memory: node " + std::to_string(node) + " is not a memory");
        }
        return this->circuit.memories[this->special_index[node]];
    }

    const MeterRecording& EventSimulator::Get_meter(dSim::NodeIndex node) const {
        if (node >= this->values.size() || this->circuit.nodes[node].kind != dSim::NodeKind::METER) {
            throw std::invalid_argument("Get_meter: node " + std::to_string(node) + " is not a meter");
        }
        return this->meters[this->special_index[node]];
    }
}
