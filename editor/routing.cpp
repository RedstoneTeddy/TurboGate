#include "routing.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <unordered_map>

#include "../circuit/pins.hpp"
#include "../circuit/wire_path.hpp"
#include "geometry.hpp"

using dCircuit::GridPos;
using dCircuit::PinInfo;

// "Library-private" functions
namespace {
    const int SEARCH_DISTANCE = 12;          // How far the search goes, in grid units
    const std::size_t MAX_WIRES = 200;       // Moving more wires than this at once would take too long
    const std::size_t MAX_NEW_WAYS = 5000;   // If the user asks for it, waiting a little is fine
    const int CONFLICT_COST = 1000;          // Looks like a connection that does not exist
    const int THROUGH_COMPONENT_COST = 100;  // Only ugly

    struct Line { // Always horizontal or vertical
        GridPos min;
        GridPos max;
        Line(const GridPos& a, const GridPos& b) : min{std::min(a.x, b.x), std::min(a.y, b.y)}, max{std::max(a.x, b.x), std::max(a.y, b.y)} {}

        bool Contains(const GridPos& pos) const {
            return pos.x >= this->min.x && pos.x <= this->max.x && pos.y >= this->min.y && pos.y <= this->max.y;
        }
    };

    // If two lines only cross each other, everything is fine. It is a conflict if the end of one is on the other one,
    // and that is also always the case if one lies on top of the other.
    bool Is_conflict(const Line& a, const Line& b) {
        return a.Contains(b.min) || a.Contains(b.max) || b.Contains(a.min) || b.Contains(a.max);
    }

    bool Goes_through(const Line& line, const dEditor::ComponentShape& shape) {
        return line.max.x > shape.min.x && line.min.x < shape.max.x && line.max.y > shape.min.y && line.min.y < shape.max.y;
    }

    std::vector<Line> Get_lines(const std::vector<GridPos>& path) {
        std::vector<Line> lines;
        for (std::size_t i = 0; i + 1 < path.size(); i++) {
            lines.emplace_back(path[i], path[i + 1]);
        }
        return lines;
    }

    // The different ways worth trying. The first one is the normal one, without bend points.
    std::vector<std::vector<GridPos>> Get_ways(const GridPos& from, const GridPos& to) {
        std::vector<std::vector<GridPos>> ways = {{}};
        if (to.x >= from.x + 2) {
            const int middle_x = from.x + (to.x - from.x) / 2;
            for (int distance = 1; distance <= SEARCH_DISTANCE; distance++) {
                for (const int x : {middle_x - distance, middle_x + distance}) {
                    if (x > from.x && x < to.x && from.y != to.y) {
                        ways.push_back({{x, from.y}, {x, to.y}});
                    }
                }
            }
        }
        // Around something: out of the output, up or down, and then into the input
        const std::vector<GridPos> normal_path = circuit::Get_wire_path(from, to, {});
        const int normal_y = normal_path.size() > 3 ? normal_path[normal_path.size() / 2].y : from.y;
        for (int distance = 0; distance <= SEARCH_DISTANCE; distance++) {
            for (const int y : {normal_y - distance, normal_y + distance}) {
                for (const int space : {1, 2, 3}) {
                    if (from.x + space < to.x - space || to.x < from.x + 2) {
                        ways.push_back({{from.x + space, from.y}, {from.x + space, y}, {to.x - space, y}, {to.x - space, to.y}});
                    }
                }
            }
        }
        return ways;
    }

    // One after the other, so every wire sees the new ways of the wires before it. "ids" have to be sorted.
    void Route_wires(const dCircuit::Project& project, dCircuit::Module& module, const std::vector<dCircuit::WireId>& ids) {
        dEditor::Geometry geometry = editor::Build_geometry(project, module);
        std::unordered_map<dCircuit::WireId, std::size_t> shapes; // Wire -> its place in geometry.wires
        for (std::size_t i = 0; i < geometry.wires.size(); i++) {
            shapes[geometry.wires[i].id] = i;
        }
        for (const dCircuit::WireId id : ids) {
            dCircuit::Wire& wire = module.wires.at(id);
            const auto pins = circuit::Find_wire_pins(project, module, wire);
            if (!pins) {
                continue;
            }
            wire.bend_points = editor::Find_free_way(geometry, module, pins->from, pins->to);
            if (const auto shape = shapes.find(id); shape != shapes.end()) {
                geometry.wires[shape->second].path = circuit::Get_wire_path(pins->from.pos, pins->to.pos, wire.bend_points);
            }
        }
    }

