#include "tests_panel.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <optional>
#include <utility>

#include "imgui/imgui.h"

#include "../utilities/text.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/sorting.hpp"
#include "../data_classes/data_simulation.hpp"
#include "../utilities/log_handler.hpp"
#include "widgets.hpp"

// "Library-private" functions
namespace {
    const std::size_t MAX_COLUMNS = 500; // ImGui can not do more than 512
    const ImU32 WRONG_VALUE_COLOR = IM_COL32(250, 190, 190, 255);
    const ImU32 RIGHT_VALUE_COLOR = IM_COL32(200, 240, 200, 255);
    const std::uint64_t DEFAULT_WAIT_TICKS = 10;

    std::vector<dCircuit::ModuleId> Get_modules_with_tests(const dCircuit::Project& project) {
        std::vector<dCircuit::ModuleId> ids;
        for (const dCircuit::Module* module : circuit::Sort_by_name(project.modules)) {
            if (!module->tests.empty()) {
                ids.push_back(module->id);
            }
        }
        return ids;
    }
}


namespace ui {

    TestsPanel::~TestsPanel() {
        this->should_stop = true; // The destructor of "running" waits for it
    }



    // Running
    void TestsPanel::Start(const editor::Document& document, const std::vector<dCircuit::ModuleId>& module_ids) {
        this->results.clear();
        this->results_revision = 0;
        this->running_revision = document.Get_revision();
        this->should_stop = false;
        // Everything is copied, so the user can continue to edit
        this->running = std::async(std::launch::async, [this, project = document.Get_project(), folder = document.Get_folder(), module_ids] {
            return sim::Run_module_tests(project, folder, module_ids, this->should_stop);
        });
    }

    void TestsPanel::Update_results(const editor::Document& document) {
        if (this->results_revision != document.Get_revision()) {
            this->results.clear();
            this->results_revision = 0;
        }
        if (!this->running.valid()) {
            return;
        }
        if (this->running_revision != document.Get_revision()) {
            this->should_stop = true; // Nobody needs these results anymore
        }
        if (this->running.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        try {
            std::vector<sim::ModuleTestResult> new_results = this->running.get();
            if (!this->should_stop) {
                this->results = std::move(new_results);
                this->results_revision = this->running_revision;
            }
        } catch (const std::exception& e) { // For example not enough memory
            util::Log_error("ui/tests_panel.cpp", e.what());
        }
    }

    const sim::ModuleTestResult* TestsPanel::Find_result(dCircuit::ModuleId module_id, std::size_t test) const {
        const auto found = std::find_if(this->results.begin(), this->results.end(), [&](const sim::ModuleTestResult& result) {
            return result.module_id == module_id && result.test == test;
        });
        return found == this->results.end() ? nullptr : &*found;
    }



    // Drawing
    dCircuit::ModuleId TestsPanel::Draw(const char* title, editor::Document& document, dCircuit::ModuleId module_id, bool can_edit) {
        this->Update_results(document);
        dCircuit::ModuleId module_to_open = 0;
        if (ImGui::Begin(title)) {
            const dCircuit::Project& project = document.Get_project();
            const bool has_module = project.modules.contains(module_id);
            const bool can_test = has_module && module_id != project.main_module;
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f); // Otherwise it is white on white
            ImGui::PushID(static_cast<int>(module_id)); // So a text field never continues with another module

            if (ImGui::BeginChild("list", ImVec2(ImGui::GetFontSize() * 16.0f, 0.0f), ImGuiChildFlags_ResizeX)) {
                this->Draw_run_buttons(document, module_id);
                if (can_test) {
                    this->Draw_list(document.Get_editor(module_id), can_edit);
                }
                module_to_open = this->Draw_failed_modules(project, module_id);
            }
            ImGui::EndChild();
            ImGui::SameLine();
            if (ImGui::BeginChild("test")) {
                if (!has_module) {
                    ImGui::TextDisabled("No module is open");
                } else if (!can_test) {
                    ImGui::TextWrapped("The main module has no pins, so it can not be tested. Open another module to write tests for it.");
                } else {
                    this->Draw_test(document.Get_editor(module_id), Get_test_ports(project.modules.at(module_id)), can_edit);
                }
            }
            ImGui::EndChild();
            ImGui::PopID();
            ImGui::PopStyleVar();
        }
        ImGui::End();
        return module_to_open;
    }

