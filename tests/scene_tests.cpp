#include "test_tools.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "../circuit/editing.hpp"
#include "../circuit/pins.hpp"
#include "../editor/geometry.hpp"
#include "../renderer/colors.hpp"
#include "../renderer/component_painter.hpp"
#include "../renderer/live_scene.hpp"
#include "../renderer/scene_builder.hpp"
#include "../renderer/sprites.hpp"

// Tests for what the canvas shows. They look at the list of shapes, so they need no window and no graphics card.

using circuit::Add_component;
using circuit::Add_module;
using circuit::Add_wire;
using circuit::Input_pin;
using circuit::Output_pin;
using dCircuit::ComponentId;
using dCircuit::ComponentType;
using dCircuit::Module;
using dCircuit::Project;
using dCircuit::Rotation;

namespace {
    struct DrawnText {
        std::string text;
        glm::vec2 pos{0.0f};
        float max_width = 0.0f;
        Rotation rotation = Rotation::right;
    };

    // Everything the font below had to draw
    std::vector<DrawnText>& Get_drawn_texts() {
        static std::vector<DrawnText> texts;
        return texts;
    }
}

// The real font needs OpenGL. The tests are linked with this one, which only writes down what it should draw.
namespace render {
    Font::Font(const std::string&) {}
    Font::~Font() = default;
    float Font::Get_text_width(const std::string& text, float text_size) const { return static_cast<float>(text.size()) * text_size * 0.5f; }
    void Font::Add_text(std::vector<GlyphInstance>& output, const std::string& text, glm::vec2 pos, float text_size, TextAlignment, const Color& color,
        float max_width, Rotation rotation) const {
        if (!text.empty()) {
            Get_drawn_texts().push_back(DrawnText{text, pos, max_width, rotation});
            output.push_back(GlyphInstance{pos, glm::vec2(text_size), {}, {}, color, static_cast<std::uint32_t>(rotation)});
        }
    }
}

namespace {
    struct Bench {
        Project project;
        Module& main;
        render::Font font{""};

        Bench() : main(Add_module(this->project, "Main")) { this->project.main_module = this->main.id; }

        ComponentId Add(ComponentType type, const dCircuit::GridPos& pos, const std::string& label = "", Rotation rotation = Rotation::right) {
            const ComponentId id = Add_component(this->main, type, pos, circuit::Get_default_settings(type), label);
            this->main.components.at(id).rotation = rotation;
            return id;
        }
        render::CanvasScene Build() {
            Get_drawn_texts().clear();
            return render::Build_scene(this->project, this->main, this->font);
        }
    };

    const DrawnText* Find_text(const std::string& text) {
        const auto& texts = Get_drawn_texts();
        const auto found = std::find_if(texts.begin(), texts.end(), [&text](const DrawnText& drawn) { return drawn.text == text; });
        return found == texts.end() ? nullptr : &*found;
    }

    bool Is_same(const render::Color& a, const render::Color& b) {
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }

    // Every type in every rotation
    void Test_all_components() {
        for (int type_index = 0; type_index < static_cast<int>(ComponentType::COUNT); type_index++) {
            const ComponentType type = static_cast<ComponentType>(type_index);
            const std::string name(dCircuit::component_type_names[static_cast<std::size_t>(type_index)]);
            const int rotation_count = dCircuit::Is_decoration(type) ? 1 : 4; // Groups and comments are never rotated
            for (int rotation = 0; rotation < rotation_count; rotation++) {
                Bench bench;
                const ComponentId id = bench.Add(type, {10, 20}, "My Name", static_cast<Rotation>(rotation));
                const render::CanvasScene scene = bench.Build();
                const bool is_group = type == ComponentType::GROUP;
                Check(name + " is visible", !scene.shapes.empty() || !scene.sprites.empty() || !scene.groups.empty());
                Check(name + " has a sprite or a box", is_group || (scene.sprites.size() == 1) == render::Get_sprite(type).has_value());
                Check_equal("Pins of " + name, scene.pins.size(), circuit::Get_pins(bench.project, bench.main.components.at(id)).size());

                const bool has_name = std::any_of(Get_drawn_texts().begin(), Get_drawn_texts().end(), [](const DrawnText& drawn) { return drawn.text.contains("My Name"); });
                Check(name + " shows its name", has_name);
                const bool is_turned = rotation % 2 == 1;
                for (const DrawnText& drawn : Get_drawn_texts()) {
                    if (is_turned && !is_group) {
                        Check(name + ": all text is rotated with the component", drawn.rotation == static_cast<Rotation>(rotation));
                    } else { // At 180 degrees, it stays readable
                        Check(name + ": the text is horizontal", drawn.rotation == Rotation::right || drawn.rotation == Rotation::left);
                    }
                    Check(name + ": there is space for the text", drawn.max_width > 0.0f);
                }

                // "Show everything" needs to know how big it is
                const dEditor::Geometry geometry = editor::Build_geometry(bench.project, bench.main);
                const dEditor::ComponentShape& shape = is_group ? geometry.groups.at(0) : geometry.components.at(0);
                Check(name + " is inside of the scene", scene.min.x <= static_cast<float>(shape.min.x) && scene.min.y <= static_cast<float>(shape.min.y)
                    && scene.max.x >= static_cast<float>(shape.max.x) && scene.max.y >= static_cast<float>(shape.max.y));
            }
        }
        Bench empty;
        const render::CanvasScene scene = empty.Build();
        Check("An empty module has no size", scene.min == glm::vec2(0.0f) && scene.max == glm::vec2(0.0f) && scene.lines.empty() && scene.shapes.empty());

        // Broken components can not be drawn
        Bench broken;
        const ComponentId gate = broken.Add(ComponentType::AND, {0, 0});
        std::get<dCircuit::GateSettings>(broken.main.components.at(gate).settings).input_count = 99;
        Check("It is skipped", broken.Build().sprites.empty());
    }

