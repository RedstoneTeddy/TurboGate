#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

struct Test { // The function throws an exception if something is wrong
    std::string name;
    std::function<void()> function;
};

std::vector<Test> Get_simulator_tests();     // See simulator_tests.cpp
std::vector<Test> Get_utility_tests();       // See utility_tests.cpp
std::vector<Test> Get_circuit_tests();       // See circuit_tests.cpp
std::vector<Test> Get_component_tests();     // See component_tests.cpp
std::vector<Test> Get_file_tests();          // See file_tests.cpp
std::vector<Test> Get_geometry_tests();      // See geometry_tests.cpp
std::vector<Test> Get_editor_tests();        // See editor_tests.cpp
std::vector<Test> Get_own_module_tests();    // See own_module_tests.cpp
std::vector<Test> Get_module_editor_tests(); // See module_editor_tests.cpp
std::vector<Test> Get_document_tests();      // See document_tests.cpp
std::vector<Test> Get_simulation_tests();    // See simulation_tests.cpp
std::vector<Test> Get_scene_tests();         // See scene_tests.cpp
std::vector<Test> Get_keypad_tests();        // See keypad_tests.cpp
std::vector<Test> Get_lamp_tests();          // See lamp_tests.cpp

inline void Check(const std::string& what, bool is_true) {
    if (!is_true) {
        throw std::runtime_error("This is not true: " + what);
    }
}

inline void Check_equal(const std::string& what, std::uint64_t actual, std::uint64_t expected) {
    if (actual != expected) {
        throw std::runtime_error(what + " is " + std::to_string(actual) + ", expected " + std::to_string(expected));
    }
}

inline void Check_text(const std::string& what, const std::string& actual, const std::string& expected) {
    if (actual != expected) {
        throw std::runtime_error(what + " is \"" + actual + "\", expected \"" + expected + "\"");
    }
}

// Returns the error message, or an empty string if there was no error
inline std::string Get_error(const std::function<void()>& function) {
    try {
        function();
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

// The function has to throw an exception with this text in its message
inline void Check_error(const std::string& what, const std::string& expected_text, const std::function<void()>& function) {
    const std::string error = Get_error(function);
    if (error.empty() || !error.contains(expected_text)) {
        throw std::runtime_error(what + ": the error is \"" + error + "\", expected \"" + expected_text + "\"");
    }
}

// An empty folder which is deleted at the end of the test
struct TemporaryFolder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / ("logic_gate_simulator_test_" + std::to_string(std::random_device{}()));
    TemporaryFolder() { std::filesystem::create_directories(this->path); }
    ~TemporaryFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(this->path, ignored);
    }
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;
};

inline void Write_file(const std::filesystem::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}
