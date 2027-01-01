#include "test_tools.hpp"

#include <algorithm>
#include <chrono>
#include <thread>

#include "../circuit/editing.hpp"
#include "../circuit/hints.hpp"
#include "../circuit/keypad.hpp"
#include "../circuit/module_json.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../simulation/circuit_builder.hpp"
#include "../simulation/compiler.hpp"
#include "../simulation/event_simulator.hpp"
#include "../simulation/node_order.hpp"
#include "../simulation/simulation.hpp"

// Tests for the keypad: its keys and codes, its rules, and what it does in the simulation

using circuit::Add_component;
using circuit::Add_module;
using circuit::Add_wire;
using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::KeyCodes;
using dCircuit::KeypadSettings;
using sim::Signal;

namespace {

    KeypadSettings Make_keypad(const std::string& keys, KeyCodes codes, const std::vector<std::uint64_t>& values = {}) {
        KeypadSettings settings;
        settings.keys = keys;
        settings.codes = codes;
        settings.values = values;
        return settings;
    }

    std::string Check_keypad(const KeypadSettings& settings) {
        dCircuit::Component component;
        component.type = ComponentType::KEYPAD;
        component.settings = settings;
        return circuit::Check_settings(component);
    }



    void Test_keys() {
        using Rows = std::vector<std::vector<std::string>>;
        Check("Rows and keys", circuit::Get_key_rows("7 8 9\n4 5 6") == Rows{{"7", "8", "9"}, {"4", "5", "6"}});
        Check("Many spaces, tabs and empty lines", circuit::Get_key_rows("  a   b\t c \n\n   \nd\n") == Rows{{"a", "b", "c"}, {"d"}});
        Check("Nothing", circuit::Get_key_rows("").empty() && circuit::Get_key_rows(" \n \n").empty());
        const std::vector<std::string> some_keys{"A", "a", "Enter", "$", "Start"};
        Check("Find a key: the same label", circuit::Find_key(some_keys, "a") == 1 && circuit::Find_key(some_keys, "A") == 0 && circuit::Find_key(some_keys, "$") == 3);
        Check("Find a key: other case", circuit::Find_key({"Q", "enter"}, "q") == 0 && circuit::Find_key({"Q", "enter"}, "Enter") == 1);
        Check("Find a key: umlauts in both cases", circuit::Find_key({"Ä", "ö"}, "ä") == 0 && circuit::Find_key({"Ä", "ö"}, "Ö") == 1);
        Check("Find a key: not there", !circuit::Find_key(some_keys, "B") && !circuit::Find_key(some_keys, "") && !circuit::Find_key({}, "A"));
        Check("All labels in one list", circuit::Get_key_labels(Make_keypad("1 2\n3", KeyCodes::POSITION)) == std::vector<std::string>{"1", "2", "3"});

        Check("A letter", circuit::Get_ascii_code("A") == 65 && circuit::Get_ascii_code("7") == 55 && circuit::Get_ascii_code("~") == 126);
        Check("Names of keys", circuit::Get_ascii_code("Enter") == 13 && circuit::Get_ascii_code("SPACE") == 32 && circuit::Get_ascii_code("back") == 8
              && circuit::Get_ascii_code("Tab") == 9 && circuit::Get_ascii_code("Esc") == 27 && circuit::Get_ascii_code("Del") == 127);
        Check("Keys that ASCII does not have", circuit::Get_ascii_code("Left") == 128 && circuit::Get_ascii_code("up") == 129
              && circuit::Get_ascii_code("Right") == 130 && circuit::Get_ascii_code("DOWN") == 131 && circuit::Get_ascii_code("Shift") == 132);
        Check("Comma and dollar", circuit::Get_ascii_code(",") == 44 && circuit::Get_ascii_code("$") == 36);
        Check("No ASCII code", !circuit::Get_ascii_code("Start") && !circuit::Get_ascii_code("") && !circuit::Get_ascii_code("\xC3\xA4"));

        using Codes = std::vector<std::optional<std::uint64_t>>;
        Check("Codes by position", circuit::Get_key_codes(Make_keypad("x y\nz", KeyCodes::POSITION)) == Codes{0, 1, 2});
        Check("ASCII codes", circuit::Get_key_codes(Make_keypad("A Start", KeyCodes::ASCII)) == Codes{65, std::nullopt});
        Check("Own codes", circuit::Get_key_codes(Make_keypad("A B", KeyCodes::OWN, {7, 1000})) == Codes{7, 1000});
        Check("Own codes without a value", circuit::Get_key_codes(Make_keypad("A B", KeyCodes::OWN, {7})) == Codes{7, std::nullopt});

        Check_equal("16 keys need 4 bits", static_cast<std::uint64_t>(circuit::Get_code_bits(Make_keypad("0 1 2 3\n4 5 6 7\n8 9 A B\nC D E F", KeyCodes::POSITION))), 4);
        Check_equal("17 keys need 5 bits", static_cast<std::uint64_t>(circuit::Get_code_bits(Make_keypad("0 1 2 3 4 5 6 7 8 9 A B C D E F G", KeyCodes::POSITION))), 5);
        Check_equal("One key needs 1 bit", static_cast<std::uint64_t>(circuit::Get_code_bits(Make_keypad("Go", KeyCodes::POSITION))), 1);
        Check_equal("ASCII has at least 7 bits", static_cast<std::uint64_t>(circuit::Get_code_bits(Make_keypad("0 1", KeyCodes::ASCII))), 7);
        Check_equal("ASCII with an arrow has 8 bits", static_cast<std::uint64_t>(circuit::Get_code_bits(Make_keypad("0 Up", KeyCodes::ASCII))), 8);
        Check_equal("Own codes: the biggest one counts", static_cast<std::uint64_t>(circuit::Get_code_bits(Make_keypad("a b", KeyCodes::OWN, {3, 256}))), 9);

        KeypadSettings keypad = Make_keypad("A B C", KeyCodes::ASCII);
        circuit::Change_key_codes(keypad, KeyCodes::OWN);
        Check("Own values start with the old codes", keypad.codes == KeyCodes::OWN && keypad.values == std::vector<std::uint64_t>{65, 66, 67});
        keypad.keys = "A B C D E";
        circuit::Fit_key_values(keypad);
        Check("New keys get their position", keypad.values == std::vector<std::uint64_t>{65, 66, 67, 3, 4});
        keypad.keys = "A";
        circuit::Fit_key_values(keypad);
        Check("Removed keys lose their value", keypad.values == std::vector<std::uint64_t>{65});
        circuit::Change_key_codes(keypad, KeyCodes::POSITION);
        Check("Only own codes have values", keypad.codes == KeyCodes::POSITION && keypad.values.empty());

        for (const circuit::KeypadPreset& preset : circuit::KEYPAD_PRESETS) {
            Check(std::string("The preset is valid: ") + preset.name, Check_keypad(Make_keypad(preset.keys, preset.codes)).empty());
        }
        Check("The hex keypad sends its numbers", circuit::Get_key_codes(Make_keypad(circuit::KEYPAD_PRESETS[1].keys, circuit::KEYPAD_PRESETS[1].codes))[11] == 11);

        // The keyboard: every key once, and the arrows like on a real keyboard
        const KeypadSettings keyboard = Make_keypad(circuit::KEYPAD_PRESETS[2].keys, circuit::KEYPAD_PRESETS[2].codes);
        const std::vector<std::string> labels = circuit::Get_key_labels(keyboard);
        for (const std::string key : {"Shift", ",", "Tab", "$", "Up", "Down", "Left", "Right", "Enter", "Space", "Back", "Q", "0"}) {
            Check("The keyboard has the key " + key, std::count(labels.begin(), labels.end(), key) == 1);
        }
        Check_equal("The keyboard has 8 bits", static_cast<std::uint64_t>(circuit::Get_code_bits(keyboard)), 8);
        const auto area_of = [&](const std::string& key) { return circuit::Get_key_areas(keyboard)[static_cast<std::size_t>(std::find(labels.begin(), labels.end(), key) - labels.begin())]; };
        Check("Up is above Down", area_of("Up").x == area_of("Down").x && area_of("Up").y < area_of("Down").y);
        Check("Left and Right are next to Down", area_of("Left").x < area_of("Down").x && area_of("Right").x > area_of("Down").x
              && area_of("Left").y == area_of("Down").y && area_of("Right").y == area_of("Down").y);
        Check("The columns are in line", area_of("1").x == area_of("A").x && area_of("Tab").x == area_of("Shift").x);
    }

