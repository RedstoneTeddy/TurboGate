#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "../data_classes/data_circuit.hpp"
#include "../editor/document.hpp"
#include "settings.hpp"

namespace ui {

    const char* const PROBLEMS_WINDOW = "###problems"; // The id of the window, because its title contains the number of problems

    /**
     * @brief The list of everything that is wrong with the circuit. The user can hide the errors, warnings or infos.
     */
    class ProblemsPanel {
    public:
        // "start_problems" are the ones of the last start of the simulation. Returns the problem that the user has clicked on.
        std::optional<dCircuit::Problem> Draw(editor::Document& document, const std::vector<dCircuit::Problem>& start_problems, Settings& settings);

        void Refresh() { this->shown_revision = 0; } // Call this if there are other "start_problems"
        unsigned int Get_dock_id() const { return this->dock_id; } // Where the window is

    private:
        void Update(editor::Document& document, const std::vector<dCircuit::Problem>& start_problems);

        std::vector<dCircuit::Problem> problems; // Of the editor and of the last start
        std::uint64_t shown_revision = 0;        // They belong to this revision of the project. 0 = they are old
        double next_file_check = 0.0;
        unsigned int dock_id = 0;
    };
}
