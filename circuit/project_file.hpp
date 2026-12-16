#pragma once

#include <filesystem>

#include "../data_classes/data_circuit.hpp"

namespace circuit {
    /*
    A project is a folder:
        project.json        name, main module, list of the module files
        modules/<name>.json one file per module, with one line per component and per wire (good for git)
        memory/             content of RAM and ROM, see simulation/memory_file.hpp
    Both functions throw std::runtime_error if something goes wrong.
    */

    void Save_project(const dCircuit::Project& project, const std::filesystem::path& folder);
    dCircuit::Project Load_project(const std::filesystem::path& folder);
}
