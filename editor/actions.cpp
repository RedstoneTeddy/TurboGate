#include "actions.hpp"

#include <algorithm>
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"

using dCircuit::Component;
using dCircuit::ComponentId;
using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::Project;
using dCircuit::Wire;

// "Library-private" functions
namespace {
    GridPos Get_rotated_size(const Project& project, const Component& component) {
        if (!circuit::Check_settings(component).empty()) {
            return GridPos{0, 0};
        }
        GridPos size = circuit::Get_size(project, component);
        if (component.rotation == dCircuit::Rotation::down || component.rotation == dCircuit::Rotation::up) {
            std::swap(size.x, size.y);
        }
        return size;
    }

    struct Rectangle {
        GridPos min{std::numeric_limits<int>::max(), std::numeric_limits<int>::max()};
        GridPos max{std::numeric_limits<int>::lowest(), std::numeric_limits<int>::lowest()};

        void Add(const GridPos& pos, const GridPos& size) {
            this->min = GridPos{std::min(this->min.x, pos.x), std::min(this->min.y, pos.y)};
            this->max = GridPos{std::max(this->max.x, pos.x + size.x), std::max(this->max.y, pos.y + size.y)};
        }
    };

    // Turns the position clockwise. The top left corner of the rectangle stays at the same place,
    // so after 4 rotations everything is exactly where it was before.
    GridPos Rotate_pos(const GridPos& pos, const Rectangle& area) {
        return GridPos{area.min.x + area.max.y - pos.y, area.min.y + pos.x - area.min.x};
    }

    // A comment is never rotated, so its size stays the same. Only its middle goes around the area.
    GridPos Get_comment_middle(const Project& project, const Component& comment) {
        const GridPos size = circuit::Get_size(project, comment);
        return GridPos{comment.pos.x + size.x / 2, comment.pos.y + size.y / 2};
    }

    // What turns. Of the comments, only the middle counts. Otherwise the area changes its shape with every rotation.
    void Add_to_turning_area(const Project& project, const Component& component, Rectangle& area) {
        if (component.type == dCircuit::ComponentType::COMMENT) {
            area.Add(Get_comment_middle(project, component), GridPos{0, 0});
        } else {
            area.Add(component.pos, Get_rotated_size(project, component));
        }
    }

    void Rotate_component(const Project& project, Component& component, const Rectangle& area) {
        if (component.type == dCircuit::ComponentType::COMMENT) {
            const GridPos middle = Get_comment_middle(project, component);
            const GridPos new_middle = Rotate_pos(middle, area);
            component.pos = GridPos{component.pos.x + new_middle.x - middle.x, component.pos.y + new_middle.y - middle.y};
            return;
        }
        const GridPos size = Get_rotated_size(project, component);
        component.pos = Rotate_pos(GridPos{component.pos.x, component.pos.y + size.y}, area); // This corner is the new top left one
        if (auto* group = std::get_if<dCircuit::GroupSettings>(&component.settings)) { // Its title should always be at the top
            std::swap(group->width, group->height);
            return;
        }
        component.rotation = static_cast<dCircuit::Rotation>((std::to_underlying(component.rotation) + 1) % std::to_underlying(dCircuit::Rotation::COUNT));
    }

    // Writes the real corners of the path into the bend points, without useless ones
    void Clean_bend_points(Wire& wire, const GridPos& from, const GridPos& to) {
        if (wire.bend_points.empty()) {
            return; // Still finds its way by itself
        }
        std::vector<GridPos> clean;
        for (const GridPos& point : circuit::Get_wire_path(from, to, wire.bend_points)) {
            // If the wire goes forward and back on the same line, or just straight on, the point in the middle is useless
            while (clean.size() >= 2) {
                const GridPos& before = clean[clean.size() - 2];
                const GridPos& last = clean.back();
                if (!(before.x == last.x && last.x == point.x) && !(before.y == last.y && last.y == point.y)) {
                    break;
                }
                clean.pop_back();
            }
            if (clean.empty() || clean.back() != point) {
                clean.push_back(point);
            }
        }
        wire.bend_points.clear();
        if (clean.size() > 2) {
            wire.bend_points.assign(clean.begin() + 1, clean.end() - 1);
        }
    }

    // If a pin moves, the bend point next to it has to follow. Otherwise the wire gets a new corner every time.
    void Follow_pin(GridPos& bend_point, const GridPos& old_pin, const GridPos& new_pin) {
        if (bend_point.y == old_pin.y) {
            bend_point.y = new_pin.y;
        } else if (bend_point.x == old_pin.x) {
            bend_point.x = new_pin.x;
        }
    }

