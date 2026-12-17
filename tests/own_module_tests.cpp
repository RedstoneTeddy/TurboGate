#include "mouse_tools.hpp"

#include <filesystem>
#include <map>
#include <random>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/project_file.hpp"
#include "../circuit/instances.hpp"
#include "../editor/actions.hpp"
#include "../editor/document.hpp"
#include "../editor/search.hpp"
#include "../simulation/compiler.hpp"
#include "../simulation/event_simulator.hpp"

// Tests for the modules the user makes: a 16-bit ALU, deleting modules, sorting their pins

using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::Module;
using dEditor::Point;
using editor::Document;
using editor::ModuleEditor;

namespace {
    ComponentId Find_port(const Module& module, const std::string& name) {
        for (const auto& [id, component] : module.components) {
            if (component.label == name && dCircuit::Is_module_pin(component.type)) {
                return id;
            }
        }
        throw std::runtime_error("There is no pin with the name " + name);
    }

    dCircuit::ModuleId Find_module(const Document& document, const std::string& name) {
        for (const auto& [id, module] : document.Get_project().modules) {
            if (module.name == name) {
                return id;
            }
        }
        throw std::runtime_error("There is no module with the name " + name);
    }

    // Puts a whole circuit into the empty main module
    void Place_circuit(Document& document, ModuleEditor& editor, const Module& circuit) {
        dEditor::Selection all;
        for (const auto& [id, component] : circuit.components) {
            all.components.insert(id);
        }
        editor.Select_all();
        editor.Delete_selected();
        editor.Start_floating(editor::Copy_selection(circuit, all));
        Click(editor, {0, 0});
        document.Update();
        Check_equal("Placed components", editor.Get_module().components.size(), circuit.components.size());
        Check_equal("Placed wires", editor.Get_module().wires.size(), circuit.wires.size());
    }

