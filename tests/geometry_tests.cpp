#include "test_tools.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"
#include "../editor/actions.hpp"
#include "../editor/geometry.hpp"
#include "../editor/module_extraction.hpp"
#include "../editor/routing.hpp"

// Tests for the functions of editor/ that work without a mouse: finding, moving, rotating, copying, routing...

using circuit::Add_component;
using circuit::Add_module;
using circuit::Add_wire;
using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::Module;
using dCircuit::PinInfo;
using dCircuit::Project;
using dCircuit::Wire;

namespace {

    ComponentId Add_default(Module& module, ComponentType type, const GridPos& pos) {
        return Add_component(module, type, pos, circuit::Get_default_settings(type));
    }

    // Gates everywhere, connected at random and with random corners
    struct RandomCircuit {
        Project project;
        Module& module;

        explicit RandomCircuit(std::mt19937& random, int gate_count = 12) : module(Add_module(this->project, "Main")) {
            this->project.main_module = this->module.id;
            const auto random_pos = [&random] { return GridPos{static_cast<int>(random() % 80), static_cast<int>(random() % 60)}; };
            std::vector<ComponentId> ids;
            for (int i = 0; i < gate_count; i++) {
                const ComponentType type = static_cast<ComponentType>(random() % 7);
                ids.push_back(Add_default(this->module, type, random_pos()));
                this->module.components.at(ids.back()).rotation = static_cast<dCircuit::Rotation>(random() % 4);
            }
            for (const ComponentId id : ids) {
                const int input_count = std::get<dCircuit::GateSettings>(this->module.components.at(id).settings).input_count;
                for (int i = 0; i < input_count; i++) {
                    std::vector<GridPos> bend_points(random() % 4);
                    std::generate(bend_points.begin(), bend_points.end(), random_pos);
                    Add_wire(this->project, this->module, Output_pin(ids[random() % ids.size()]), Input_pin(id, static_cast<std::uint32_t>(i)), bend_points);
                }
            }
        }

        std::vector<GridPos> Get_path(const Wire& wire) const {
            const GridPos from = circuit::Find_pin(this->project, this->module, wire.from).value().pos;
            const GridPos to = circuit::Find_pin(this->project, this->module, wire.to).value().pos;
            return circuit::Get_wire_path(from, to, wire.bend_points);
        }
    };

    void Test_finding() {
        Project project;
        Module& module = Add_module(project, "Main");
        const ComponentId left = Add_default(module, ComponentType::BUFFER, {0, 0}); // Output at 4, 2
        const ComponentId right = Add_default(module, ComponentType::BUFFER, {20, 0}); // Input at 20, 2
        const dCircuit::WireId wire = Add_wire(project, module, Output_pin(left), Input_pin(right), {{10, 2}, {10, 8}, {15, 8}, {15, 2}});
        const dEditor::Geometry geometry = editor::Build_geometry(project, module);
        Check("Everything is there", geometry.components.size() == 2 && geometry.pins.size() == 4 && geometry.wires.size() == 1 && geometry.groups.empty());

        // Pins
        Check("Exactly on the pin", editor::Find_pin_at(geometry, {4, 2}, 0.5)->ref == Output_pin(left));
        Check("Near enough", editor::Find_pin_at(geometry, {4.3, 2.3}, 0.5)->ref == Output_pin(left));
        Check("Too far away", !editor::Find_pin_at(geometry, {4.5, 2.5}, 0.5).has_value());
        Check("The nearest one", editor::Find_pin_at(geometry, {13, 2}, 100)->ref == Input_pin(right));

        // Components, including their border
        Check("In the middle", editor::Find_component_at(geometry, {2, 2}) == left);
        Check("On the corner", editor::Find_component_at(geometry, {24, 4}) == right);
        Check("Next to it", !editor::Find_component_at(geometry, {24.1, 4}).has_value());

        // Wires. The second line goes down from 10, 2 to 10, 8
        const auto hit = editor::Find_wire_at(geometry, {10.2, 5.4}, 0.3);
        Check("The second line", hit.has_value() && hit->id == wire && hit->line == 1 && hit->pos == GridPos{10, 5});
        Check("Too far away from the wire", !editor::Find_wire_at(geometry, {10.4, 5}, 0.3).has_value());
        Check("Not behind the end of a line", !editor::Find_wire_at(geometry, {10, 8.5}, 0.3).has_value());

        // The selection box: components only have to touch it, wires have to be completely inside. The corners can be in any order.
        const auto select = [&](const dEditor::Point& a, const dEditor::Point& b) { return editor::Find_in_rectangle(geometry, a, b); };
        Check("Everything", select({-1, -1}, {30, 10}) == dEditor::Selection{{left, right}, {wire}});
        Check("From the other side", select({30, 10}, {-1, -1}) == dEditor::Selection{{left, right}, {wire}});
        Check("Only touching is enough for a component", select({24, 4}, {30, 30}) == dEditor::Selection{{right}, {}} && select({-9, -9}, {0, 0}) == dEditor::Selection{{left}, {}});
        Check("The box is exactly as big as the wire", select({4, 2}, {20, 8}).wires.contains(wire));
        Check("It is a bit too small for the wire", !select({4, 2.1}, {20, 8}).wires.contains(wire) && !select({4, 2}, {20, 7.9}).wires.contains(wire)
            && !select({4.1, 2}, {20, 8}).wires.contains(wire) && !select({4, 2}, {19.9, 8}).wires.contains(wire));
        Check("The wire goes out of the box", select({-1, -1}, {30, 7}) == dEditor::Selection{{left, right}, {}});
        Check("It only touches one", select({3, 3}, {6, 6}) == dEditor::Selection{{left}, {}});
        Check("Nothing is there", select({30, 30}, {40, 40}).Is_empty());

        Check("Rounding", editor::Snap_to_grid({1.4, 1.6}) == GridPos{1, 2} && editor::Snap_to_grid({-1.4, -1.6}) == GridPos{-1, -2});

        // Things that are broken can not be drawn, but everything else can
        std::get<dCircuit::GateSettings>(module.components.at(right).settings).bit_width = 0;
        const dEditor::Geometry broken = editor::Build_geometry(project, module);
        Check("Only the left one is left", broken.components.size() == 1 && broken.wires.empty());
    }

