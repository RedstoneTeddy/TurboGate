#pragma once

#include <string>

#include "json.hpp"

#include "../data_classes/data_circuit.hpp"

// How a module looks inside of its file. Only project_file.cpp and the functions here need to know this.

namespace circuit {
    // Increase this when the format changes, and still support the old versions in project_file.cpp
    //   1: the first one
    //   2: a RAM has no clock, a Button always has 1 bit, no module pins in the main module, cables can have a label and a color
    //   3: modules can have tests
    //   4: groups
    //   5: comments
    //   6: screens
    //   7: keypads
    //   8: tests can wait a number of ticks, constants can start at 0
    //   9: disks, cable nodes, null outputs, underground cables, module folders, easy and advanced mode
    inline constexpr int FORMAT_VERSION = 9;

    // Throws std::runtime_error if this program does not know the format of the file. Returns the version
    int Check_version(const nlohmann::ordered_json& json);

    std::string Module_id_to_text(dCircuit::ModuleId id);
    dCircuit::ModuleId Text_to_module_id(const std::string& text);

    // Text_to_module throws an exception if something in the text is wrong
    std::string Module_to_text(const dCircuit::Module& module);
    dCircuit::Module Text_to_module(const std::string& text);
}
