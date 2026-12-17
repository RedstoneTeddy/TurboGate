#include "scene_builder.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "../circuit/instances.hpp"
#include "../circuit/pins.hpp"
#include "../circuit/validation.hpp"
#include "../circuit/wire_path.hpp"
#include "colors.hpp"
#include "sprites.hpp"

using dCircuit::Component;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::PinDirection;
using dCircuit::PinInfo;
using dCircuit::Rotation;
using render::BUS_COLOR;
using render::ERROR_COLOR;
using render::NO_COLOR;
using render::TEXT_COLOR;
using render::To_vec2;
using render::WIRE_COLOR;

// "Library-private" functions
namespace {
    const render::Color DARK = {48, 44, 46}; // Same color as the outline of the sprites
    const render::Color PIN_COLOR = {255, 255, 255};
    const render::Color PIN_TEXT_COLOR = {95, 95, 110};
    const render::Color BLOCK_COLOR = {240, 241, 245};
    const render::Color MODULE_COLOR = {222, 233, 250};
    const render::Color PORT_COLOR = {228, 244, 228};
    const render::Color MEMORY_COLOR = {250, 239, 218};
    const render::Color LAMP_COLOR = {255, 250, 205};

    const render::Color CABLE_BODY_COLOR = {74, 78, 96}; // Splitter and Merger
    const render::Color CABLE_TEXT_COLOR = {255, 255, 255};

    const render::Color COMMENT_COLOR = {255, 247, 196};
    const render::Color COMMENT_BORDER_COLOR = {205, 186, 110};

    const float WIRE_THICKNESS = 0.2f;
    const float BUS_THICKNESS = 0.4f;
    const float PIN_SIZE = 0.5f;
    const float TEXT_SIZE = 1.1f;
    const float PIN_TEXT_SIZE = 0.75f;
    const float CABLE_LABEL_SIZE = 0.9f;
    const std::size_t MAX_WIRES_FOR_JUNCTIONS = 100; // More wires at one output would take too long

    // The bubble of NAND, NOR, XNOR and NOT in the sprites: pixel 27 to 32, with 8 pixels per grid unit
    const glm::vec2 BUBBLE_POS(3.6875f, 2.0f);
    const float BUBBLE_SIZE = 0.4f;

    bool Has_bubble(ComponentType type) {
        return type == ComponentType::NAND || type == ComponentType::NOR || type == ComponentType::XNOR || type == ComponentType::NOT;
    }

    float Get_thickness(int bit_width) {
        return bit_width == 1 ? WIRE_THICKNESS : BUS_THICKNESS;
    }

    render::Color Get_wire_color(int bit_width) {
        return bit_width == 1 ? WIRE_COLOR : BUS_COLOR;
    }

    /**
     * @brief Builds the scene of one module, and is thrown away after that.
     *
     * The components come first. They remember where their pins are, so the wires can be added after them.
     */
    class SceneBuilder {
    public:
        // Without "moving", everything is built
        SceneBuilder(const dCircuit::Project& project, const dCircuit::Module& module, const render::Font& font, const dEditor::MovingParts* moving = nullptr)
            : project(project), module(module), font(font), moving(moving) {}

        render::CanvasScene Build() {
            const std::size_t wire_count = this->module.wires.size(); // Reserving the space first is a lot faster for huge modules
            this->wire_sources.reserve(wire_count);
            this->input_pins.reserve(wire_count);
            this->output_pins.reserve(this->module.components.size());
            this->output_signals.reserve(this->module.components.size());
            for (const auto& [id, wire] : this->module.wires) {
                this->wire_sources[dCircuit::Get_pin_key(wire.to)] = wire.from;
            }
            this->instance_numbers = circuit::Get_instance_numbers(this->module);
            std::vector<const dCircuit::Wire*> wires;
            wires.reserve(wire_count);
            for (const auto& [id, wire] : this->module.wires) {
                if (this->moving == nullptr || !this->moving->cables.contains(id)) {
                    wires.push_back(&wire);
                }
            }
            for (const auto& [id, component] : this->module.components) {
                if ((this->moving == nullptr || !this->moving->components.contains(id)) && circuit::Check_settings(component).empty()) {
                    this->Add_component(component);
                }
            }
            return this->Finish(wires);
        }

