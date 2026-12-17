#include "test_tools.hpp"

#include <algorithm>
#include <set>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/project_file.hpp"
#include "../circuit/validation.hpp"
#include "../editor/actions.hpp"
#include "../editor/document.hpp"
#include "../simulation/compiler.hpp"
#include "../simulation/event_simulator.hpp"
#include "../test_circuits/counter_project.hpp"
#include "../utilities/file_handler.hpp"

// Tests for editor/document: opening and saving, and changes that touch several modules

using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::Module;
using editor::Document;
using editor::ModuleEditor;

namespace {
    const double WIRE_REACH = 0.3;

    ComponentId Place(Document& document, dCircuit::ModuleId module_id, ComponentType type, const dCircuit::ComponentSettings& settings, const dEditor::Point& pos) {
        ModuleEditor& editor = document.Get_editor(module_id);
        editor.Start_floating(editor::Create_fragment(editor.Get_module(), type, settings));
        Check("It can be placed: " + editor.Get_message(), editor.Get_mode() == dEditor::Mode::FLOATING);
        editor.Mouse_move(pos);
        editor.Place_floating(false);
        document.Update();
        return *editor.Get_selection().components.begin();
    }

    // All problems as a text, in the same order
    std::vector<std::string> Get_texts(const Document& document) {
        std::vector<std::string> texts;
        for (const dCircuit::Problem& problem : document.Get_problems()) {
            std::string text = std::to_string(static_cast<int>(problem.level)) + " " + problem.message + " " + std::to_string(problem.module_id) + " "
                + std::to_string(problem.wire) + " " + std::to_string(problem.component);
            for (const ComponentId id : problem.more_components) {
                text += " " + std::to_string(id);
            }
            texts.push_back(text);
        }
        return texts;
    }

    const dCircuit::Problem* Find_problem(const Document& document, dCircuit::ModuleId module_id, const std::string& text) {
        const std::vector<dCircuit::Problem>& problems = document.Get_problems();
        const auto found = std::find_if(problems.begin(), problems.end(), [&](const dCircuit::Problem& problem) { return problem.module_id == module_id && problem.message.contains(text); });
        return found == problems.end() ? nullptr : &*found;
    }

