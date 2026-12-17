#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <utility>

#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"

using dCircuit::GridPos;
using dCircuit::PinInfo;
using dEditor::Point;

// "Library-private" functions
namespace {
    // The positions of all items in the list for which "is_wanted" is true
    template <typename Item, typename Function>
    std::vector<std::size_t> Find_indexes(const std::vector<Item>& items, const Function& is_wanted) {
        std::vector<std::size_t> found;
        for (std::size_t i = 0; i < items.size(); i++) {
            if (is_wanted(items[i])) {
                found.push_back(i);
            }
        }
        return found;
    }
}


namespace editor {

    dEditor::Geometry Build_geometry(const dCircuit::Project& project, const dCircuit::Module& module) {
        dEditor::Geometry geometry;
        std::unordered_map<dCircuit::ComponentId, std::pair<std::size_t, std::size_t>> pin_ranges; // First pin and the one after the last

        for (const auto& [id, component] : module.components) {
            if (!circuit::Check_settings(component).empty()) {
                continue; // Can not be drawn either
            }
            auto& shapes = component.type == dCircuit::ComponentType::GROUP ? geometry.groups : geometry.components;
            shapes.push_back({id, component.pos, component.pos + circuit::Get_rotated_size(project, component)});

            const std::vector<PinInfo> pins = circuit::Get_pins(project, component);
            pin_ranges[id] = {geometry.pins.size(), geometry.pins.size() + pins.size()};
            geometry.pins.insert(geometry.pins.end(), pins.begin(), pins.end());
        }

        const auto find_pin = [&](const dCircuit::PinRef& ref) -> const PinInfo* {
            const auto range = pin_ranges.find(ref.component);
            if (range == pin_ranges.end()) {
                return nullptr;
            }
            for (std::size_t i = range->second.first; i < range->second.second; i++) {
                if (geometry.pins[i].ref == ref) {
                    return &geometry.pins[i];
                }
            }
            return nullptr;
        };
        for (const auto& [id, wire] : module.wires) {
            const PinInfo* from = find_pin(wire.from);
            const PinInfo* to = find_pin(wire.to);
            if (from != nullptr && to != nullptr) {
                geometry.wires.push_back({id, circuit::Get_wire_path(from->pos, to->pos, wire.bend_points)});
            }
        }
        return geometry;
    }

    MovingPlaces Find_places(const dEditor::Geometry& geometry, const dEditor::MovingParts& moving) {
        const auto is_moving = [&moving](const dEditor::ComponentShape& shape) { return moving.components.contains(shape.id); };
        MovingPlaces places;
        places.components = Find_indexes(geometry.components, is_moving);
        places.groups = Find_indexes(geometry.groups, is_moving);
        places.pins = Find_indexes(geometry.pins, [&moving](const PinInfo& pin) { return moving.components.contains(pin.ref.component); });
        places.wires = Find_indexes(geometry.wires, [&moving](const dEditor::WireShape& shape) { return moving.wires.contains(shape.id); });
        return places;
    }

    void Update_geometry(const dCircuit::Project& project, const dCircuit::Module& module, dEditor::Geometry& geometry, const MovingPlaces& places) {
        std::unordered_map<dCircuit::ComponentId, GridPos> offsets;
        for (const std::size_t i : places.components) {
            dEditor::ComponentShape& shape = geometry.components[i];
            const GridPos offset = module.components.at(shape.id).pos - shape.min;
            offsets[shape.id] = offset;
            shape.min = shape.min + offset;
            shape.max = shape.max + offset;
        }
        for (const std::size_t i : places.groups) {
            dEditor::ComponentShape& shape = geometry.groups[i];
            const dCircuit::Component& group = module.components.at(shape.id);
            shape.min = group.pos;
            shape.max = group.pos + circuit::Get_size(project, group); // It can also have a new size
        }
        for (const std::size_t i : places.pins) {
            PinInfo& pin = geometry.pins[i];
            pin.pos = pin.pos + offsets.at(pin.ref.component);
        }
        for (const std::size_t i : places.wires) {
            dEditor::WireShape& shape = geometry.wires[i];
            const dCircuit::Wire& wire = module.wires.at(shape.id);
            const circuit::WirePins pins = circuit::Find_wire_pins(project, module, wire).value(); // Broken wires are not in this list
            shape.path = circuit::Get_wire_path(pins.from.pos, pins.to.pos, wire.bend_points);
        }
    }

    std::optional<PinInfo> Find_pin_at(const dEditor::Geometry& geometry, const Point& point, double max_distance) {
        const PinInfo* nearest = nullptr;
        double nearest_distance = max_distance;
        for (const PinInfo& pin : geometry.pins) {
            const double distance = std::hypot(pin.pos.x - point.x, pin.pos.y - point.y);
            if (distance <= nearest_distance) {
                nearest_distance = distance;
                nearest = &pin;
            }
        }
        return nearest == nullptr ? std::nullopt : std::optional<PinInfo>(*nearest);
    }

    std::optional<dCircuit::ComponentId> Find_component_at(const dEditor::Geometry& geometry, const Point& point) {
        for (const dEditor::ComponentShape& shape : geometry.components) {
            if (point.x >= shape.min.x && point.x <= shape.max.x && point.y >= shape.min.y && point.y <= shape.max.y) {
                return shape.id;
            }
        }
        return std::nullopt;
    }