    void Test_group_edges() {
        Project project;
        Module& module = Add_module(project, "Main");
        const ComponentId outer = Add_component(module, ComponentType::GROUP, {0, 0}, dCircuit::GroupSettings{40, 30, dCircuit::CableColor::RED});
        const ComponentId inner = Add_component(module, ComponentType::GROUP, {10, 10}, dCircuit::GroupSettings{10, 10, dCircuit::CableColor::BLUE});
        const ComponentId gate = Add_default(module, ComponentType::AND, {12, 14});
        const ComponentId on_edge = Add_default(module, ComponentType::AND, {38, 14});
        const dEditor::Geometry geometry = editor::Build_geometry(project, module);

        struct Case {
            dEditor::Point point;
            std::string edges; // "title", or the first letters of the edges
        };
        for (const Case& test : std::vector<Case>{
            {{0, 15}, "l"}, {{40, 15}, "r"}, {{20, 0}, "t"}, {{20, 30}, "b"},
            {{0, 0}, "lt"}, {{40, 0}, "rt"}, {{0, 30}, "lb"}, {{40, 30}, "rb"},
            {{20, 1.5}, "title"}, {{-0.2, 15}, "l"}, {{40.2, 30.2}, "rb"}, {{20, 5}, ""}, {{-1, 15}, ""}, {{20, 31}, ""}
        }) {
            const auto hit = editor::Find_group_at(geometry, test.point, 0.3);
            std::string edges;
            if (hit) {
                Check("It is the outer group", hit->id == outer);
                edges = std::string(hit->left ? "l" : "") + (hit->right ? "r" : "") + (hit->top ? "t" : "") + (hit->bottom ? "b" : "");
                edges = hit->Is_edge() ? edges : "title";
            }
            Check_text("Edges at " + std::to_string(test.point.x) + ", " + std::to_string(test.point.y), edges, test.edges);
        }
        Check("The smaller one is in front", editor::Find_group_at(geometry, {15, 11}, 0.3)->id == inner);
        Check("A far zoom still leaves something of the title", !editor::Find_group_at(geometry, {15, 11}, 100.0)->Is_edge());

        std::unordered_set<ComponentId> ids = {inner};
        editor::Add_group_contents(geometry, ids);
        Check("The inner one contains the gate", ids == std::unordered_set<ComponentId>{inner, gate});
        ids = {outer};
        editor::Add_group_contents(geometry, ids);
        Check("The outer one also contains the inner one, but not what is only half inside", ids == std::unordered_set<ComponentId>{outer, inner, gate});
        ids = {gate};
        editor::Add_group_contents(geometry, ids);
        Check("A gate has nothing inside", ids.size() == 1);
        Check("Half of a group is not enough for the box", !editor::Find_in_rectangle(geometry, {-1, -1}, {41, 25}).components.contains(outer));
        Check("The box contains the group", editor::Find_in_rectangle(geometry, {-1, -1}, {41, 31}).components == std::unordered_set<ComponentId>{outer, inner, gate, on_edge});

        Check("The box is exactly as big as the group", editor::Find_in_rectangle(geometry, {0, 0}, {40, 30}).components.contains(outer));
        for (const dEditor::Point& corner : {dEditor::Point{0.1, 0}, dEditor::Point{0, 0.1}}) {
            Check("It is a bit too small for the group", !editor::Find_in_rectangle(geometry, corner, {40, 30}).components.contains(outer));
        }

        Check("The title grows with the group, but not forever", circuit::Get_group_title_height({10, 500}) == 2 && circuit::Get_group_title_height({30, 50}) == 3
            && circuit::Get_group_title_height({5000, 5000}) == 3);

        // Resizing: the opposite edge never moves
        std::mt19937 random(1);
        for (int i = 0; i < 1000; i++) {
            dCircuit::Component group = module.components.at(outer);
            const dEditor::GroupHit edges = {outer, random() % 2 == 0, random() % 2 == 0, random() % 2 == 0, random() % 2 == 0};
            if ((edges.left && edges.right) || (edges.top && edges.bottom)) {
                continue;
            }
            const GridPos offset = {static_cast<int>(random() % 100) - 50, static_cast<int>(random() % 100) - 50};
            editor::Resize_group(group, edges, offset);
            const auto& settings = std::get<dCircuit::GroupSettings>(group.settings);
            Check("The size is valid", circuit::Check_settings(group).empty());
            Check("The left edge", group.pos.x == (edges.left ? std::min(offset.x, 40 - dCircuit::MIN_GROUP_SIZE) : 0));
            Check("The top edge", group.pos.y == (edges.top ? std::min(offset.y, 30 - dCircuit::MIN_GROUP_SIZE) : 0));
            Check("The right edge", group.pos.x + settings.width == (edges.right ? std::max(40 + offset.x, dCircuit::MIN_GROUP_SIZE) : 40));
            Check("The bottom edge", group.pos.y + settings.height == (edges.bottom ? std::max(30 + offset.y, dCircuit::MIN_GROUP_SIZE) : 30));
        }
    }