    // Changes the components, and then all wires connected to them
    void Change_positions(const Project& project, Module& module, const std::unordered_set<ComponentId>& ids, const std::unordered_set<dCircuit::WireId>& connected_wires, bool only_moved,
                          const std::function<void(Component&)>& change_component, const std::function<GridPos(const GridPos&)>& change_pos) {
        struct OldPins {
            std::optional<dCircuit::PinInfo> from;
            std::optional<dCircuit::PinInfo> to;
        };
        std::unordered_map<dCircuit::WireId, OldPins> old_pins;
        for (const dCircuit::WireId id : connected_wires) {
            const Wire& wire = module.wires.at(id);
            if (!wire.bend_points.empty()) {
                old_pins[id] = OldPins{circuit::Find_pin(project, module, wire.from), circuit::Find_pin(project, module, wire.to)};
            }
        }

        for (const ComponentId id : ids) {
            if (const auto component = module.components.find(id); component != module.components.end()) {
                change_component(component->second);
            }
        }

        for (const auto& [id, old] : old_pins) {
            Wire& wire = module.wires.at(id);
            if (ids.contains(wire.from.component) && ids.contains(wire.to.component)) {
                for (GridPos& point : wire.bend_points) {
                    point = change_pos(point);
                }
                continue;
            }
            const auto from = circuit::Find_pin(project, module, wire.from);
            const auto to = circuit::Find_pin(project, module, wire.to);
            if (!old.from || !old.to || !from || !to) {
                continue; // A broken wire
            }
            if (only_moved) {
                Follow_pin(wire.bend_points.front(), old.from->pos, from->pos);
                Follow_pin(wire.bend_points.back(), old.to->pos, to->pos);
            }
            Clean_bend_points(wire, from->pos, to->pos);
        }
    }

    Rectangle Get_area(const Project& project, const dEditor::Fragment& fragment) {
        Rectangle area;
        for (const Component& component : fragment.components) {
            area.Add(component.pos, Get_rotated_size(project, component));
        }
        return area;
    }
}


namespace editor {

    std::unordered_set<dCircuit::WireId> Find_connected_wires(const Module& module, const std::unordered_set<ComponentId>& ids) {
        std::unordered_set<dCircuit::WireId> found;
        for (const auto& [id, wire] : module.wires) {
            if (ids.contains(wire.from.component) || ids.contains(wire.to.component)) {
                found.insert(id);
            }
        }
        return found;
    }

    void Move_components(const Project& project, Module& module, const std::unordered_set<ComponentId>& ids, const GridPos& offset) {
        Move_components(project, module, ids, Find_connected_wires(module, ids), offset);
    }

    void Move_components(const Project& project, Module& module, const std::unordered_set<ComponentId>& ids,
                         const std::unordered_set<dCircuit::WireId>& connected_wires, const GridPos& offset) {
        const auto move = [&offset](const GridPos& pos) { return GridPos{pos.x + offset.x, pos.y + offset.y}; };
        Change_positions(project, module, ids, connected_wires, true, [&move](Component& component) { component.pos = move(component.pos); }, move);
    }

    void Rotate_components(const Project& project, Module& module, const std::unordered_set<ComponentId>& ids) {
        Rectangle area;
        for (const ComponentId id : ids) {
            Add_to_turning_area(project, module.components.at(id), area);
        }
        Change_positions(
            project, module, ids, Find_connected_wires(module, ids), false,
            [&](Component& component) { Rotate_component(project, component, area); },
            [&](const GridPos& pos) { return Rotate_pos(pos, area); }
        );
    }

    void Delete_selection(Module& module, const dEditor::Selection& selection) {
        std::erase_if(module.wires, [&selection](const auto& entry) {
            const Wire& wire = entry.second;
            return selection.wires.contains(wire.id) || selection.components.contains(wire.from.component) || selection.components.contains(wire.to.component);
        });
        std::erase_if(module.components, [&selection](const auto& entry) { return selection.components.contains(entry.first); });
    }