        // Never looks at the whole module, because this has to be fast
        render::CanvasScene Build_moving() {
            const auto& components = this->module.components;
            if (std::any_of(this->moving->components.begin(), this->moving->components.end(), [&](const auto id) { return components.at(id).type == ComponentType::MODULE; })) {
                this->instance_numbers = circuit::Get_instance_numbers(this->module);
            }
            std::vector<const dCircuit::Wire*> wires;
            std::unordered_set<dCircuit::ComponentId> neighbours; // They do not move, but the cables end there
            for (const dCircuit::WireId id : this->moving->cables) {
                const dCircuit::Wire& wire = this->module.wires.at(id);
                wires.push_back(&wire);
                this->wire_sources[dCircuit::Get_pin_key(wire.to)] = wire.from;
                for (const dCircuit::ComponentId component : {wire.from.component, wire.to.component}) {
                    if (!this->moving->components.contains(component) && components.contains(component)) {
                        neighbours.insert(component);
                    }
                }
            }
            for (const dCircuit::ComponentId id : this->moving->components) {
                if (circuit::Check_settings(components.at(id)).empty()) {
                    this->Add_component(components.at(id));
                }
            }
            for (const dCircuit::ComponentId id : neighbours) {
                if (circuit::Check_settings(components.at(id)).empty()) {
                    for (const PinInfo& pin : circuit::Get_pins(this->project, components.at(id))) {
                        this->Remember_pin(pin, this->Get_signal(pin.ref, pin.bit_width));
                    }
                }
            }
            return this->Finish(wires);
        }

    private:
        render::CanvasScene Finish(const std::vector<const dCircuit::Wire*>& wires) {
            this->Add_groups();
            this->Add_wires(wires);
            if (this->min.x <= this->max.x) { // Not true if the module is empty
                this->scene.min = this->min;
                this->scene.max = this->max;
            }
            return std::move(this->scene);
        }

        struct KnownPin { // Where a wire starts or ends
            GridPos pos;
            int bit_width = 1;
            std::uint32_t signal = 0;
        };

        // Where is this position of an unrotated component on the canvas?
        static glm::vec2 To_canvas(const Component& component, const glm::vec2& size, const glm::vec2& pos) {
            const glm::vec2 corner = To_vec2(component.pos);
            switch (component.rotation) { // Like in circuit/pins.cpp, but the positions are not always on the grid
                case Rotation::down: return corner + glm::vec2(size.y - pos.y, pos.x);
                case Rotation::left: return corner + size - pos;
                case Rotation::up: return corner + glm::vec2(pos.y, size.x - pos.x);
                case Rotation::right:
                case Rotation::COUNT:
                    break;
            }
            return corner + pos;
        }

        void Add_to_bounds(const glm::vec2& pos) {
            this->min = glm::min(this->min, pos);
            this->max = glm::max(this->max, pos);
        }

        // The number of the signal at this pin. All pins connected to the same output have the same one.
        std::uint32_t Get_signal(const dCircuit::PinRef& pin, int bit_width) {
            dCircuit::PinRef source = pin;
            if (pin.direction == PinDirection::INPUT) {
                const auto wire = this->wire_sources.find(dCircuit::Get_pin_key(pin));
                if (wire != this->wire_sources.end()) {
                    source = wire->second;
                }
            }
            auto& signals = source.direction == PinDirection::OUTPUT ? this->output_signals : this->input_signals;
            const auto [signal, is_new] = signals.try_emplace(dCircuit::Get_pin_key(source), static_cast<std::uint32_t>(this->scene.signals.size() + 1));
            if (is_new) {
                this->scene.signals.push_back(render::SceneSignal{PinInfo{source, {}, bit_width, ""}, false});
            }
            return signal->second;
        }

        void Add_line(const glm::vec2& start, const glm::vec2& end, float thickness, const render::Color& color, std::uint32_t signal = 0, const render::Color& stripe_color = NO_COLOR) {
            this->scene.lines.push_back(render::LineInstance{start, end, thickness, color, signal, stripe_color});
        }