    void Test_unused_modules() {
        using enum dCircuit::ProblemLevel;
        Document document;
        const dCircuit::ModuleId main = document.Get_project().main_module;
        Check("A new project has no tips", document.Get_problems().empty() && document.Get_unused_modules().empty());
        const dCircuit::ModuleId inner = document.Add_module("Inner");
        Check("It is new, so nobody uses it", Find_problem(document, inner, "never used") != nullptr && Find_problem(document, inner, "never used")->level == INFO);
        Check("The library knows it too", document.Get_unused_modules() == std::unordered_set{inner});

        // One tip for the whole module, but real warnings are still there
        Place(document, inner, ComponentType::MODULE_INPUT, dCircuit::PortSettings{1, 0}, {0, 0});
        Place(document, inner, ComponentType::ROM, dCircuit::MemorySettings{4, 8, ""}, {20, 0});
        Check("No tip about the pin", Find_problem(document, inner, "does nothing") == nullptr);
        Check("The warning", Find_problem(document, inner, "no file") != nullptr);

        const dCircuit::ModuleId outer = document.Add_module("Outer");
        Place(document, outer, ComponentType::MODULE, dCircuit::ModuleSettings{inner}, {0, 0});
        Check("Outer is not used either", document.Get_unused_modules() == std::unordered_set{inner, outer});
        Check("The text says it", Find_problem(document, inner, "only used inside of modules that are never used") != nullptr
            && Find_problem(document, outer, "This module is never used") != nullptr);

        Place(document, main, ComponentType::MODULE, dCircuit::ModuleSettings{outer}, {0, 0});
        Check("Now both are used", document.Get_unused_modules().empty() && Find_problem(document, inner, "never used") == nullptr && Find_problem(document, outer, "never used") == nullptr);
        Check("Now the pin is interesting", Find_problem(document, inner, "The module input \"In 1\" does nothing") != nullptr);
        for (std::size_t i = 1; i < document.Get_problems().size(); i++) {
            Check("Errors first, then warnings, then tips", document.Get_problems()[i - 1].level >= document.Get_problems()[i].level);
        }

        // Used, but nothing is inside
        const dCircuit::ModuleId empty = document.Add_module("Empty");
        Place(document, main, ComponentType::MODULE, dCircuit::ModuleSettings{empty}, {30, 0});
        Place(document, main, ComponentType::MODULE, dCircuit::ModuleSettings{empty}, {60, 0});
        Check("It is empty", Find_problem(document, empty, "it is empty") != nullptr && Find_problem(document, empty, "it is empty")->level == WARNING);
        Check_equal("Only one line for 2 instances", static_cast<std::uint64_t>(std::count_if(document.Get_problems().begin(), document.Get_problems().end(), [](const auto& problem) {
            return problem.message.contains("it is empty");
        })), 1);
        Place(document, empty, ComponentType::GROUP, dCircuit::GroupSettings{}, {0, 0});
        Place(document, empty, ComponentType::COMMENT, dCircuit::CommentSettings{}, {0, 60});
        Check("Groups and comments alone do nothing", Find_problem(document, empty, "it is empty") != nullptr);
        Place(document, empty, ComponentType::NOT, dCircuit::GateSettings{1, 1}, {0, 30});
        Check("Now it is not empty", Find_problem(document, empty, "it is empty") == nullptr);
        document.Get_editor(main).Undo();
        document.Get_editor(main).Undo();
        document.Update();
        Check("Undo makes it unused again", document.Get_unused_modules() == std::unordered_set{empty});
        document.Delete_module(empty);
        Check("It is gone", document.Get_unused_modules().empty() && Find_problem(document, empty, "") == nullptr);
    }

    void Test_missing_memory_files() {
        const TemporaryFolder folder;
        Document document;
        const dCircuit::ModuleId main = document.Get_project().main_module;
        document.Save_as(folder.path / "Project");
        const ComponentId rom = Place(document, main, ComponentType::ROM, dCircuit::MemorySettings{2, 8, "data.bin"}, {0, 0});
        const dCircuit::Problem* problem = Find_problem(document, main, "data.bin");
        Check("The file is missing", problem != nullptr && problem->level == dCircuit::ProblemLevel::CRITICAL && problem->component == rom && problem->message.contains("Failed to open"));

        // The start finds the same problem, but it should only be in the list once
        sim::Compiler compiler;
        Check("It can not run", !compiler.Compile(document.Get_project(), document.Get_folder()));
        Check_equal("Both lists together", circuit::Merge_problems(document.Get_problems(), compiler.Get_problems()).size(), document.Get_problems().size());

        const std::uint64_t revision = document.Get_revision();
        document.Check_memory_files();
        Check("Nothing is new", document.Get_revision() == revision);
        Write_file(folder.path / "Project" / "data.bin", "1234");
        document.Check_memory_files();
        Check("The file is there now", document.Get_revision() != revision && Find_problem(document, main, "data.bin") == nullptr);
        Write_file(folder.path / "Project" / "data.bin", "12345");
        document.Check_memory_files();
        Check("5 bytes do not fit", Find_problem(document, main, "too big") != nullptr);
        Check("The start says the same", !compiler.Compile(document.Get_project(), document.Get_folder())
            && circuit::Merge_problems(document.Get_problems(), compiler.Get_problems()).size() == document.Get_problems().size());

        document.Get_editor(main).Undo();
        document.Update();
        Check("Without the ROM, there is no problem", document.Get_problems().empty());
        Place(document, main, ComponentType::ROM, dCircuit::MemorySettings{2, 8, ""}, {0, 0});
        Check("No file is only a warning", Find_problem(document, main, "no file")->level == dCircuit::ProblemLevel::WARNING);
    }