    void Test_texts() {
        Bench bench;
        Module& adder = Add_module(bench.project, "Adder");
        Add_component(adder, ComponentType::MODULE_INPUT, {}, dCircuit::PortSettings{4, 0}, "Number A");
        Add_component(adder, ComponentType::MODULE_OUTPUT, {}, dCircuit::PortSettings{4, 0}, "Sum");
        Module& main = bench.project.modules.at(bench.project.main_module);
        Add_component(main, ComponentType::MODULE, {0, 0}, dCircuit::ModuleSettings{adder.id});
        const ComponentId second = Add_component(main, ComponentType::MODULE, {20, 0}, dCircuit::ModuleSettings{adder.id}, "Low");
        Add_component(main, ComponentType::BUFFER, {40, 0}, dCircuit::GateSettings{1, 1, 10});
        Add_component(main, ComponentType::BUFFER, {40, 10}, dCircuit::GateSettings{1, 1, 20}, "Wait");
        Add_component(main, ComponentType::RAM, {60, 0}, dCircuit::MemorySettings{10, 16, ""}, "Stack");
        Add_component(main, ComponentType::ROM, {60, 10}, dCircuit::MemorySettings{4, 8, ""});
        Add_component(main, ComponentType::CONSTANT, {80, 0}, dCircuit::ConstantSettings{8, 200});
        Add_component(main, ComponentType::SPLITTER, {80, 10}, dCircuit::CableSettings{{4, 1}});
        bench.Build();
        for (const std::string text : {"Adder #1", "Low (Adder) #2", "Number A", "Sum", "10 ticks", "Wait (20 ticks)", "Stack (RAM 1024 x 16)", "ROM 16 x 8",
            "address", "data out", "200", "0-3", "4"}) {
            Check("The text \"" + text + "\" is there", Find_text(text) != nullptr);
        }

        // The names of the pins are inside of the module, in every rotation
        for (int rotation = 0; rotation < 4; rotation++) {
            main.components.at(second).rotation = static_cast<Rotation>(rotation);
            Project project = bench.project;
            Module& module = project.modules.at(project.main_module);
            std::erase_if(module.components, [&](const auto& entry) { return entry.first != second; });
            Get_drawn_texts().clear();
            render::Build_scene(project, module, bench.font);
            const dEditor::ComponentShape shape = editor::Build_geometry(project, module).components.at(0);
            for (const std::string text : {"Number A", "Sum"}) {
                const DrawnText* drawn = Find_text(text);
                Check(text + " is inside in rotation " + std::to_string(rotation), drawn != nullptr
                    && drawn->pos.x > static_cast<float>(shape.min.x) && drawn->pos.x < static_cast<float>(shape.max.x)
                    && drawn->pos.y > static_cast<float>(shape.min.y) && drawn->pos.y < static_cast<float>(shape.max.y));
                Check("The text has the same space in every rotation", drawn->max_width == 8.0f * 0.5f - 0.8f);
            }
            const DrawnText* title = Find_text("Low (Adder)");
            Check("The title is outside", title != nullptr && !(title->pos.x > static_cast<float>(shape.min.x) && title->pos.x < static_cast<float>(shape.max.x)
                && title->pos.y > static_cast<float>(shape.min.y) && title->pos.y < static_cast<float>(shape.max.y)));
        }
    }

