#include "simulation_thread.hpp"

#include <algorithm>
#include <exception>
#include <optional>
#include <utility>

// "Library-private" functions
namespace {
    const std::uint64_t MAX_BATCH_SIZE = 1 << 20;
    const std::chrono::microseconds MIN_BATCH_TIME(500); // The batches get bigger or smaller, until they take about this long
    const std::chrono::microseconds MAX_BATCH_TIME(2000);
    const std::chrono::microseconds IDLE_BATCH_TIME(100); // Even the biggest batch was this fast: nothing happens in this circuit
    const std::chrono::milliseconds MAX_LAG(100);         // If we are further behind than this, we do not try to catch up
    const std::chrono::milliseconds MEASURE_TIME(500);
    const std::chrono::seconds DISK_SAVE_TIME(1); // While it runs, a disk is saved at most this often

    template <typename... Functions>
    struct Overloaded : Functions... { // So std::visit can use one lambda per command
        using Functions::operator()...;
    };
}


namespace sim {

    SimulationThread::SimulationThread(std::unique_ptr<Simulator> new_simulator, std::vector<Signal> new_breakpoints)
        : simulator(std::move(new_simulator)), breakpoints(std::move(new_breakpoints)) {
        const auto values = this->simulator->Get_values();
        for (const Signal& breakpoint : this->breakpoints) { // A lamp that is already on at the start does not pause it
            this->breakpoint_was_on.push_back(breakpoint.Read(values.data()) != 0);
        }
        this->Restart_timing();
        this->thread = std::thread([this] { this->Run(); });
    }

    SimulationThread::~SimulationThread() {
        this->Stop();
    }

    std::unique_ptr<Simulator> SimulationThread::Stop() {
        {
            const std::lock_guard lock(this->mutex);
            this->should_stop = true;
        }
        this->wake_up.notify_one();
        if (this->thread.joinable()) {
            this->thread.join();
        }
        return std::move(this->simulator);
    }

    void SimulationThread::Send(const dSim::Command& command) {
        {
            const std::lock_guard lock(this->mutex);
            this->commands.push_back(command);
        }
        this->wake_up.notify_one();
    }

    bool SimulationThread::Take_snapshot(dSim::Snapshot& snapshot) {
        {
            const std::lock_guard lock(this->mutex);
            if (!this->snapshot_is_ready) {
                return false;
            }
            std::swap(snapshot, this->shared_snapshot); // No copy. The simulation writes the next one into the old memory.
            this->snapshot_is_ready = false;
            this->snapshot_is_wanted = true;
        }
        this->wake_up.notify_one();
        return true;
    }



    // Everything from here on runs in the simulation thread
    void SimulationThread::Run() {
        std::vector<dSim::Command> new_commands;
        while (this->Wait_for_work(new_commands)) {
            for (const dSim::Command& command : new_commands) {
                this->Do_command(command);
            }
            this->Run_batch();
            this->Save_disks(Clock::now());
            this->Update_snapshot();
        }
        this->Save_disks(Clock::time_point::max()); // Stop() saves them again and reports the errors, but the destructor does not
    }

    void SimulationThread::Save_disks(Clock::time_point now) {
        const bool is_busy = this->is_running || this->steps_left > 0;
        if (is_busy && now - this->last_disk_save < DISK_SAVE_TIME) {
            return;
        }
        this->last_disk_save = now;
        const std::vector<std::string> errors = this->simulator->Save_disks(); // Nothing to do if nothing was written
        if (!errors.empty()) {
            this->disk_errors++;
            this->last_disk_error = errors.front();
            this->has_new_values = true; // So the window gets the error
        }
    }

    bool SimulationThread::Wait_for_work(std::vector<dSim::Command>& new_commands) {
        std::unique_lock lock(this->mutex);
        const auto has_work = [this] { return this->should_stop || !this->commands.empty() || (this->snapshot_is_wanted && this->has_new_values); };
        if (this->is_running || this->steps_left > 0) {
            this->wake_up.wait_until(lock, this->next_wake_up, has_work);
        } else {
            this->wake_up.wait(lock, has_work);
        }
        new_commands.clear();
        std::swap(new_commands, this->commands);
        return !this->should_stop;
    }