    // Moving everything must not change how it looks
    void Test_moving_everything() {
        for (unsigned int seed = 0; seed < 100; seed++) {
            std::mt19937 random(seed);
            RandomCircuit circuit(random);
            std::map<dCircuit::WireId, std::vector<GridPos>> paths;
            std::unordered_set<ComponentId> all;
            for (const auto& [id, wire] : circuit.module.wires) {
                paths[id] = circuit.Get_path(wire);
            }
            for (const auto& [id, component] : circuit.module.components) {
                all.insert(id);
            }
            const Module before = circuit.module;
            editor::Move_components(circuit.project, circuit.module, all, {7, -13});
            for (auto& [id, path] : paths) {
                for (GridPos& point : path) {
                    point = {point.x + 7, point.y - 13};
                }
                Check("The wire looks the same", circuit.Get_path(circuit.module.wires.at(id)) == path);
            }
            editor::Move_components(circuit.project, circuit.module, all, {-7, 13});
            Check("Moving it back gives the same module", circuit.module == before);

            for (int i = 0; i < 4; i++) {
                editor::Rotate_components(circuit.project, circuit.module, all);
                Check("It has moved", i == 3 || circuit.module != before);
            }
            Check("4 rotations give the same module", circuit.module == before);
        }
    }

    // A binary Constant is wide enough for all its digits
    void Test_binary_constant_size() {
        Project project;
        Module& module = Add_module(project, "Main");
        const auto size_of = [&](const dCircuit::ConstantSettings& settings) {
            const ComponentId id = Add_component(module, ComponentType::CONSTANT, {0, 0}, settings);
            return circuit::Get_size(project, module.components.at(id));
        };
        const GridPos decimal = size_of({16, 5});
        Check("Decimal and hex have the normal size", size_of({16, 5, true}) == decimal);
        Check("Short binary has the normal size", size_of({1, 1, false, false, true}) == decimal);
        const GridPos binary_16 = size_of({16, 5, false, false, true});
        const GridPos binary_64 = size_of({64, 5, false, false, true});
        Check("Long binary is wider, but not taller", binary_16.x > decimal.x && binary_64.x > binary_16.x && binary_64.y == decimal.y);
    }

