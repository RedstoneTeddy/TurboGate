#include "module_json.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "editing.hpp"
#include "sorting.hpp"

using Json = nlohmann::ordered_json; // Keeps the order, so the files are easier to read

// "Library-private" functions
namespace {
    // Small converters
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
        if (settings.is_hex) {
            json["is_hex"] = true;
        }
        if (settings.starts_at_zero) {
            json["starts_at_zero"] = true;
        }
        if (settings.is_binary) {
            json["is_binary"] = true;
        }
    }
    void Load_settings(const Json& json, dCircuit::ConstantSettings& settings) {
        json.at("bit_width").get_to(settings.bit_width);
        json.at("value").get_to(settings.value);
        settings.is_hex = json.value("is_hex", false);
        settings.starts_at_zero = json.value("starts_at_zero", false);
        settings.is_binary = json.value("is_binary", false);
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
        const dCircuit::MemorySettings defaults;
        if (settings.seek_ticks != defaults.seek_ticks || settings.next_ticks != defaults.next_ticks) { // Only a Disk, the others stay short
            json["seek_ticks"] = settings.seek_ticks;
            json["next_ticks"] = settings.next_ticks;
        }
    }
    void Load_settings(const Json& json, dCircuit::MemorySettings& settings) {
        json.at("address_bits").get_to(settings.address_bits);
        json.at("data_bits").get_to(settings.data_bits);
        json.at("file_path").get_to(settings.file_path);
        const dCircuit::MemorySettings defaults;
        settings.seek_ticks = json.value("seek_ticks", defaults.seek_ticks);
        settings.next_ticks = json.value("next_ticks", defaults.next_ticks);
    }

    void Save_settings(Json& json, const dCircuit::InteractionSettings& settings) {
        json["bit_width"] = settings.bit_width;
        if (settings.is_color) { // Only lamps have these, so the others stay short
            json["is_color"] = true;
        }
        if (settings.pauses) {
            json["pauses"] = true;
        }
        if (settings.is_hex) {
            json["is_hex"] = true;
        }
    }
    void Load_settings(const Json& json, dCircuit::InteractionSettings& settings) {
        json.at("bit_width").get_to(settings.bit_width);
        settings.is_color = json.value("is_color", false);
        settings.pauses = json.value("pauses", false);
        settings.is_hex = json.value("is_hex", false);
    }

    void Save_settings(Json& json, const dCircuit::ScreenSettings& settings) {
        json["x_bits"] = settings.x_bits;
        json["y_bits"] = settings.y_bits;
        json["color"] = dCircuit::screen_color_names[std::to_underlying(settings.color)];
        json["size"] = settings.size;
    }
    void Load_settings(const Json& json, dCircuit::ScreenSettings& settings) {
        json.at("x_bits").get_to(settings.x_bits);
        json.at("y_bits").get_to(settings.y_bits);
        settings.color = Text_to_enum<dCircuit::ScreenColor>(json.at("color").get<std::string>(), dCircuit::screen_color_names);
        json.at("size").get_to(settings.size);
    }

    void Save_settings(Json& json, const dCircuit::KeypadSettings& settings) {
        json["keys"] = settings.keys;
        json["codes"] = dCircuit::key_codes_names[std::to_underlying(settings.codes)];
        if (settings.codes == dCircuit::KeyCodes::OWN) {
            json["values"] = settings.values;
        }
        json["key_size"] = settings.key_size;
        json["use_keyboard"] = settings.use_keyboard;
    }
    void Load_settings(const Json& json, dCircuit::KeypadSettings& settings) {
        json.at("keys").get_to(settings.keys);
        settings.codes = Text_to_enum<dCircuit::KeyCodes>(json.at("codes").get<std::string>(), dCircuit::key_codes_names);
        settings.values.clear();
        if (json.contains("values")) {
            json.at("values").get_to(settings.values);
        }
        json.at("key_size").get_to(settings.key_size);
        settings.use_keyboard = json.value("use_keyboard", false); // Missing in the first files with keypads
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
        json["module"] = circuit::Module_id_to_text(settings.module_id);
    }
    void Load_settings(const Json& json, dCircuit::ModuleSettings& settings) {
        settings.module_id = circuit::Text_to_module_id(json.at("module").get<std::string>());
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



    // The content of a json list, with every entry in its own line
    std::string Join_lines(const std::vector<std::string>& lines, std::size_t indent) {
        std::string text;
        for (const std::string& line : lines) {
            text += (text.empty() ? "\n" : ",\n") + std::string(indent, ' ') + line;
        }
        return text;
    }



    // Tests
    std::string Test_to_text(const dCircuit::ModuleTest& test) {
        std::vector<std::string> steps;
        for (const dCircuit::TestStep& step : test.steps) { // One line per step: [pin, value], [pin, value]... or {"wait": ticks}
            if (step.Is_wait()) {
                steps.push_back(Json{{"wait", step.wait_ticks}}.dump());
                continue;
            }
            Json values = Json::array();
            for (const auto& [port, value] : step.values) {
                values.push_back(Json::array({port, value}));
            }
            steps.push_back(values.dump());
        }
        const std::string lines = steps.empty() ? "" : Join_lines(steps, 12) + "\n        ";
        return "{\"name\": " + Json(test.name).dump() + ", \"ticks_per_step\": " + std::to_string(test.ticks_per_step) + ", \"steps\": [" + lines + "]}";
    }

    dCircuit::ModuleTest Json_to_test(const Json& json) {
        dCircuit::ModuleTest test;
        json.at("name").get_to(test.name);
        json.at("ticks_per_step").get_to(test.ticks_per_step);
        for (const Json& step_json : json.at("steps")) {
            dCircuit::TestStep step;
            if (step_json.is_object()) {
                step_json.at("wait").get_to(step.wait_ticks);
                if (!step.Is_wait()) {
                    throw std::runtime_error("A test waits for 0 ticks");
                }
                test.steps.push_back(std::move(step));
                continue;
            }
            for (const Json& value : step_json) {
                step.values[value.at(0).get<dCircuit::ComponentId>()] = value.at(1).get<std::uint64_t>();
            }
            test.steps.push_back(std::move(step));
        }
        return test;
    }
}