    std::vector<TestsPanel::Port> TestsPanel::Get_test_ports(const dCircuit::Module& module) {
        std::vector<Port> ports;
        for (const dCircuit::PinDirection direction : {dCircuit::PinDirection::INPUT, dCircuit::PinDirection::OUTPUT}) {
            for (const dCircuit::Component* port : circuit::Get_ports(module, direction)) {
                ports.push_back(Port{port->id, port->label.empty() ? "?" : port->label, std::get<dCircuit::PortSettings>(port->settings).bit_width,
                                     direction == dCircuit::PinDirection::INPUT});
            }
        }
        return ports;
    }

    void TestsPanel::Draw_run_buttons(const editor::Document& document, dCircuit::ModuleId module_id) {
        const std::vector<dCircuit::ModuleId> modules = Get_modules_with_tests(document.Get_project());
        if (this->running.valid()) {
            if (ImGui::Button("Cancel")) {
                this->should_stop = true;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("Running...");
            return;
        }
        ImGui::BeginDisabled(document.Is_dragging() || std::find(modules.begin(), modules.end(), module_id) == modules.end());
        if (ImGui::Button("Run Tests")) {
            this->Start(document, {module_id});
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Only the tests of this module");
        ImGui::SameLine();
        ImGui::BeginDisabled(this->running.valid() || document.Is_dragging() || modules.empty());
        if (ImGui::Button("Run All Modules")) {
            this->Start(document, modules);
        }
        ImGui::EndDisabled();
        if (this->results_revision != 0) {
            const std::size_t passed_count = static_cast<std::size_t>(std::count_if(this->results.begin(), this->results.end(), [](const auto& result) { return result.Has_passed(); }));
            ImGui::TextColored(passed_count == this->results.size() ? READY_TEXT_COLOR : ERROR_TEXT_COLOR, "%zu of %zu tests passed", passed_count, this->results.size());
        }
    }

    // Buttons to open the other modules with failed tests
    dCircuit::ModuleId TestsPanel::Draw_failed_modules(const dCircuit::Project& project, dCircuit::ModuleId current_module) const {
        dCircuit::ModuleId clicked = 0;
        dCircuit::ModuleId last_module = current_module;
        for (const sim::ModuleTestResult& result : this->results) {
            const auto module = project.modules.find(result.module_id);
            if (result.Has_passed() || result.module_id == last_module || result.module_id == current_module || module == project.modules.end()) {
                continue;
            }
            if (last_module == current_module) {
                ImGui::TextColored(ERROR_TEXT_COLOR, "Failed in other modules:");
            }
            last_module = result.module_id; // Sorted, so every module is only here once
            if (ImGui::Button(std::format("{}###failed_{}", module->second.name, result.module_id).c_str())) {
                clicked = result.module_id;
            }
        }
        return clicked;
    }

    void TestsPanel::Draw_list(editor::ModuleEditor& module_editor, bool can_edit) {
        const std::vector<dCircuit::ModuleTest>& tests = module_editor.Get_module().tests;
        this->selected_test = tests.empty() ? 0 : std::min(this->selected_test, tests.size() - 1);
        for (std::size_t i = 0; i < tests.size(); i++) {
            const sim::ModuleTestResult* result = this->Find_result(module_editor.Get_module().id, i);
            if (result != nullptr) {
                ImGui::PushStyleColor(ImGuiCol_Text, result->Has_passed() ? READY_TEXT_COLOR : ERROR_TEXT_COLOR);
            }
            const char* state = result == nullptr ? "" : (result->Has_passed() ? "  (ok)" : "  (failed)");
            if (ImGui::Selectable(std::format("{}{}###test_{}", tests[i].name.empty() ? "?" : tests[i].name, state, i).c_str(), i == this->selected_test)) {
                this->selected_test = i;
            }
            if (result != nullptr) {
                ImGui::PopStyleColor();
            }
        }

        std::vector<dCircuit::ModuleTest> new_tests = tests;
        ImGui::BeginDisabled(!can_edit);
        if (ImGui::Button("New Test")) {
            new_tests.push_back(dCircuit::ModuleTest{std::format("Test {}", tests.size() + 1), 0, {dCircuit::TestStep{}}});
            this->selected_test = tests.size();
            module_editor.Set_tests(new_tests);
        } else if (!tests.empty()) {
            ImGui::SameLine();
            if (ImGui::Button("Delete")) {
                new_tests.erase(new_tests.begin() + static_cast<std::ptrdiff_t>(this->selected_test));
                module_editor.Set_tests(new_tests);
            }
        }
        ImGui::EndDisabled();
    }

    void TestsPanel::Draw_test(editor::ModuleEditor& module_editor, const std::vector<Port>& ports, bool can_edit) {
        std::vector<dCircuit::ModuleTest> tests = module_editor.Get_module().tests; // The user edits this copy
        if (this->selected_test >= tests.size()) {
            ImGui::TextWrapped("A test sets the inputs of this module and checks its outputs, one step after the other. Click on \"New Test\" to write one.");
            return;
        }
        dCircuit::ModuleTest& test = tests[this->selected_test];
        const sim::ModuleTestResult* result = this->Find_result(module_editor.Get_module().id, this->selected_test);
        bool has_changed = false;
        ImGui::PushID(static_cast<int>(this->selected_test));
        ImGui::BeginDisabled(!can_edit);

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
        Input_text("Name", test.name);
        has_changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine(0.0f, ImGui::GetFontSize());
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
        ImGui::InputScalar("Ticks per step", ImGuiDataType_U64, &test.ticks_per_step);
        has_changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("How long to wait before the outputs are checked.\n0 = until nothing changes anymore\nFor a longer pause between two steps, use \"+ Add Wait\"");
        ImGui::SameLine(0.0f, ImGui::GetFontSize());
        ImGui::Checkbox("Hex", &this->is_hexadecimal);
        if (result != nullptr) {
            Error_text(result->error);
        }

        if (ports.empty()) {
            ImGui::TextDisabled("This module has no pins. They are under \"Module Pins\" in the library.");
        } else if (ports.size() + 2 > MAX_COLUMNS) {
            ImGui::TextDisabled("This module has too many pins for a table");
        } else {
            has_changed |= this->Draw_steps(test, ports, result);
        }
        ImGui::EndDisabled();
        ImGui::PopID();
        if (has_changed) {
            module_editor.Set_tests(tests);
        }
    }

    bool TestsPanel::Draw_steps(dCircuit::ModuleTest& test, const std::vector<Port>& ports, const sim::ModuleTestResult* result) {
        bool has_changed = false;
        const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings;
        const float button_height = ImGui::GetFrameHeightWithSpacing();
        if (ImGui::BeginTable("steps", static_cast<int>(ports.size()) + 2, flags, ImVec2(0.0f, std::max(ImGui::GetContentRegionAvail().y - button_height, ImGui::GetFontSize() * 4.0f)))) {
            ImGui::TableSetupScrollFreeze(1, 1);
            ImGui::TableSetupColumn("Step");
            for (const Port& port : ports) {
                const std::string name = std::format("{} {}{}###{}", port.is_input ? "Set" : "Check", port.name, port.bit_width == 1 ? "" : std::format(" [{}]", port.bit_width), port.id);
                ImGui::TableSetupColumn(name.c_str());
            }
            ImGui::TableSetupColumn("Result");
            ImGui::TableHeadersRow();

            std::optional<std::size_t> copied_step; // Done after the loop, so the list does not change while it is drawn
            std::optional<std::size_t> removed_step;
            ImGuiListClipper clipper; // Only draws the visible rows
            clipper.Begin(static_cast<int>(test.steps.size()));
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++) {
                    const std::size_t i = static_cast<std::size_t>(row);
                    const sim::TestStepResult* step_result = result != nullptr && i < result->steps.size() ? &result->steps[i] : nullptr;
                    const RowAction action = this->Draw_step(test.steps[i], i, ports, step_result, has_changed);
                    if (action == RowAction::COPY) {
                        copied_step = i;
                    } else if (action == RowAction::REMOVE) {
                        removed_step = i;
                    }
                }
            }
            ImGui::EndTable();
            if (copied_step) {
                const dCircuit::TestStep copy = test.steps[*copied_step];
                test.steps.insert(test.steps.begin() + static_cast<std::ptrdiff_t>(*copied_step) + 1, copy);
                has_changed = true;
            } else if (removed_step) {
                test.steps.erase(test.steps.begin() + static_cast<std::ptrdiff_t>(*removed_step));
                has_changed = true;
            }
        }
        if (ImGui::Button("+ Add Step")) { // Usually only a few values are different from the last step
            const auto last = std::find_if(test.steps.rbegin(), test.steps.rend(), [](const dCircuit::TestStep& step) { return !step.Is_wait(); });
            test.steps.push_back(last == test.steps.rend() ? dCircuit::TestStep{} : *last);
            has_changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("+ Add Wait")) {
            test.steps.push_back(dCircuit::TestStep{{}, DEFAULT_WAIT_TICKS});
            has_changed = true;
        }
        ImGui::SetItemTooltip("A step that only lets ticks pass. The inputs stay as they are, and nothing is checked");
        ImGui::SameLine();
        if (this->input_error.empty()) {
            ImGui::TextDisabled("The steps are done from top to bottom. An empty output is not checked.");
        } else {
            ImGui::TextColored(ERROR_TEXT_COLOR, "%s", this->input_error.c_str());
        }
        return has_changed;
    }