    // The text stays readable, so a comment only changes its place
    void Test_rotated_comments() {
        Project project;
        Module& module = Add_module(project, "Main");
        const ComponentId gate = Add_default(module, ComponentType::AND, {0, 0}); // 4 x 4
        const ComponentId comment = Add_component(module, ComponentType::COMMENT, {-3, -6}, dCircuit::CommentSettings{}, "Some text\nabove the gate"); // An odd size is the hard part
        const ComponentId other = Add_component(module, ComponentType::COMMENT, {7, 1}, dCircuit::CommentSettings{}, "Right");
        const GridPos size = circuit::Get_size(project, module.components.at(comment));
        Check("It has no pins", circuit::Get_pins(project, module.components.at(comment)).empty());
        const auto get_middle = [&] { const GridPos pos = module.components.at(comment).pos; return GridPos{pos.x + size.x / 2, pos.y + size.y / 2}; };
        const Module before = module;

        const std::unordered_set<ComponentId> all = {gate, comment, other};
        editor::Rotate_components(project, module, all);
        Check("It is not turned", module.components.at(comment).rotation == dCircuit::Rotation::right && circuit::Get_size(project, module.components.at(comment)) == size);
        Check("The gate is turned", module.components.at(gate).rotation == dCircuit::Rotation::down);
        const GridPos gate_pos = module.components.at(gate).pos;
        Check("Above becomes right", get_middle().x > gate_pos.x + 4 && get_middle().y >= gate_pos.y && get_middle().y <= gate_pos.y + 4);
        for (int i = 0; i < 3; i++) {
            editor::Rotate_components(project, module, all);
        }
        Check("4 rotations give the same module", module == before);

        editor::Rotate_components(project, module, {comment});
        Check("Alone, nothing happens", module == before);

        dEditor::Fragment fragment = editor::Copy_selection(module, dEditor::Selection{all, {}});
        const dEditor::Fragment not_rotated = fragment;
        editor::Rotate_fragment(project, fragment);
        Check("It has moved", fragment.components != not_rotated.components);
        for (int i = 0; i < 3; i++) {
            editor::Rotate_fragment(project, fragment);
        }
        Check("The same for what hangs on the mouse", fragment.components == not_rotated.components);

        Check_text("A new one has a text", editor::Create_fragment(module, ComponentType::COMMENT).components.at(0).label, editor::NEW_COMMENT_TEXT);
        Check("Comments alone are not enough for a module", !editor::Extract_module(project, module, {comment, other}).error.empty());
        const editor::ExtractedModule extracted = editor::Extract_module(project, module, all);
        Check("They move into the new module", extracted.error.empty() && extracted.content.components.contains(comment));
    }

    // Copies, rotates and inserts. The copy has to have the same connections, and the original stays as it is.
    void Test_fragments() {
        for (unsigned int seed = 0; seed < 100; seed++) {
            std::mt19937 random(seed);
            RandomCircuit circuit(random);
            dEditor::Selection selection;
            for (const auto& [id, component] : circuit.module.components) {
                if (random() % 2 == 0) {
                    selection.components.insert(id);
                }
            }
            dEditor::Fragment fragment = editor::Copy_selection(circuit.module, selection);
            Check_equal("Number of copies", fragment.components.size(), selection.components.size());
            for (const Wire& wire : fragment.wires) {
                Check("Only wires inside of the selection", selection.components.contains(wire.from.component) && selection.components.contains(wire.to.component));
            }

            const Module before = circuit.module;
            const dEditor::Selection inserted = editor::Insert_fragment(circuit.module, fragment, {100, 200});
            Check_equal("Number of new components", inserted.components.size(), fragment.components.size());
            Check_equal("Number of new wires", circuit.module.wires.size(), before.wires.size() + fragment.wires.size());
            for (const auto& [id, component] : before.components) {
                Check("The original did not change", circuit.module.components.at(id) == component && !inserted.components.contains(id));
            }
            for (const ComponentId id : inserted.components) {
                Check("It really has a new id", id >= before.next_id && circuit.module.components.at(id).id == id);
            }
            for (const dCircuit::Problem& problem : circuit::Find_problems(circuit.project, circuit.module)) {
                Check("The wires are still right", problem.level == dCircuit::ProblemLevel::WARNING);
            }
            // Copying the copy gives the same again, only moved and with other ids
            dEditor::Fragment copy = editor::Copy_selection(circuit.module, inserted);
            Check("The copy is complete", copy.components.size() == fragment.components.size() && copy.wires.size() == fragment.wires.size());
            for (std::size_t i = 0; i < copy.components.size(); i++) {
                const dCircuit::Component& original = fragment.components[i];
                Check("The copy is at the right place", copy.components[i].pos == GridPos{original.pos.x + 100, original.pos.y + 200} && copy.components[i].type == original.type
                    && copy.components[i].rotation == original.rotation);
            }

            const dEditor::Fragment not_rotated = fragment;
            for (int i = 0; i < 4; i++) {
                editor::Rotate_fragment(circuit.project, fragment);
            }
            Check("4 rotations of what hangs on the mouse", fragment.components == not_rotated.components && fragment.wires == not_rotated.wires);
        }
        Check("The middle of nothing", editor::Get_fragment_middle(Project{}, {}) == GridPos{0, 0});
    }