namespace circuit {

    int Check_version(const nlohmann::ordered_json& json) {
        const int version = json.at("format_version").get<int>();
        if (version < 1) {
            throw std::runtime_error("Invalid format version: " + std::to_string(version));
        }
        if (version > FORMAT_VERSION) {
            throw std::runtime_error("The file was made with a newer version of this program (format " + std::to_string(version) + ")");
        }
        return version;
    }

    std::string Module_id_to_text(dCircuit::ModuleId id) {
        return std::format("{:016x}", id);
    }

    dCircuit::ModuleId Text_to_module_id(const std::string& text) {
        if (text.size() != 16 || text.find_first_not_of("0123456789abcdef") != std::string::npos) {
            throw std::runtime_error("Invalid module id: " + text);
        }
        return std::stoull(text, nullptr, 16);
    }

    std::string Module_to_text(const dCircuit::Module& module) {
        // Sorted and one line each, so git only shows the lines that really changed
        std::vector<std::string> components;
        for (const dCircuit::Component* component : Sort_by_id(module.components)) {
            components.push_back(Component_to_json(*component).dump());
        }
        std::vector<std::string> wires;
        for (const dCircuit::Wire* wire : Sort_by_id(module.wires)) {
            wires.push_back(Wire_to_json(*wire).dump());
        }
        std::vector<std::string> tests; // In the order of the user
        for (const dCircuit::ModuleTest& test : module.tests) {
            tests.push_back(Test_to_text(test));
        }

        std::string text = "{\n";
        text += "    \"format_version\": " + std::to_string(FORMAT_VERSION) + ",\n";
        text += "    \"id\": \"" + Module_id_to_text(module.id) + "\",\n";
        text += "    \"name\": " + Json(module.name).dump() + ",\n";
        text += "    \"next_id\": " + std::to_string(module.next_id) + ",\n";
        text += "    \"components\": [" + Join_lines(components, 8) + "\n    ],\n";
        text += "    \"wires\": [" + Join_lines(wires, 8) + "\n    ],\n";
        text += "    \"tests\": [" + Join_lines(tests, 8) + "\n    ]\n";
        text += "}\n";
        return text;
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
}