    void Test_wires() {
        Bench bench;
        const ComponentId source = bench.Add(ComponentType::SWITCH, {0, 0});
        const ComponentId top = bench.Add(ComponentType::LAMP, {20, 0});
        const ComponentId bottom = bench.Add(ComponentType::LAMP, {20, 10});
        Add_wire(bench.project, bench.main, Output_pin(source), Input_pin(top));
        render::CanvasScene scene = bench.Build();
        Check_equal("One straight line", scene.lines.size(), 1);
        Check("From pin to pin", scene.lines[0].start == glm::vec2(4, 1) && scene.lines[0].end == glm::vec2(20, 1));
        Check_equal("Nothing splits up", scene.pins.size(), 3);
        Check("It has no stripes", scene.lines[0].stripe_color.a == 0);

        // A second wire: now there is a dot where they split up
        const dCircuit::WireId second = Add_wire(bench.project, bench.main, Output_pin(source), Input_pin(bottom));
        scene = bench.Build();
        Check_equal("The dot", scene.pins.size(), 4);
        Check_equal("All of them have the same signal", scene.signals.size(), 1);
        for (const render::LineInstance& line : scene.lines) {
            Check_equal("Signal of a line", line.signal, 1);
            Check("Horizontal or vertical", line.start.x == line.end.x || line.start.y == line.end.y);
        }

        // Label and color of a cable
        for (auto& [id, wire] : bench.main.wires) {
            wire.label = "Data";
            wire.color = dCircuit::CableColor::RED;
        }
        scene = bench.Build();
        const auto& texts = Get_drawn_texts();
        Check_equal("The label is only there once", static_cast<std::uint64_t>(std::count_if(texts.begin(), texts.end(), [](const DrawnText& drawn) { return drawn.text == "Data"; })), 1);
        Check("Red stripes", Is_same(scene.lines[0].stripe_color, render::Get_cable_color(dCircuit::CableColor::RED)) && scene.signals[0].has_cable_color);

        // A bus is thicker, and a broken wire is red
        const render::LineInstance thin = scene.lines[0];
        std::get<dCircuit::InteractionSettings>(bench.main.components.at(source).settings).bit_width = 8;
        bench.main.wires.erase(second);
        scene = bench.Build();
        Check("It is red now", scene.lines[0].color.r > 200 && scene.lines[0].color.g < 100);
        std::get<dCircuit::InteractionSettings>(bench.main.components.at(top).settings).bit_width = 8;
        scene = bench.Build();
        Check("It is thicker", scene.lines[0].thickness > thin.thickness && scene.lines[0].color.r < 200);

        // Wires to nowhere are not drawn
        bench.main.wires.begin()->second.to = Input_pin(999);
        Check("The lost wire is not there", bench.Build().lines.empty());
    }

    // A rotated component has to look exactly like the normal one, only turned
    void Test_rotations() {
        using Points = std::multiset<std::pair<int, int>>;
        const auto get_points = [](const std::vector<glm::vec2>& points, glm::vec2 size, int rotation) { // Around the corner, in 1/100 grid units
            Points result;
            for (glm::vec2 point : points) {
                glm::vec2 current_size = size;
                for (int i = 0; i < rotation; i++) {
                    point = glm::vec2(current_size.y - point.y, point.x); // 90 degrees clockwise
                    current_size = glm::vec2(current_size.y, current_size.x);
                }
                result.insert({static_cast<int>(std::lround(point.x * 100.0f)), static_cast<int>(std::lround(point.y * 100.0f))});
            }
            return result;
        };
        struct Drawn {
            std::vector<glm::vec2> pins;
            std::vector<glm::vec2> lines;
            std::vector<glm::vec2> texts;
        };
        const auto draw = [](ComponentType type, const dCircuit::ComponentSettings& settings, Rotation rotation) {
            Bench bench;
            const ComponentId id = Add_component(bench.main, type, {0, 0}, settings, "Name");
            bench.main.components.at(id).rotation = rotation;
            const render::CanvasScene scene = bench.Build();
            Drawn drawn;
            for (const render::ShapeInstance& pin : scene.pins) {
                drawn.pins.push_back(pin.pos + pin.size * 0.5f);
            }
            for (const render::LineInstance& line : scene.lines) {
                drawn.lines.push_back(line.start);
                drawn.lines.push_back(line.end);
            }
            for (const DrawnText& text : Get_drawn_texts()) {
                drawn.texts.push_back(text.pos);
            }
            return drawn;
        };

        std::vector<std::pair<ComponentType, dCircuit::ComponentSettings>> components;
        for (int i = 0; i < static_cast<int>(ComponentType::COUNT); i++) {
            if (!dCircuit::Is_decoration(static_cast<ComponentType>(i))) {
                components.emplace_back(static_cast<ComponentType>(i), circuit::Get_default_settings(static_cast<ComponentType>(i)));
            }
        }
        for (int input_count = 2; input_count <= 12; input_count++) {
            components.emplace_back(ComponentType::NOR, dCircuit::GateSettings{1, input_count});
        }
        for (const auto& [type, settings] : components) {
            dCircuit::Component component;
            component.type = type;
            component.settings = settings;
            const dCircuit::GridPos grid_size = circuit::Get_size(Project{}, component);
            const glm::vec2 size(grid_size.x, grid_size.y);
            const Drawn normal = draw(type, settings, Rotation::right);
            for (int rotation = 1; rotation < 4; rotation++) {
                const std::string name = std::string(dCircuit::component_type_names[std::to_underlying(type)]) + " in rotation " + std::to_string(rotation);
                const Drawn turned = draw(type, settings, static_cast<Rotation>(rotation));
                Check(name + ": pins", get_points(turned.pins, size, 0) == get_points(normal.pins, size, rotation));
                Check(name + ": lines", get_points(turned.lines, size, 0) == get_points(normal.lines, size, rotation));
                if (rotation != 2) { // At 180 degrees the texts stay readable, so they are at other places
                    Check(name + ": texts", get_points(turned.texts, size, 0) == get_points(normal.texts, size, rotation));
                }
            }
        }
    }

