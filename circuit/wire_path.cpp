#include "wire_path.hpp"

#include <algorithm>
#include <cstdlib>

using dCircuit::GridPos;

namespace circuit {

    std::vector<GridPos> Get_wire_path(const GridPos& from, const GridPos& to, const std::vector<GridPos>& bend_points) {
        std::vector<GridPos> stops = bend_points;
        if (bend_points.empty()) {
            if (to.x >= from.x + 2) {
                // Go up or down in the middle
                const int middle_x = from.x + (to.x - from.x) / 2;
                stops = {{middle_x, from.y}, {middle_x, to.y}};
            } else if (to.x < from.x) {
                // The target is behind the start, so go around: out of the output, back, and into the input
                const bool has_space = std::abs(to.y - from.y) >= 4;
                const int back_y = has_space ? from.y + (to.y - from.y) / 2 : std::max(from.y, to.y) + 4;
                stops = {{from.x + 1, from.y}, {from.x + 1, back_y}, {to.x - 1, back_y}, {to.x - 1, to.y}};
            }
        }
        stops.push_back(to);

        std::vector<GridPos> path = {from};
        const auto add_point = [&path](const GridPos& point) {
            if (point == path.back()) {
                return;
            }
            // Skip points in the middle of a straight line
            if (path.size() >= 2) {
                const GridPos& before = path[path.size() - 2];
                const GridPos& last = path.back();
                const bool same_x = before.x == last.x && last.x == point.x && (last.y > before.y) == (point.y > last.y);
                const bool same_y = before.y == last.y && last.y == point.y && (last.x > before.x) == (point.x > last.x);
                if (same_x || same_y) {
                    path.back() = point;
                    return;
                }
            }
            path.push_back(point);
        };
        for (std::size_t i = 0; i < stops.size(); i++) {
            const GridPos& stop = stops[i];
            const GridPos last = path.back();
            if (stop.x != last.x && stop.y != last.y) { // Not on a straight line, so add a corner
                const bool enters_pin = i + 1 == stops.size() && !bend_points.empty();
                add_point(enters_pin ? GridPos{last.x, stop.y} : GridPos{stop.x, last.y}); // Into the last pin from the side
            }
            add_point(stop);
        }
        return path;
    }
}