    void Test_saving() {
        const TemporaryFolder folder;
        Document document;
        const dCircuit::ModuleId main = document.Get_project().main_module;
        Check("A new project has no changes", !document.Is_modified() && document.Get_folder().empty());
        Place(document, main, ComponentType::SWITCH, dCircuit::InteractionSettings{1}, {0, 0});
        Check("Now it has", document.Is_modified());
        Check_error("It has no folder", "no folder", [&] { document.Save(); });
        Check_error("This is not a complete path", "complete path", [&] { document.Save_as("somewhere"); });
        Check("Nothing was saved", document.Is_modified() && document.Get_folder().empty());

        document.Save_as(folder.path / "My Project" / ""); // With a slash at the end
        Check("It is saved", !document.Is_modified() && document.Get_folder() == folder.path / "My Project");
        Check_text("The project has the name of its folder", document.Get_project().name, "My Project");
        Check("The file is the same", circuit::Load_project(folder.path / "My Project") == document.Get_project());

        ModuleEditor& editor = document.Get_editor(main);
        editor.Undo();
        Check("Undo is a change too", document.Is_modified());
        document.Save();
        Check("Saved without a question", !document.Is_modified() && circuit::Load_project(folder.path / "My Project").modules.at(main).components.empty());
        document.Save_as(folder.path / "My Project"); // The same folder is allowed

        // Another project is in the way
        Document other;
        other.Save_as(folder.path / "Other");
        const std::string old_name = document.Get_project().name;
        Check_error("There is already a project", "already another project", [&] { document.Save_as(folder.path / "Other"); });
        Check("It still belongs to the old folder", document.Get_folder() == folder.path / "My Project" && document.Get_project().name == old_name);
        Write_file(folder.path / "file", "");
        Check("This is not a folder", !Get_error([&] { document.Save_as(folder.path / "file" / "inside"); }).empty());
        Check("Nothing has changed", document.Get_folder() == folder.path / "My Project" && document.Get_project().name == old_name);

        // A half finished drag is never saved
        const ComponentId gate = Place(document, main, ComponentType::NOT, dCircuit::GateSettings{1, 1}, {0, 0});
        const dCircuit::GridPos pos = editor.Get_module().components.at(gate).pos;
        const dEditor::Point middle = {pos.x + 2.0, pos.y + 2.0};
        editor.Mouse_down(middle, WIRE_REACH, false);
        editor.Mouse_move({middle.x + 10, middle.y});
        Check("It is dragged", document.Is_dragging());
        document.Save();
        Check("Now it is not", !document.Is_dragging());
        Check("It was saved where it was before", circuit::Load_project(folder.path / "My Project").modules.at(main).components.at(gate).pos == pos);
    }

    void Test_opening() {
        const TemporaryFolder folder;
        circuit::Save_project(circuits::Create_counter_project().project, folder.path);
        Document document;
        const dCircuit::ModuleId old_main = document.Get_project().main_module;
        Place(document, old_main, ComponentType::NOT, dCircuit::GateSettings{1, 1}, {0, 0});
        document.clipboard = editor::Create_fragment(document.Get_editor(old_main).Get_module(), ComponentType::AND);
        Check("Not connected", !document.Get_problems().empty());

        Check("This folder does not exist", !Get_error([&] { document.Open(folder.path / "nothing"); }).empty());
        Check("The old project is still open", document.Get_project().main_module == old_main && document.Is_modified() && !document.clipboard.components.empty());

        const std::uint64_t revision = document.Get_revision();
        document.Open(folder.path);
        Check("The new project is open", document.Get_folder() == folder.path && !document.Is_modified() && document.Get_project().modules.size() == 5);
        Check("The window notices it", document.Get_revision() != revision);
        Check("Nothing is left of the old one", document.clipboard.components.empty() && document.Get_problems().empty());

        document.Open(folder.path, true);
        Check("An example has no folder, so it can not be overwritten", document.Get_folder().empty());
        Check_error("Saving it asks for a folder", "no folder", [&] { document.Save(); });
        document.New_project();
        Check("A new project", document.Get_project().modules.size() == 1 && !document.Is_modified());
    }