        void Add_text(const std::string& text, const glm::vec2& pos, float size, render::TextAlignment alignment, const render::Color& color, float max_width, Rotation rotation = Rotation::right) {
            this->font.Add_text(this->scene.glyphs, text, pos, size, alignment, color, max_width, rotation);
        }



        // Components
        void Add_component(const Component& component) {
            if (component.type == ComponentType::GROUP) {
                this->groups.push_back(&component);
                return;
            }
            if (component.type == ComponentType::COMMENT) {
                this->Add_comment(component);
                return;
            }
            const std::vector<PinInfo> pins = circuit::Get_pins(this->project, component);
            const glm::vec2 size = To_vec2(circuit::Get_size(this->project, component));
            const bool is_turned = dCircuit::Is_turned(component.rotation);
            const glm::vec2 canvas_size = is_turned ? glm::vec2(size.y, size.x) : size;
            const glm::vec2 corner = To_vec2(component.pos);
            this->Add_to_bounds(corner);
            this->Add_to_bounds(is_turned ? To_canvas(component, size, {0.0f, -1.5f}) : corner - glm::vec2(0.0f, 1.5f)); // With space for the title
            this->Add_to_bounds(corner + canvas_size);

            std::string title = component.label;
            if (const auto sprite = render::Get_sprite(component.type)) {
                const auto* gate = std::get_if<dCircuit::GateSettings>(&component.settings); // nullptr = a meter
                if (gate != nullptr) {
                    this->Add_gate_lines(component, size);
                }
                this->scene.sprites.push_back(render::SpriteInstance{corner, canvas_size, *sprite, static_cast<std::uint32_t>(component.rotation)});
                if (gate != nullptr && gate->delay != 1) {
                    const std::string delay_text = std::to_string(gate->delay) + " ticks";
                    title = title.empty() ? delay_text : title + " (" + delay_text + ")";
                }
            } else if (std::holds_alternative<dCircuit::CableSettings>(component.settings)) {
                this->Add_cable_component(component, size, pins);
            } else {
                title = this->Add_block(component, corner, canvas_size, pins);
            }
            if (!title.empty()) {
                // Above the component. If it is turned, the pins are there, so then the title is turned too.
                const glm::vec2 title_pos = is_turned ? To_canvas(component, size, {size.x * 0.5f, -0.75f}) : corner + glm::vec2(size.x * 0.5f, -0.75f);
                this->Add_text(title, title_pos, TEXT_SIZE, render::TextAlignment::CENTER, TEXT_COLOR, std::max(size.x * 2.0f, 8.0f), component.rotation);
            }

            for (const PinInfo& pin : pins) {
                this->Add_pin(component, size, pin);
            }
        }

        void Add_pin(const Component& component, const glm::vec2& size, const PinInfo& pin) {
            const std::uint32_t signal = this->Get_signal(pin.ref, pin.bit_width);
            if (Has_bubble(component.type) && pin.ref.direction == PinDirection::OUTPUT) {
                // The bubble in the sprite already looks like a pin. It only gets filled while the simulation runs.
                this->scene.pins.push_back(render::Make_circle(To_canvas(component, size, BUBBLE_POS), BUBBLE_SIZE, 0.0f, NO_COLOR, NO_COLOR, signal));
            } else {
                const bool is_bus = pin.bit_width > 1;
                this->scene.pins.push_back(render::Make_circle(To_vec2(pin.pos), is_bus ? PIN_SIZE * 1.3f : PIN_SIZE, 0.1f, PIN_COLOR, is_bus ? BUS_COLOR : DARK, signal));
            }
            this->Add_to_bounds(To_vec2(pin.pos));
            this->Remember_pin(pin, signal);
        }

        void Add_comment(const Component& comment) {
            const glm::vec2 corner = To_vec2(comment.pos);
            const glm::vec2 size = To_vec2(circuit::Get_size(this->project, comment));
            this->scene.shapes.push_back(render::ShapeInstance{corner, size, 0.2f, 0.12f, COMMENT_COLOR, COMMENT_BORDER_COLOR});
            this->Add_to_bounds(corner);
            this->Add_to_bounds(corner + size);

            const std::vector<std::string> lines = circuit::Split_lines(comment.label);
            float y = (size.y - static_cast<float>(lines.size()) * circuit::COMMENT_LINE_HEIGHT) * 0.5f;
            for (const std::string& line : lines) {
                const glm::vec2 pos = corner + glm::vec2(circuit::COMMENT_MARGIN, y + circuit::COMMENT_LINE_HEIGHT * 0.5f);
                this->Add_text(line, pos, circuit::COMMENT_TEXT_SIZE, render::TextAlignment::LEFT, TEXT_COLOR, size.x - 2.0f * circuit::COMMENT_MARGIN);
                y += circuit::COMMENT_LINE_HEIGHT;
            }
        }