    // View > Ticks Inside Buffers
    void Test_delay_inside_buffers() {
        Bench bench;
        const ComponentId buffer = Add_component(bench.main, ComponentType::BUFFER, {0, 0}, dCircuit::GateSettings{1, 1, 4});
        Add_component(bench.main, ComponentType::BUFFER, {10, 0}, dCircuit::GateSettings{1, 1, 1}, "Fast");

        bench.Build();
        Check("Normally the delay is above the buffer", Find_text("4 ticks") != nullptr && Find_text("4") == nullptr);

        Get_drawn_texts().clear();
        render::Build_scene(bench.project, bench.main, bench.font, render::SceneOptions{true});
        const DrawnText* number = Find_text("4");
        Check("Now only the number is there", number != nullptr && Find_text("4 ticks") == nullptr);
        Check("It is inside of the buffer", number != nullptr && number->pos.x > 0.5f && number->pos.x < 3.0f && number->pos.y == 2.0f);
        Check("A buffer with 1 tick shows nothing", Find_text("1") == nullptr && Find_text("Fast") != nullptr);

        bench.main.components.at(buffer).rotation = Rotation::down;
        Get_drawn_texts().clear();
        render::Build_scene(bench.project, bench.main, bench.font, render::SceneOptions{true});
        number = Find_text("4");
        Check("It moves with the buffer, but stays upright", number != nullptr && number->rotation == Rotation::right && number->pos.x == 2.0f && number->pos.y > 0.5f && number->pos.y < 3.0f);
    }

    // The shape of a gate is drawn by a shader. The lines to its pins are normal lines.
    void Test_gate_inputs() {
        for (int input_count = 2; input_count <= 12; input_count++) {
            Bench bench;
            const ComponentId id = Add_component(bench.main, ComponentType::OR, {0, 0}, dCircuit::GateSettings{1, input_count});
            const render::CanvasScene scene = bench.Build();
            std::set<float> pins;
            std::set<float> horizontal_lines;
            int output_lines = 0;
            float middle_end = 0.0f;
            float other_end = 1000.0f; // The shortest of the others
            float back_top = 1000.0f;
            float back_bottom = -1000.0f;
            for (const dCircuit::PinInfo& pin : circuit::Get_pins(bench.project, bench.main.components.at(id))) {
                if (pin.ref.direction == dCircuit::PinDirection::INPUT) {
                    pins.insert(static_cast<float>(pin.pos.y));
                }
            }
            for (const render::LineInstance& line : scene.lines) {
                if (line.start.y == line.end.y && line.start.x > 0.0f) {
                    Check("The output line goes to the output pin", line.start.y == 2.0f && line.end.x == 4.0f);
                    output_lines++;
                } else if (line.start.y == line.end.y) {
                    Check("The line starts at the pin", line.end.x > 0.0f && line.end.x < 1.5f && horizontal_lines.insert(line.start.y).second);
                    if (line.start.y == 2.0f) {
                        middle_end = line.end.x;
                    } else if (line.start.y > 0.0f && line.start.y < 4.0f) { // Pins next to the gate, not above or below it
                        other_end = std::min(other_end, line.end.x);
                    }
                } else {
                    back_top = std::min({back_top, line.start.y, line.end.y});
                    back_bottom = std::max({back_bottom, line.start.y, line.end.y});
                }
            }
            const std::string name = std::to_string(input_count) + " inputs";
            Check(name + ": one line for each", horizontal_lines == pins);
            Check_equal(name + ": one line to the output", output_lines, 1);
            Check(name + ": the back of an OR is curved", input_count % 2 == 0 || middle_end > other_end);
            Check(name + ": the back reaches all pins", input_count <= 3 ? scene.lines.size() == horizontal_lines.size() + 1 : back_top == *pins.begin() && back_bottom == *pins.rbegin());
        }

        // The bubble of a gate is its output pin
        for (int i = 0; i <= static_cast<int>(ComponentType::BUFFER); i++) {
            const ComponentType type = static_cast<ComponentType>(i);
            const bool is_inverted = type == ComponentType::NAND || type == ComponentType::NOR || type == ComponentType::XNOR || type == ComponentType::NOT;
            Bench bench;
            bench.Add(type, {0, 0});
            const render::CanvasScene scene = bench.Build();
            for (std::size_t k = 0; k < scene.pins.size(); k++) {
                const bool is_output = k + 1 == scene.pins.size();
                Check("Only the output of an inverted gate is invisible", (scene.pins[k].fill_color.a == 0) == (is_inverted && is_output));
            }
        }
    }

