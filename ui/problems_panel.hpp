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
        // "can_edit" = the quick fixes are allowed.
        std::optional<dCircuit::Problem> Draw(editor::Document& document, const std::vector<dCircuit::Problem>& start_problems, Settings& settings, bool can_edit);

        void Refresh() { // Call this if there are other "start_problems"
            this->shown_revision = 0;
            this->fixed_problems.clear();
        }
        unsigned int Get_dock_id() const { return this->dock_id; } // Where the window is

    private:
        void Update(editor::Document& document, const std::vector<dCircuit::Problem>& start_problems);

        void Apply_fix(editor::Document& document, const dCircuit::Problem& problem);

        std::vector<dCircuit::Problem> problems; // Of the editor and of the last start
        std::vector<dCircuit::Problem> fixed_problems; // Problems of the last start stay in the list until the next start, except for these
        std::uint64_t shown_revision = 0;        // They belong to this revision of the project. 0 = they are old
        double next_file_check = 0.0;
        unsigned int dock_id = 0;
    };
}