    void Test_fragment_rules() {
        Project project;
        const dCircuit::ModuleId main = Add_module(project, "Main").id;
        const dCircuit::ModuleId inner = Add_module(project, "Inner").id;
        project.main_module = main;
        const auto check = [&](dCircuit::ModuleId target, ComponentType type, const dCircuit::ComponentSettings& settings) {
            const Module& module = project.modules.at(target);
            return editor::Check_fragment(project, module, editor::Create_fragment(module, type, settings));
        };
        Check_text("A module in the main module", check(main, ComponentType::MODULE, dCircuit::ModuleSettings{inner}), "");
        Check_text("A module in itself", check(inner, ComponentType::MODULE, dCircuit::ModuleSettings{inner}), "A module can not contain itself");
        Check_text("A module that is gone", check(main, ComponentType::MODULE, dCircuit::ModuleSettings{123}), "This module does not exist anymore");
        Check("Module pins in the main module", check(main, ComponentType::MODULE_OUTPUT, dCircuit::PortSettings{}).contains("can not have module pins"));
        Check_text("Module pins in another module", check(inner, ComponentType::MODULE_OUTPUT, dCircuit::PortSettings{}), "");

        // New pins get a name, and come after the others
        Module& module = project.modules.at(inner);
        for (int i = 1; i <= 3; i++) {
            editor::Insert_fragment(module, editor::Create_fragment(module, ComponentType::MODULE_INPUT), {});
            editor::Insert_fragment(module, editor::Create_fragment(module, ComponentType::MODULE_OUTPUT), {});
            const auto inputs = circuit::Get_ports(module, dCircuit::PinDirection::INPUT);
            const auto outputs = circuit::Get_ports(module, dCircuit::PinDirection::OUTPUT);
            Check_text("Name of the input", inputs.back()->label, "In " + std::to_string(i));
            Check_text("Name of the output", outputs.back()->label, "Out " + std::to_string(i));
            Check("Inputs and outputs are counted separately", std::get<dCircuit::PortSettings>(outputs.back()->settings).order == i - 1);
        }
    }

    // Cleaning removes corners nobody needs, but the wire still connects the same pins
    void Test_cleaning_wires() {
        for (unsigned int seed = 0; seed < 200; seed++) {
            std::mt19937 random(seed);
            RandomCircuit circuit(random);
            for (auto& [id, wire] : circuit.module.wires) {
                const std::vector<GridPos> old_path = circuit.Get_path(wire);
                const bool was_automatic = wire.bend_points.empty();
                editor::Clean_wire(circuit.project, circuit.module, id);
                Check("A wire that finds its own way stays like that", !was_automatic || wire.bend_points.empty());
                const std::vector<GridPos> path = circuit.Get_path(wire);
                Check("It has the same ends", path.front() == old_path.front() && path.back() == old_path.back());
                const std::vector<GridPos> bend_points = wire.bend_points;
                for (std::size_t i = 0; i + 2 < bend_points.size(); i++) {
                    Check("No corner is in the middle of a straight line", !(bend_points[i].x == bend_points[i + 1].x && bend_points[i + 1].x == bend_points[i + 2].x)
                        && !(bend_points[i].y == bend_points[i + 1].y && bend_points[i + 1].y == bend_points[i + 2].y));
                }
                editor::Clean_wire(circuit.project, circuit.module, id);
                Check("Cleaning it again changes nothing", wire.bend_points == bend_points);
            }
        }
    }

    void Test_moving_lines() {
        for (unsigned int seed = 0; seed < 200; seed++) {
            std::mt19937 random(seed);
            RandomCircuit circuit(random);
            const auto found = std::min_element(circuit.module.wires.begin(), circuit.module.wires.end(), [](const auto& left, const auto& right) { return left.first < right.first; });
            editor::Clean_wire(circuit.project, circuit.module, found->first); // Otherwise it could go back and forth on the same line
            const Wire before = found->second;
            const std::vector<GridPos> path = circuit.Get_path(before);
            if (path.size() < 2) {
                continue;
            }
            const std::size_t line = random() % (path.size() - 1);
            const GridPos offset = {static_cast<int>(random() % 20) - 10, static_cast<int>(random() % 20) - 10};
            editor::Move_wire_line(circuit.project, circuit.module, {before.id, line, {}}, offset);
            const std::vector<GridPos> new_path = circuit.Get_path(circuit.module.wires.at(before.id));
            Check("The ends do not move", new_path.front() == path.front() && new_path.back() == path.back());

            const bool is_horizontal = path[line].y == path[line + 1].y;
            const int length = std::abs(path[line].x - path[line + 1].x) + std::abs(path[line].y - path[line + 1].y);
            if (length > 2) { // Short pieces can disappear
                const bool is_there = std::any_of(new_path.begin(), new_path.end(), [&](const GridPos& point) {
                    return is_horizontal ? point.y == path[line].y + offset.y : point.x == path[line].x + offset.x;
                });
                Check("The line is at its new place, seed " + std::to_string(seed), is_there);
            }
        }

        // Moving the only line of a wire: a short piece stays at both pins
        Project project;
        Module& module = Add_module(project, "Main");
        const ComponentId left = Add_default(module, ComponentType::NOT, {0, 0});
        const ComponentId right = Add_default(module, ComponentType::NOT, {20, 0});
        const dCircuit::WireId id = Add_wire(project, module, Output_pin(left), Input_pin(right));
        editor::Move_wire_line(project, module, {id, 0, {}}, {3, 5});
        Check("It looks like a bridge", module.wires.at(id).bend_points == std::vector<GridPos>{{5, 2}, {5, 7}, {19, 7}, {19, 2}});
        module.components.erase(right);
        editor::Move_wire_line(project, module, {id, 0, {}}, {3, 5});
        Check("A broken wire can not be moved", module.wires.at(id).bend_points.size() == 4);

        // Nothing happens if the line does not exist
        std::mt19937 random(1);
        RandomCircuit circuit(random);
        const Module before = circuit.module;
        editor::Move_wire_line(circuit.project, circuit.module, {before.wires.begin()->first, 1000, {}}, {1, 1});
        Check("Nothing has changed", circuit.module == before);
    }