    void Test_layout() {
        KeypadSettings keypad = Make_keypad("1 2 3\n4", KeyCodes::POSITION);
        keypad.key_size = 2;
        Check("The size: space for the pin names left and right", circuit::Get_keypad_size(keypad) == dCircuit::GridPos{2 * circuit::KEYPAD_PIN_SPACE + 6, 6});
        const std::vector<circuit::KeyArea> keys = circuit::Get_key_areas(keypad);
        Check_equal("One area per key", keys.size(), 4);
        Check("The first row", keys[0].x == 3.0f && keys[0].y == 1.0f && keys[2].x == 7.0f && keys[2].size == 2.0f);
        Check("A short row is in the middle", keys[3].x == 5.0f && keys[3].y == 3.0f);

        keypad.keys = "A";
        Check("A small keypad still has space for the pins", circuit::Get_keypad_size(keypad).y >= 3);
        keypad.key_size = 1'000'000;
        Check("A wrong size does not make it huge", circuit::Get_keypad_size(keypad).x <= 2 * circuit::KEYPAD_PIN_SPACE + dCircuit::MAX_KEY_SIZE);

        dCircuit::Project project;
        dCircuit::Component component;
        component.id = 1;
        component.type = ComponentType::KEYPAD;
        component.settings = KeypadSettings{};
        const std::vector<dCircuit::PinInfo> pins = circuit::Get_pins(project, component);
        Check_equal("Three pins", pins.size(), 3);
        Check("read, code and valid", pins[0].name == "read" && pins[0].bit_width == 1 && pins[1].name == "code" && pins[1].bit_width == 4
              && pins[2].name == "valid" && pins[2].bit_width == 1);
    }

