#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../editor/document.hpp"
#include "../editor/search.hpp"

namespace ui {

    /**
     * @brief Ctrl+F: finds components, cables and modules in the whole project.
     */
    class SearchPopup {
    public:
        void Open() { this->should_open = true; }

        // Returns what the user has chosen. Call it in every frame
        std::optional<editor::SearchResult> Draw(const editor::Document& document, dCircuit::ModuleId current_module);

    private:
        void Update(const editor::Document& document, dCircuit::ModuleId current_module);
        bool Draw_results(const dCircuit::Project& project, bool has_moved); // Returns true if the user has clicked on one

        bool should_open = false;
        std::string text;
        std::vector<editor::SearchResult> results;
        std::size_t selected = 0; // In the results

        // The results belong to these
        std::string shown_text;
        std::uint64_t shown_revision = 0;
        dCircuit::ModuleId shown_module = 0;
    };
}
