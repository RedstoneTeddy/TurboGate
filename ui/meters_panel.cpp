#include "meters_panel.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "../utilities/text.hpp"

// "Library-private" functions
namespace {
    const double MIN_TICKS_PER_PIXEL = 1.0 / 64.0;
    const double ZOOM_STEP = 1.25; // Per step of the mouse wheel
    const float CLICK_DISTANCE = 4.0f; // If the mouse moves less than this, it is a click
    const float SNAP_DISTANCE = 6.0f;  // To the next change of the signal

    const ImU32 LOW_COLOR = IM_COL32(120, 120, 128, 255);
    const ImU32 HIGH_COLOR = IM_COL32(20, 150, 60, 255);
    const ImU32 HIGH_FILL_COLOR = IM_COL32(20, 150, 60, 45);
    const ImU32 BUSY_COLOR = IM_COL32(20, 150, 60, 130);
    const ImU32 BUS_COLOR = IM_COL32(60, 95, 170, 255);
    const ImU32 BUS_FILL_COLOR = IM_COL32(60, 95, 170, 35);
    const ImU32 BUSY_BUS_COLOR = IM_COL32(60, 95, 170, 130);
    const ImU32 GRID_COLOR = IM_COL32(0, 0, 0, 28);
    const ImU32 ROW_COLOR = IM_COL32(0, 0, 0, 10);
    const ImU32 FORGOTTEN_COLOR = IM_COL32(0, 0, 0, 30);
    const ImU32 CURSOR_COLOR = IM_COL32(40, 40, 40, 150);
    const ImU32 MARKER_COLOR = IM_COL32(210, 90, 0, 255);

    // 1, 2, 5, 10, 20, 50... The first one that is big enough
    std::uint64_t Get_round_step(double min_step) {
        std::uint64_t power = 1;
        while (true) {
            for (const std::uint64_t factor : {1, 2, 5}) {
                if (static_cast<double>(factor * power) >= min_step) {
                    return factor * power;
                }
            }
            power *= 10;
        }
    }

    // Removes the outer modules if there is not enough space: "... > Flip-Flop > Clock"
    std::string Shorten_name(std::string name, float max_width) {
        const std::string separator = " > ";
        const std::string start = "..." + separator;
        while (ImGui::CalcTextSize(name.c_str()).x > max_width) {
            const std::size_t end = name.find(separator, name.starts_with(start) ? start.size() : 0);
            if (end == std::string::npos) {
                break;
            }
            name = start + name.substr(end + separator.size());
        }
        return name;
    }

    // nullptr = nobody knows
    const dSim::MeterSegment* Find_segment(const dSim::MeterView* view, std::uint64_t tick) {
        if (view == nullptr || tick >= view->end_tick) {
            return nullptr;
        }
        const auto next = std::upper_bound(view->segments.begin(), view->segments.end(), tick, [](std::uint64_t wanted, const dSim::MeterSegment& segment) { return wanted < segment.tick; });
        return next == view->segments.begin() ? nullptr : &*(next - 1);
    }
}


namespace ui {

    float MetersPanel::Get_x(const Area& area, double tick) const {
        const double x = (tick - this->start_tick) / this->ticks_per_pixel;
        return area.left + static_cast<float>(std::clamp(x, -10.0, static_cast<double>(area.width) + 10.0)); // Very big numbers are not exact as a float
    }

    void MetersPanel::Draw(const char* title, sim::Simulation& simulation) {
        if (!ImGui::Begin(title)) {
            simulation.Watch_meters({}); // Nobody looks at it
            ImGui::End();
            return;
        }
        if (simulation.Get_meters().empty()) {
            ImGui::TextWrapped("Connect a Meter (in the library under \"Outputs\") to a cable and start the simulation. It records every change of the signal, and you see it here.");
            simulation.Watch_meters({});
            ImGui::End();
            return;
        }
        if (simulation.Get_start_count() != this->seen_start_count) { // The old ticks do not exist anymore
            this->seen_start_count = simulation.Get_start_count();
            this->start_tick = 0.0;
            this->follow = true;
            this->marker_tick.reset();
            this->longest_name = 0.0f;
            for (const sim::MeterInfo& meter : simulation.Get_meters()) {
                this->longest_name = std::max(this->longest_name, ImGui::CalcTextSize((meter.place + meter.name).c_str()).x);
            }
        }

        const float full_width = ImGui::GetContentRegionAvail().x;
        const float names_width = std::min(this->longest_name + ImGui::GetFontSize() * 8.0f, full_width * 0.4f); // With space for the value
        const float wave_width = std::max(full_width - names_width - ImGui::GetStyle().ScrollbarSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f); // Otherwise it is white on white
        this->Draw_toolbar(simulation, wave_width);
        ImGui::PopStyleVar();

        if (this->follow) { // With a bit of space on the right
            this->start_tick = std::max(static_cast<double>(simulation.Get_recorded_ticks()) - static_cast<double>(wave_width) * 0.95 * this->ticks_per_pixel, 0.0);
        }
        this->Draw_rows(simulation, names_width, wave_width);
        ImGui::End();
    }