    void Test_rules() {
        Check("No keys", Check_keypad(Make_keypad(" \n ", KeyCodes::POSITION)).contains("at least one key"));
        std::string many_keys;
        for (int i = 0; i <= dCircuit::MAX_KEYS; i++) {
            many_keys += "k ";
        }
        Check("Too many keys", Check_keypad(Make_keypad(many_keys, KeyCodes::POSITION)).contains("number of keys"));
        KeypadSettings small = Make_keypad("A", KeyCodes::POSITION);
        small.key_size = dCircuit::MIN_KEY_SIZE - 1;
        Check("The key size", Check_keypad(small).contains("key size"));
        Check("A key without an ASCII code", Check_keypad(Make_keypad("A Start", KeyCodes::ASCII)).contains("\"Start\" has no ASCII code"));
        Check("A value is missing", Check_keypad(Make_keypad("A B", KeyCodes::OWN, {1})).contains("Every key needs"));
        Check("A value is too big", Check_keypad(Make_keypad("A B", KeyCodes::OWN, {1, ~std::uint64_t{0}})).contains("\"B\" is too big"));
        Check("The biggest value is fine", Check_keypad(Make_keypad("A", KeyCodes::OWN, {(std::uint64_t{1} << 63) - 1})).empty());

        // Two keys with the same code still work, so it is only a warning
        dCircuit::Project project;
        dCircuit::Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        const ComponentId keypad = Add_component(main, ComponentType::KEYPAD, {}, Make_keypad("A B C", KeyCodes::OWN, {1, 2, 1}));
        const std::vector<dCircuit::Problem> hints = circuit::Find_hints(project, main);
        const auto found = std::find_if(hints.begin(), hints.end(), [](const dCircuit::Problem& hint) { return hint.message.contains("the same code"); });
        Check("Same codes are a warning", found != hints.end() && found->level == dCircuit::ProblemLevel::WARNING && found->component == keypad);
        Check("It names the keys", found->message.contains("\"A\" and \"C\""));
    }