    void Move_wire_line(const Project& project, Module& module, const dEditor::WireHit& hit, const GridPos& offset) {
        Wire& wire = module.wires.at(hit.id);
        const auto from = circuit::Find_pin(project, module, wire.from);
        const auto to = circuit::Find_pin(project, module, wire.to);
        if (!from || !to) {
            return;
        }
        std::vector<GridPos> path = circuit::Get_wire_path(from->pos, to->pos, wire.bend_points);
        if (hit.line + 1 >= path.size()) {
            return;
        }

        const bool is_horizontal = path[hit.line].y == path[hit.line + 1].y;
        const int length = is_horizontal ? path[hit.line + 1].x - path[hit.line].x : path[hit.line + 1].y - path[hit.line].y;
        const int direction = length > 0 ? 1 : -1;
        const GridPos step = is_horizontal ? GridPos{direction, 0} : GridPos{0, direction};

        // The pins do not move. So if the line starts or ends at a pin, a short piece stays there.
        std::size_t start = hit.line;
        if (start + 2 == path.size()) {
            path.insert(path.end() - 1, GridPos{path.back().x - step.x, path.back().y - step.y});
        }
        if (start == 0) {
            path.insert(path.begin() + 1, GridPos{path.front().x + step.x, path.front().y + step.y});
            start = 1;
        }
        for (const std::size_t i : {start, start + 1}) {
            if (is_horizontal) {
                path[i].y += offset.y;
            } else {
                path[i].x += offset.x;
            }
        }
        wire.bend_points.assign(path.begin() + 1, path.end() - 1);
        Clean_bend_points(wire, from->pos, to->pos);
    }

    void Resize_group(Component& group, const dEditor::GroupHit& edges, const GridPos& offset) {
        auto& settings = std::get<dCircuit::GroupSettings>(group.settings);
        const auto resize = [](int& pos, int& size, bool is_start, bool is_end, int change) {
            if (is_start) { // The other edge stays where it is
                const int new_size = std::clamp(size - change, dCircuit::MIN_GROUP_SIZE, dCircuit::MAX_GROUP_SIZE);
                pos += size - new_size;
                size = new_size;
            } else if (is_end) {
                size = std::clamp(size + change, dCircuit::MIN_GROUP_SIZE, dCircuit::MAX_GROUP_SIZE);
            }
        };
        resize(group.pos.x, settings.width, edges.left, edges.right, offset.x);
        resize(group.pos.y, settings.height, edges.top, edges.bottom, offset.y);
    }

    void Clean_wire(const Project& project, Module& module, dCircuit::WireId id) {
        Wire& wire = module.wires.at(id);
        const auto from = circuit::Find_pin(project, module, wire.from);
        const auto to = circuit::Find_pin(project, module, wire.to);
        if (from && to) {
            Clean_bend_points(wire, from->pos, to->pos);
        }
    }

    void Remove_lost_wires(const Project& project, Module& module, ComponentId id) {
        const std::vector<dCircuit::PinInfo> pins = circuit::Get_pins(project, module.components.at(id));
        const auto is_lost = [&](const dCircuit::PinRef& ref) {
            return ref.component == id && std::none_of(pins.begin(), pins.end(), [&ref](const dCircuit::PinInfo& pin) { return pin.ref == ref; });
        };
        std::erase_if(module.wires, [&](const auto& entry) { return is_lost(entry.second.from) || is_lost(entry.second.to); });
    }

    void Remove_cable_part(Module& module, ComponentId id, std::size_t part) {
        Component& component = module.components.at(id);
        std::vector<int>& part_widths = std::get<dCircuit::CableSettings>(component.settings).part_widths;
        part_widths.erase(part_widths.begin() + static_cast<std::ptrdiff_t>(part));

        const bool is_splitter = component.type == dCircuit::ComponentType::SPLITTER;
        const auto get_part_pin = [&](Wire& wire) -> dCircuit::PinRef& { return is_splitter ? wire.from : wire.to; };
        std::erase_if(module.wires, [&](auto& entry) {
            const dCircuit::PinRef& pin = get_part_pin(entry.second);
            return pin.component == id && pin.pin == part;
        });
        for (auto& [wire_id, wire] : module.wires) {
            dCircuit::PinRef& pin = get_part_pin(wire);
            if (pin.component == id && pin.pin > part) {
                pin.pin--;
            }
        }
    }

    void Set_port_order(Module& module, const std::vector<ComponentId>& ports) {
        for (std::size_t i = 0; i < ports.size(); i++) {
            std::get<dCircuit::PortSettings>(module.components.at(ports[i]).settings).order = static_cast<int>(i);
        }
    }

    void Change_cables(Module& module, const std::unordered_set<dCircuit::WireId>& ids, const std::function<void(Wire&)>& change) {
        std::set<std::pair<ComponentId, std::uint32_t>> outputs;
        for (const dCircuit::WireId id : ids) {
            const Wire& wire = module.wires.at(id);
            outputs.insert({wire.from.component, wire.from.pin});
        }
        for (auto& [id, wire] : module.wires) {
            if (outputs.contains({wire.from.component, wire.from.pin})) {
                change(wire);
            }
        }
    }

    dEditor::Fragment Create_fragment(const Module& module, dCircuit::ComponentType type) {
        return Create_fragment(module, type, circuit::Get_default_settings(type));
    }

