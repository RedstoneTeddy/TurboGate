#include "scene_builder.hpp"

#include <algorithm>
#include <array>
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
#include "component_painter.hpp"

using dCircuit::Component;
using dCircuit::ComponentType;
using dCircuit::GridPos;
using dCircuit::PinDirection;
using dCircuit::PinInfo;
using render::BUS_COLOR;
using render::ERROR_COLOR;
using render::TEXT_COLOR;
using render::To_vec2;
using render::WIRE_COLOR;

// "Library-private" functions
namespace {
    const float WIRE_THICKNESS = 0.2f;
    const float BUS_THICKNESS = 0.4f;
    const float CABLE_LABEL_SIZE = 0.9f;
    const std::size_t MAX_WIRES_FOR_JUNCTIONS = 100; // More wires at one output would take too long

    float Get_thickness(int bit_width) {
        return bit_width == 1 ? WIRE_THICKNESS : BUS_THICKNESS;
    }

    render::Color Get_wire_color(int bit_width) {
        return bit_width == 1 ? WIRE_COLOR : BUS_COLOR;
    }

    /**
     * @brief Builds the scene of one module, and is thrown away after that.
     *
     * The ComponentPainter draws the components, and this class does everything with signals and wires.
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
            if (!this->bounds.Is_empty()) {
                this->scene.min = this->bounds.min;
                this->scene.max = this->bounds.max;
            }
            return std::move(this->scene);
        }

        struct KnownPin { // Where a wire starts or ends
            GridPos pos;
            int bit_width = 1;
            std::uint32_t signal = 0;
        };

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

        void Add_line(const glm::vec2& start, const glm::vec2& end, float thickness, const render::Color& color, std::uint32_t signal, const render::Color& stripe_color) {
            this->scene.lines.push_back(render::LineInstance{start, end, thickness, color, signal, stripe_color});
        }



        // Components
        void Add_component(const Component& component) {
            if (component.type == ComponentType::GROUP) {
                this->groups.push_back(&component);
                return;
            }
            const std::vector<PinInfo> pins = circuit::Get_pins(this->project, component);
            const auto number = this->instance_numbers.find(component.id);
            this->painter.Add_component(component, pins, number == this->instance_numbers.end() ? 0 : number->second);
            for (const PinInfo& pin : pins) {
                const std::uint32_t signal = this->Get_signal(pin.ref, pin.bit_width);
                this->painter.Add_pin(component, pin, signal);
                this->Remember_pin(pin, signal);
            }
        }

        // So the wires know where they start and end
        void Remember_pin(const PinInfo& pin, std::uint32_t signal) {
            auto& pin_lookup = pin.ref.direction == PinDirection::INPUT ? this->input_pins : this->output_pins;
            pin_lookup[dCircuit::Get_pin_key(pin.ref)] = KnownPin{pin.pos, pin.bit_width, signal};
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
                this->painter.Add_group(*group);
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
                    this->bounds.Add(To_vec2(point));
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
                this->font.Add_text(this->scene.glyphs, label, middle - glm::vec2(0.0f, 0.7f), CABLE_LABEL_SIZE, render::TextAlignment::CENTER, TEXT_COLOR, max_width);
            } else {
                this->font.Add_text(this->scene.glyphs, label, middle + glm::vec2(0.5f, 0.0f), CABLE_LABEL_SIZE, render::TextAlignment::LEFT, TEXT_COLOR, 8.0f);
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
        render::Bounds bounds;
        render::ComponentPainter painter{this->project, this->font, this->scene, this->bounds};
        std::vector<const Component*> groups;

        std::unordered_map<dCircuit::ComponentId, int> instance_numbers;

        // All with dCircuit::Get_pin_key
        std::unordered_map<std::uint64_t, KnownPin> input_pins;
        std::unordered_map<std::uint64_t, KnownPin> output_pins;
        std::unordered_map<std::uint64_t, dCircuit::PinRef> wire_sources; // Input pin -> the output it is connected to
        std::unordered_map<std::uint64_t, std::uint32_t> output_signals; // Output pin -> number of the signal
        std::unordered_map<std::uint64_t, std::uint32_t> input_signals; // The same for inputs without a wire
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
