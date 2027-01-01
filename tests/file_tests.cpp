#include "test_tools.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

#include "../circuit/editing.hpp"
#include "../circuit/module_folders.hpp"
#include "../circuit/project_file.hpp"
#include "../circuit/validation.hpp"
#include "../editor/document.hpp"
#include "../editor/geometry.hpp"
#include "../simulation/compiler.hpp"
#include "../simulation/event_simulator.hpp"
#include "../simulation/module_tests.hpp"
#include "../test_circuits/counter_project.hpp"
#include "../utilities/file_handler.hpp"

// Tests for the project files. Losing the work of the user is the worst thing that can happen.

using circuit::Add_component;
using circuit::Add_module;
using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::Module;
using dCircuit::Project;

namespace {

    // All files of a folder: name -> content
    std::map<std::string, std::string> Read_folder(const std::filesystem::path& folder) {
        std::map<std::string, std::string> files;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
            if (entry.is_regular_file()) {
                files[util::Path_to_text(entry.path().lexically_relative(folder))] = util::Read_file(entry.path());
            }
        }
        return files;
    }

    // Uses every possible value. The circuit makes no sense, but it has to be the same after loading.
    Project Create_strange_project(std::mt19937_64& random) {
        const auto random_int = [&random](int min, int max) { return min + static_cast<int>(random() % static_cast<std::uint64_t>(max - min + 1)); };
        const auto random_text = [&random]() {
            const std::vector<std::string> pieces = {"a", "Z", " ", "\"", "\\", "/", "\n", "\t", "{", "]", ",", "\xC3\xA4", "\xE6\x97\xA5", "\xF0\x9F\x98\x80", "\x01"};
            std::string text;
            while (random() % 5 != 0) {
                text += pieces[random() % pieces.size()];
            }
            return text;
        };
        const auto random_pos = [&random_int] { return dCircuit::GridPos{random_int(-100000, 100000), random_int(-100000, 100000)}; };
        const auto random_color = [&random] { return static_cast<dCircuit::CableColor>(random() % std::to_underlying(dCircuit::CableColor::COUNT)); };

        Project project;
        project.name = random_text();
        const int module_count = random_int(1, 5);
        for (int m = 0; m < module_count; m++) {
            Module& module = Add_module(project, random_text());
            project.main_module = module.id;
            const int component_count = random_int(0, 30);
            for (int i = 0; i < component_count; i++) {
                const ComponentType type = static_cast<ComponentType>(random() % std::to_underlying(ComponentType::COUNT));
                dCircuit::ComponentSettings settings = circuit::Get_default_settings(type);
                if (auto* gate = std::get_if<dCircuit::GateSettings>(&settings)) {
                    *gate = {random_int(1, 64), random_int(1, 8), random_int(1, 3)};
                } else if (auto* cable = std::get_if<dCircuit::CableSettings>(&settings)) {
                    cable->part_widths.assign(static_cast<std::size_t>(random_int(1, 10)), random_int(1, 6));
                } else if (auto* constant = std::get_if<dCircuit::ConstantSettings>(&settings)) {
                    const bool is_hex = random() % 2 == 0;
                    *constant = {64, random(), is_hex, random() % 2 == 0, !is_hex && random() % 2 == 0};
                } else if (auto* clock = std::get_if<dCircuit::ClockSettings>(&settings)) {
                    clock->half_period = random();
                } else if (auto* memory = std::get_if<dCircuit::MemorySettings>(&settings)) {
                    *memory = {random_int(1, 24), random_int(1, 64), random_text()};
                } else if (auto* interaction = std::get_if<dCircuit::InteractionSettings>(&settings)) {
                    interaction->bit_width = random_int(1, 64);
                    interaction->is_color = random() % 4 == 0; // Saving does not care if it is a lamp
                    interaction->pauses = random() % 4 == 0;
                    interaction->is_hex = random() % 4 == 0;
                } else if (auto* screen = std::get_if<dCircuit::ScreenSettings>(&settings)) {
                    const auto color = static_cast<dCircuit::ScreenColor>(random() % std::to_underlying(dCircuit::ScreenColor::COUNT));
                    *screen = {random_int(1, 10), random_int(1, 10), color, random_int(2, 1000)};
                } else if (auto* keypad = std::get_if<dCircuit::KeypadSettings>(&settings)) {
                    keypad->keys = random_text() + " " + random_text() + "\n" + random_text();
                    keypad->codes = static_cast<dCircuit::KeyCodes>(random() % std::to_underlying(dCircuit::KeyCodes::COUNT));
                    if (keypad->codes == dCircuit::KeyCodes::OWN) { // Only these save their values
                        keypad->values = {random(), random()};
                    }
                    keypad->key_size = random_int(-5, 20);
                    keypad->use_keyboard = random() % 2 == 0;
                } else if (auto* port = std::get_if<dCircuit::PortSettings>(&settings)) {
                    *port = {random_int(1, 64), random_int(-5, 5)};
                } else if (auto* instance = std::get_if<dCircuit::ModuleSettings>(&settings)) {
                    instance->module_id = random();
                } else if (auto* group = std::get_if<dCircuit::GroupSettings>(&settings)) {
                    *group = {random_int(4, 1000), random_int(4, 1000), random_color()};
                }
                const ComponentId id = Add_component(module, type, random_pos(), settings, random_text());
                module.components.at(id).rotation = static_cast<dCircuit::Rotation>(random() % 4);
            }
            const int wire_count = random_int(0, 20);
            for (int i = 0; i < wire_count; i++) {
                dCircuit::Wire wire;
                wire.id = module.next_id++;
                wire.from = Output_pin(static_cast<ComponentId>(random()), static_cast<std::uint32_t>(random()));
                wire.to = Input_pin(static_cast<ComponentId>(random()), static_cast<std::uint32_t>(random()));
                for (int k = random_int(0, 5); k > 0; k--) {
                    wire.bend_points.push_back(random_pos());
                }
                wire.label = random_text();
                wire.color = random_color();
                module.wires.emplace(wire.id, wire);
            }
            for (int i = random_int(0, 3); i > 0; i--) {
                dCircuit::ModuleTest test{random_text(), random(), {}};
                for (int k = random_int(0, 4); k > 0; k--) {
                    dCircuit::TestStep step;
                    if (random_int(0, 3) == 0) {
                        step.wait_ticks = std::max<std::uint64_t>(random(), 1);
                    } else {
                        for (int v = random_int(0, 4); v > 0; v--) {
                            step.values[static_cast<ComponentId>(random())] = random();
                        }
                    }
                    test.steps.push_back(step);
                }
                module.tests.push_back(test);
            }
        }
        return project;
    }

    void Test_random_save_and_load() {
        std::mt19937_64 random(1);
        const TemporaryFolder folder; // Always the same one, so old files have to be replaced correctly
        for (int i = 0; i < 100; i++) {
            const Project project = Create_strange_project(random);
            circuit::Save_project(project, folder.path);
            const Project loaded = circuit::Load_project(folder.path);
            Check("Project " + std::to_string(i) + " is the same", loaded == project);
            std::size_t module_files = 0;
            for (const auto& entry : std::filesystem::directory_iterator(folder.path / "modules")) {
                module_files += entry.is_regular_file();
            }
            Check_equal("No old files are left", module_files, project.modules.size());

            const auto files = Read_folder(folder.path);
            circuit::Save_project(loaded, folder.path);
            Check("Saving it again gives exactly the same files", Read_folder(folder.path) == files);
        }
    }

    // One small change should be a small change in git too
    void Test_small_changes() {
        const TemporaryFolder folder;
        Project project = circuits::Create_counter_project().project;
        circuit::Save_project(project, folder.path);
        const auto before = Read_folder(folder.path);
        Module& main = project.modules.at(project.main_module);
        main.components.begin()->second.pos.x += 5;
        circuit::Save_project(project, folder.path);
        const auto after = Read_folder(folder.path);

        Check_equal("Number of files", after.size(), before.size());
        int changed_lines = 0;
        for (const auto& [name, text] : after) {
            std::stringstream new_text(text);
            std::stringstream old_text(before.at(name));
            std::string new_line;
            std::string old_line;
            while (std::getline(new_text, new_line) && std::getline(old_text, old_line)) {
                changed_lines += new_line != old_line;
            }
        }
        Check_equal("Number of changed lines", static_cast<std::uint64_t>(changed_lines), 1);
    }

    // All of these names are problems on Windows or on Linux
    void Test_file_names() {
        const TemporaryFolder folder;
        Project project;
        const std::vector<std::string> names = {"", "CON", "con", "nul", "Aux", "COM1", "lpt9", "ALU", "alu", "Alu", "a/b", "a\\b", "a:b", "a_b", "../evil", ".", "..", " ", "x.json",
                                                "\xC3\xA4", "\xC3\xB6", std::string(300, 'x'), std::string(300, 'x') + "y", "ALU"};
        for (const std::string& name : names) {
            project.main_module = Add_module(project, name).id;
        }
        circuit::Save_project(project, folder.path);
        Check("All modules are there", circuit::Load_project(folder.path) == project);

        std::set<std::string> found;
        for (const auto& [path, text] : Read_folder(folder.path)) {
            std::string lower = path;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            Check("Only once, also on Windows: " + path, found.insert(lower).second);
            Check("Not too long: " + path, path.size() < 120);
            const std::string name = std::filesystem::path(lower).stem().string();
            Check("Windows allows this name: " + path, name != "con" && name != "nul" && name != "aux" && name != "prn" && name != "com1" && name != "lpt9" && !name.empty());
        }
        Check_equal("Number of files", found.size(), names.size() + 1);
        Check("Nothing is outside of the folder", !std::filesystem::exists(folder.path.parent_path() / "evil.json") && !std::filesystem::exists(folder.path / "evil.json"));
    }

    // On Windows, "ALU.json" and "alu.json" are the same file. Cleaning up the old one must not delete the new one.
    void Test_rename_letter_case() {
        const TemporaryFolder folder;
        Project project = circuits::Create_counter_project().project;
        Module& module = Add_module(project, "ALU");
        circuit::Save_project(project, folder.path);
        module.name = "alu";
        circuit::Save_project(project, folder.path);
        Check("Nothing is lost", circuit::Load_project(folder.path) == project);
        Check_equal("Number of files", Read_folder(folder.path).size(), project.modules.size() + 1);
        module.name = "Adder";
        circuit::Save_project(project, folder.path);
        Check("Nothing is lost with a really new name", circuit::Load_project(folder.path) == project);
        Check_equal("The old file is gone", Read_folder(folder.path).size(), project.modules.size() + 1);
    }

    // Folders in the library: changing them, and saving them in project.json
    void Test_module_folders() {
        Project project = circuits::Create_counter_project().project;
        const dCircuit::ModuleId alu = Add_module(project, "ALU").id;
        const dCircuit::ModuleId adder = Add_module(project, "Adder").id;
        const dCircuit::ModuleId ram = Add_module(project, "RAM").id;
        std::vector<dCircuit::ModuleFolder>& folders = project.module_folders;
        folders = {{"Math", {}}, {"Memory", {}}};
        circuit::Move_to_folder(folders, alu, 0);
        circuit::Move_to_folder(folders, adder, 0);
        circuit::Move_to_folder(folders, ram, 0);
        circuit::Move_to_folder(folders, ram, 1);
        Check("RAM moved to the other folder", folders[0].modules == std::vector{alu, adder} && folders[1].modules == std::vector{ram});
        Check("Found in its folder", circuit::Find_folder(folders, ram) == 1 && !circuit::Find_folder(folders, project.main_module));
        Check("Moving down", circuit::Move_in_folder(folders, alu, 1) && folders[0].modules == std::vector{adder, alu});
        Check("Not further than the end", !circuit::Move_in_folder(folders, alu, 1) && !circuit::Move_in_folder(folders, adder, -1));
        Check("A folder moves", circuit::Move_folder(folders, 1, -1) && folders[0].name == "Memory" && !circuit::Move_folder(folders, 1, 1));
        circuit::Move_to_folder(folders, ram, std::nullopt);
        Check("Out of all folders", folders[0].modules.empty() && !circuit::Find_folder(folders, ram));
        circuit::Move_to_folder(folders, ram, 0);

        const TemporaryFolder folder;
        circuit::Save_project(project, folder.path);
        Check("Loading gives the same folders", circuit::Load_project(folder.path) == project);
        Check("They are in project.json", util::Read_file(folder.path / "project.json").contains("\"module_folders\""));

        // A deleted module disappears from its folder, and a module can only be in one folder
        project.modules.erase(alu);
        folders[0].modules.push_back(adder);
        circuit::Save_project(project, folder.path);
        const Project loaded = circuit::Load_project(folder.path);
        Check("Only existing modules, each only once", loaded.module_folders.size() == 2 && loaded.module_folders[0].modules == std::vector{ram, adder}
              && loaded.module_folders[1].modules.empty());

        // Without folders, nothing changes in the file
        project.module_folders.clear();
        circuit::Save_project(project, folder.path);
        Check("No folders, no entry", !util::Read_file(folder.path / "project.json").contains("module_folders"));

        // The document counts it as a change
        editor::Document document;
        document.Set_module_folders({{"Parts", {document.Get_project().main_module}}});
        Check("The project is changed", document.Is_modified() && document.Get_project().module_folders.size() == 1);
    }

    // Easy Mode or Advanced Mode, for each project
    void Test_project_mode() {
        editor::Document document;
        Check("A new project starts in the Easy Mode", !document.Get_project().advanced_mode && !document.Is_modified());
        document.Set_advanced_mode(true);
        Check("Switching is a change", document.Get_project().advanced_mode && document.Is_modified());
        document.New_project(true);
        Check("A new project can start advanced", document.Get_project().advanced_mode && !document.Is_modified());

        const TemporaryFolder folder;
        for (const bool mode : {false, true}) {
            Project project = circuits::Create_counter_project().project;
            project.advanced_mode = mode;
            circuit::Save_project(project, folder.path);
            Check("The mode is saved: " + std::to_string(mode), circuit::Load_project(folder.path).advanced_mode == mode);
        }
        // A project from before the modes had everything, so it stays like that
        std::string text = util::Read_file(folder.path / "project.json");
        const std::size_t start = text.find("    \"advanced_mode\"");
        text.erase(start, text.find('\n', start) + 1 - start);
        Write_file(folder.path / "project.json", text);
        Check("An old project is advanced", !text.contains("advanced_mode") && circuit::Load_project(folder.path).advanced_mode);

        Check("RAM is advanced", dCircuit::Is_advanced_type(ComponentType::RAM) && dCircuit::Is_advanced_type(ComponentType::UNDERGROUND_IN));
        Check("Gates and switches are not", !dCircuit::Is_advanced_type(ComponentType::AND) && !dCircuit::Is_advanced_type(ComponentType::SWITCH)
              && !dCircuit::Is_advanced_type(ComponentType::METER) && !dCircuit::Is_advanced_type(ComponentType::SPLITTER));
    }

    // Every mistake in a file gives a message, and the message contains the name of the file
    void Test_broken_files() {
        const TemporaryFolder folder;
        const std::filesystem::path main_path = folder.path / "modules" / "Main.json";
        const std::string good_project = R"({"format_version": 7, "name": "P", "main_module": "0000000000000001", "module_files": ["Main.json"]})";
        const std::string good_module = R"({"format_version": 7, "id": "0000000000000001", "name": "Main", "next_id": 10, "components": [
            {"id": 1, "type": "SWITCH", "pos": [0, 0], "rotation": "right", "label": "", "bit_width": 1},
            {"id": 2, "type": "NOT", "pos": [10, 0], "rotation": "up", "label": "", "bit_width": 1, "input_count": 1},
            {"id": 3, "type": "GROUP", "pos": [0, 0], "rotation": "right", "label": "G", "width": 20, "height": 10, "color": "blue"}
        ], "wires": [{"id": 4, "from": [1, 0], "to": [2, 0], "bend_points": [[5, 5]], "color": "red"}], "tests": []})";
        std::filesystem::create_directories(folder.path / "modules");
        const auto write = [&](const std::string& project, const std::string& module) {
            Write_file(folder.path / "project.json", project);
            Write_file(main_path, module);
        };
        write(good_project, good_module);
        const Project project = circuit::Load_project(folder.path);
        Check("The good one works", project.modules.at(1).components.size() == 3 && project.modules.at(1).wires.at(4).color == dCircuit::CableColor::RED);

        const auto check = [&](bool in_project, const std::string& old_text, const std::string& new_text, const std::string& error) {
            std::string text = in_project ? good_project : good_module;
            const std::size_t pos = text.find(old_text);
            Check("The test is right: " + old_text, pos != std::string::npos);
            text.replace(pos, old_text.size(), new_text);
            if (in_project) {
                write(text, good_module);
            } else {
                write(good_project, text);
            }
            Check_error(old_text + " -> " + new_text, error, [&] { circuit::Load_project(folder.path); });
            Check_error("The file is in the message", in_project ? "project.json" : "Main.json", [&] { circuit::Load_project(folder.path); });
        };
        check(true, "\"format_version\": 7", "\"format_version\": 99", "newer version");
        check(true, "\"format_version\": 7", "\"format_version\": 0", "Invalid format version");
        check(true, "\"format_version\": 7, ", "", "format_version");
        check(true, "0000000000000001", "0000000000000002", "main module does not exist");
        check(true, "0000000000000001", "1", "Invalid module id");
        check(true, "0000000000000001", "000000000000000G", "Invalid module id");
        check(true, "Main.json", "Main.txt", "Invalid name");
        check(true, "Main.json", "..\\\\Main.json", "Invalid name");
        check(true, "Main.json", "C:Main.json", "Invalid name");
        check(true, "}", "", "parse error");
        check(false, "\"format_version\": 7", "\"format_version\": 99", "newer version");
        check(false, "\"type\": \"NOT\"", "\"type\": \"BANANA\"", "Unknown name: BANANA");
        check(false, "\"up\"", "\"upwards\"", "Unknown name: upwards");
        check(false, "\"blue\"", "\"blau\"", "Unknown name: blau");
        check(false, "\"red\"", "\"rot\"", "Unknown name: rot");
        check(false, "\"id\": 2", "\"id\": 1", "used twice");
        check(false, "\"id\": 4", "\"id\": 3", "used twice"); // Wires and components share their ids
        check(false, "\"id\": 2", "\"id\": 0", "invalid");
        check(false, "\"id\": 2", "\"id\": 10", "invalid"); // The next new component would get the same one
        check(false, "\"bit_width\": 1, ", "", "bit_width");
        check(false, "[10, 0]", "[10]", "");
        check(false, "[10, 0]", "\"here\"", "type");

        Write_file(folder.path / "project.json", R"({"format_version": 7, "name": "P", "main_module": "0000000000000001", "module_files": ["Main.json", "Copy.json"]})");
        Write_file(main_path, good_module);
        Check_error("A module file is missing", "Copy.json", [&] { circuit::Load_project(folder.path); });
        Write_file(folder.path / "modules" / "Copy.json", good_module);
        Check_error("The same module twice", "same id", [&] { circuit::Load_project(folder.path); });

        // Saving still works if the old project file is broken
        Write_file(folder.path / "project.json", "broken");
        circuit::Save_project(project, folder.path);
        Check("It is repaired", circuit::Load_project(folder.path) == project);
    }

    // Random damage: the program can say no, but it must never crash
    void Test_damaged_files() {
        const TemporaryFolder folder;
        const Project project = circuits::Create_counter_project().project;
        circuit::Save_project(project, folder.path);
        const std::filesystem::path path = folder.path / "modules" / "Counter Bit.json";
        const std::string original = util::Read_file(path);

        std::mt19937 random(1);
        int loaded_count = 0;
        for (int i = 0; i < 1500; i++) {
            std::string text = original;
            if (i % 3 == 0) {
                text.resize(random() % text.size()); // For example the disk was full
            } else if (i % 3 == 1) { // The file is still right, but the numbers are not
                for (int k = 0; k < 5; k++) {
                    const std::size_t pos = text.find_first_of("0123456789", random() % text.size());
                    if (pos != std::string::npos) {
                        text[pos] = static_cast<char>('0' + random() % 10);
                    }
                }
            } else {
                const std::string letters = "0123456789{}[],:\" aZ\xFF";
                for (unsigned int k = 0; k <= random() % 3; k++) {
                    text[random() % text.size()] = letters[random() % letters.size()];
                }
            }
            Write_file(path, text);
            Project damaged;
            if (!Get_error([&] { damaged = circuit::Load_project(folder.path); }).empty()) {
                continue;
            }
            loaded_count++;
            for (const auto& [id, module] : damaged.modules) { // Everything the window does with it
                circuit::Find_problems(damaged, module);
                editor::Build_geometry(damaged, module);
            }
            sim::Compiler compiler;
            if (compiler.Compile(damaged, "")) {
                sim::EventSimulator simulator;
                simulator.Load(compiler.Get_circuit());
                simulator.Run_ticks(20);
            }
        }
        Check("Some could still be loaded, and others not: " + std::to_string(loaded_count), loaded_count > 50 && loaded_count < 1400);
    }

    void Test_failed_save() {
        const TemporaryFolder folder;
        const Project project = circuits::Create_counter_project().project;
        Write_file(folder.path / "file", "I am not a folder");
        Check("Saving into a file is an error", !Get_error([&] { circuit::Save_project(project, folder.path / "file"); }).empty());
        Check_text("The file is still the same", util::Read_file(folder.path / "file"), "I am not a folder");

        // The new file can not be written, so the old one has to stay
        circuit::Save_project(project, folder.path / "project");
        const std::filesystem::path path = folder.path / "project" / "modules" / "Counter.json";
        const std::string before = util::Read_file(path);
        std::filesystem::create_directory(folder.path / "project" / "modules" / "Counter.json.new");
        Project changed = project;
        for (auto& [id, module] : changed.modules) {
            module.next_id += 100;
        }
        Check_error("The message has the name of the file", "Counter.json", [&] { circuit::Save_project(changed, folder.path / "project"); });
        Check("The old file is still complete", util::Read_file(path) == before);
    }

    // The example that comes with the program. "make tests" starts in the folder of the project
    void Test_example() {
        const std::filesystem::path examples = "assets/examples";
        Check("The tests were started in the folder of the project", std::filesystem::is_directory(examples));
        int count = 0;
        for (const auto& entry : std::filesystem::directory_iterator(examples)) {
            if (!entry.is_directory()) {
                continue;
            }
            count++;
            const std::string name = util::Path_to_text(entry.path());
            const Project project = circuit::Load_project(entry.path());
            sim::Compiler compiler;
            Check(name + " can run", compiler.Compile(project, entry.path()));
            Check(name + " has no problems", compiler.Get_problems().empty());
            Check(name + " is for beginners, so it uses the Easy Mode", !project.advanced_mode);
            editor::Document document;
            document.Open(entry.path());
            Check(name + " does not even have a tip", document.Get_problems().empty());

            std::vector<dCircuit::ModuleId> modules;
            for (const auto& [id, module] : project.modules) {
                modules.push_back(id);
            }
            const std::atomic<bool> should_stop = false;
            for (const sim::ModuleTestResult& result : sim::Run_module_tests(project, entry.path(), modules, should_stop)) {
                Check(name + " passes its own tests", result.Has_passed());
            }

            const TemporaryFolder folder;
            circuit::Save_project(project, folder.path);
            Check(name + " can be saved in the new format", circuit::Load_project(folder.path) == project);
        }
        Check("There is an example", count > 0);
    }
}


std::vector<Test> Get_file_tests() {
    return {
        {"Random projects: save and load", Test_random_save_and_load},
        {"Small changes in the files", Test_small_changes},
        {"Names of the files", Test_file_names},
        {"Only upper and lower case of a name changes", Test_rename_letter_case},
        {"Broken files", Test_broken_files},
        {"Folders for the modules", Test_module_folders},
        {"Easy Mode and Advanced Mode", Test_project_mode},
        {"Randomly damaged files", Test_damaged_files},
        {"Saving does not work", Test_failed_save},
        {"Example projects", Test_example}
    };
}