    dEditor::Fragment Create_fragment(const Module& module, dCircuit::ComponentType type, const dCircuit::ComponentSettings& settings) {
        Component component;
        component.id = 1; // Gets a new one when it is placed
        component.type = type;
        component.settings = settings;
        if (type == dCircuit::ComponentType::MODULE_INPUT || type == dCircuit::ComponentType::MODULE_OUTPUT) { // These need a name
            const bool is_input = type == dCircuit::ComponentType::MODULE_INPUT;
            const std::size_t count = circuit::Get_ports(module, is_input ? dCircuit::PinDirection::INPUT : dCircuit::PinDirection::OUTPUT).size();
            component.label = (is_input ? "In " : "Out ") + std::to_string(count + 1);
        } else if (type == dCircuit::ComponentType::COMMENT) {
            component.label = NEW_COMMENT_TEXT;
        }
        return dEditor::Fragment{{component}, {}};
    }

    dEditor::Fragment Copy_selection(const Module& module, const dEditor::Selection& selection) {
        dEditor::Fragment fragment;
        for (const auto& [id, component] : module.components) {
            if (selection.components.contains(id)) {
                fragment.components.push_back(component);
            }
        }
        // All wires between the components, even if only the components are selected
        for (const auto& [id, wire] : module.wires) {
            if (selection.components.contains(wire.from.component) && selection.components.contains(wire.to.component)) {
                fragment.wires.push_back(wire);
            }
        }
        // Sorted, so the copies are numbered in the same order as the originals
        std::sort(fragment.components.begin(), fragment.components.end(), [](const Component& left, const Component& right) { return left.id < right.id; });
        std::sort(fragment.wires.begin(), fragment.wires.end(), [](const Wire& left, const Wire& right) { return left.id < right.id; });
        return fragment;
    }

    void Rotate_fragment(const Project& project, dEditor::Fragment& fragment) {
        Rectangle area;
        for (const Component& component : fragment.components) {
            Add_to_turning_area(project, component, area);
        }
        for (Component& component : fragment.components) {
            Rotate_component(project, component, area);
        }
        for (Wire& wire : fragment.wires) {
            for (GridPos& point : wire.bend_points) {
                point = Rotate_pos(point, area);
            }
        }
    }

    GridPos Get_fragment_middle(const Project& project, const dEditor::Fragment& fragment) {
        const Rectangle area = Get_area(project, fragment);
        if (fragment.components.empty()) {
            return GridPos{};
        }
        return GridPos{area.min.x + (area.max.x - area.min.x) / 2, area.min.y + (area.max.y - area.min.y) / 2};
    }

    std::string Check_fragment(const Project& project, const Module& module, const dEditor::Fragment& fragment) {
        for (const Component& component : fragment.components) {
            if (module.id == project.main_module && circuit::Is_module_pin(component.type)) {
                return "The main module can not have module pins. Use a Switch or a Lamp, or open another module";
            }
            if (const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings)) {
                if (!project.modules.contains(settings->module_id)) {
                    return "This module does not exist anymore";
                }
                if (circuit::Contains_module(project, settings->module_id, module.id)) {
                    return "A module can not contain itself";
                }
            }
        }
        return "";
    }

    dEditor::Selection Insert_fragment(Module& module, const dEditor::Fragment& fragment, const GridPos& offset) {
        // New pins of the module come after the existing ones
        std::unordered_map<dCircuit::ComponentType, int> next_order;
        for (const auto& [id, component] : module.components) {
            if (const auto* port = std::get_if<dCircuit::PortSettings>(&component.settings)) {
                next_order[component.type] = std::max(next_order[component.type], port->order + 1);
            }
        }

        dEditor::Selection inserted;
        std::unordered_map<ComponentId, ComponentId> new_ids;
        for (Component component : fragment.components) {
            const ComponentId old_id = component.id;
            component.id = module.next_id++;
            component.pos.x += offset.x;
            component.pos.y += offset.y;
            if (auto* port = std::get_if<dCircuit::PortSettings>(&component.settings)) {
                port->order = next_order[component.type]++;
            }
            new_ids[old_id] = component.id;
            inserted.components.insert(component.id);
            module.components.emplace(component.id, std::move(component));
        }
        for (Wire wire : fragment.wires) {
            wire.id = module.next_id++;
            wire.from.component = new_ids.at(wire.from.component);
            wire.to.component = new_ids.at(wire.to.component);
            for (GridPos& point : wire.bend_points) {
                point.x += offset.x;
                point.y += offset.y;
            }
            module.wires.emplace(wire.id, std::move(wire));
        }
        return inserted;
    }
}