    // Only files inside of the project folder belong to the project
    void Test_memory_files() {
        const TemporaryFolder folder;
        std::filesystem::create_directories(folder.path / "First" / "memory");
        Write_file(folder.path / "outside.bin", "o");
        Write_file(folder.path / "First" / "memory" / "a.bin", "new");
        Document document;
        const dCircuit::ModuleId main = document.Get_project().main_module;
        for (const std::string& path : {std::string("memory/a.bin"), std::string("../outside.bin"), std::string("missing.bin"), std::string(),
            util::Path_to_text(folder.path / "outside.bin")}) {
            Place(document, main, ComponentType::ROM, dCircuit::MemorySettings{4, 8, path}, {0, 0});
        }
        document.Save_as(folder.path / "First");
        std::filesystem::create_directories(folder.path / "Deep" / "Second" / "memory");
        Write_file(folder.path / "Deep" / "Second" / "memory" / "a.bin", "old");
        document.Save_as(folder.path / "Deep" / "Second");
        Check_text("Existing files are not overwritten", util::Read_file(folder.path / "Deep" / "Second" / "memory" / "a.bin"), "old");
        Check("The other file was not copied", !std::filesystem::exists(folder.path / "Deep" / "outside.bin"));
        document.Save_as(folder.path / "Third");
        Check("It was copied", std::filesystem::exists(folder.path / "Third" / "memory" / "a.bin"));
    }

    void Test_revisions() {
        Document document;
        const dCircuit::ModuleId main = document.Get_project().main_module;
        const dCircuit::ModuleId other = document.Add_module("Other");
        const ComponentId gate = Place(document, main, ComponentType::NOT, dCircuit::GateSettings{1, 1}, {2, 2});
        ModuleEditor& editor = document.Get_editor(main);
        editor.Select({{gate}, {}});
        document.Get_editor(other).Start_floating(editor::Create_fragment(document.Get_editor(other).Get_module(), ComponentType::AND));

        // The rest of the window only has to look at the project at the end of a drag
        std::uint64_t revision = document.Get_revision();
        document.Update();
        Check("Nothing is new", document.Get_revision() == revision);
        const dCircuit::GridPos pos = editor.Get_module().components.at(gate).pos;
        editor.Mouse_down({pos.x + 2.0, pos.y + 2.0}, WIRE_REACH, false);
        for (int i = 1; i < 5; i++) {
            editor.Mouse_move({pos.x + 2.0 + i, pos.y + 2.0});
            document.Update();
            Check("Not while dragging", document.Get_revision() == revision);
        }
        editor.Mouse_up({pos.x + 7.0, pos.y + 2.0}, false);
        document.Update();
        Check("At the end", document.Get_revision() != revision);

        document.Stop_everything();
        Check("Nothing is selected or placed", editor.Get_selection().Is_empty() && document.Get_editor(other).Get_mode() == dEditor::Mode::IDLE);

        // Real errors come first
        const ComponentId lost = Place(document, other, ComponentType::NOT, dCircuit::GateSettings{1, 1}, {0, 0});
        Place(document, main, ComponentType::MODULE, dCircuit::ModuleSettings{other}, {50, 0});
        Check("Only warnings", !document.Get_problems().empty() && document.Get_problems().front().level == dCircuit::ProblemLevel::WARNING);
        const ComponentId ram = Place(document, other, ComponentType::RAM, dCircuit::MemorySettings{99, 8, ""}, {0, 20});
        Check("The error is the first one", document.Get_problems().front().level == dCircuit::ProblemLevel::CRITICAL && document.Get_problems().front().component == ram);
        document.Get_editor(other).Select({{lost, ram}, {}});
        document.Get_editor(other).Delete_selected();
        document.Update();
        Check("It is gone", document.Get_problems().front().module_id == main && document.Get_problems().front().level == dCircuit::ProblemLevel::WARNING);

        Check_error("The main module has to stay", "can not be deleted", [&] { document.Delete_module(main); });
        Check_error("This module does not exist", "can not be deleted", [&] { document.Delete_module(12345); });
        document.Stop_everything();
        Check("Nothing is selected", document.Make_module(main, "New").contains("Select the gates") && document.Get_project().modules.size() == 2);
    }