    void Test_cable_details() {
        Bench bench;
        const ComponentId source = bench.Add(ComponentType::SWITCH, {0, 0}); // Output at 4, 1
        const ComponentId top = bench.Add(ComponentType::LAMP, {40, 0});
        const ComponentId bottom = bench.Add(ComponentType::LAMP, {40, 20});
        const dCircuit::WireId first = Add_wire(bench.project, bench.main, Output_pin(source), Input_pin(top), {{10, 1}, {10, -30}, {35, -30}, {35, 1}});
        bench.main.wires.at(first).label = "Far";
        render::CanvasScene scene = bench.Build();
        Check("The label is above the longest horizontal piece", Find_text("Far")->pos.x == 22.5f && Find_text("Far")->pos.y < -30.0f
            && Find_text("Far")->pos.y > -31.0f && Find_text("Far")->max_width == 25.0f);
        Check("The bounds contain the wire", scene.min.y == -30.0f && scene.max.x == 44.0f && scene.max.y == 22.0f);
        Check_equal("No dot at a corner", scene.pins.size(), 3);

        Add_wire(bench.project, bench.main, Output_pin(source), Input_pin(bottom), {{10, 1}, {10, 21}});
        scene = bench.Build();
        Check_equal("One dot", scene.pins.size(), 4);
        const render::ShapeInstance& dot = scene.pins.back();
        Check("The dot is where they split up", std::abs(dot.pos.x + dot.size.x * 0.5f - 10.0f) < 0.01f && std::abs(dot.pos.y + dot.size.y * 0.5f - 1.0f) < 0.01f);

        bench.main.wires.at(first).bend_points = {{10, 1}, {10, -200}, {11, -200}, {11, 1}};
        bench.Build();
        Check("The label is next to the longest vertical piece", Find_text("Far")->pos == glm::vec2(11.5f, -99.5f));
    }

    void Test_comments() {
        Bench bench;
        const ComponentId comment = bench.Add(ComponentType::COMMENT, {10, 20}, "First line\n\nThe last one is longer");
        const render::CanvasScene scene = bench.Build();
        Check_equal("One box", scene.shapes.size(), 1);
        Check("Nothing else", scene.pins.empty() && scene.sprites.empty() && scene.lines.empty() && scene.groups.empty());
        const glm::vec2 min = scene.shapes[0].pos;
        const glm::vec2 max = min + scene.shapes[0].size;
        Check("It is where it should be", min == glm::vec2(10.0f, 20.0f));

        const DrawnText* first = Find_text("First line");
        const DrawnText* last = Find_text("The last one is longer");
        Check("Every line is drawn alone", first != nullptr && last != nullptr);
        Check("They start at the same place", first->pos.x == last->pos.x && first->pos.x > min.x);
        Check("The empty line needs space too", last->pos.y - first->pos.y == 2.0f * circuit::COMMENT_LINE_HEIGHT);
        Check("The text is inside", first->pos.y - 0.5f * circuit::COMMENT_TEXT_SIZE > min.y && last->pos.y + 0.5f * circuit::COMMENT_TEXT_SIZE < max.y);
        Check("It has the same space on both sides", std::abs((max.x - last->pos.x - last->max_width) - (last->pos.x - min.x)) < 0.001f);

        bench.main.components.at(comment).label = "";
        Check("Without a text, it is still there", bench.Build().shapes.at(0).size.x >= 4.0f);
    }

    void Test_groups() {
        Bench bench;
        const auto add_group = [&](int width, int height, dCircuit::CableColor color, const std::string& label) {
            return Add_component(bench.main, ComponentType::GROUP, {0, 0}, dCircuit::GroupSettings{width, height, color}, label);
        };
        add_group(10, 10, dCircuit::CableColor::BLUE, "Small");
        add_group(100, 100, dCircuit::CableColor::ORANGE, "Big");
        add_group(50, 50, dCircuit::CableColor::NONE, "Middle");
        bench.Add(ComponentType::AND, {5, 5});
        const render::CanvasScene scene = bench.Build();
        Check_equal("A box and a title for each", scene.groups.size(), 6);
        Check("The big ones are behind the small ones", scene.groups[0].size.x == 100.0f && scene.groups[2].size.x == 50.0f && scene.groups[4].size.x == 10.0f);
        Check_equal("Their names are in the same layer", scene.group_titles.size(), 3);
        Check("They are not in front of the gates", scene.shapes.empty() && scene.sprites.size() == 1);
        for (const render::ShapeInstance& shape : scene.groups) {
            Check("What is behind is still visible", shape.fill_color.a < 150);
        }
        const render::Color orange = render::Get_cable_color(dCircuit::CableColor::ORANGE);
        Check("It is orange", scene.groups[0].border_color.r == orange.r && scene.groups[0].border_color.g == orange.g);
        Check("A group without a color is visible too", scene.groups[2].border_color.a > 0);
    }