    void SimulationThread::Run_batch() {
        const Clock::time_point start = Clock::now();
        this->next_wake_up = start; // Usually there is more to do, so do not wait at all
        const bool is_unlimited = this->steps_left > 0 || this->speed == dSim::UNLIMITED_SPEED;
        if (this->steps_left > 0) {
            const std::uint64_t count = std::min(this->steps_left, this->batch_size);
            this->steps_left -= count;
            this->Run_ticks(count);
        } else if (this->is_running) {
            const std::uint64_t due_ticks = this->Get_due_ticks(start);
            const std::uint64_t count = std::min(due_ticks, this->batch_size);
            this->Run_ticks(count);
            this->timing_ticks += count;
            if (!is_unlimited && count == due_ticks) { // Everything is done, so sleep until the next tick
                const double next_tick_time = static_cast<double>(this->timing_ticks + 1) / static_cast<double>(this->speed);
                this->next_wake_up = this->timing_start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(next_tick_time));
            }
        }

        const Clock::time_point end = Clock::now();
        if (this->is_running || this->steps_left > 0) {
            const Clock::duration batch_time = end - start;
            if (batch_time > MAX_BATCH_TIME) {
                this->batch_size = std::max<std::uint64_t>(this->batch_size / 2, 1);
            } else if (batch_time < MIN_BATCH_TIME) {
                this->batch_size = std::min(this->batch_size * 2, MAX_BATCH_SIZE);
            }
            if (is_unlimited && this->batch_size == MAX_BATCH_SIZE && batch_time < IDLE_BATCH_TIME) {
                this->next_wake_up = end + std::chrono::milliseconds(1); // Do not keep a CPU core busy for nothing
            }
        }
        this->Measure_speed(end);
    }

    void SimulationThread::Update_snapshot() {
        const std::lock_guard lock(this->mutex);
        if (!this->snapshot_is_wanted || !this->has_new_values) {
            return;
        }
        this->has_new_values = false;
        const auto values = this->simulator->Get_values();
        this->shared_snapshot.values.assign(values.begin(), values.end());
        this->Copy_watched_memories(this->shared_snapshot.memories);
        this->Copy_screens(this->shared_snapshot.screens);
        this->shared_snapshot.meters = Get_meter_views(this->watched_meters, this->simulator->Get_tick(),
            [this](dSim::NodeIndex node) -> const MeterRecording& { return this->simulator->Get_meter(node); });
        this->shared_snapshot.tick = this->simulator->Get_tick();
        this->shared_snapshot.ticks_per_second = this->measured_speed;
        this->shared_snapshot.breakpoint_hits = this->breakpoint_hits;
        this->shared_snapshot.last_breakpoint = this->last_breakpoint;
        this->shared_snapshot.disk_errors = this->disk_errors;
        this->shared_snapshot.last_disk_error = this->last_disk_error;
        this->snapshot_is_wanted = false;
        this->snapshot_is_ready = true;
    }

    void SimulationThread::Do_command(const dSim::Command& command) {
        std::visit(Overloaded{
            [this](const dSim::CommandRun&) {
                this->is_running = true;
                this->Restart_timing();
            },
            [this](const dSim::CommandPause&) {
                this->is_running = false;
                this->steps_left = 0;
                this->Restart_timing();
            },
            [this](const dSim::CommandStep& step) {
                this->steps_left += step.ticks;
            },
            [this](const dSim::CommandSetSpeed& new_speed) {
                this->speed = new_speed.ticks_per_second;
                this->Restart_timing();
            },
            [this](const dSim::CommandSetSource& source) {
                std::erase_if(this->waiting_sources, [&source](const auto& waiting) { return waiting.node == source.node; });
                if (source.wait_for_tick) {
                    this->waiting_sources.push_back(source);
                } else {
                    this->simulator->Set_source(source.node, source.value);
                    this->has_new_values = true;
                }
            },
            [this](const dSim::CommandPressKey& key) {
                this->simulator->Press_key(key.node, key.code);
            },
            [this](const dSim::CommandWatchMemories& watch) {
                this->watched_memories = watch.ranges;
                this->has_new_values = true; // So they are also visible while it is paused
            },
            [this](const dSim::CommandWatchMeters& watch) {
                this->watched_meters = watch.request;
                this->has_new_values = true;
            },
            [this](const dSim::CommandCopyMemory& copy) {
                try {
                    copy.result->set_value(this->simulator->Get_memory(copy.node));
                } catch (...) { // For example not enough memory. The window has to handle it.
                    copy.result->set_exception(std::current_exception());
                }
            }
        }, command);
    }

    void SimulationThread::Copy_watched_memories(std::vector<dSim::MemoryView>& views) const {
        views.resize(this->watched_memories.size());
        for (std::size_t i = 0; i < views.size(); i++) {
            const dSim::MemoryRange& range = this->watched_memories[i];
            const std::vector<std::uint64_t>& words = this->simulator->Get_memory(range.node).words;
            const std::uint64_t start = std::min<std::uint64_t>(range.first_address, words.size());
            const std::uint64_t end = start + std::min<std::uint64_t>(range.word_count, words.size() - start);
            views[i].node = range.node;
            views[i].first_address = start;
            views[i].words.assign(words.begin() + static_cast<std::ptrdiff_t>(start), words.begin() + static_cast<std::ptrdiff_t>(end));
        }
    }

    // "images" still contains the pictures of an older snapshot, so only the ones that are different now have to be copied
    void SimulationThread::Copy_screens(std::vector<dSim::ScreenImage>& images) const {
        const std::vector<dSim::ScreenImage>& screens = this->simulator->Get_screens();
        images.resize(screens.size());
        for (std::size_t i = 0; i < screens.size(); i++) {
            if (images[i].revision != screens[i].revision) {
                images[i] = screens[i];
            }
        }
    }

    std::uint64_t SimulationThread::Get_due_ticks(Clock::time_point now) {
        if (this->speed == dSim::UNLIMITED_SPEED) {
            return MAX_BATCH_SIZE;
        }
        const double speed_per_second = static_cast<double>(this->speed);
        const double seconds = std::chrono::duration<double>(now - this->timing_start).count();
        const std::uint64_t wanted_ticks = static_cast<std::uint64_t>(seconds * speed_per_second + 1e-6);
        const std::uint64_t due_ticks = wanted_ticks > this->timing_ticks ? wanted_ticks - this->timing_ticks : 0;

        const std::uint64_t max_due_ticks = static_cast<std::uint64_t>(std::chrono::duration<double>(MAX_LAG).count() * speed_per_second) + 1;
        if (due_ticks > max_due_ticks) { // The circuit is too big for this speed
            this->timing_start = now;
            this->timing_ticks = 0;
            return 1;
        }
        return due_ticks;
    }

    void SimulationThread::Run_ticks(std::uint64_t count) {
        if (count == 0) {
            return;
        }
        this->has_new_values = true;
        if (!this->waiting_sources.empty()) {
            this->simulator->Run_ticks(1);
            count--;
            for (const dSim::CommandSetSource& source : this->waiting_sources) {
                this->simulator->Set_source(source.node, source.value);
            }
            this->waiting_sources.clear();
            if (this->Check_breakpoints()) {
                return;
            }
        }
        this->Run_checked_ticks(count);
    }

    void SimulationThread::Run_checked_ticks(std::uint64_t count) {
        if (this->breakpoints.empty()) {
            this->simulator->Run_ticks(count); // The fast way
            return;
        }
        for (std::uint64_t i = 0; i < count; i++) {
            this->simulator->Run_ticks(1);
            if (this->Check_breakpoints()) {
                return; // The rest of the batch is not done
            }
        }
    }

    bool SimulationThread::Check_breakpoints() {
        const auto values = this->simulator->Get_values();
        std::optional<std::size_t> hit;
        for (std::size_t i = 0; i < this->breakpoints.size(); i++) {
            const bool is_on = this->breakpoints[i].Read(values.data()) != 0;
            if (is_on && !this->breakpoint_was_on[i] && !hit) {
                hit = i;
            }
            this->breakpoint_was_on[i] = is_on;
        }
        if (!hit) {
            return false;
        }
        this->is_running = false;
        this->steps_left = 0; // Also a long step stops here
        this->breakpoint_hits++;
        this->last_breakpoint = *hit;
        this->Restart_timing();
        return true;
    }

    void SimulationThread::Measure_speed(Clock::time_point now) {
        if (now - this->measure_start >= MEASURE_TIME) {
            const double seconds = std::chrono::duration<double>(now - this->measure_start).count();
            this->measured_speed = static_cast<double>(this->simulator->Get_tick() - this->measure_start_tick) / seconds;
            this->measure_start = now;
            this->measure_start_tick = this->simulator->Get_tick();
        }
    }

    void SimulationThread::Restart_timing() {
        this->timing_start = Clock::now();
        this->timing_ticks = 0;
        this->measure_start = this->timing_start;
        this->measure_start_tick = this->simulator->Get_tick();
        this->measured_speed = 0.0;
    }
}
