#include "cable_labels.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <tuple>
#include <unordered_map>

#include "colors.hpp"

using dCircuit::GridPos;
using render::CableLabel;
using render::CanvasScene;
using render::To_vec2;

// "Library-private" functions
namespace {
    const float LABEL_SIZE = 0.9f;
    const float LABEL_HEIGHT = 0.8f;       // Of the letters
    const float CELL_SIZE = 8.0f;          // Only things in the same cell are compared with each other
    const float WIRE_WEIGHT = 3.0f;        // Wires are thin, but a label on top of one is hard to read
    const std::size_t MAX_LINES = 8;       // Only the best straight pieces of every cable are tried
    const std::array<float, 7> PLACES = {0.5f, 0.375f, 0.625f, 0.25f, 0.75f, 0.125f, 0.875f}; // Along the line. The middle is the best one

    struct Box {
        glm::vec2 min;
        glm::vec2 max;
    };

    struct Line { // A straight piece of a cable
        GridPos min;
        GridPos max;
        bool operator==(const Line& other) const = default;
        int Get_score() const { return (this->max.x - this->min.x) * 2 + (this->max.y - this->min.y); } // Text fits better to horizontal lines
    };

    struct Candidate { // One possible place for a label
        glm::vec2 pos;
        render::TextAlignment alignment = render::TextAlignment::CENTER;
        float max_width = 0.0f;
        Box box;
    };

    /**
     * @brief Knows what is in the scene close to the labels. Everything else is skipped, so a few labels in a huge module are fast.
     */
    class Surroundings {
    public:
        void Add_area(const Box& box) { // First call this for everything that "Get_covered" will need
            For_every_cell(box, [this](std::uint64_t key, const Box&) { this->cells.try_emplace(key); });
        }

        void Add(const Box& box, float weight) {
            For_every_cell(box, [&](std::uint64_t key, const Box&) {
                if (const auto cell = this->cells.find(key); cell != this->cells.end()) {
                    cell->second.push_back(Item{box, weight});
                }
            });
        }

        // How much of the scene would be behind this box? 0 = it is a free place
        float Get_covered(const Box& box) const {
            float covered = 0.0f;
            For_every_cell(box, [&](std::uint64_t key, const Box& cell_box) {
                for (const Item& item : this->cells.at(key)) { // Only the part in this cell, so nothing is counted twice
                    const glm::vec2 size = glm::min(glm::min(box.max, item.box.max), cell_box.max) - glm::max(glm::max(box.min, item.box.min), cell_box.min);
                    if (size.x > 0.0f && size.y > 0.0f) {
                        covered += size.x * size.y * item.weight;
                    }
                }
            });
            return covered;
        }

    private:
        struct Item {
            Box box;
            float weight = 1.0f;
        };

        static void For_every_cell(const Box& box, const std::function<void(std::uint64_t, const Box&)>& function) {
            const auto get_cell = [](float pos) { return static_cast<std::int32_t>(std::floor(pos / CELL_SIZE)); };
            for (std::int32_t y = get_cell(box.min.y); y <= get_cell(box.max.y); y++) {
                for (std::int32_t x = get_cell(box.min.x); x <= get_cell(box.max.x); x++) {
                    const std::uint64_t key = static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32 | static_cast<std::uint32_t>(y);
                    const glm::vec2 corner = glm::vec2(x, y) * CELL_SIZE;
                    function(key, Box{corner, corner + CELL_SIZE});
                }
            }
        }

        std::unordered_map<std::uint64_t, std::vector<Item>> cells;
    };

    // The longest straight pieces of the cable, the best one first
    std::vector<Line> Get_best_lines(const CableLabel& label) {
        std::vector<Line> lines;
        for (const std::vector<GridPos>& path : label.paths) {
            for (std::size_t i = 0; i + 1 < path.size(); i++) {
                const GridPos& a = path[i];
                const GridPos& b = path[i + 1];
                lines.push_back(Line{{std::min(a.x, b.x), std::min(a.y, b.y)}, {std::max(a.x, b.x), std::max(a.y, b.y)}});
            }
        }
        std::sort(lines.begin(), lines.end(), [](const Line& left, const Line& right) { // With the positions, so the order is always the same
            return std::tuple(left.Get_score(), left.min.y, left.min.x, left.max.x) > std::tuple(right.Get_score(), right.min.y, right.min.x, right.max.x);
        });
        lines.erase(std::unique(lines.begin(), lines.end()), lines.end()); // Wires of the same cable often lie on top of each other
        lines.resize(std::min(lines.size(), MAX_LINES));
        return lines;
    }