    void Test_saving() {
        dCircuit::Module module;
        module.id = 1;
        module.name = "Main";
        const ComponentId own = Add_component(module, ComponentType::KEYPAD, {3, 4}, Make_keypad("x y\nz", KeyCodes::OWN, {5, 6, 0xFFFF'FFFF'FFFF}), "Input");
        KeypadSettings ascii = Make_keypad(circuit::KEYPAD_PRESETS[2].keys, KeyCodes::ASCII);
        ascii.key_size = 3;
        ascii.use_keyboard = true;
        const ComponentId keyboard = Add_component(module, ComponentType::KEYPAD, {}, ascii);
        const dCircuit::Module loaded = circuit::Text_to_module(circuit::Module_to_text(module));
        Check("Own values are saved", loaded.components.at(own).settings == module.components.at(own).settings && loaded.components.at(own).label == "Input");
        Check("ASCII and the key size", loaded.components.at(keyboard).settings == module.components.at(keyboard).settings);
        Check("Only own codes save their values", !circuit::Module_to_text(module).contains("\"values\": []"));

        // The first files with keypads did not have "use_keyboard"
        std::string old_text = circuit::Module_to_text(module);
        const std::size_t found = old_text.find("\"use_keyboard\":true");
        Check("The keyboard is saved", found != std::string::npos);
        old_text.replace(found, std::string("\"use_keyboard\"").size(), "\"unknown\"");
        const dCircuit::Module old = circuit::Text_to_module(old_text);
        Check("Without it: no keyboard", !std::get<KeypadSettings>(old.components.at(keyboard).settings).use_keyboard);
    }



    // The simulator alone: a key is on the outputs for exactly one tick
    void Test_simulator() {
        sim::CircuitBuilder builder;
        const Signal read = builder.Add_source(1);
        const Signal keypad = builder.Add_keypad(4, {read});
        const Signal valid_later = builder.Add_gate(dSim::NodeKind::OR, false, 1, {sim::Split(keypad, 4)}); // Somebody reads "valid"
        sim::EventSimulator simulator;
        simulator.Load(builder.Build());
        const dSim::NodeIndex node = keypad.parts[0].node;
        const auto output = [&] { return keypad.Read(simulator.Get_values().data()); };
        const auto tick = [&] {
            simulator.Run_ticks(1);
            return output();
        };
        const std::uint64_t valid = 1 << 4;

        Check_equal("Nothing at the start", output(), 0);
        simulator.Press_key(node, 5);
        Check_equal("Without read, nothing comes out", tick(), 0);
        Check_equal("Still nothing", tick(), 0);
        simulator.Set_source(read.parts[0].node, 1);
        Check_equal("Read: the key with valid", tick(), 5 | valid);
        Check_equal("The gate sees it one tick later", valid_later.Read(simulator.Get_values().data()), 0);
        Check_equal("Only for one tick", tick(), 0);
        Check_equal("The gate saw it for one tick", valid_later.Read(simulator.Get_values().data()), 1);
        Check_equal("The buffer is empty now", tick(), 0);
        Check("Nothing is left to do", simulator.Is_settled());

        simulator.Press_key(node, 9);
        Check_equal("Read is still 1: the new key comes at once", tick(), 9 | valid);
        Check_equal("And goes again", tick(), 0);

        simulator.Set_source(read.parts[0].node, 0);
        simulator.Press_key(node, 3);
        simulator.Press_key(node, 7);
        tick();
        simulator.Set_source(read.parts[0].node, 1);
        Check_equal("A newer key replaces the older one", tick(), 7 | valid);
        Check_equal("And the older one is gone too", tick(), 0);

        simulator.Press_key(node, 0);
        Check_equal("Key 0 is valid too", tick(), valid);
        simulator.Press_key(node, 0x1F);
        Check_equal("Only the bits of the code", tick(), 0xF | valid);
        Check("Only a keypad has keys", !Get_error([&] { simulator.Press_key(read.parts[0].node, 1); }).empty());

        // After the new order of the nodes, it still reads itself
        dSim::CompiledCircuit circuit = builder.Build();
        const std::vector<dSim::NodeIndex> new_numbers = sim::Improve_node_order(circuit);
        sim::EventSimulator improved;
        improved.Load(circuit);
        improved.Set_source(new_numbers[read.parts[0].node], 1);
        improved.Run_ticks(1);
        improved.Press_key(new_numbers[node], 2);
        improved.Run_ticks(1);
        Check_equal("With other numbers", improved.Get_values()[new_numbers[node]], 2 | valid);
        improved.Run_ticks(1);
        Check_equal("With other numbers, only one tick", improved.Get_values()[new_numbers[node]], 0);
    }