    // While dragging, the scene has two parts. Together they have to be the same as the whole scene.
    void Test_moving_scene() {
        const auto get_content = [](const render::CanvasScene& scene, const render::CanvasScene* other) {
            std::multiset<std::vector<float>> content;
            for (const render::CanvasScene* part : {&scene, other}) {
                if (part == nullptr) {
                    continue;
                }
                for (const render::LineInstance& line : part->lines) {
                    content.insert({0.0f, line.start.x, line.start.y, line.end.x, line.end.y, line.thickness, static_cast<float>(line.color.r), static_cast<float>(line.stripe_color.r)});
                }
                float kind = 1.0f;
                for (const auto* shapes : {&part->groups, &part->shapes, &part->pins}) {
                    for (const render::ShapeInstance& shape : *shapes) {
                        content.insert({kind, shape.pos.x, shape.pos.y, shape.size.x, shape.size.y, shape.corner_radius, static_cast<float>(shape.fill_color.r),
                            static_cast<float>(shape.fill_color.a)});
                    }
                    kind += 1.0f;
                }
                for (const render::SpriteInstance& sprite : part->sprites) {
                    content.insert({4.0f, sprite.pos.x, sprite.pos.y, static_cast<float>(sprite.sprite), static_cast<float>(sprite.rotation)});
                }
                for (const auto* glyphs : {&part->glyphs, &part->group_titles}) {
                    for (const render::GlyphInstance& glyph : *glyphs) {
                        content.insert({5.0f, glyph.pos.x, glyph.pos.y, glyph.size.x, static_cast<float>(glyph.rotation)});
                    }
                }
            }
            return content;
        };

        for (unsigned int seed = 0; seed < 200; seed++) {
            std::mt19937 random(seed);
            Bench bench;
            std::vector<dCircuit::PinInfo> outputs;
            std::vector<dCircuit::PinInfo> inputs;
            for (int i = 0; i < 15; i++) {
                const ComponentType type = static_cast<ComponentType>(random() % std::to_underlying(ComponentType::COUNT));
                const ComponentId id = bench.Add(type, {static_cast<int>(random() % 100), static_cast<int>(random() % 100)}, random() % 2 == 0 ? "Name" : "",
                    static_cast<Rotation>(random() % 4));
                for (const dCircuit::PinInfo& pin : circuit::Get_pins(bench.project, bench.main.components.at(id))) {
                    (pin.ref.direction == dCircuit::PinDirection::INPUT ? inputs : outputs).push_back(pin);
                }
            }
            for (const dCircuit::PinInfo& input : inputs) {
                const dCircuit::PinInfo* output = outputs.empty() ? nullptr : &outputs[random() % outputs.size()];
                if (output != nullptr && output->bit_width == input.bit_width) {
                    Add_wire(bench.project, bench.main, output->ref, input.ref);
                }
            }

            dEditor::MovingParts moving;
            for (const auto& [id, component] : bench.main.components) {
                if (random() % 3 == 0) {
                    moving.components.insert(id);
                }
            }
            for (const auto& [id, wire] : bench.main.wires) {
                if (moving.components.contains(wire.from.component) || moving.components.contains(wire.to.component)) {
                    moving.wires.insert(id);
                }
            }
            for (const dCircuit::WireId id : moving.wires) {
                for (const auto& [other_id, other] : bench.main.wires) {
                    if (other.from == bench.main.wires.at(id).from) {
                        moving.cables.insert(other_id);
                    }
                }
            }
            const render::CanvasScene all = bench.Build();
            const render::CanvasScene still = render::Build_scene_without(bench.project, bench.main, bench.font, moving);
            const render::CanvasScene moved = render::Build_moving_scene(bench.project, bench.main, bench.font, moving);
            Check("Both parts together are everything, seed " + std::to_string(seed), get_content(all, nullptr) == get_content(still, &moved));
        }
    }

