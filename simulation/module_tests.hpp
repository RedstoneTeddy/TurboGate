#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"

// Runs the tests that the user wrote for the modules, see dCircuit::ModuleTest

namespace sim {

    struct TestStepResult {
        std::map<dCircuit::ComponentId, std::uint64_t> outputs; // MODULE_OUTPUT -> the value it really had
        std::string error;                                      // What is wrong, or empty
        std::uint64_t tick = 0;                                 // When the outputs were checked, or when the wait ended
    };

    struct ModuleTestResult {
        dCircuit::ModuleId module_id = 0;
        std::size_t test = 0; // Index in Module::tests
        std::string error;    // Why the test could not run at all, or empty
        std::vector<TestStepResult> steps;

        bool Has_passed() const;
    };

    // Every test starts with a fresh module: all inputs are 0, and the memories have the content of their files.
    // Can run in another thread. If should_stop gets true, some results are missing.
    std::vector<ModuleTestResult> Run_module_tests(const dCircuit::Project& project, const std::filesystem::path& project_folder,
                                                   const std::vector<dCircuit::ModuleId>& module_ids, const std::atomic<bool>& should_stop);
}
