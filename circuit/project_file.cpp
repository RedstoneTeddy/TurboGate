#include "project_file.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "json.hpp"

#include "../utilities/file_handler.hpp"
#include "editing.hpp"
#include "validation.hpp"

using dCircuit::ComponentType;
using Json = nlohmann::ordered_json; // Keeps the order, so the files are easier to read

// "Library-private" functions
namespace {
    // Increase this when the format changes, and still support the old versions in Upgrade_project
    //   1: the first one
    //   2: a RAM has no clock, a Button always has 1 bit, no module pins in the main module, cables can have a label and a color
    //   3: modules can have tests
    //   4: groups
    //   5: comments
    const int FORMAT_VERSION = 5;

    // Files
    std::string Read_text(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) {
            throw std::runtime_error("The file does not exist or can not be opened");
        }
        std::stringstream buffer;
        buffer << file.rdbuf();
        return buffer.str();
    }

    // Writes a new file first and then replaces the old one. So a crash while saving never destroys the old file.
    void Write_text(const std::filesystem::path& path, const std::string& text) {
        std::filesystem::path new_path = path;
        new_path += ".new";
        std::ofstream file(new_path, std::ios::binary);
        file << text;
        file.close();
        if (!file) {
            throw std::runtime_error("Failed to write the file " + util::Path_to_text(new_path));
        }
        std::filesystem::rename(new_path, path);
    }

    // Only a name inside of the modules folder, not a path to somewhere else
    void Check_file_name(const std::string& file_name) {
        if (file_name.empty() || file_name.find_first_of("/\\:") != std::string::npos || !file_name.ends_with(".json")) {
            throw std::runtime_error("Invalid name of a module file: " + file_name);
        }
    }

    // Converts the module name to a file name which works on Windows and on Linux
    std::string Create_file_name(const dCircuit::Module& module, std::set<std::string>& used_names) {
        const std::string allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_ ";
        std::string name = module.name.substr(0, 60);
        for (char& c : name) {
            if (allowed.find(c) == std::string::npos) {
                c = '_';
            }
        }

        // Windows does not see a difference between "ALU" and "alu", and does not allow a few names
        const auto to_lower = [](std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        };
        const std::set<std::string> forbidden = {"", "con", "prn", "aux", "nul"};
        if (forbidden.contains(to_lower(name)) || used_names.contains(to_lower(name))) {
            name += std::format("_{:016x}", module.id);
        }
        used_names.insert(to_lower(name));
        return name + ".json";
    }



    // Small converters
    std::string Module_id_to_text(dCircuit::ModuleId id) {
        return std::format("{:016x}", id);
    }

    dCircuit::ModuleId Text_to_module_id(const std::string& text) {
        if (text.size() != 16 || text.find_first_not_of("0123456789abcdef") != std::string::npos) {
            throw std::runtime_error("Invalid module id: " + text);
        }
        return std::stoull(text, nullptr, 16);
    }

    template <typename Enum, std::size_t COUNT>
    Enum Text_to_enum(const std::string& text, const std::array<std::string_view, COUNT>& names) {
        const auto found = std::find(names.begin(), names.end(), text);
        if (found == names.end()) {
            throw std::runtime_error("Unknown name: " + text);
        }
        return static_cast<Enum>(found - names.begin());
    }

    Json Pos_to_json(const dCircuit::GridPos& pos) {
        return Json::array({pos.x, pos.y});
    }

    dCircuit::GridPos Json_to_pos(const Json& json) {
        return dCircuit::GridPos{json.at(0).get<int>(), json.at(1).get<int>()};
    }



    // Settings: every type needs one function to save and one to load
    void Save_settings(Json& json, const dCircuit::GateSettings& settings) {
        json["bit_width"] = settings.bit_width;
        json["input_count"] = settings.input_count;
        if (settings.delay != 1) {
            json["delay"] = settings.delay;
        }
    }
    void Load_settings(const Json& json, dCircuit::GateSettings& settings) {
        json.at("bit_width").get_to(settings.bit_width);
        json.at("input_count").get_to(settings.input_count);
        if (json.contains("delay")) {
            json.at("delay").get_to(settings.delay);
        }
    }

    void Save_settings(Json& json, const dCircuit::CableSettings& settings) {
        json["part_widths"] = settings.part_widths;
    }
    void Load_settings(const Json& json, dCircuit::CableSettings& settings) {
        json.at("part_widths").get_to(settings.part_widths);
    }

    void Save_settings(Json& json, const dCircuit::ConstantSettings& settings) {
        json["bit_width"] = settings.bit_width;
        json["value"] = settings.value;
    }
    void Load_settings(const Json& json, dCircuit::ConstantSettings& settings) {
        json.at("bit_width").get_to(settings.bit_width);
        json.at("value").get_to(settings.value);
    }

    void Save_settings(Json& json, const dCircuit::ClockSettings& settings) {
        json["half_period"] = settings.half_period;
    }
    void Load_settings(const Json& json, dCircuit::ClockSettings& settings) {
        json.at("half_period").get_to(settings.half_period);
    }

    void Save_settings(Json& json, const dCircuit::MemorySettings& settings) {
        json["address_bits"] = settings.address_bits;
        json["data_bits"] = settings.data_bits;
        json["file_path"] = settings.file_path;
    }
    void Load_settings(const Json& json, dCircuit::MemorySettings& settings) {
        json.at("address_bits").get_to(settings.address_bits);
        json.at("data_bits").get_to(settings.data_bits);
        json.at("file_path").get_to(settings.file_path);
    }

    void Save_settings(Json& json, const dCircuit::InteractionSettings& settings) {
        json["bit_width"] = settings.bit_width;
    }
    void Load_settings(const Json& json, dCircuit::InteractionSettings& settings) {
        json.at("bit_width").get_to(settings.bit_width);
    }

    void Save_settings(Json& json, const dCircuit::PortSettings& settings) {
        json["bit_width"] = settings.bit_width;
        json["order"] = settings.order;
    }
    void Load_settings(const Json& json, dCircuit::PortSettings& settings) {
        json.at("bit_width").get_to(settings.bit_width);
        json.at("order").get_to(settings.order);
    }

    void Save_settings(Json& json, const dCircuit::ModuleSettings& settings) {
        json["module"] = Module_id_to_text(settings.module_id);
    }
    void Load_settings(const Json& json, dCircuit::ModuleSettings& settings) {
        settings.module_id = Text_to_module_id(json.at("module").get<std::string>());
    }

    void Save_settings(Json& json, const dCircuit::GroupSettings& settings) {
        json["width"] = settings.width;
        json["height"] = settings.height;
        json["color"] = dCircuit::cable_color_names[std::to_underlying(settings.color)];
    }
    void Load_settings(const Json& json, dCircuit::GroupSettings& settings) {
        json.at("width").get_to(settings.width);
        json.at("height").get_to(settings.height);
        settings.color = Text_to_enum<dCircuit::CableColor>(json.at("color").get<std::string>(), dCircuit::cable_color_names);
    }


    void Save_settings(Json&, const dCircuit::CommentSettings&) {} // The text is the label
    void Load_settings(const Json&, dCircuit::CommentSettings&) {}



    // Components and wires
    Json Component_to_json(const dCircuit::Component& component) {
        Json json;
        json["id"] = component.id;
        json["type"] = dCircuit::component_type_names[std::to_underlying(component.type)];
        json["pos"] = Pos_to_json(component.pos);
        json["rotation"] = dCircuit::rotation_names[std::to_underlying(component.rotation)];
        json["label"] = component.label;
        std::visit([&json](const auto& settings) { Save_settings(json, settings); }, component.settings);
        return json;
    }

    dCircuit::Component Json_to_component(const Json& json) {
        dCircuit::Component component;
        json.at("id").get_to(component.id);
        component.type = Text_to_enum<dCircuit::ComponentType>(json.at("type").get<std::string>(), dCircuit::component_type_names);
        component.pos = Json_to_pos(json.at("pos"));
        component.rotation = Text_to_enum<dCircuit::Rotation>(json.at("rotation").get<std::string>(), dCircuit::rotation_names);
        json.at("label").get_to(component.label);
        component.settings = circuit::Get_default_settings(component.type);
        std::visit([&json](auto& settings) { Load_settings(json, settings); }, component.settings);
        return component;
    }

    Json Wire_to_json(const dCircuit::Wire& wire) {
        Json json;
        json["id"] = wire.id;
        json["from"] = Json::array({wire.from.component, wire.from.pin});
        json["to"] = Json::array({wire.to.component, wire.to.pin});
        json["bend_points"] = Json::array();
        for (const dCircuit::GridPos& point : wire.bend_points) {
            json["bend_points"].push_back(Pos_to_json(point));
        }
        if (!wire.label.empty()) {
            json["label"] = wire.label;
        }
        if (wire.color != dCircuit::CableColor::NONE) {
            json["color"] = dCircuit::cable_color_names[std::to_underlying(wire.color)];
        }
        return json;
    }

    dCircuit::Wire Json_to_wire(const Json& json) {
        dCircuit::Wire wire;
        json.at("id").get_to(wire.id);
        wire.from = circuit::Output_pin(json.at("from").at(0).get<dCircuit::ComponentId>(), json.at("from").at(1).get<std::uint32_t>());
        wire.to = circuit::Input_pin(json.at("to").at(0).get<dCircuit::ComponentId>(), json.at("to").at(1).get<std::uint32_t>());
        for (const Json& point : json.at("bend_points")) {
            wire.bend_points.push_back(Json_to_pos(point));
        }
        if (json.contains("label")) {
            json.at("label").get_to(wire.label);
        }
        if (json.contains("color")) {
            wire.color = Text_to_enum<dCircuit::CableColor>(json.at("color").get<std::string>(), dCircuit::cable_color_names);
        }
        return wire;
    }



    // Tests
    std::string Test_to_text(const dCircuit::ModuleTest& test) {
        std::string text = "{\"name\": " + Json(test.name).dump() + ", \"ticks_per_step\": " + std::to_string(test.ticks_per_step) + ", \"steps\": [";
        for (std::size_t i = 0; i < test.steps.size(); i++) { // One line per step: [pin, value], [pin, value]...
            Json values = Json::array();
            for (const auto& [port, value] : test.steps[i].values) {
                values.push_back(Json::array({port, value}));
            }
            text += (i == 0 ? "\n            " : ",\n            ") + values.dump();
        }
        return text + (test.steps.empty() ? "]}" : "\n        ]}");
    }

    dCircuit::ModuleTest Json_to_test(const Json& json) {
        dCircuit::ModuleTest test;
        json.at("name").get_to(test.name);
        json.at("ticks_per_step").get_to(test.ticks_per_step);
        for (const Json& step_json : json.at("steps")) {
            dCircuit::TestStep step;
            for (const Json& value : step_json) {
                step.values[value.at(0).get<dCircuit::ComponentId>()] = value.at(1).get<std::uint64_t>();
            }
            test.steps.push_back(std::move(step));
        }
        return test;
    }



    // Modules
    std::string Module_to_text(const dCircuit::Module& module) {
        // Sorted and one line each, so git only shows the lines that really changed
        std::map<dCircuit::ComponentId, std::string> component_lines;
        for (const auto& [id, component] : module.components) {
            component_lines[id] = Component_to_json(component).dump();
        }
        std::map<dCircuit::WireId, std::string> wire_lines;
        for (const auto& [id, wire] : module.wires) {
            wire_lines[id] = Wire_to_json(wire).dump();
        }
        const auto join_lines = [](const std::map<std::uint32_t, std::string>& lines) {
            std::string text;
            for (const auto& [id, line] : lines) {
                text += (text.empty() ? "\n        " : ",\n        ") + line;
            }
            return text + "\n    ";
        };

        std::string text = "{\n";
        text += "    \"format_version\": " + std::to_string(FORMAT_VERSION) + ",\n";
        text += "    \"id\": \"" + Module_id_to_text(module.id) + "\",\n";
        text += "    \"name\": " + Json(module.name).dump() + ",\n";
        text += "    \"next_id\": " + std::to_string(module.next_id) + ",\n";
        text += "    \"components\": [" + join_lines(component_lines) + "],\n";
        text += "    \"wires\": [" + join_lines(wire_lines) + "],\n";
        std::map<std::uint32_t, std::string> tests; // In the order of the user
        for (const dCircuit::ModuleTest& test : module.tests) {
            tests[static_cast<std::uint32_t>(tests.size())] = Test_to_text(test);
        }
        text += "    \"tests\": [" + join_lines(tests) + "]\n";
        text += "}\n";
        return text;
    }

    int Check_version(const Json& json) {
        const int version = json.at("format_version").get<int>();
        if (version < 1 || version > FORMAT_VERSION) {
            throw std::runtime_error("The file was made with a newer version of this program (format " + std::to_string(version) + ")");
        }
        return version;
    }

    dCircuit::Module Text_to_module(const std::string& text) {
        const Json json = Json::parse(text);
        Check_version(json);

        dCircuit::Module module;
        module.id = Text_to_module_id(json.at("id").get<std::string>());
        json.at("name").get_to(module.name);
        json.at("next_id").get_to(module.next_id);

        std::set<std::uint32_t> used_ids;
        const auto check_id = [&](std::uint32_t id) {
            if (id == 0 || id >= module.next_id || !used_ids.insert(id).second) {
                throw std::runtime_error("The id " + std::to_string(id) + " is invalid or used twice");
            }
        };
        for (const Json& component_json : json.at("components")) {
            const dCircuit::Component component = Json_to_component(component_json);
            check_id(component.id);
            module.components.emplace(component.id, component);
        }
        for (const Json& wire_json : json.at("wires")) {
            const dCircuit::Wire wire = Json_to_wire(wire_json);
            check_id(wire.id);
            module.wires.emplace(wire.id, wire);
        }
        if (json.contains("tests")) { // Since version 3
            for (const Json& test_json : json.at("tests")) {
                module.tests.push_back(Json_to_test(test_json));
            }
        }
        return module;
    }

    // Changes a project from an older version of this program, so it works with the current rules
    void Upgrade_project(dCircuit::Project& project, int version) {
        if (version >= 2) {
            return;
        }
        const std::uint32_t old_clock_pin = 3;
        for (auto& [module_id, module] : project.modules) {
            for (auto& [id, component] : module.components) {
                if (component.type == ComponentType::RAM) {
                    std::erase_if(module.wires, [&](const auto& entry) { return entry.second.to == circuit::Input_pin(component.id, old_clock_pin); });
                } else if (component.type == ComponentType::BUTTON) {
                    component.settings = dCircuit::InteractionSettings{1};
                } else if (module_id == project.main_module && circuit::Is_module_pin(component.type)) {
                    // In the main module, these worked exactly like a switch and a lamp
                    const int bit_width = std::get<dCircuit::PortSettings>(component.settings).bit_width;
                    const ComponentType output_type = bit_width == 1 ? ComponentType::LAMP : ComponentType::NUMBER_DISPLAY;
                    component.type = component.type == ComponentType::MODULE_INPUT ? ComponentType::SWITCH : output_type;
                    component.settings = dCircuit::InteractionSettings{bit_width};
                }
            }
        }
    }
}