    void MetersPanel::Draw_toolbar(const sim::Simulation& simulation, float wave_width) {
        if (ImGui::Button("Show All")) {
            std::uint64_t known_from = 0; // After a very long time, the oldest changes are forgotten
            for (const sim::MeterInfo& meter : simulation.Get_meters()) {
                if (const dSim::MeterView* view = simulation.Get_meter_view(meter.node)) {
                    known_from = std::max(known_from, view->known_from);
                }
            }
            const std::uint64_t end_tick = std::max(simulation.Get_recorded_ticks(), known_from);
            this->follow = false;
            this->start_tick = static_cast<double>(known_from);
            this->ticks_per_pixel = std::max(static_cast<double>(end_tick - known_from) / static_cast<double>(wave_width), MIN_TICKS_PER_PIXEL);
        }
        ImGui::SetItemTooltip("Everything that was recorded");
        ImGui::SameLine();
        ImGui::Checkbox("Follow", &this->follow);
        ImGui::SetItemTooltip("Always show the newest ticks");
        ImGui::SameLine();
        Number_format_combo("##format", this->format);
        ImGui::SetItemTooltip("For cables with more than 1 bit");
        ImGui::SameLine();
        if (this->hovered_tick) {
            ImGui::Text("Tick %s", Format_number(*this->hovered_tick).c_str());
            if (this->marker_tick) {
                const std::uint64_t distance = std::max(*this->hovered_tick, *this->marker_tick) - std::min(*this->hovered_tick, *this->marker_tick);
                ImGui::SameLine();
                ImGui::Text("   %s ticks from the marker", Format_number(distance).c_str());
            }
        } else if (this->marker_tick) {
            ImGui::Text("Marker at tick %s", Format_number(*this->marker_tick).c_str());
        } else {
            ImGui::TextDisabled("Mouse wheel: zoom    Drag: move    Click: set a marker    Right-click: remove it");
        }
    }