    // The whole way from the project: the pins "code" and "valid", and keypads inside of a module that is used twice
    void Test_compiler() {
        dCircuit::Project project;
        const dCircuit::ModuleId main_id = Add_module(project, "Main").id;
        dCircuit::Module& inner = Add_module(project, "Inner");
        project.main_module = main_id;
        const ComponentId keypad = Add_component(inner, ComponentType::KEYPAD, {10, 0}, Make_keypad(circuit::KEYPAD_PRESETS[0].keys, KeyCodes::ASCII));
        const ComponentId read_in = Add_component(inner, ComponentType::MODULE_INPUT, {0, 0}, dCircuit::PortSettings{1, 0}, "read");
        const ComponentId code_out = Add_component(inner, ComponentType::MODULE_OUTPUT, {30, 0}, dCircuit::PortSettings{7, 0}, "code");
        const ComponentId valid_out = Add_component(inner, ComponentType::MODULE_OUTPUT, {30, 4}, dCircuit::PortSettings{1, 1}, "valid");
        Add_wire(project, inner, Output_pin(read_in), Input_pin(keypad, 0));
        Add_wire(project, inner, Output_pin(keypad, 0), Input_pin(code_out));
        Add_wire(project, inner, Output_pin(keypad, 1), Input_pin(valid_out));

        dCircuit::Module& main = project.modules.at(main_id);
        const ComponentId read = Add_component(main, ComponentType::SWITCH, {0, 0}, dCircuit::InteractionSettings{1});
        std::vector<ComponentId> instances;
        for (int i = 0; i < 2; i++) {
            instances.push_back(Add_component(main, ComponentType::MODULE, {10, i * 20}, dCircuit::ModuleSettings{inner.id}));
            Add_wire(project, main, Output_pin(read), Input_pin(instances.back(), read_in));
        }

        sim::Compiler compiler;
        Check("It can run", compiler.Compile(project, ""));
        sim::EventSimulator simulator;
        simulator.Load(compiler.Get_circuit());
        const auto read_pin = [&](std::size_t instance, ComponentId output) {
            const dCircuit::PinRef ref = Output_pin(instances[instance], output);
            return compiler.Get_signal(sim::MAIN_INSTANCE, circuit::Find_pin(project, main, ref).value()).Read(simulator.Get_values().data());
        };
        const sim::InstanceIndex first = compiler.Get_child(sim::MAIN_INSTANCE, instances[0]).value();
        simulator.Set_source(compiler.Get_node(sim::MAIN_INSTANCE, read).value(), 1);
        simulator.Run_ticks(1);
        simulator.Press_key(compiler.Get_node(first, keypad).value(), '8');
        simulator.Run_ticks(1);
        Check_equal("The code of the first keypad", read_pin(0, code_out), '8');
        Check_equal("Valid of the first keypad", read_pin(0, valid_out), 1);
        Check_equal("The second keypad has its own buffer", read_pin(1, code_out) | read_pin(1, valid_out), 0);
        simulator.Run_ticks(1);
        Check_equal("Gone after one tick", read_pin(0, code_out) | read_pin(0, valid_out), 0);
        Check_equal("A keypad is not a gate", sim::Count_gates(compiler.Get_circuit()), 0);
    }

    void Wait_until(const std::string& what, sim::Simulation& simulation, const std::function<bool()>& is_done) {
        const auto start = std::chrono::steady_clock::now();
        while (!is_done()) {
            simulation.Update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (std::chrono::steady_clock::now() - start > std::chrono::seconds(10)) {
                throw std::runtime_error("Waited too long for: " + what);
            }
        }
    }

