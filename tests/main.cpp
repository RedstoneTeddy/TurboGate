#include <exception>
#include <iostream>
#include <vector>

#include "test_tools.hpp"

// Run with "make tests". test_tools.hpp lists all files with tests.
// "./build/tests Groups" only runs the tests with "Groups" in their name.

int main(int argc, char** argv) {
    std::vector<Test> tests;
    for (const std::vector<Test>& more_tests : {
        Get_simulator_tests(), Get_utility_tests(), Get_circuit_tests(), Get_component_tests(), Get_file_tests(), Get_geometry_tests(),
        Get_editor_tests(), Get_own_module_tests(), Get_module_editor_tests(), Get_document_tests(), Get_scene_tests(), Get_simulation_tests(), Get_keypad_tests(), Get_lamp_tests()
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
