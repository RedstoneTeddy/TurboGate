#pragma once

#include <filesystem>
#include <string>

#include "../data_classes/data_circuit.hpp"

// One click in the Problems panel repairs a problem. The functions here know nothing about the window.

namespace editor {

    // The text of the button, or an empty string if this problem has no quick fix
    std::string Get_fix_name(dCircuit::QuickFix fix);

    // Repairs the problem in "module". "folder" is the project folder, to find a file name that is still free.
    // Returns false if nothing changed, for example because the problem is already gone.
    bool Apply_fix(const dCircuit::Project& project, dCircuit::Module& module, const dCircuit::Problem& problem, const std::filesystem::path& folder);
}