    // A label never covers something if there is a free place next to its cable
    void Test_label_places() {
        Bench bench;
        const ComponentId source = bench.Add(ComponentType::SWITCH, {0, 0}); // Output at 4, 1
        const ComponentId lamp = bench.Add(ComponentType::LAMP, {44, 0});
        const dCircuit::WireId wire = Add_wire(bench.project, bench.main, Output_pin(source), Input_pin(lamp));
        bench.main.wires.at(wire).label = "Data";
        const auto get_pos = [&] {
            bench.Build();
            return Find_text("Data")->pos;
        };
        Check("Above the middle", get_pos() == glm::vec2(24.0f, 0.3f));
        const ComponentId above = bench.Add(ComponentType::AND, {22, -4});
        Check("Below, because there is a gate above", get_pos() == glm::vec2(24.0f, 1.7f));
        bench.Add(ComponentType::AND, {22, 2});
        Check("Further to the left", get_pos() == glm::vec2(19.0f, 0.3f));
        bench.main.components.erase(above);
        Check("Above the middle again", get_pos() == glm::vec2(24.0f, 0.3f));

        const ComponentId group = Add_component(bench.main, ComponentType::GROUP, {-10, -10}, dCircuit::GroupSettings{80, 40, dCircuit::CableColor::RED}, "");
        Check("A group is not in the way", get_pos() == glm::vec2(24.0f, 0.3f));
        bench.main.components.erase(group);

        // Another wire goes through the label
        const ComponentId other_source = bench.Add(ComponentType::SWITCH, {20, -20});
        const ComponentId other_lamp = bench.Add(ComponentType::LAMP, {30, 20});
        const dCircuit::WireId other = Add_wire(bench.project, bench.main, Output_pin(other_source), Input_pin(other_lamp), {{24, -19}, {24, 21}});
        const glm::vec2 pos = get_pos();
        Check("Not on top of the other wire", std::abs(pos.x - 24.0f) > 1.0f);

        // Two labels next to each other
        bench.main.wires.at(other).bend_points = {{24, -19}, {24, 0}, {40, 0}, {40, 21}};
        bench.main.wires.at(other).label = "Other";
        bench.Build();
        const glm::vec2 distance = glm::abs(Find_text("Data")->pos - Find_text("Other")->pos);
        Check("They are not on top of each other", distance.x > 2.0f || distance.y > 0.8f);

        // Everything is full: it is still there
        for (int x = -10; x < 60; x += 4) {
            for (int y = -30; y < 40; y += 4) {
                bench.Add(ComponentType::AND, {x, y});
            }
        }
        bench.Build();
        Check("The label never disappears", Find_text("Data") != nullptr);
    }

    void Test_screen_picture() {
        using dCircuit::ScreenColor;
        Project project;
        dCircuit::Component screen;
        screen.type = ComponentType::SCREEN;
        screen.settings = dCircuit::ScreenSettings{7, 6, ScreenColor::BLACK_WHITE, 20}; // 128 x 64 pixels
        Check("The box", circuit::Get_size(project, screen) == dCircuit::GridPos{24, 12});
        render::CanvasArea area = render::Get_screen_area(project, screen);
        Check("The picture is right of the pins", area.pos == glm::vec2(3, 1) && area.size == glm::vec2(20, 10));
        screen.rotation = Rotation::down; // The pins are above it now
        area = render::Get_screen_area(project, screen);
        Check("It is turned", area.pos == glm::vec2(1, 3) && area.size == glm::vec2(10, 20));
        screen.rotation = Rotation::left; // The pins are on the right
        Check("It is upside down", render::Get_screen_area(project, screen).pos == glm::vec2(1, 1));
        screen.rotation = Rotation::right;
        screen.settings = dCircuit::ScreenSettings{8, 2, ScreenColor::BLACK_WHITE, 16}; // Not as high as the pins
        area = render::Get_screen_area(project, screen);
        Check("A flat one is in the middle", circuit::Get_size(project, screen) == dCircuit::GridPos{20, 6} && area.pos.y == 2.875f && area.size.y == 0.25f);

        const auto is_color = [](ScreenColor type, std::uint32_t value, const render::Color& color) { return Is_same(render::Get_screen_color(type, value), color); };
        Check("Black and white", is_color(ScreenColor::BLACK_WHITE, 0, {0, 0, 0}) && is_color(ScreenColor::BLACK_WHITE, 1, {255, 255, 255}));
        Check("Grayscale", is_color(ScreenColor::GRAYSCALE, 100, {100, 100, 100}));
        Check("Simple color", is_color(ScreenColor::SIMPLE_COLOR, 0xF80, {255, 136, 0}) && is_color(ScreenColor::SIMPLE_COLOR, 0xFFF, {255, 255, 255}));
        Check("True color", is_color(ScreenColor::TRUE_COLOR, 0x123456, {0x12, 0x34, 0x56}));
    }

    // Every key with its label, also when the keypad is turned
    void Test_keypad() {
        Bench bench;
        dCircuit::KeypadSettings settings;
        settings.keys = "1 2 3\nEnter";
        const ComponentId keypad = Add_component(bench.main, ComponentType::KEYPAD, {0, 0}, settings, "Input");
        Get_drawn_texts().clear();
        bench.Build();
        for (const std::string text : {"1", "2", "3", "Enter", "read", "code", "valid", "Input"}) {
            Check("It draws \"" + text + "\"", Find_text(text) != nullptr);
        }
        Check("A long label fits on its key", Find_text("Enter")->max_width < static_cast<float>(settings.key_size));

        const std::vector<render::CanvasArea> keys = render::Get_key_areas(bench.main.components.at(keypad));
        Check_equal("One area per key", keys.size(), 4);
        Check("The label is on its key", keys[3].Contains(Find_text("Enter")->pos) && !keys[0].Contains(Find_text("Enter")->pos));

        bench.main.components.at(keypad).rotation = Rotation::down;
        Get_drawn_texts().clear();
        bench.Build();
        const std::vector<render::CanvasArea> turned = render::Get_key_areas(bench.main.components.at(keypad));
        Check("Turned: the label is still on its key", turned[0].Contains(Find_text("1")->pos) && Find_text("1")->rotation == Rotation::down);
        Check("Turned: the rows go from right to left", turned[0].pos.x > turned[3].pos.x);
    }