    void MetersPanel::Draw_rows(sim::Simulation& simulation, float names_width, float wave_width) {
        const std::vector<sim::MeterInfo>& meters = simulation.Get_meters();
        const std::uint64_t end_tick = simulation.Get_recorded_ticks();

        // The time is above the rows, so it does not scroll away
        Area area;
        area.left = ImGui::GetCursorScreenPos().x + names_width;
        area.width = wave_width;
        area.top = ImGui::GetCursorScreenPos().y;
        ImGui::Dummy(ImVec2(names_width + wave_width, ImGui::GetTextLineHeight()));
        area.bottom = area.top + ImGui::GetTextLineHeight();
        this->Draw_time_axis(area);

        if (!ImGui::BeginChild("rows")) {
            ImGui::EndChild();
            return;
        }
        const float row_height = std::round(ImGui::GetFontSize() * 1.9f);
        const float visible_height = ImGui::GetWindowHeight();
        const ImVec2 content = ImGui::GetCursorScreenPos();
        const float content_height = std::max(static_cast<float>(meters.size()) * row_height, visible_height);
        area.top = ImGui::GetWindowPos().y;
        area.bottom = area.top + visible_height;

        ImGui::SetCursorScreenPos(ImVec2(area.left, content.y));
        ImGui::InvisibleButton("waves", ImVec2(area.width, content_height), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        this->Handle_mouse(area, end_tick);
        const bool is_hovered = ImGui::IsItemHovered();
        const int hovered_row = static_cast<int>((ImGui::GetMousePos().y - content.y) / row_height);

        // Only the visible rows, because a module with a meter can be placed a thousand times
        const int row_count = static_cast<int>(meters.size());
        const int first_row = std::clamp(static_cast<int>(ImGui::GetScrollY() / row_height), 0, row_count);
        const int last_row = std::clamp(static_cast<int>((ImGui::GetScrollY() + visible_height) / row_height) + 1, 0, row_count);
        dSim::MeterRequest request;
        request.follow = this->follow;
        request.first_tick = this->follow ? 0 : static_cast<std::uint64_t>(this->start_tick);
        request.tick_count = static_cast<std::uint64_t>(std::ceil(static_cast<double>(area.width) * this->ticks_per_pixel)) + 1;
        request.ticks_per_column = this->ticks_per_pixel;
        for (int row = first_row; row < last_row; row++) {
            request.nodes.push_back(meters[static_cast<std::size_t>(row)].node);
        }
        simulation.Watch_meters(request);

        this->hovered_tick.reset();
        if (is_hovered) {
            const bool is_on_row = hovered_row >= 0 && hovered_row < row_count;
            const dSim::MeterView* view = is_on_row ? simulation.Get_meter_view(meters[static_cast<std::size_t>(hovered_row)].node) : nullptr;
            this->hovered_tick = this->Find_hovered_tick(area, view, end_tick);
            if (view != nullptr && this->hovered_tick && *this->hovered_tick < view->known_from) {
                ImGui::SetTooltip("Not known anymore. Only the newest changes of every signal are kept.");
            } else if (view != nullptr && this->hovered_tick && !ImGui::IsItemActive()) { // Not while dragging
                this->Draw_value_tooltip(meters[static_cast<std::size_t>(hovered_row)], Find_segment(view, *this->hovered_tick), *this->hovered_tick);
            }
        }
        const std::uint64_t value_tick = this->hovered_tick ? *this->hovered_tick : this->marker_tick.value_or(end_tick == 0 ? 0 : end_tick - 1);

        for (int row = first_row; row < last_row; row++) {
            const float top = content.y + static_cast<float>(row) * row_height;
            if (row % 2 == 0) {
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(content.x, top), ImVec2(area.left + area.width, top + row_height), ROW_COLOR);
            }
            const sim::MeterInfo& meter = meters[static_cast<std::size_t>(row)];
            const dSim::MeterView* view = simulation.Get_meter_view(meter.node);
            this->Draw_name(meter, Find_segment(view, value_tick), Area{content.x, names_width, top, top + row_height});
            if (view != nullptr) {
                const float border = row_height * 0.18f;
                this->Draw_wave(Area{area.left, area.width, top + border, top + row_height - border}, *view, meter.bit_width);
            }
        }

        const auto draw_line = [&](std::uint64_t tick, ImU32 color) {
            const float x = this->Get_x(area, static_cast<double>(tick));
            if (x >= area.left && x <= area.left + area.width) {
                ImGui::GetWindowDrawList()->AddLine(ImVec2(x, area.top), ImVec2(x, area.bottom), color);
            }
        };
        if (this->marker_tick) {
            draw_line(*this->marker_tick, MARKER_COLOR);
        }
        if (this->hovered_tick) {
            draw_line(*this->hovered_tick, CURSOR_COLOR);
        }
        ImGui::EndChild();
    }