    int Get_length(const std::vector<Line>& lines) {
        int length = 0;
        for (const Line& line : lines) {
            length += line.max.x - line.min.x + line.max.y - line.min.y;
        }
        return length;
    }
}


namespace editor {

    std::vector<GridPos> Find_free_way(const dEditor::Geometry& geometry, const dCircuit::Module& module, const PinInfo& from, const PinInfo& to) {
        // Only look at things that are near enough
        const Line pins(from.pos, to.pos);
        const GridPos space = {SEARCH_DISTANCE + 4, SEARCH_DISTANCE + 4};
        const Line area(pins.min - space, pins.max + space);
        const auto is_near = [&area](const GridPos& min, const GridPos& max) {
            return max.x >= area.min.x && min.x <= area.max.x && max.y >= area.min.y && min.y <= area.max.y;
        };
        std::vector<Line> other_lines;
        for (const dEditor::WireShape& shape : geometry.wires) {
            const dCircuit::Wire& wire = module.wires.at(shape.id);
            if (wire.from == from.ref || wire.to == to.ref) {
                continue; // The same signal, or a wire that gets replaced
            }
            for (const Line& line : Get_lines(shape.path)) {
                if (is_near(line.min, line.max)) {
                    other_lines.push_back(line);
                }
            }
        }
        for (const PinInfo& pin : geometry.pins) {
            if (pin.ref != from.ref && pin.ref != to.ref && is_near(pin.pos, pin.pos)) {
                other_lines.emplace_back(pin.pos, pin.pos);
            }
        }
        std::vector<dEditor::ComponentShape> components;
        for (const dEditor::ComponentShape& shape : geometry.components) {
            if (is_near(shape.min, shape.max)) {
                components.push_back(shape);
            }
        }

        std::vector<GridPos> best_way;
        int best_cost = std::numeric_limits<int>::max();
        const int normal_length = Get_length(Get_lines(circuit::Get_wire_path(from.pos, to.pos, {})));
        for (const std::vector<GridPos>& way : Get_ways(from.pos, to.pos)) {
            const std::vector<Line> lines = Get_lines(circuit::Get_wire_path(from.pos, to.pos, way));
            int cost = std::abs(Get_length(lines) - normal_length) + 4 * static_cast<int>(lines.size());
            for (const Line& line : lines) {
                for (const Line& other_line : other_lines) {
                    cost += Is_conflict(line, other_line) ? CONFLICT_COST : 0;
                }
                for (const dEditor::ComponentShape& shape : components) {
                    cost += Goes_through(line, shape) ? THROUGH_COMPONENT_COST : 0;
                }
            }
            if (cost < best_cost) { // The ways are sorted, so the first one wins if two are equally good
                best_cost = cost;
                best_way = way;
            }
            if (way.empty() && cost < THROUGH_COMPONENT_COST) {
                break; // The normal way is fine
            }
        }
        return best_way;
    }

    void Find_free_ways(const dCircuit::Project& project, dCircuit::Module& module, const std::unordered_set<dCircuit::ComponentId>& ids) {
        std::vector<dCircuit::WireId> wire_ids;
        for (const auto& [id, wire] : module.wires) {
            const bool has_from = ids.contains(wire.from.component);
            const bool has_to = ids.contains(wire.to.component);
            if (has_from != has_to && wire.bend_points.empty()) { // If both ends have moved, the wire looks the same as before
                wire_ids.push_back(id);
            }
        }
        if (wire_ids.size() > MAX_WIRES) {
            return;
        }
        std::sort(wire_ids.begin(), wire_ids.end()); // So the result does not depend on the order in the map
        Route_wires(project, module, wire_ids);
    }

    void Find_new_ways(const dCircuit::Project& project, dCircuit::Module& module, const std::unordered_set<dCircuit::WireId>& ids) {
        std::vector<dCircuit::WireId> wire_ids;
        for (const dCircuit::WireId id : ids) {
            if (module.wires.contains(id)) {
                wire_ids.push_back(id);
            }
        }
        if (wire_ids.size() > MAX_NEW_WAYS) {
            return;
        }
        std::sort(wire_ids.begin(), wire_ids.end());
        for (const dCircuit::WireId id : wire_ids) {
            module.wires.at(id).bend_points.clear(); // The old corners must not be in the way of the new ones
        }
        Route_wires(project, module, wire_ids);
    }
}