    // Every module has its own undo, so it can bring back an instance that is not allowed anymore: A -> B -> C -> A
    void Test_circle_of_modules() {
        Document document;
        const dCircuit::ModuleId a = document.Add_module("A");
        const dCircuit::ModuleId b = document.Add_module("B");
        const dCircuit::ModuleId c = document.Add_module("C");
        Place(document, a, ComponentType::MODULE, dCircuit::ModuleSettings{b}, {0, 0});
        document.Get_editor(a).Undo();
        Place(document, b, ComponentType::MODULE, dCircuit::ModuleSettings{c}, {0, 0});
        Place(document, c, ComponentType::MODULE, dCircuit::ModuleSettings{a}, {0, 0});
        const auto has_error = [&document] { return !document.Get_problems().empty() && document.Get_problems().front().level == dCircuit::ProblemLevel::CRITICAL; };
        Check("This is still allowed", !has_error());

        document.Get_editor(a).Redo();
        document.Update();
        const std::vector<dCircuit::Problem>& problems = document.Get_problems();
        Check_equal("All 3 modules have the problem", static_cast<std::uint64_t>(std::count_if(problems.begin(), problems.end(), [](const dCircuit::Problem& problem) {
            return problem.level == dCircuit::ProblemLevel::CRITICAL && problem.message == "A module can not contain itself";
        })), 3);
        document.Get_editor(b).Undo();
        document.Update();
        Check("One undo repairs all of them", !has_error());
    }