    // On the left of the wave: the name of the meter, and its value at one tick. "segment" is nullptr if nobody knows it.
    void MetersPanel::Draw_name(const sim::MeterInfo& meter, const dSim::MeterSegment* segment, const Area& area) const {
        const float right = area.left + area.width;
        const float space = ImGui::GetFontSize() * 0.5f;
        const float text_top = (area.top + area.bottom - ImGui::GetTextLineHeight()) * 0.5f;
        const bool has_value = segment != nullptr && !segment->is_busy;
        const std::string value = has_value ? Format_word(segment->value, meter.bit_width, this->format) : (segment == nullptr ? "" : "~");
        const float value_left = std::max(right - space - ImGui::CalcTextSize(value.c_str()).x, area.left + area.width * 0.3f); // A long number never hides the whole name
        const std::string name = meter.place + meter.name;

        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        draw_list->PushClipRect(ImVec2(area.left, area.top), ImVec2(value_left - space, area.bottom), true);
        draw_list->AddText(ImVec2(area.left + space, text_top), ImGui::GetColorU32(ImGuiCol_Text), Shorten_name(name, value_left - area.left - 2.0f * space).c_str());
        draw_list->PopClipRect();
        draw_list->PushClipRect(ImVec2(value_left, area.top), ImVec2(right - space * 0.5f, area.bottom), true);
        draw_list->AddText(ImVec2(value_left, text_top), meter.bit_width > 1 ? BUS_COLOR : HIGH_COLOR, value.c_str());
        draw_list->PopClipRect();
        if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(ImVec2(area.left, area.top), ImVec2(right, area.bottom))) {
            const std::string details = has_value ? "\n" + util::Format_value(segment->value, meter.bit_width) : "";
            ImGui::SetTooltip("%s%s", name.c_str(), details.c_str());
        }
    }

    // Over the wave: the value at the tick of the mouse, also when the segment is too short for its number
    void MetersPanel::Draw_value_tooltip(const sim::MeterInfo& meter, const dSim::MeterSegment* segment, std::uint64_t tick) const {
        if (segment == nullptr) {
            return;
        }
        const std::string name = meter.place + meter.name;
        if (segment->is_busy) {
            ImGui::SetTooltip("%s\nTick %s\nChanges several times here. Zoom in to see the values.", name.c_str(), Format_number(tick).c_str());
        } else {
            ImGui::SetTooltip("%s\nTick %s\n%s", name.c_str(), Format_number(tick).c_str(), util::Format_value(segment->value, meter.bit_width).c_str());
        }
    }

    void MetersPanel::Draw_time_axis(const Area& area) const {
        const double last_tick = this->start_tick + static_cast<double>(area.width) * this->ticks_per_pixel;
        const float label_width = ImGui::CalcTextSize(Format_number(static_cast<std::uint64_t>(last_tick)).c_str()).x + ImGui::GetFontSize() * 2.0f;
        const std::uint64_t step = Get_round_step(static_cast<double>(label_width) * this->ticks_per_pixel);
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        const float window_bottom = ImGui::GetWindowPos().y + ImGui::GetWindowHeight();
        draw_list->PushClipRect(ImVec2(area.left, area.top), ImVec2(area.left + area.width, window_bottom), true);
        for (std::uint64_t tick = static_cast<std::uint64_t>(this->start_tick) / step * step; static_cast<double>(tick) <= last_tick; tick += step) {
            if (static_cast<double>(tick) < this->start_tick) {
                continue;
            }
            const float x = this->Get_x(area, static_cast<double>(tick));
            draw_list->AddLine(ImVec2(x, area.top), ImVec2(x, window_bottom), GRID_COLOR);
            draw_list->AddText(ImVec2(x + 3.0f, area.top), ImGui::GetColorU32(ImGuiCol_TextDisabled), Format_number(tick).c_str());
        }
        draw_list->PopClipRect();
    }

    void MetersPanel::Draw_wave(const Area& area, const dSim::MeterView& view, int bit_width) const {
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        draw_list->PushClipRect(ImVec2(area.left, area.top - 2.0f), ImVec2(area.left + area.width, area.bottom + 2.0f), true);
        if (static_cast<double>(view.known_from) > this->start_tick) {
            draw_list->AddRectFilled(ImVec2(area.left, area.top), ImVec2(this->Get_x(area, static_cast<double>(view.known_from)), area.bottom), FORGOTTEN_COLOR);
        }

        const bool is_bus = bit_width > 1;
        for (std::size_t i = 0; i < view.segments.size(); i++) {
            const dSim::MeterSegment& segment = view.segments[i];
            const bool is_last = i + 1 == view.segments.size();
            const float left = this->Get_x(area, static_cast<double>(segment.tick));
            const float right = this->Get_x(area, static_cast<double>(is_last ? view.end_tick : view.segments[i + 1].tick));
            if (segment.is_busy) { // At least one pixel, so even the shortest pulse is visible
                draw_list->AddRectFilled(ImVec2(left, area.top), ImVec2(std::max(right, left + 1.0f), area.bottom), is_bus ? BUSY_BUS_COLOR : BUSY_COLOR);
                continue;
            }

            if (is_bus) {
                this->Draw_number(area, left, right, Format_word(segment.value, bit_width, this->format), i > 0);
                continue;
            }

            const bool is_high = segment.value != 0;
            const float y = is_high ? area.top : area.bottom;
            if (is_high) {
                draw_list->AddRectFilled(ImVec2(left, area.top), ImVec2(right, area.bottom), HIGH_FILL_COLOR);
            }
            draw_list->AddLine(ImVec2(left, y), ImVec2(right, y), is_high ? HIGH_COLOR : LOW_COLOR, 2.0f);
            if (i > 0 && !view.segments[i - 1].is_busy) {
                draw_list->AddLine(ImVec2(left, area.top), ImVec2(left, area.bottom), HIGH_COLOR, 1.0f);
            }
        }
        draw_list->PopClipRect();
    }

    // A box with the number in it, if there is enough space. "has_start" is false if the signal already had this value before.
    void MetersPanel::Draw_number(const Area& area, float left, float right, const std::string& text, bool has_start) {
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        draw_list->AddRectFilled(ImVec2(left, area.top), ImVec2(right, area.bottom), BUS_FILL_COLOR);
        draw_list->AddLine(ImVec2(left, area.top), ImVec2(right, area.top), BUS_COLOR);
        draw_list->AddLine(ImVec2(left, area.bottom), ImVec2(right, area.bottom), BUS_COLOR);
        if (has_start) {
            draw_list->AddLine(ImVec2(left, area.top), ImVec2(left, area.bottom), BUS_COLOR, 2.0f);
        }
        const ImVec2 text_size = ImGui::CalcTextSize(text.c_str());
        const float visible_left = std::max(left, area.left);
        const float visible_right = std::min(right, area.left + area.width);
        if (text_size.x + 6.0f <= visible_right - visible_left) {
            const ImVec2 pos((visible_left + visible_right - text_size.x) * 0.5f, (area.top + area.bottom - text_size.y) * 0.5f);
            draw_list->AddText(pos, ImGui::GetColorU32(ImGuiCol_Text), text.c_str());
        }
    }

    void MetersPanel::Handle_mouse(const Area& area, std::uint64_t end_tick) {
        const ImGuiIO& io = ImGui::GetIO();
        const double width = static_cast<double>(area.width);
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY); // Otherwise the rows would scroll too
        if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f) {
            const double mouse_x = static_cast<double>(io.MousePos.x - area.left);
            const double mouse_tick = this->start_tick + mouse_x * this->ticks_per_pixel;
            const double max_ticks_per_pixel = std::max(static_cast<double>(end_tick) * 2.0 / width, 1.0);
            this->ticks_per_pixel = std::clamp(this->ticks_per_pixel * std::pow(ZOOM_STEP, -static_cast<double>(io.MouseWheel)), MIN_TICKS_PER_PIXEL, max_ticks_per_pixel);
            this->start_tick = mouse_tick - mouse_x * this->ticks_per_pixel; // The tick below the mouse stays there
        }

        const ImVec2 distance = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, CLICK_DISTANCE);
        const bool was_dragged = distance.x != 0.0f || distance.y != 0.0f;
        if (ImGui::IsItemActive() && was_dragged) {
            this->start_tick -= static_cast<double>(distance.x) * this->ticks_per_pixel;
            this->follow = false;
            ImGui::ResetMouseDragDelta(ImGuiMouseButton_Left);
        }
        const bool was_moved = io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= CLICK_DISTANCE * CLICK_DISTANCE;
        const bool is_click = ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !was_moved;
        if (is_click && this->hovered_tick) {
            this->marker_tick = this->hovered_tick;
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            this->marker_tick.reset();
        }
        this->start_tick = std::clamp(this->start_tick, 0.0, std::max(static_cast<double>(end_tick) - width * 0.1 * this->ticks_per_pixel, 0.0));
    }

    std::optional<std::uint64_t> MetersPanel::Find_hovered_tick(const Area& area, const dSim::MeterView* hovered_view, std::uint64_t end_tick) const {
        const float mouse_x = ImGui::GetMousePos().x;
        const double exact_tick = this->start_tick + static_cast<double>(mouse_x - area.left) * this->ticks_per_pixel;
        if (exact_tick < 0.0 || exact_tick >= static_cast<double>(end_tick)) {
            return std::nullopt;
        }
        const std::uint64_t tick = static_cast<std::uint64_t>(exact_tick);
        if (const dSim::MeterSegment* segment = Find_segment(hovered_view, tick)) { // Is there a change of this signal close to the mouse?
            const bool is_last = segment + 1 == hovered_view->segments.data() + hovered_view->segments.size();
            const dSim::MeterSegment* next = is_last ? segment : segment + 1;
            const float next_distance = std::abs(this->Get_x(area, static_cast<double>(next->tick)) - mouse_x);
            const float distance = std::abs(this->Get_x(area, static_cast<double>(segment->tick)) - mouse_x);
            const float end_x = this->Get_x(area, static_cast<double>(is_last ? hovered_view->end_tick : next->tick));
            const bool is_narrow = end_x - this->Get_x(area, static_cast<double>(segment->tick)) < 2.0f * SNAP_DISTANCE;
            // In a short pulse the mouse is always close to a change. Snapping would jump to its end and show the value after it.
            if (!is_narrow && std::min(distance, next_distance) < SNAP_DISTANCE) {
                return distance <= next_distance ? segment->tick : next->tick;
            }
        }
        return tick;
    }
}