    // Like a click in the window: through the simulation thread
    void Test_simulation() {
        dCircuit::Project project;
        dCircuit::Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        const ComponentId keypad = Add_component(main, ComponentType::KEYPAD, {10, 0}, Make_keypad("a b c d", KeyCodes::POSITION));
        const ComponentId read = Add_component(main, ComponentType::SWITCH, {0, 0}, dCircuit::InteractionSettings{1});
        const ComponentId lamp = Add_component(main, ComponentType::LAMP, {30, 0}, dCircuit::InteractionSettings{2});
        Add_wire(project, main, Output_pin(read), Input_pin(keypad, 0));
        Add_wire(project, main, Output_pin(keypad, 0), Input_pin(lamp));

        sim::Simulation simulation;
        simulation.Start(project, "");
        Wait_until("the start", simulation, [&] { return simulation.Is_active(); });
        const auto node = simulation.Get_keypad_node(sim::MAIN_INSTANCE, main.components.at(keypad));
        Check("The keypad has a node", node.has_value() && !simulation.Get_keypad_node(sim::MAIN_INSTANCE, main.components.at(read)));
        const Signal code = simulation.Get_signal(sim::MAIN_INSTANCE, circuit::Find_pin(project, main, Output_pin(keypad, 0)).value());
        const auto step = [&] {
            const std::uint64_t tick = simulation.Get_tick();
            simulation.Step(1);
            Wait_until("the step", simulation, [&] { return simulation.Get_tick() == tick + 1; });
        };

        simulation.Set_source(*simulation.Get_source(sim::MAIN_INSTANCE, main.components.at(read)), 1);
        step();
        simulation.Press_key(*node, 3);
        step();
        Check_equal("The key", simulation.Read(code), 3);
        step();
        Check_equal("Only for one tick", simulation.Read(code), 0);
        simulation.Stop();
    }

    // Which keypads the real keyboard presses: in every instance, but only with "use the keyboard"
    void Test_keyboard() {
        dCircuit::Project project;
        dCircuit::Module& main = Add_module(project, "Main");
        project.main_module = main.id;
        dCircuit::Module& inner = Add_module(project, "Inner");
        KeypadSettings keyboard = Make_keypad("A B Up", KeyCodes::ASCII);
        keyboard.use_keyboard = true;
        const ComponentId inner_keypad = Add_component(inner, ComponentType::KEYPAD, {10, 0}, keyboard);
        Add_component(main, ComponentType::KEYPAD, {0, 30}, Make_keypad("1 2", KeyCodes::POSITION)); // Without the keyboard
        std::vector<ComponentId> modules;
        for (int i = 0; i < 2; i++) {
            modules.push_back(Add_component(main, ComponentType::MODULE, {10, i * 20}, dCircuit::ModuleSettings{inner.id}));
        }

        sim::Simulation simulation;
        Check("Nothing while it is stopped", simulation.Find_keyboard_keypads(project).empty());
        simulation.Start(project, "");
        Wait_until("the start", simulation, [&] { return simulation.Is_active(); });
        const std::vector<sim::KeyboardKeypad> found = simulation.Find_keyboard_keypads(project);
        Check_equal("Both instances, not the one without the keyboard", found.size(), 2);
        std::vector<sim::InstanceIndex> expected;
        for (const ComponentId module : modules) {
            expected.push_back(simulation.Get_child(sim::MAIN_INSTANCE, module).value());
        }
        for (const sim::KeyboardKeypad& keypad : found) {
            Check("In one of the instances", std::ranges::contains(expected, keypad.instance) && keypad.component == inner_keypad);
            Check("With its node", keypad.node == simulation.Get_keypad_node(keypad.instance, inner.components.at(inner_keypad)));
            Check("With its keys and codes", keypad.labels == std::vector<std::string>{"A", "B", "Up"}
                  && keypad.codes == std::vector<std::optional<std::uint64_t>>{65, 66, 129});
        }
        Check("Two different keypads", found.size() == 2 && found[0].node != found[1].node);
        simulation.Stop();
    }
}


std::vector<Test> Get_keypad_tests() {
    return {
        {"Keypad: keys and codes", Test_keys},
        {"Keypad: where the keys are", Test_layout},
        {"Keypad: rules and warnings", Test_rules},
        {"Keypad: saving", Test_saving},
        {"Keypad: in the simulator", Test_simulator},
        {"Keypad: compiled from a project", Test_compiler},
        {"Keypad: with the simulation thread", Test_simulation},
        {"Keypad: which ones use the keyboard", Test_keyboard}
    };
}