    // The goal of milestone 6: a 16-bit ALU out of own modules
    void Test_alu() {
        Document document;
        ModuleEditor& editor = document.Get_editor(document.Get_project().main_module);
        const dCircuit::Project& project = document.Get_project();

        // One bit, first built and tested directly in the main module
        Module slice;
        const auto add = [](Module& module, ComponentType type, GridPos pos, const dCircuit::ComponentSettings& settings, const std::string& label = "") {
            return circuit::Add_component(module, type, pos, settings, label);
        };
        const auto gate = [&](ComponentType type, GridPos pos, int input_count = 2) { return add(slice, type, pos, dCircuit::GateSettings{1, input_count}); };
        const auto connect = [&](Module& module, ComponentId from, std::uint32_t from_pin, ComponentId to, std::uint32_t to_pin) {
            circuit::Add_wire(project, module, Output_pin(from, from_pin), Input_pin(to, to_pin));
        };
        const std::vector<std::string> input_names = {"A", "B", "Carry In", "Add", "And", "Or", "Xor"};
        std::map<std::string, ComponentId> inputs;
        for (int i = 0; i < 7; i++) {
            const std::string& name = input_names[static_cast<std::size_t>(i)];
            inputs[name] = add(slice, ComponentType::SWITCH, {0, i * 6}, dCircuit::InteractionSettings{1}, name);
        }
        const ComponentId half_sum = gate(ComponentType::XOR, {20, 0});
        const ComponentId sum = gate(ComponentType::XOR, {30, 2});
        const ComponentId both = gate(ComponentType::AND, {20, 8});
        const ComponentId carry = gate(ComponentType::AND, {30, 10});
        const ComponentId any_carry = gate(ComponentType::OR, {40, 8});
        const ComponentId any = gate(ComponentType::OR, {20, 20});
        const ComponentId result = gate(ComponentType::OR, {60, 22}, 4);
        for (const ComponentId id : {half_sum, both, any}) {
            connect(slice, inputs["A"], 0, id, 0);
            connect(slice, inputs["B"], 0, id, 1);
        }
        connect(slice, half_sum, 0, sum, 0);
        connect(slice, inputs["Carry In"], 0, sum, 1);
        connect(slice, half_sum, 0, carry, 0);
        connect(slice, inputs["Carry In"], 0, carry, 1);
        connect(slice, both, 0, any_carry, 0);
        connect(slice, carry, 0, any_carry, 1);
        const std::vector<std::pair<std::string, ComponentId>> operations = {{"Add", sum}, {"And", both}, {"Or", any}, {"Xor", half_sum}};
        for (std::uint32_t i = 0; i < 4; i++) {
            const ComponentId select = gate(ComponentType::AND, {48, 16 + static_cast<int>(i) * 6});
            connect(slice, operations[i].second, 0, select, 0);
            connect(slice, inputs[operations[i].first], 0, select, 1);
            connect(slice, select, 0, result, i);
        }
        connect(slice, result, 0, add(slice, ComponentType::LAMP, {70, 22}, dCircuit::InteractionSettings{1}, "Result"), 0);
        connect(slice, any_carry, 0, add(slice, ComponentType::LAMP, {70, 8}, dCircuit::InteractionSettings{1}, "Carry Out"), 0);
        Place_circuit(document, editor, slice);

        // Everything is selected, but the switches and lamps stay outside
        editor.Select_all();
        const Module before = editor.Get_module();
        Check("The slice becomes a module", document.Make_module(project.main_module, "Slice").empty());
        document.Update();
        Check_equal("Problems", document.Get_problems().size(), 0);
        const dCircuit::ModuleId slice_id = Find_module(document, "Slice");
        const Module& slice_module = project.modules.at(slice_id);
        Check_equal("Components outside", editor.Get_module().components.size(), 7 + 2 + 1);
        Check_equal("Inputs", circuit::Get_ports(slice_module, dCircuit::PinDirection::INPUT).size(), 7);
        Check_equal("Outputs", circuit::Get_ports(slice_module, dCircuit::PinDirection::OUTPUT).size(), 2);
        Check("The new module is selected", editor.Get_module().components.at(*editor.Get_selection().components.begin()).type == ComponentType::MODULE);
        editor.Undo();
        Check("Undo brings the gates back", editor.Get_module().components == before.components && editor.Get_module().wires == before.wires);
        editor.Redo();

        // 16 of them, between splitters and mergers
        Module alu;
        const ComponentId a = add(alu, ComponentType::SWITCH, {0, 0}, dCircuit::InteractionSettings{16}, "A");
        const ComponentId b = add(alu, ComponentType::SWITCH, {0, 20}, dCircuit::InteractionSettings{16}, "B");
        const ComponentId operation = add(alu, ComponentType::SWITCH, {0, 40}, dCircuit::InteractionSettings{4}, "Operation");
        const dCircuit::CableSettings bits{std::vector<int>(16, 1)};
        const ComponentId a_bits = add(alu, ComponentType::SPLITTER, {12, 0}, bits);
        const ComponentId b_bits = add(alu, ComponentType::SPLITTER, {12, 20}, bits);
        const ComponentId operation_bits = add(alu, ComponentType::SPLITTER, {12, 40}, dCircuit::CableSettings{{1, 1, 1, 1}});
        const ComponentId result_bits = add(alu, ComponentType::MERGER, {60, 0}, bits);
        connect(alu, a, 0, a_bits, 0);
        connect(alu, b, 0, b_bits, 0);
        connect(alu, operation, 0, operation_bits, 0);
        ComponentId last_slice = 0;
        for (std::uint32_t i = 0; i < 16; i++) {
            const ComponentId id = add(alu, ComponentType::MODULE, {30, static_cast<int>(i) * 10}, dCircuit::ModuleSettings{slice_id});
            connect(alu, a_bits, i, id, Find_port(slice_module, "A"));
            connect(alu, b_bits, i, id, Find_port(slice_module, "B"));
            for (std::uint32_t k = 0; k < 4; k++) {
                connect(alu, operation_bits, k, id, Find_port(slice_module, operations[k].first));
            }
            if (last_slice != 0) {
                connect(alu, last_slice, Find_port(slice_module, "Carry Out"), id, Find_port(slice_module, "Carry In"));
            }
            connect(alu, id, Find_port(slice_module, "Result"), result_bits, i);
            last_slice = id;
        }
        connect(alu, result_bits, 0, add(alu, ComponentType::NUMBER_DISPLAY, {70, 0}, dCircuit::InteractionSettings{16}, "Result"), 0);
        connect(alu, last_slice, Find_port(slice_module, "Carry Out"), add(alu, ComponentType::LAMP, {70, 150}, dCircuit::InteractionSettings{1}, "Carry"), 0);
        Place_circuit(document, editor, alu);
        editor.Select_all();
        Check("The ALU becomes a module", document.Make_module(project.main_module, "ALU").empty());
        document.Update();
        const Module& alu_module = project.modules.at(Find_module(document, "ALU"));
        Check("The ALU has wide pins", std::get<dCircuit::PortSettings>(alu_module.components.at(Find_port(alu_module, "Operation")).settings).bit_width == 4);

        // Save it, load it, and calculate
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("logic_gate_simulator_test_" + std::to_string(std::random_device{}()));
        document.Save_as(folder);
        const dCircuit::Project loaded = circuit::Load_project(folder);
        std::filesystem::remove_all(folder);
        Check("Loading gives the same project", loaded == project);
        sim::Compiler compiler;
        Check("It can run", compiler.Compile(loaded, ""));
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        std::map<std::string, dCircuit::Component> parts;
        for (const auto& [id, component] : loaded.modules.at(loaded.main_module).components) {
            parts[component.label] = component;
        }
        const auto set = [&](const std::string& name, std::uint64_t value) { simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, parts.at(name).id).value(), value); };
        const auto read = [&](const std::string& name) {
            return compiler.Get_signal(sim::MAIN_INSTANCE, circuit::Get_pins(loaded, parts.at(name)).at(0)).Read(simulator.Get_values().data());
        };
        std::mt19937 random(1);
        for (std::uint64_t i = 0; i < 400; i++) {
            const std::uint64_t x = random() & 0xFFFF;
            const std::uint64_t y = random() & 0xFFFF;
            set("A", x);
            set("B", y);
            set("Operation", std::uint64_t{1} << (i % 4));
            simulator.Run_ticks(100);
            const std::uint64_t expected[] = {(x + y) & 0xFFFF, x & y, x | y, x ^ y};
            Check_equal("The result", read("Result"), expected[i % 4]);
            Check_equal("The carry", read("Carry"), (x + y) >> 16);
        }
    }

    void Test_delete_module() {
        Document document;
        const dCircuit::ModuleId main = document.Get_project().main_module;
        const dCircuit::ModuleId outer = document.Add_module("Outer");
        const dCircuit::ModuleId inner = document.Add_module("Inner");
        const auto place = [&](dCircuit::ModuleId module_id, dCircuit::ModuleId other_module, Point pos) {
            ModuleEditor& editor = document.Get_editor(module_id);
            editor.Start_floating(editor::Create_fragment(editor.Get_module(), ComponentType::MODULE, dCircuit::ModuleSettings{other_module}));
            Click(editor, pos);
            document.Update();
        };
        Place(document, document.Get_editor(inner), ComponentType::AND, {0, 0});
        place(outer, inner, {0, 0});
        place(main, outer, {0, 0});
        place(main, outer, {20, 0});
        place(main, inner, {40, 0});
        const std::vector<circuit::ModuleUser> users = circuit::Find_users(document.Get_project(), inner);
        Check("Inner is used in both", users.size() == 2 && users[0].module_id == main && users[0].instance_count == 1 && users[1].module_id == outer);

        bool has_failed = false;
        try {
            document.Delete_module(main);
        } catch (const std::invalid_argument&) {
            has_failed = true;
        }
        Check("The main module can not be deleted", has_failed);

        const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("logic_gate_simulator_test_" + std::to_string(std::random_device{}()));
        document.Save_as(folder);
        document.Delete_module(inner);
        document.Update();
        Check("It counts as a change", document.Is_modified());
        Check("Inner is gone", !document.Get_project().modules.contains(inner));
        Check_equal("Instances in main", document.Get_editor(main).Get_module().components.size(), 2);
        document.Delete_module(outer);
        document.Update();
        Check_equal("Instances in main", document.Get_editor(main).Get_module().components.size(), 0);
        document.Save();
        Check_equal("Saved modules", circuit::Load_project(folder).modules.size(), 1);
        std::filesystem::remove_all(folder);

        document.Get_editor(main).Undo(); // The instances of Outer come back. So Outer is needed again.
        document.Update();
        Check("Undo brings Outer back, but Inner was deleted before that", document.Get_project().modules.contains(outer) && !document.Get_project().modules.contains(inner));
        document.Get_editor(main).Undo();
        document.Update();
        Check("Now Inner is back too", document.Get_project().modules.contains(inner) && document.Get_project().modules.at(inner).components.size() == 1);
        for (const dCircuit::Problem& problem : document.Get_problems()) {
            Check("There is no error", problem.level != dCircuit::ProblemLevel::CRITICAL);
        }
    }

    void Test_sort_pins() {
        Document document;
        const dCircuit::ModuleId module_id = document.Add_module("Pins");
        ModuleEditor& editor = document.Get_editor(module_id);
        const ComponentId first = Place(document, editor, ComponentType::MODULE_INPUT, {0, 20});
        const ComponentId second = Place(document, editor, ComponentType::MODULE_INPUT, {0, 10});
        const ComponentId third = Place(document, editor, ComponentType::MODULE_INPUT, {0, 0});
        const auto get_order = [&] {
            std::vector<ComponentId> ids;
            for (const dCircuit::Component* port : circuit::Get_ports(editor.Get_module(), dCircuit::PinDirection::INPUT)) {
                ids.push_back(port->id);
            }
            return ids;
        };
        Check("New pins come last", get_order() == std::vector<ComponentId>{first, second, third});
        editor.Set_port_order({second, third, first});
        Check("The new order", get_order() == std::vector<ComponentId>{second, third, first});
        editor.Sort_ports_by_position(dCircuit::PinDirection::INPUT);
        Check("Like on the canvas", get_order() == std::vector<ComponentId>{third, second, first});
        editor.Undo();
        Check("Undo", get_order() == std::vector<ComponentId>{second, third, first});
    }

    void Test_search() {
        dCircuit::Project project;
        const dCircuit::ModuleId main = circuit::Add_module(project, "Main").id;
        const dCircuit::ModuleId alu = circuit::Add_module(project, "ALU").id;
        project.main_module = main;
        Module& module = project.modules.at(main);
        const ComponentId ram = circuit::Add_component(module, ComponentType::RAM, {0, 0}, circuit::Get_default_settings(ComponentType::RAM), "Stack");
        const ComponentId named = circuit::Add_component(module, ComponentType::SWITCH, {0, 20}, dCircuit::InteractionSettings{1}, "Write to ram");
        const ComponentId first = circuit::Add_component(module, ComponentType::MODULE, {20, 0}, dCircuit::ModuleSettings{alu});
        circuit::Add_component(module, ComponentType::MODULE, {40, 0}, dCircuit::ModuleSettings{alu});
        const ComponentId comment = circuit::Add_component(module, ComponentType::COMMENT, {0, 40}, dCircuit::CommentSettings{}, "Two\nlines \xC3\x84");
        const ComponentId left = circuit::Add_component(module, ComponentType::NUMBER_DISPLAY, {10, 20}, dCircuit::InteractionSettings{1});
        const ComponentId right = circuit::Add_component(module, ComponentType::LAMP, {10, 30}, dCircuit::InteractionSettings{1});
        const dCircuit::WireId wire = circuit::Add_wire(project, module, Output_pin(named), Input_pin(left));
        const dCircuit::WireId other_wire = circuit::Add_wire(project, module, Output_pin(named), Input_pin(right));
        module.wires.at(wire).label = "Enable";
        module.wires.at(other_wire).label = "Enable";

        const auto find = [&](const std::string& text, dCircuit::ModuleId first_module = 0) { return editor::Find_in_project(project, text, first_module); };
        const auto rams = find("RAM");
        Check_equal("Results for RAM", rams.size(), 2);
        Check("Names come before types", rams[0].items.components.contains(named) && rams[1].items.components.contains(ram) && rams[1].name == "Stack");
        const auto displays = find("number disp");
        Check("Types are found without the name", displays.size() == 1 && displays[0].items.components.contains(left) && displays[0].name.empty());

        const auto cables = find("enable");
        Check("All wires of a cable are one result", cables.size() == 1 && cables[0].items.wires == std::unordered_set<dCircuit::WireId>{wire, other_wire} && !cables[0].type);

        const auto modules = find("alu", main);
        Check_equal("Results for alu", modules.size(), 3);
        Check("The instances in the current module come first", modules[0].name == "ALU #1" && modules[0].items.components.contains(first) && modules[1].name == "ALU #2");
        Check("Then the module itself", modules[2].items.Is_empty() && modules[2].module_id == alu);
        Check("If the module is open, it comes first", find("alu", alu)[0].module_id == alu);

        const auto umlauts = find("lines \xC3\xA4");
        Check("Comments and umlauts", umlauts.size() == 1 && umlauts[0].items.components.contains(comment) && umlauts[0].name == "Two lines \xC3\x84");
        Check("Nothing", find("").empty() && find("  ").empty() && find("banana").empty());

        for (int i = 0; i < 600; i++) {
            circuit::Add_component(module, ComponentType::XOR, {i * 10, 100}, circuit::Get_default_settings(ComponentType::XOR));
        }
        Check_equal("Not more than the limit", find("xor").size(), editor::MAX_SEARCH_RESULTS);
    }
}


std::vector<Test> Get_own_module_tests() {
    return {
        {"Searching in the project", Test_search},
        {"16-bit ALU out of own modules", Test_alu},
        {"Deleting modules", Test_delete_module},
        {"Sorting the pins of a module", Test_sort_pins}
    };
}