    // A way around other wires is never worse than the normal way
    void Test_routing() {
        const auto count_conflicts = [](const dEditor::Geometry& geometry, const Module& module, const Wire& wire, const std::vector<GridPos>& path) {
            const auto is_on = [](const GridPos& pos, const GridPos& a, const GridPos& b) {
                return pos.x >= std::min(a.x, b.x) && pos.x <= std::max(a.x, b.x) && pos.y >= std::min(a.y, b.y) && pos.y <= std::max(a.y, b.y);
            };
            int count = 0;
            for (const dEditor::WireShape& other : geometry.wires) {
                if (module.wires.at(other.id).from == wire.from || module.wires.at(other.id).to == wire.to) {
                    continue;
                }
                for (std::size_t i = 0; i + 1 < path.size(); i++) {
                    for (std::size_t k = 0; k + 1 < other.path.size(); k++) {
                        count += is_on(path[i], other.path[k], other.path[k + 1]) || is_on(path[i + 1], other.path[k], other.path[k + 1])
                            || is_on(other.path[k], path[i], path[i + 1]) || is_on(other.path[k + 1], path[i], path[i + 1]);
                    }
                }
            }
            return count;
        };
        int old_conflicts = 0;
        int new_conflicts = 0;
        for (unsigned int seed = 0; seed < 100; seed++) {
            std::mt19937 random(seed);
            const RandomCircuit circuit(random);
            const dEditor::Geometry geometry = editor::Build_geometry(circuit.project, circuit.module);
            for (const auto& [id, wire] : circuit.module.wires) {
                const PinInfo from = circuit::Find_pin(circuit.project, circuit.module, wire.from).value();
                const PinInfo to = circuit::Find_pin(circuit.project, circuit.module, wire.to).value();
                const std::vector<GridPos> way = editor::Find_free_way(geometry, circuit.module, from, to);
                Check("The same question has the same answer", way == editor::Find_free_way(geometry, circuit.module, from, to));
                old_conflicts += count_conflicts(geometry, circuit.module, wire, circuit::Get_wire_path(from.pos, to.pos, {}));
                new_conflicts += count_conflicts(geometry, circuit.module, wire, circuit::Get_wire_path(from.pos, to.pos, way));
            }
        }
        Check("There are a lot fewer conflicts: " + std::to_string(new_conflicts) + " and not " + std::to_string(old_conflicts), new_conflicts * 2 < old_conflicts);

        Project project;
        Module& module = Add_module(project, "Main");
        const ComponentId left = Add_default(module, ComponentType::NOT, {0, 0});
        const ComponentId right = Add_default(module, ComponentType::NOT, {20, 0});
        Add_wire(project, module, Output_pin(left), Input_pin(right));
        const auto find_way = [&] {
            return editor::Find_free_way(editor::Build_geometry(project, module), module, circuit::Find_pin(project, module, Output_pin(left)).value(),
                circuit::Find_pin(project, module, Input_pin(right)).value());
        };
        Check("Nothing is in the way, so no corners are needed", find_way().empty());
        Add_default(module, ComponentType::NOT, {10, 0});
        Check("Now a gate is in the way", !find_way().empty());

        // Only wires without corners get a new way, because the others are from the user
        Wire& wire = module.wires.begin()->second;
        wire.bend_points = {{12, 2}};
        editor::Find_free_ways(project, module, {left});
        Check("The way of the user stays", wire.bend_points == std::vector<GridPos>{{12, 2}});
        wire.bend_points.clear();
        editor::Find_free_ways(project, module, {left, right});
        Check("Both ends have moved, so the wire stays", wire.bend_points.empty());
        editor::Find_free_ways(project, module, {left});
        Check("Now it goes around the gate", !wire.bend_points.empty());

        // The user asks for a new way: the old corners are forgotten
        const std::vector<GridPos> good_way = wire.bend_points;
        wire.bend_points = {{3, 0}, {3, 30}, {17, 30}, {17, 0}};
        editor::Find_new_ways(project, module, {wire.id, 999});
        Check("The long way is gone", wire.bend_points == good_way);
    }