    // Like a user who clicks on everything in all modules. The project always has to stay consistent.
    void Test_random_document() {
        for (unsigned int seed = 0; seed < 60; seed++) {
            std::mt19937 random(seed);
            const TemporaryFolder folder;
            circuit::Save_project(circuits::Create_counter_project().project, folder.path);
            Document document;
            document.Open(folder.path);
            bool should_be_modified = false;
            for (int step = 0; step < 80; step++) {
                std::vector<dCircuit::ModuleId> modules;
                for (const auto& [id, module] : document.Get_project().modules) {
                    modules.push_back(id);
                }
                std::sort(modules.begin(), modules.end(), [&](const auto left, const auto right) {
                    return document.Get_project().modules.at(left).name < document.Get_project().modules.at(right).name;
                });
                const dCircuit::ModuleId module_id = modules[random() % modules.size()];
                ModuleEditor& editor = document.Get_editor(module_id);

                // Selects some of the components
                std::vector<ComponentId> ids;
                for (const auto& [id, component] : editor.Get_module().components) {
                    ids.push_back(id);
                }
                std::sort(ids.begin(), ids.end());
                dEditor::Selection selection;
                for (const ComponentId id : ids) {
                    if (random() % 3 == 0) {
                        selection.components.insert(id);
                    }
                }
                editor.Select(selection);

                const std::string context = "Seed " + std::to_string(seed) + ", step " + std::to_string(step);
                switch (random() % 13) {
                    case 0: document.Add_module("Module"); break;
                    case 1: document.Make_module(module_id, "Part"); break;
                    case 2:
                        if (module_id != document.Get_project().main_module && random() % 2 == 0) {
                            document.Delete_module(module_id);
                        }
                        break;
                    case 3: case 4: editor.Undo(); break;
                    case 5: editor.Redo(); break;
                    case 6: document.clipboard = random() % 4 == 0 ? editor.Cut_selected() : editor.Copy_selected(); break;
                    case 7: case 8:
                        editor.Start_floating(document.clipboard); // Not always possible, for example a module in itself
                        editor.Mouse_move({static_cast<double>(random() % 100), static_cast<double>(random() % 100)});
                        editor.Place_floating(false);
                        break;
                    case 9:
                        editor.Start_floating(editor::Create_fragment(editor.Get_module(), ComponentType::MODULE, dCircuit::ModuleSettings{modules[random() % modules.size()]}));
                        editor.Mouse_move({static_cast<double>(random() % 100), static_cast<double>(random() % 100)});
                        editor.Place_floating(false);
                        break;
                    case 10: editor.Rotate(); break;
                    case 11: editor.Make_group(); break;
                    case 12:
                        document.Save();
                        Check(context + ": it is saved", !document.Is_modified() && circuit::Load_project(folder.path) == document.Get_project());
                        break;
                }
                document.Update();
                should_be_modified = document.Is_modified();

                const dCircuit::Project& project = document.Get_project();
                Check(context + ": the main module is there", project.modules.contains(project.main_module));
                std::set<std::string> names;
                for (const auto& [id, module] : project.modules) {
                    Check(context + ": the id is right", module.id == id);
                    Check(context + ": every module has its own name", names.insert(module.name).second);
                    for (const auto& [component_id, component] : module.components) {
                        const auto* settings = std::get_if<dCircuit::ModuleSettings>(&component.settings);
                        if (settings == nullptr) {
                            continue;
                        }
                        // Every module has its own undo, so an old step can create a module that contains itself. Then the user has to see it.
                        const bool is_recursive = circuit::Contains_module(project, settings->module_id, id);
                        const std::vector<dCircuit::Problem>& problems = document.Get_problems();
                        Check(context + ": a module that contains itself is reported", !is_recursive || std::any_of(problems.begin(), problems.end(), [&](const dCircuit::Problem& problem) {
                            return problem.module_id == id && problem.component == component_id && problem.message == "A module can not contain itself";
                        }));
                        Check(context + ": no module is missing", project.modules.contains(settings->module_id));
                    }
                }
                if (step % 5 == 0) { // Only the changed modules are checked again, but the list has to be the same as after opening the project
                    const TemporaryFolder copy;
                    circuit::Save_project(project, copy.path);
                    Document opened;
                    opened.Open(copy.path);
                    Check(context + ": the list of problems is up to date", Get_texts(document) == Get_texts(opened));
                }
            }

            // Whatever it is now, it can be saved, and starting it never crashes
            document.Save();
            Check("There was something to save", should_be_modified || !document.Is_modified());
            sim::Compiler compiler;
            const bool has_error = !document.Get_problems().empty() && document.Get_problems().front().level == dCircuit::ProblemLevel::CRITICAL;
            const bool can_run = compiler.Compile(document.Get_project(), folder.path);
            Check("Without an error, it can run", can_run || has_error || std::any_of(compiler.Get_problems().begin(), compiler.Get_problems().end(), [](const auto& problem) {
                return problem.message.contains("loop");
            }));
            if (can_run) {
                sim::EventSimulator simulator;
                simulator.Load(compiler.Get_circuit());
                simulator.Run_ticks(200);
            }
        }
    }
}


std::vector<Test> Get_document_tests() {
    return {
        {"Unused and empty modules", Test_unused_modules},
        {"Missing memory files", Test_missing_memory_files},
        {"Saving a project", Test_saving},
        {"Opening a project", Test_opening},
        {"Memory files of a project", Test_memory_files},
        {"What the window notices", Test_revisions},
        {"Modules in a circle", Test_circle_of_modules},
        {"Random changes in all modules", Test_random_document}
    };
}