    // All places to try, the best one first
    std::vector<Candidate> Get_candidates(const render::Font& font, const CableLabel& label) {
        const float text_width = font.Get_text_width(label.text, LABEL_SIZE);
        std::vector<Candidate> candidates;
        for (const Line& line : Get_best_lines(label)) {
            const glm::vec2 start = To_vec2(line.min);
            const glm::vec2 way = To_vec2(line.max) - start;
            for (const float place : PLACES) {
                const glm::vec2 middle = start + way * place;
                const glm::vec2 half_height(0.0f, LABEL_HEIGHT * 0.5f);
                if (line.min.y == line.max.y) {
                    const float max_width = std::max(way.x, 6.0f);
                    const glm::vec2 half_size(std::min(text_width, max_width) * 0.5f, half_height.y);
                    for (const float distance : {-0.7f, 0.7f}) { // Above and below
                        const glm::vec2 pos = middle + glm::vec2(0.0f, distance);
                        candidates.push_back(Candidate{pos, render::TextAlignment::CENTER, max_width, Box{pos - half_size, pos + half_size}});
                    }
                } else {
                    const float max_width = 8.0f;
                    const glm::vec2 width(std::min(text_width, max_width), 0.0f);
                    const glm::vec2 right = middle + glm::vec2(0.5f, 0.0f);
                    const glm::vec2 left = middle - glm::vec2(0.5f, 0.0f);
                    candidates.push_back(Candidate{right, render::TextAlignment::LEFT, max_width, Box{right - half_height, right + half_height + width}});
                    candidates.push_back(Candidate{left, render::TextAlignment::RIGHT, max_width, Box{left - half_height - width, left + half_height}});
                }
            }
        }
        return candidates;
    }

    void Add_scene(Surroundings& surroundings, const CanvasScene& scene) {
        for (const render::ShapeInstance& shape : scene.shapes) {
            surroundings.Add(Box{shape.pos, shape.pos + shape.size}, 1.0f);
        }
        for (const render::SpriteInstance& sprite : scene.sprites) {
            surroundings.Add(Box{sprite.pos, sprite.pos + sprite.size}, 1.0f);
        }
        for (const auto* glyphs : {&scene.glyphs, &scene.group_titles}) {
            for (const render::GlyphInstance& glyph : *glyphs) {
                surroundings.Add(Box{glyph.pos, glyph.pos + glyph.size}, 1.0f);
            }
        }
        for (const render::LineInstance& line : scene.lines) {
            const glm::vec2 space(line.thickness * 0.5f);
            surroundings.Add(Box{glm::min(line.start, line.end) - space, glm::max(line.start, line.end) + space}, WIRE_WEIGHT);
        }
    }
}


namespace render {

    void Add_cable_labels(CanvasScene& scene, const Font& font, const std::vector<CableLabel>& labels) {
        if (labels.empty()) {
            return;
        }
        Surroundings surroundings;
        std::vector<std::vector<Candidate>> all_candidates;
        for (const CableLabel& label : labels) {
            all_candidates.push_back(Get_candidates(font, label));
            for (const Candidate& candidate : all_candidates.back()) {
                surroundings.Add_area(candidate.box);
            }
        }
        Add_scene(surroundings, scene);

        for (std::size_t i = 0; i < labels.size(); i++) {
            const Candidate* best = nullptr;
            float best_covered = 0.0f;
            for (const Candidate& candidate : all_candidates[i]) {
                const float covered = surroundings.Get_covered(candidate.box);
                if (best == nullptr || covered < best_covered) {
                    best = &candidate;
                    best_covered = covered;
                }
                if (covered == 0.0f) {
                    break;
                }
            }
            if (best != nullptr) { // Not if the cable has no length
                font.Add_text(scene.glyphs, labels[i].text, best->pos, LABEL_SIZE, best->alignment, TEXT_COLOR, best->max_width);
                surroundings.Add(best->box, 1.0f); // So the next labels do not cover this one
            }
        }
    }
}