    // Switches, lamps and displays while the simulation runs
    void Test_live() {
        Bench bench;
        const auto build = [&](ComponentType type, std::uint64_t value, int bit_width, Rotation rotation = Rotation::right) {
            dCircuit::Component component;
            component.type = type;
            component.label = "Pin";
            component.rotation = rotation;
            Get_drawn_texts().clear();
            const glm::vec2 size = rotation == Rotation::right ? glm::vec2(4, 2) : glm::vec2(2, 4);
            return render::Build_live_scene({render::LiveComponent{&component, {0, 0}, size, value, bit_width}}, bench.font);
        };
        for (int i = 0; i < static_cast<int>(ComponentType::COUNT); i++) {
            const ComponentType type = static_cast<ComponentType>(i);
            if (!render::Is_live(type)) {
                continue;
            }
            const std::string name(dCircuit::component_type_names[static_cast<std::size_t>(i)]);
            const render::CanvasScene off = build(type, 0, 1);
            const render::CanvasScene on = build(type, 1, 1);
            const bool looks_different = type == ComponentType::NUMBER_DISPLAY
                || !std::equal(off.shapes.begin(), off.shapes.end(), on.shapes.begin(), on.shapes.end(), [](const auto& a, const auto& b) {
                    return Is_same(a.fill_color, b.fill_color) && a.pos == b.pos;
                });
            Check(name + " looks different when it is on", looks_different);
        }
        build(ComponentType::NUMBER_DISPLAY, 123, 8);
        Check("The display shows the number", Find_text("123") != nullptr);
        build(ComponentType::SWITCH, 42, 8, Rotation::down);
        Check("A big switch shows its number, rotated", Find_text("42") != nullptr && Find_text("42")->rotation == Rotation::down && Find_text("42")->max_width == 3.0f);
        build(ComponentType::MODULE_INPUT, 7, 4);
        Check("A module pin shows both", Find_text("Pin = 7") != nullptr);
        std::set<ComponentType> live_types;
        for (int i = 0; i < static_cast<int>(ComponentType::COUNT); i++) {
            if (render::Is_live(static_cast<ComponentType>(i))) {
                live_types.insert(static_cast<ComponentType>(i));
            }
        }
        using enum ComponentType;
        Check("What is drawn again all the time", live_types == std::set{SWITCH, BUTTON, LAMP, NUMBER_DISPLAY, CLOCK, MODULE_INPUT, MODULE_OUTPUT});
        Check("The round ones stay round when they are wide", build(LAMP, 0, 1).shapes.at(0).corner_radius < 1.0f && build(LAMP, 0, 1).shapes.at(0).corner_radius > 0.5f);

        const render::Color on = render::Get_signal_color(5, true);
        Check("On is green", on.g > on.r && on.g > on.b && Is_same(on, render::Get_signal_color(1, false)));
        Check("Off is not", !Is_same(render::Get_signal_color(0, true), on) && !Is_same(render::Get_signal_color(0, false), on));
        Check("No color is transparent", render::Get_cable_color(dCircuit::CableColor::NONE).a == 0);
        for (int i = 1; i < static_cast<int>(dCircuit::CableColor::COUNT); i++) {
            for (int k = 1; k < i; k++) {
                Check("All colors are different", !Is_same(render::Get_cable_color(static_cast<dCircuit::CableColor>(i)), render::Get_cable_color(static_cast<dCircuit::CableColor>(k))));
            }
        }
    }
}


std::vector<Test> Get_scene_tests() {
    return {
        {"Drawing: all components", Test_all_components},
        {"Drawing: texts", Test_texts},
        {"Drawing: wires", Test_wires},
        {"Drawing: rotated components", Test_rotations},
        {"Drawing: inputs of gates", Test_gate_inputs},
        {"Drawing: the delay inside of buffers", Test_delay_inside_buffers},
        {"Drawing: labels and dots of cables", Test_cable_details},
        {"Drawing: free places for labels", Test_label_places},
        {"Drawing: the picture of a screen", Test_screen_picture},
        {"Drawing: comments", Test_comments},
        {"Drawing: keypads", Test_keypad},
        {"Drawing: groups", Test_groups},
        {"Drawing: while dragging", Test_moving_scene},
        {"Drawing: while the simulation runs", Test_live}
    };
}