namespace circuit {

    void Save_project(const dCircuit::Project& project, const std::filesystem::path& folder) {
        // Convert everything first. If something goes wrong here, no file was touched yet.
        const std::map<dCircuit::ModuleId, dCircuit::Module> modules(project.modules.begin(), project.modules.end());
        std::set<std::string> used_names;
        std::map<std::string, std::string> module_files; // File name -> content
        for (const auto& [id, module] : modules) {
            const std::string file_name = Create_file_name(module, used_names);
            module_files[file_name] = Module_to_text(module);
        }
        Json project_json;
        project_json["format_version"] = FORMAT_VERSION;
        project_json["name"] = project.name;
        project_json["main_module"] = Module_id_to_text(project.main_module);
        project_json["module_files"] = Json::array();
        for (const auto& [file_name, text] : module_files) {
            project_json["module_files"].push_back(file_name);
        }
        const std::string project_text = project_json.dump(4) + "\n";

        // Which module files did the last save create?
        const std::filesystem::path project_path = folder / "project.json";
        std::vector<std::string> old_files;
        if (std::filesystem::exists(project_path)) {
            try {
                Json::parse(Read_text(project_path)).at("module_files").get_to(old_files);
                std::for_each(old_files.begin(), old_files.end(), Check_file_name);
            } catch (const std::exception&) {
                old_files.clear(); // The old file is broken. Then we just do not clean up.
            }
        }

        std::filesystem::create_directories(folder / "modules");
        for (const auto& [file_name, text] : module_files) {
            Write_text(folder / "modules" / file_name, text);
        }
        Write_text(project_path, project_text);

        // Remove the files of modules which were renamed or deleted, but only files we created ourselves
        for (const std::string& file_name : old_files) {
            if (!module_files.contains(file_name)) {
                std::error_code ignored;
                std::filesystem::remove(folder / "modules" / file_name, ignored);
            }
        }
    }

    dCircuit::Project Load_project(const std::filesystem::path& folder) {
        std::filesystem::path current_path = folder / "project.json"; // For the error message
        try {
            const Json json = Json::parse(Read_text(current_path));
            const int version = Check_version(json);
            dCircuit::Project project;
            json.at("name").get_to(project.name);
            project.main_module = Text_to_module_id(json.at("main_module").get<std::string>());

            for (const std::string file_name : json.at("module_files")) {
                Check_file_name(file_name);
                current_path = folder / "modules" / file_name;
                const dCircuit::Module module = Text_to_module(Read_text(current_path));
                if (!project.modules.emplace(module.id, module).second) {
                    throw std::runtime_error("There are two modules with the same id");
                }
            }

            current_path = folder / "project.json";
            if (!project.modules.contains(project.main_module)) {
                throw std::runtime_error("The main module does not exist");
            }
            Upgrade_project(project, version);
            return project;
        } catch (const std::exception& e) {
            throw std::runtime_error("Failed to load " + util::Path_to_text(current_path) + ": " + e.what());
        }
    }
}
