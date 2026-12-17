#pragma once

#include <atomic>
#include <cstdint>
#include <future>
#include <string>
#include <vector>

#include "../editor/document.hpp"
#include "../simulation/module_tests.hpp"

namespace ui {

    /**
     * @brief The tests of the current module: a table with one row per step, and buttons to run them.
     */
    class TestsPanel {
    public:
        TestsPanel() = default;
        ~TestsPanel();
        TestsPanel(const TestsPanel&) = delete;
        TestsPanel& operator=(const TestsPanel&) = delete;

        // Returns a module that the user wants to open, or 0
        dCircuit::ModuleId Draw(const char* title, editor::Document& document, dCircuit::ModuleId module_id, bool can_edit);

    private:
        struct Port { // One column of the table
            dCircuit::ComponentId id = 0;
            std::string name;
            int bit_width = 1;
            bool is_input = true;
        };
        enum class RowAction {NONE, COPY, REMOVE}; // Which button the user clicked in a row of the table

        void Start(const editor::Document& document, const std::vector<dCircuit::ModuleId>& module_ids); // In the background
        void Update_results(const editor::Document& document);
        const sim::ModuleTestResult* Find_result(dCircuit::ModuleId module_id, std::size_t test) const;

        static std::vector<Port> Get_test_ports(const dCircuit::Module& module);
        void Draw_run_buttons(const editor::Document& document, dCircuit::ModuleId module_id);
        dCircuit::ModuleId Draw_failed_modules(const dCircuit::Project& project, dCircuit::ModuleId current_module) const; // Returns what the user clicked
        void Draw_list(editor::ModuleEditor& module_editor, bool can_edit);
        void Draw_test(editor::ModuleEditor& module_editor, const std::vector<Port>& ports, bool can_edit);
        bool Draw_steps(dCircuit::ModuleTest& test, const std::vector<Port>& ports, const sim::ModuleTestResult* result); // Returns true if something has changed
        RowAction Draw_step(dCircuit::TestStep& step, std::size_t index, const std::vector<Port>& ports, const sim::TestStepResult* result, bool& has_changed);
        bool Draw_value(dCircuit::TestStep& step, const Port& port, const sim::TestStepResult* result);

        std::size_t selected_test = 0;
        bool is_hexadecimal = false;
        std::string input_error; // What is wrong with the last number the user has typed

        // The results are only valid as long as nothing is changed
        std::vector<sim::ModuleTestResult> results;
        std::uint64_t results_revision = 0; // 0 = there are none
        std::uint64_t running_revision = 0;
        std::atomic<bool> should_stop = false;
        std::future<std::vector<sim::ModuleTestResult>> running; // The last one, so it is stopped first
    };
}