    // One row of the table
    TestsPanel::RowAction TestsPanel::Draw_step(dCircuit::TestStep& step, std::size_t index, const std::vector<Port>& ports, const sim::TestStepResult* result, bool& has_changed) {
        RowAction action = RowAction::NONE;
        ImGui::PushID(static_cast<int>(index));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::SmallButton("x")) {
            action = RowAction::REMOVE;
        }
        ImGui::SetItemTooltip("Remove this step");
        ImGui::SameLine();
        if (ImGui::SmallButton("+")) {
            action = RowAction::COPY;
        }
        ImGui::SetItemTooltip("Copy this step");
        ImGui::SameLine();
        ImGui::Text("%zu", index + 1);
        if (step.Is_wait()) {
            ImGui::TableNextColumn(); // In the column of the first pin, the others stay empty
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
            std::uint64_t ticks = step.wait_ticks;
            ImGui::InputScalar("##wait", ImGuiDataType_U64, &ticks);
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                step.wait_ticks = std::max<std::uint64_t>(ticks, 1); // 0 would turn it into a normal step
                has_changed = true;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("ticks wait");
            for (std::size_t i = 1; i < ports.size(); i++) {
                ImGui::TableNextColumn();
            }
        } else {
            for (const Port& port : ports) {
                ImGui::TableNextColumn();
                has_changed |= this->Draw_value(step, port, result);
            }
        }
        ImGui::TableNextColumn();
        if (result != nullptr) {
            const bool is_ok = result->error.empty();
            ImGui::TextColored(is_ok ? READY_TEXT_COLOR : ERROR_TEXT_COLOR, "Tick %llu: %s", static_cast<unsigned long long>(result->tick),
                               is_ok ? (step.Is_wait() ? "waited" : "ok") : result->error.c_str());
        }
        ImGui::PopID();
        return action;
    }

    // One cell of the table
    bool TestsPanel::Draw_value(dCircuit::TestStep& step, const Port& port, const sim::TestStepResult* result) {
        const auto value = step.values.find(port.id);
        const bool has_value = value != step.values.end();
        std::string text;
        if (has_value) {
            text = this->is_hexadecimal && port.bit_width > 1 ? std::format("0x{:X}", value->second) : std::to_string(value->second);
        } else if (port.is_input) {
            text = "0";
        }

        const bool has_result = !port.is_input && has_value && result != nullptr && result->outputs.contains(port.id);
        if (has_result) {
            const bool is_right = result->outputs.at(port.id) == value->second;
            ImGui::PushStyleColor(ImGuiCol_FrameBg, is_right ? RIGHT_VALUE_COLOR : WRONG_VALUE_COLOR);
        }
        ImGui::PushID(static_cast<int>(port.id));
        ImGui::SetNextItemWidth(std::max(ImGui::GetFontSize() * (port.bit_width > 16 ? 8.0f : 4.0f), ImGui::GetContentRegionAvail().x));
        Input_text("##value", text, ImGuiInputTextFlags_AutoSelectAll);
        const bool is_finished = ImGui::IsItemDeactivatedAfterEdit();
        if (result != nullptr && result->outputs.contains(port.id)) {
            ImGui::SetItemTooltip("It was:\n%s", util::Format_value(result->outputs.at(port.id), port.bit_width).c_str());
        }
        ImGui::PopID();
        if (has_result) {
            ImGui::PopStyleColor();
        }
        if (!is_finished) {
            return false;
        }

        this->input_error.clear();
        if (text.find_first_not_of(' ') == std::string::npos) {
            return step.values.erase(port.id) != 0;
        }
        const std::optional<std::uint64_t> new_value = Text_to_value(text, port.bit_width, this->input_error);
        if (!new_value) {
            this->input_error = port.name + ": " + this->input_error;
            return false;
        }
        step.values[port.id] = *new_value;
        return true;
    }
}
