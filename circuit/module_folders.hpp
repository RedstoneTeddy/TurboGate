#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"

// The folders of the modules in the library. They only sort the modules, the simulation does not know them.

namespace circuit {

    // Without modules that do not exist anymore, and every module in only one folder
    std::vector<dCircuit::ModuleFolder> Clean_folders(const dCircuit::Project& project);

    // The index of the folder that contains this module
    std::optional<std::size_t> Find_folder(const std::vector<dCircuit::ModuleFolder>& folders, dCircuit::ModuleId module_id);

    // Takes the module out of its folder and puts it at the end of another one. No folder = out of all folders.
    void Move_to_folder(std::vector<dCircuit::ModuleFolder>& folders, dCircuit::ModuleId module_id, std::optional<std::size_t> folder);

    // One place up (-1) or down (+1) inside of its folder. Returns false if that is not possible.
    bool Move_in_folder(std::vector<dCircuit::ModuleFolder>& folders, dCircuit::ModuleId module_id, int step);

    // The whole folder one place up (-1) or down (+1). Returns false if that is not possible.
    bool Move_folder(std::vector<dCircuit::ModuleFolder>& folders, std::size_t folder, int step);
}