    void Test_cable_parts() {
        Project project;
        Module& module = Add_module(project, "Main");
        for (const bool is_splitter : {true, false}) {
            const ComponentId cable = Add_component(module, is_splitter ? ComponentType::SPLITTER : ComponentType::MERGER, {}, dCircuit::CableSettings{{1, 2, 3}});
            std::vector<dCircuit::WireId> wires;
            for (std::uint32_t i = 0; i < 3; i++) {
                const int bit_width = static_cast<int>(i) + 1;
                const ComponentId other = Add_component(module, is_splitter ? ComponentType::LAMP : ComponentType::SWITCH, {}, dCircuit::InteractionSettings{bit_width});
                wires.push_back(is_splitter ? Add_wire(project, module, Output_pin(cable, i), Input_pin(other)) : Add_wire(project, module, Output_pin(other), Input_pin(cable, i)));
            }
            editor::Remove_cable_part(module, cable, 1);
            Check("The part is gone", std::get<dCircuit::CableSettings>(module.components.at(cable).settings).part_widths == std::vector<int>{1, 3});
            Check("Its wire is gone too", !module.wires.contains(wires[1]));
            for (const dCircuit::WireId id : {wires[0], wires[2]}) {
                Check("The other wires still fit", circuit::Check_wire(project, module, module.wires.at(id).from, module.wires.at(id).to).empty());
            }
        }

        // A cable is everything from one output
        const ComponentId source = Add_default(module, ComponentType::SWITCH, {});
        const ComponentId other_source = Add_default(module, ComponentType::SWITCH, {});
        const ComponentId gate = Add_component(module, ComponentType::AND, {}, dCircuit::GateSettings{1, 3});
        const dCircuit::WireId first = Add_wire(project, module, Output_pin(source), Input_pin(gate, 0));
        const dCircuit::WireId second = Add_wire(project, module, Output_pin(source), Input_pin(gate, 1));
        const dCircuit::WireId other = Add_wire(project, module, Output_pin(other_source), Input_pin(gate, 2));
        editor::Change_cables(module, {first}, [](Wire& wire) { wire.label = "A"; });
        Check("Both wires changed", module.wires.at(first).label == "A" && module.wires.at(second).label == "A" && module.wires.at(other).label.empty());
        Check("Wires of both", editor::Find_connected_wires(module, {source}) == std::unordered_set<dCircuit::WireId>{first, second});

        std::get<dCircuit::GateSettings>(module.components.at(gate).settings).input_count = 2;
        editor::Remove_lost_wires(project, module, gate);
        Check("Only the third wire is lost", module.wires.contains(first) && module.wires.contains(second) && !module.wires.contains(other));
        editor::Delete_selection(module, {{}, {first}});
        Check("Only the wire is deleted", !module.wires.contains(first) && module.components.contains(source));
        editor::Delete_selection(module, {{source}, {}});
        const dCircuit::WireId last = Add_wire(project, module, Output_pin(other_source), Input_pin(gate, 0));
        circuit::Remove_component(module, Add_default(module, ComponentType::NOT, {}));
        Check("Wires of other components stay", module.wires.contains(last));
        Check("The component is deleted with its wires", !module.wires.contains(second) && !module.components.contains(source) && module.components.contains(gate));
    }

