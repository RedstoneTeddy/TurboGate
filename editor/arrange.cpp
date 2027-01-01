#include "arrange.hpp"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

using dCircuit::ComponentId;
using dCircuit::GridPos;

// "Library-private" functions
namespace {
    // This needs (!) to line up with editor::Arrangement
    constexpr std::array<const char*, std::to_underlying(editor::Arrangement::COUNT)> arrangement_names = {
        "Left Edges", "Centers (Left to Right)", "Right Edges", "Top Edges", "Middles (Top to Bottom)", "Bottom Edges", "Spread Evenly Across", "Spread Evenly Down"
    };

    struct Box {
        ComponentId id = 0;
        GridPos min;
        GridPos max;
    };

    int Get(const GridPos& pos, bool is_across) {
        return is_across ? pos.x : pos.y;
    }

    GridPos Make_offset(int distance, bool is_across) {
        return is_across ? GridPos{distance, 0} : GridPos{0, distance};
    }
}


namespace editor {

    const char* Get_arrangement_name(Arrangement arrangement) {
        return arrangement_names[std::to_underlying(arrangement)];
    }

    int Get_minimum_count(Arrangement arrangement) {
        return arrangement == Arrangement::SPREAD_ACROSS || arrangement == Arrangement::SPREAD_DOWN ? 3 : 2;
    }

    std::unordered_map<ComponentId, GridPos> Plan_arrangement(const dEditor::Geometry& geometry, const std::unordered_set<ComponentId>& ids, Arrangement arrangement) {
        std::vector<Box> boxes;
        for (const dEditor::ComponentShape& shape : geometry.components) { // Without the groups
            if (ids.contains(shape.id)) {
                boxes.push_back(Box{shape.id, shape.min, shape.max});
            }
        }
        std::unordered_map<ComponentId, GridPos> offsets;
        if (static_cast<int>(boxes.size()) < Get_minimum_count(arrangement)) {
            return offsets;
        }
        const auto add = [&offsets](ComponentId id, const GridPos& offset) {
            if (offset != GridPos{0, 0}) {
                offsets[id] = offset;
            }
        };

        // Across = changes x, so the components end up in a column (LEFT, CENTER, RIGHT) or in a spread out row
        const bool is_across = arrangement == Arrangement::LEFT || arrangement == Arrangement::CENTER || arrangement == Arrangement::RIGHT
            || arrangement == Arrangement::SPREAD_ACROSS;
        if (arrangement == Arrangement::SPREAD_ACROSS || arrangement == Arrangement::SPREAD_DOWN) {
            std::sort(boxes.begin(), boxes.end(), [is_across](const Box& left, const Box& right) {
                return std::pair(Get(left.min, is_across), left.id) < std::pair(Get(right.min, is_across), right.id);
            });
            const int start = Get(boxes.front().min, is_across);
            const int end = std::max(Get(boxes.back().max, is_across), start);
            int sizes = 0;
            for (const Box& box : boxes) {
                sizes += Get(box.max, is_across) - Get(box.min, is_across);
            }
            const int free_space = std::max(end - start - sizes, 0); // If they overlap, they just touch afterwards
            const int gaps = static_cast<int>(boxes.size()) - 1;
            int pos = start;
            for (int i = 0; i <= gaps; i++) {
                const Box& box = boxes[static_cast<std::size_t>(i)];
                const int wanted = pos + free_space * i / gaps; // Integer steps, the rest is spread over the gaps
                add(box.id, Make_offset(wanted - Get(box.min, is_across), is_across));
                pos += Get(box.max, is_across) - Get(box.min, is_across);
            }
            return offsets;
        }

        int target = 0;
        if (arrangement == Arrangement::LEFT || arrangement == Arrangement::TOP) {
            target = Get(std::min_element(boxes.begin(), boxes.end(), [is_across](const Box& l, const Box& r) { return Get(l.min, is_across) < Get(r.min, is_across); })->min, is_across);
        } else if (arrangement == Arrangement::RIGHT || arrangement == Arrangement::BOTTOM) {
            target = Get(std::max_element(boxes.begin(), boxes.end(), [is_across](const Box& l, const Box& r) { return Get(l.max, is_across) < Get(r.max, is_across); })->max, is_across);
        } else { // The middle of the area around all of them. Twice the middle, so it stays an integer.
            int low = Get(boxes.front().min, is_across);
            int high = Get(boxes.front().max, is_across);
            for (const Box& box : boxes) {
                low = std::min(low, Get(box.min, is_across));
                high = std::max(high, Get(box.max, is_across));
            }
            target = low + high;
        }
        for (const Box& box : boxes) {
            int distance = 0;
            if (arrangement == Arrangement::LEFT || arrangement == Arrangement::TOP) {
                distance = target - Get(box.min, is_across);
            } else if (arrangement == Arrangement::RIGHT || arrangement == Arrangement::BOTTOM) {
                distance = target - Get(box.max, is_across);
            } else {
                const int twice_middle = Get(box.min, is_across) + Get(box.max, is_across);
                distance = (target - twice_middle) / 2; // Rounds to 0, so an odd rest stays on the grid
            }
            add(box.id, Make_offset(distance, is_across));
        }
        return offsets;
    }
}