        // So the wires know where they start and end
        void Remember_pin(const PinInfo& pin, std::uint32_t signal) {
            auto& pin_lookup = pin.ref.direction == PinDirection::INPUT ? this->input_pins : this->output_pins;
            pin_lookup[dCircuit::Get_pin_key(pin.ref)] = KnownPin{pin.pos, pin.bit_width, signal};
        }

        // The sprites only have lines for 1 or 2 inputs. Everything else is drawn here, below the sprite.
        void Add_gate_lines(const Component& component, const glm::vec2& size) {
            const float back_x = 0.5f; // The back of the gate in the sprite
            const float line_width = 0.25f;
            const int input_count = std::get<dCircuit::GateSettings>(component.settings).input_count;
            if (input_count < 3) {
                return;
            }

            const int half = input_count / 2;
            const float middle = size.y * 0.5f;
            for (int y = -half; y <= half; y++) {
                if (y == 0 && input_count % 2 == 0) {
                    continue; // No pin in the middle
                }
                const float pin_y = middle + static_cast<float>(y);
                const float end_x = y == 0 ? 1.1f : back_x; // The back of an OR is curved, so this line is longer
                this->Add_line(To_canvas(component, size, {0.0f, pin_y}), To_canvas(component, size, {end_x, pin_y}), line_width, DARK);
            }
            if (input_count > 3) { // Make the back longer, so it reaches all inputs
                const float back_top = middle - static_cast<float>(half);
                const float back_bottom = middle + static_cast<float>(half);
                this->Add_line(To_canvas(component, size, {back_x, back_top}), To_canvas(component, size, {back_x, 0.6f}), line_width, DARK);
                this->Add_line(To_canvas(component, size, {back_x, size.y - 0.6f}), To_canvas(component, size, {back_x, back_bottom}), line_width, DARK);
            }
        }

        // SPLITTER and MERGER: a solid block. The numbers of the bits are in the middle of it, next to their pins.
        void Add_cable_component(const Component& component, const glm::vec2& size, const std::vector<PinInfo>& pins) {
            const float space = 0.25f; // Above the first and below the last pin
            const glm::vec2 corner = To_canvas(component, size, {0.0f, space});
            const glm::vec2 other_corner = To_canvas(component, size, {size.x, size.y - space});
            const glm::vec2 min = glm::min(corner, other_corner);
            this->scene.shapes.push_back(render::ShapeInstance{min, glm::abs(corner - other_corner), 0.3f, 0.15f, CABLE_BODY_COLOR, DARK});

            const PinDirection part_direction = component.type == ComponentType::SPLITTER ? PinDirection::OUTPUT : PinDirection::INPUT;
            for (const PinInfo& pin : pins) {
                if (pin.ref.direction != part_direction) {
                    continue;
                }
                const glm::vec2 middle = To_canvas(component, size, {size.x * 0.5f, static_cast<float>(pin.ref.pin) + 1.0f});
                this->Add_text(pin.name, middle, PIN_TEXT_SIZE, render::TextAlignment::CENTER, CABLE_TEXT_COLOR, size.x - 0.75f, component.rotation);
            }
        }