    // Names and pins of a new module
    void Test_extraction() {
        Project project;
        Module& module = Add_module(project, "Main");
        project.main_module = module.id;
        const ComponentId named_source = Add_component(module, ComponentType::SWITCH, {0, 0}, dCircuit::InteractionSettings{1}, "Start");
        const ComponentId source = Add_default(module, ComponentType::SWITCH, {0, 10});
        const ComponentId gate = Add_component(module, ComponentType::AND, {20, 0}, dCircuit::GateSettings{1, 3});
        const ComponentId not_gate = Add_default(module, ComponentType::NOT, {30, 0});
        const ComponentId lamp = Add_component(module, ComponentType::LAMP, {50, 0}, dCircuit::InteractionSettings{1}, "Done");
        const ComponentId other_lamp = Add_default(module, ComponentType::LAMP, {50, 10});
        Add_wire(project, module, Output_pin(named_source), Input_pin(gate, 0));
        Add_wire(project, module, Output_pin(named_source), Input_pin(gate, 1)); // The same signal needs only one pin
        const dCircuit::WireId labeled = Add_wire(project, module, Output_pin(source), Input_pin(gate, 2));
        module.wires.at(labeled).label = "Enable";
        const dCircuit::WireId inside = Add_wire(project, module, Output_pin(gate), Input_pin(not_gate));
        Add_wire(project, module, Output_pin(not_gate), Input_pin(lamp));
        Add_wire(project, module, Output_pin(not_gate), Input_pin(other_lamp));

        std::unordered_set<ComponentId> all;
        for (const auto& [id, component] : module.components) {
            all.insert(id);
        }
        const Module before = module;
        const editor::ExtractedModule extracted = editor::Extract_module(project, module, all);
        Check("The first step changes nothing", module == before);
        Check_text("Error", extracted.error, "");
        Check("Switches and lamps stay outside", extracted.components == std::unordered_set<ComponentId>{gate, not_gate});
        Check("The wire between them moves with them", extracted.content.wires.contains(inside));
        Check("2 inputs and 1 output", extracted.inputs.size() == 2 && extracted.outputs.size() == 1 && extracted.outputs[0].wires.size() == 2);
        std::set<std::string> names;
        for (const auto& [id, component] : extracted.content.components) {
            names.insert(component.label);
        }
        Check("The pins have useful names", names.contains("Start") && names.contains("Enable") && (names.contains("Done") || names.contains("Out 1")));

        // Where everything is
        const dEditor::Geometry content = editor::Build_geometry(project, extracted.content);
        const auto find_shape = [&content](ComponentId id) {
            return *std::find_if(content.components.begin(), content.components.end(), [id](const auto& shape) { return shape.id == id; });
        };
        const dEditor::ComponentShape first_input = find_shape(extracted.inputs[0].port);
        const dEditor::ComponentShape second_input = find_shape(extracted.inputs[1].port);
        const dEditor::ComponentShape output = find_shape(extracted.outputs[0].port);
        Check("The inputs are on the left, below each other", first_input.max.x < 20 && second_input.max.x < 20 && first_input.max.y < second_input.min.y);
        Check("The output is on the right", output.min.x > 34);
        Check("The first input is next to its gate", first_input.min.y == circuit::Find_pin(project, extracted.content, Input_pin(gate, 0))->pos.y - 1);

        Module changed = module;
        const dCircuit::ModuleId part = 777;
        project.modules[part] = extracted.content;
        project.modules.at(part).id = part;
        const ComponentId obstacle = Add_component(changed, ComponentType::GROUP, {500, 500}, dCircuit::GroupSettings{10, 10, dCircuit::CableColor::NONE});
        const ComponentId instance = editor::Insert_extracted_module(project, changed, extracted, part);
        const GridPos pos = changed.components.at(instance).pos;
        const GridPos size = circuit::Get_size(project, changed.components.at(instance));
        Check("The module is in the middle of the old gates", std::abs(pos.x + size.x / 2 - 27) <= 1 && std::abs(pos.y + size.y / 2 - 2) <= 1);
        Check("The gates are gone, and the rest is still there", !changed.components.contains(gate) && changed.components.size() == 6 && changed.components.contains(obstacle));
        Check("All wires are right", changed.wires.size() == 4 && std::none_of(changed.wires.begin(), changed.wires.end(), [&](const auto& entry) {
            return !circuit::Check_wire(project, changed, entry.second.from, entry.second.to).empty();
        }));

        // If something is in the way, it is placed next to it
        Module full = module;
        const ComponentId wall = Add_default(full, ComponentType::AND, {25, 0});
        const GridPos wall_pos = full.components.at(wall).pos;
        const ComponentId moved = editor::Insert_extracted_module(project, full, extracted, part);
        const GridPos new_pos = full.components.at(moved).pos;
        Check("It is not on top of the other gate", new_pos.x > wall_pos.x + 4 || new_pos.x + size.x < wall_pos.x || new_pos.y > wall_pos.y + 4 || new_pos.y + size.y < wall_pos.y);
        Check("But it is near", std::abs(new_pos.x - pos.x) < 15 && std::abs(new_pos.y - pos.y) < 15);

        Check("Nothing is selected", editor::Extract_module(project, module, {}).error.contains("Select the gates"));
        Check("Only a lamp is selected", editor::Extract_module(project, module, {lamp}).error.contains("Select the gates"));
        module.wires.at(inside).to = Input_pin(not_gate, 5);
        Check("A broken wire", editor::Extract_module(project, module, {gate}).error.contains("wire of the selection is broken"));
        std::get<dCircuit::GateSettings>(module.components.at(gate).settings).bit_width = 0;
        Check("Invalid settings", editor::Extract_module(project, module, {gate}).error.contains("invalid settings"));

        for (int i = 0; i < static_cast<int>(ComponentType::COUNT); i++) {
            const ComponentType type = static_cast<ComponentType>(i);
            const bool stays = type == ComponentType::SWITCH || type == ComponentType::BUTTON || type == ComponentType::KEYPAD || type == ComponentType::LAMP
                || type == ComponentType::NUMBER_DISPLAY || type == ComponentType::SCREEN || dCircuit::Is_module_pin(type);
            Check("What can be moved: " + std::string(dCircuit::component_type_names[static_cast<std::size_t>(i)]), editor::Can_extract(type) == !stays);
        }
    }
}


std::vector<Test> Get_geometry_tests() {
    return {
        {"Finding things on the canvas", Test_finding},
        {"Edges and content of groups", Test_group_edges},
        {"Moving and rotating everything", Test_moving_everything},
        {"Editor: comments are never rotated", Test_rotated_comments},
        {"Binary Constants are wider", Test_binary_constant_size},
        {"Copying and inserting", Test_fragments},
        {"What can be placed where", Test_fragment_rules},
        {"Cleaning wires", Test_cleaning_wires},
        {"Moving a piece of a wire", Test_moving_lines},
        {"Finding a free way", Test_routing},
        {"Cables and their parts", Test_cable_parts},
        {"Extracting a module", Test_extraction}
    };
}
