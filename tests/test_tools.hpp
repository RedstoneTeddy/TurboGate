#pragma once

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

struct Test { // The function throws an exception if something is wrong
    std::string name;
    std::function<void()> function;
};

std::vector<Test> Get_circuit_tests(); // See circuit_tests.cpp
std::vector<Test> Get_editor_tests();  // See editor_tests.cpp
std::vector<Test> Get_simulation_tests(); // See simulation_tests.cpp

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