        void Add_groups() {
            const auto get_area = [](const Component* group) {
                const auto& settings = std::get<dCircuit::GroupSettings>(group->settings);
                return static_cast<std::int64_t>(settings.width) * settings.height;
            };
            std::sort(this->groups.begin(), this->groups.end(), [&](const Component* left, const Component* right) { // Small ones in front of big ones
                return std::tuple(get_area(right), left->id) < std::tuple(get_area(left), right->id);
            });
            for (const Component* group : this->groups) {
                const auto& settings = std::get<dCircuit::GroupSettings>(group->settings);
                const glm::vec2 pos = To_vec2(group->pos);
                const glm::vec2 size(settings.width, settings.height);
                const float title_height = static_cast<float>(circuit::Get_group_title_height({settings.width, settings.height}));
                const bool has_color = settings.color != dCircuit::CableColor::NONE;
                const auto get_color = [&](std::uint8_t alpha) {
                    render::Color color = has_color ? render::Get_cable_color(settings.color) : WIRE_COLOR;
                    color.a = alpha;
                    return color;
                };
                this->scene.groups.push_back(render::ShapeInstance{pos, size, 0.5f, 0.15f, get_color(45), get_color(220)});
                this->scene.groups.push_back(render::ShapeInstance{pos, glm::vec2(size.x, title_height), 0.5f, 0.0f, get_color(100), get_color(100)});
                this->font.Add_text(this->scene.group_titles, group->label, pos + glm::vec2(0.35f, 0.5f) * title_height, title_height * 0.65f,
                                    render::TextAlignment::LEFT, TEXT_COLOR, size.x - 0.7f * title_height);
                this->Add_to_bounds(pos);
                this->Add_to_bounds(pos + size);
            }
        }

        // Everything that is just a box. "size" is with rotation. Returns the title, which is drawn above it.
        std::string Add_block(const Component& component, const glm::vec2& corner, const glm::vec2& size, const std::vector<PinInfo>& pins) {
            const bool is_turned = dCircuit::Is_turned(component.rotation);
            const float width = is_turned ? size.y : size.x; // Along the text
            std::string title = component.label;
            std::string text; // Inside of the box
            render::Color color = BLOCK_COLOR;
            float radius = 0.3f;

            switch (component.type) {
                case ComponentType::CONSTANT:
                    text = std::to_string(std::get<dCircuit::ConstantSettings>(component.settings).value);
                    break;
                case ComponentType::CLOCK: text = "Clock"; break;
                case ComponentType::SWITCH: text = "Switch"; break;
                case ComponentType::BUTTON: text = "Button"; break;
                case ComponentType::LAMP:
                    text = "Lamp";
                    color = LAMP_COLOR;
                    radius = std::min(size.x, size.y) * 0.5f;
                    break;
                case ComponentType::NUMBER_DISPLAY: text = "Number"; break;
                case ComponentType::MODULE_INPUT:
                case ComponentType::MODULE_OUTPUT:
                    text = component.label.empty() ? "?" : component.label;
                    title = "";
                    color = PORT_COLOR;
                    radius = std::min(size.x, size.y) * 0.5f;
                    break;
                case ComponentType::RAM:
                case ComponentType::ROM: {
                    const auto& settings = std::get<dCircuit::MemorySettings>(component.settings);
                    const std::string name = component.type == ComponentType::RAM ? "RAM " : "ROM ";
                    const std::string memory_size = name + std::to_string(1 << settings.address_bits) + " x " + std::to_string(settings.data_bits);
                    title = title.empty() ? memory_size : title + " (" + memory_size + ")";
                    color = MEMORY_COLOR;
                    break;
                }
                case ComponentType::MODULE: {
                    const auto number = this->instance_numbers.find(component.id);
                    title = circuit::Get_instance_title(this->project, component, number == this->instance_numbers.end() ? 0 : number->second);
                    color = MODULE_COLOR;
                    break;
                }
                default: break; // Has its own function
            }

            this->scene.shapes.push_back(render::ShapeInstance{corner, size, radius, 0.2f, color, DARK});
            if (!text.empty()) {
                this->Add_text(text, corner + size * 0.5f, TEXT_SIZE * 0.9f, render::TextAlignment::CENTER, TEXT_COLOR, width - 1.0f, component.rotation);
            }

            this->Add_pin_names(component, corner, width * 0.5f - 0.8f, pins);
            return title;
        }