    std::optional<dEditor::WireHit> Find_wire_at(const dEditor::Geometry& geometry, const Point& point, double max_distance) {
        std::optional<dEditor::WireHit> nearest;
        double nearest_distance = max_distance;
        for (const dEditor::WireShape& wire : geometry.wires) {
            for (std::size_t i = 0; i + 1 < wire.path.size(); i++) {
                const auto [min_x, max_x] = std::minmax(wire.path[i].x, wire.path[i + 1].x);
                const auto [min_y, max_y] = std::minmax(wire.path[i].y, wire.path[i + 1].y);
                const Point on_line = {std::clamp<double>(point.x, min_x, max_x), std::clamp<double>(point.y, min_y, max_y)};
                const double distance = std::hypot(on_line.x - point.x, on_line.y - point.y);
                if (distance <= nearest_distance) {
                    nearest_distance = distance;
                    nearest = dEditor::WireHit{wire.id, i, Snap_to_grid(on_line)};
                }
            }
        }
        return nearest;
    }

    std::optional<dEditor::GroupHit> Find_group_at(const dEditor::Geometry& geometry, const Point& point, double edge_reach) {
        std::optional<dEditor::GroupHit> found;
        std::int64_t smallest_area = std::numeric_limits<std::int64_t>::max(); // If a group is inside of another one, the inner one is in front
        for (const dEditor::ComponentShape& shape : geometry.groups) {
            const GridPos size = shape.max - shape.min;
            const double title_height = circuit::Get_group_title_height(size);
            const double reach = std::min(edge_reach, title_height * 0.25); // There always has to be something left of the title
            if (point.x < shape.min.x - reach || point.x > shape.max.x + reach || point.y < shape.min.y - reach || point.y > shape.max.y + reach) {
                continue;
            }
            dEditor::GroupHit hit;
            hit.id = shape.id;
            hit.left = point.x <= shape.min.x + reach;
            hit.right = point.x >= shape.max.x - reach;
            hit.top = point.y <= shape.min.y + reach;
            hit.bottom = point.y >= shape.max.y - reach;
            const std::int64_t area = std::int64_t{size.x} * size.y;
            if ((hit.Is_edge() || point.y <= shape.min.y + title_height) && area < smallest_area) {
                smallest_area = area;
                found = hit;
            }
        }
        return found;
    }

    void Add_group_contents(const dEditor::Geometry& geometry, std::unordered_set<dCircuit::ComponentId>& ids) {
        std::vector<dEditor::ComponentShape> groups;
        for (const dEditor::ComponentShape& group : geometry.groups) {
            if (ids.contains(group.id)) {
                groups.push_back(group);
            }
        }
        if (groups.empty()) {
            return;
        }
        for (const auto* shapes : {&geometry.components, &geometry.groups}) {
            for (const dEditor::ComponentShape& shape : *shapes) {
                const bool is_inside = std::any_of(groups.begin(), groups.end(), [&shape](const dEditor::ComponentShape& group) {
                    return shape.min.x >= group.min.x && shape.min.y >= group.min.y && shape.max.x <= group.max.x && shape.max.y <= group.max.y;
                });
                if (is_inside) {
                    ids.insert(shape.id);
                }
            }
        }
    }

    dEditor::Selection Find_in_rectangle(const dEditor::Geometry& geometry, const Point& corner, const Point& other_corner) {
        const auto [min_x, max_x] = std::minmax(corner.x, other_corner.x);
        const auto [min_y, max_y] = std::minmax(corner.y, other_corner.y);

        dEditor::Selection found;
        for (const dEditor::ComponentShape& shape : geometry.components) {
            if (shape.max.x >= min_x && shape.min.x <= max_x && shape.max.y >= min_y && shape.min.y <= max_y) {
                found.components.insert(shape.id);
            }
        }
        for (const dEditor::ComponentShape& shape : geometry.groups) {
            if (shape.min.x >= min_x && shape.max.x <= max_x && shape.min.y >= min_y && shape.max.y <= max_y) {
                found.components.insert(shape.id);
            }
        }
        for (const dEditor::WireShape& wire : geometry.wires) {
            const bool is_inside = std::all_of(wire.path.begin(), wire.path.end(), [&](const GridPos& pos) {
                return pos.x >= min_x && pos.x <= max_x && pos.y >= min_y && pos.y <= max_y;
            });
            if (is_inside) {
                found.wires.insert(wire.id);
            }
        }
        return found;
    }

    dEditor::Rectangle Get_area(const dEditor::Geometry& geometry, const dEditor::Selection& items) {
        dEditor::Rectangle area;
        for (const auto* shapes : {&geometry.components, &geometry.groups}) {
            for (const dEditor::ComponentShape& shape : *shapes) {
                if (items.components.contains(shape.id)) {
                    area.Add(shape.min, shape.max);
                }
            }
        }
        for (const dEditor::WireShape& shape : geometry.wires) {
            if (items.wires.contains(shape.id)) {
                for (const GridPos& point : shape.path) {
                    area.Add(point);
                }
            }
        }
        return area;
    }

    GridPos Snap_to_grid(const Point& point) {
        return GridPos{static_cast<int>(std::lround(point.x)), static_cast<int>(std::lround(point.y))};
    }
}