        // Inside of the box, next to the pin
        void Add_pin_names(const Component& component, const glm::vec2& corner, float max_width, const std::vector<PinInfo>& pins) {
            for (const PinInfo& pin : pins) {
                const glm::vec2 pos = To_vec2(pin.pos);
                if (dCircuit::Is_turned(component.rotation)) { // The text goes from the inputs to the outputs, like always
                    const bool is_input = pin.ref.direction == PinDirection::INPUT;
                    const float to_outputs = component.rotation == Rotation::down ? 1.0f : -1.0f;
                    const glm::vec2 offset(0.0f, is_input ? 0.5f * to_outputs : -0.5f * to_outputs);
                    this->Add_text(pin.name, pos + offset, PIN_TEXT_SIZE, is_input ? render::TextAlignment::LEFT : render::TextAlignment::RIGHT, PIN_TEXT_COLOR, max_width, component.rotation);
                } else if (pos.x == corner.x) { // On the left border
                    this->Add_text(pin.name, pos + glm::vec2(0.5f, 0.0f), PIN_TEXT_SIZE, render::TextAlignment::LEFT, PIN_TEXT_COLOR, max_width);
                } else {
                    this->Add_text(pin.name, pos - glm::vec2(0.5f, 0.0f), PIN_TEXT_SIZE, render::TextAlignment::RIGHT, PIN_TEXT_COLOR, max_width);
                }
            }
        }



        // Wires
        void Add_wires(const std::vector<const dCircuit::Wire*>& wires) {
            struct OutputWires {
                int bit_width = 1;
                std::uint32_t signal = 0;
                std::vector<std::vector<GridPos>> paths;
                std::string label;
            };
            std::unordered_map<std::uint64_t, OutputWires> outputs;
            outputs.reserve(std::min(wires.size(), this->module.components.size()));

            for (const dCircuit::Wire* wire_pointer : wires) {
                const dCircuit::Wire& wire = *wire_pointer;
                const auto from = this->output_pins.find(dCircuit::Get_pin_key(wire.from));
                const auto to = this->input_pins.find(dCircuit::Get_pin_key(wire.to));
                if (from == this->output_pins.end() || to == this->input_pins.end()) {
                    continue; // Nobody knows where this wire ends. It is in the list of problems.
                }
                const int bit_width = from->second.bit_width;
                const bool is_broken = bit_width != to->second.bit_width;
                const bool has_gray_stripes = bit_width == 1 || wire.color != dCircuit::CableColor::NONE; // Blue on blue would be invisible
                const render::Color color = is_broken ? ERROR_COLOR : Get_wire_color(has_gray_stripes ? 1 : bit_width);

                const std::uint32_t signal = from->second.signal;
                if (wire.color != dCircuit::CableColor::NONE) {
                    this->scene.signals[signal - 1].has_cable_color = true;
                }
                std::vector<GridPos> path = circuit::Get_wire_path(from->second.pos, to->second.pos, wire.bend_points);
                for (std::size_t i = 0; i + 1 < path.size(); i++) {
                    this->Add_line(To_vec2(path[i]), To_vec2(path[i + 1]), Get_thickness(bit_width), color, signal, render::Get_cable_color(wire.color));
                }
                for (const GridPos& point : path) {
                    this->Add_to_bounds(To_vec2(point));
                }
                OutputWires& output = outputs[dCircuit::Get_pin_key(wire.from)];
                output.bit_width = bit_width;
                output.signal = signal;
                output.label = wire.label;
                output.paths.push_back(std::move(path));
            }

            for (const auto& [pin, output] : outputs) {
                if (output.paths.size() > 1 && output.paths.size() <= MAX_WIRES_FOR_JUNCTIONS) {
                    this->Add_junctions(output.paths, output.bit_width, output.signal);
                }
                if (!output.label.empty()) {
                    this->Add_cable_label(output.label, output.paths);
                }
            }
        }

        // Writes the label once, next to the longest straight piece of the whole cable
        void Add_cable_label(const std::string& label, const std::vector<std::vector<GridPos>>& paths) {
            dEditor::Rectangle best{{0, 0}, {0, 0}};
            int best_score = 0;
            for (const std::vector<GridPos>& path : paths) {
                for (std::size_t i = 0; i + 1 < path.size(); i++) {
                    dEditor::Rectangle line; // Without any height or without any width
                    line.Add(path[i], path[i + 1]);
                    const int score = line.Get_size().x * 2 + line.Get_size().y; // Text fits better to horizontal lines
                    if (std::tie(score, line.min.y, line.min.x) > std::tie(best_score, best.min.y, best.min.x)) {
                        best = line;
                        best_score = score;
                    }
                }
            }
            const glm::vec2 middle = (To_vec2(best.min) + To_vec2(best.max)) * 0.5f;
            if (best.min.y == best.max.y) {
                const float max_width = std::max(static_cast<float>(best.Get_size().x), 6.0f);
                this->Add_text(label, middle - glm::vec2(0.0f, 0.7f), CABLE_LABEL_SIZE, render::TextAlignment::CENTER, TEXT_COLOR, max_width);
            } else {
                this->Add_text(label, middle + glm::vec2(0.5f, 0.0f), CABLE_LABEL_SIZE, render::TextAlignment::LEFT, TEXT_COLOR, 8.0f);
            }
        }

        // Draws a dot where wires of the same output split up. Without it, this looks like two wires crossing each other.
        void Add_junctions(const std::vector<std::vector<GridPos>>& paths, int bit_width, std::uint32_t signal) {
            std::set<std::pair<int, int>> points;
            for (const auto& path : paths) {
                for (std::size_t i = 1; i + 1 < path.size(); i++) { // Without the pins
                    points.insert({path[i].x, path[i].y});
                }
            }

            const render::Color color = Get_wire_color(bit_width);
            for (const auto& [x, y] : points) {
                if (Count_directions(paths, GridPos{x, y}) >= 3) {
                    this->scene.pins.push_back(render::Make_circle(glm::vec2(x, y), Get_thickness(bit_width) * 2.6f, 0.0f, color, color, signal));
                }
            }
        }

        // In how many of the 4 directions does this cable go from here?
        static std::ptrdiff_t Count_directions(const std::vector<std::vector<GridPos>>& paths, const GridPos& point) {
            std::array<bool, 4> has_line = {}; // Right, left, down, up
            for (const std::vector<GridPos>& path : paths) {
                for (std::size_t i = 0; i + 1 < path.size(); i++) {
                    dEditor::Rectangle line;
                    line.Add(path[i], path[i + 1]);
                    if (point.x < line.min.x || point.x > line.max.x || point.y < line.min.y || point.y > line.max.y) {
                        continue; // The point is not on this line
                    }
                    has_line[0] = has_line[0] || line.max.x > point.x;
                    has_line[1] = has_line[1] || line.min.x < point.x;
                    has_line[2] = has_line[2] || line.max.y > point.y;
                    has_line[3] = has_line[3] || line.min.y < point.y;
                }
            }
            return std::count(has_line.begin(), has_line.end(), true);
        }

        const dCircuit::Project& project;
        const dCircuit::Module& module;
        const render::Font& font;
        const dEditor::MovingParts* moving; // Or nullptr
        render::CanvasScene scene;
        std::vector<const Component*> groups;

        std::unordered_map<dCircuit::ComponentId, int> instance_numbers;

        // All with dCircuit::Get_pin_key
        std::unordered_map<std::uint64_t, KnownPin> input_pins;
        std::unordered_map<std::uint64_t, KnownPin> output_pins;
        std::unordered_map<std::uint64_t, dCircuit::PinRef> wire_sources; // Input pin -> the output it is connected to
        std::unordered_map<std::uint64_t, std::uint32_t> output_signals; // Output pin -> number of the signal
        std::unordered_map<std::uint64_t, std::uint32_t> input_signals; // The same for inputs without a wire

        glm::vec2 min{std::numeric_limits<float>::max()};
        glm::vec2 max{std::numeric_limits<float>::lowest()};
    };
}


namespace render {

    CanvasScene Build_scene(const dCircuit::Project& project, const dCircuit::Module& module, const Font& font) {
        return SceneBuilder(project, module, font).Build();
    }

    CanvasScene Build_scene_without(const dCircuit::Project& project, const dCircuit::Module& module, const Font& font, const dEditor::MovingParts& moving) {
        return SceneBuilder(project, module, font, &moving).Build();
    }

    CanvasScene Build_moving_scene(const dCircuit::Project& project, const dCircuit::Module& module, const Font& font, const dEditor::MovingParts& moving) {
        return SceneBuilder(project, module, font, &moving).Build_moving();
    }
}
