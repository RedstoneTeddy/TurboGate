#include "shortcuts_window.hpp"

#include <vector>

#include "imgui/imgui.h"

// "Library-private" functions
namespace {
    struct Shortcut {
        const char* keys;
        const char* action;
        bool is_advanced = false; // Only in the Advanced Mode
    };

    struct ShortcutGroup {
        const char* name;
        std::vector<Shortcut> shortcuts;
    };

    const std::vector<ShortcutGroup> shortcut_groups = {
        {"Placing", {
            {"Space", "Type a name, Enter: it hangs on the mouse", true},
            {"Drag or click in the library", "It hangs on the mouse"},
            {"Shift + Click", "Place it, and keep placing more"},
            {"R, Shift + R", "Rotate, rotate the other way"},
            {"Esc or right click", "Stop placing"},
        }},
        {"Wires", {
            {"Drag from pin to pin, or click both", "New wire. Clicks in between add corners"},
            {"Hold Ctrl at the end of a wire", "Connects the next pins too, in order. Or the same pin of all selected components, from top to bottom", true},
            {"Drag from a wire", "New wire with the same signal"},
            {"Drag a selected wire", "Moves this piece of it"},
            {"Right click > Find a New Way", "Forgets the old corners and goes around things", true},
            {"Mouse on a wire or pin", "Shows the whole cable"},
        }},
        {"Editing", {
            {"Click, Ctrl or Shift + Click", "Select, add to the selection (again: take it out)"},
            {"Drag on an empty place", "Selection box"},
            {"Drag, or the arrow keys", "Move the selection"},
            {"Ctrl + Z, Ctrl + Y", "Undo, redo"},
            {"Ctrl + C, X, V", "Copy, cut, paste"},
            {"Ctrl + D", "Duplicate"},
            {"Ctrl + A", "Select all"},
            {"R, Shift + R, Del", "Rotate, rotate the other way, delete"},
            {"Ctrl + G", "Make a module from the selection"},
            {"Ctrl + Shift + G", "Make a group around the selection"},
            {"Right click > Change to", "Another type, for example AND to OR. The wires stay", true},
            {"Right click > Line Up", "Line up the selection, or give it the same space between", true},
            {"Select several of one type", "Change their bit width and more for all of them, in the properties", true},
            {"Double-click a comment", "Change its text"},
        }},
        {"Moving around", {
            {"Mouse wheel", "Zoom"},
            {"Drag with the right or middle button", "Move the view"},
            {"F", "Show the whole circuit"},
            {"Shift + F", "Zoom to the selection", true},
            {"Double-click a module", "Open it"},
            {"Ctrl + W", "Close the tab, but not the one of the main module"},
            {"Alt + Left, Alt + Right", "Back and forward, also the side buttons of the mouse"},
            {"Ctrl + F", "Find something in the whole project"},
            {"Click on the minimap", "Jump there"},
        }},
        {"Simulation", {
            {"F5", "Run and pause"},
            {"F10", "1 tick, keep it pressed for more"},
            {"Shift + F5", "Stop, then you can edit again"},
            {"F11", "Full window, Esc goes back"},
            {"Double-click a RAM or ROM", "Show its content"},
        }},
        {"Files", {
            {"Ctrl + N, Ctrl + O", "New project, open project"},
            {"Ctrl + S, Ctrl + Shift + S", "Save, save as"},
            {"Ctrl + ,", "Settings"},
            {"F1", "This window"},
        }},
    };

    const float KEYS_WIDTH = 14.5f; // In font sizes
    const float ACTION_WIDTH = 21.0f;

    float Get_group_width() {
        return ImGui::GetFontSize() * (KEYS_WIDTH + ACTION_WIDTH) + ImGui::GetStyle().CellPadding.x * 4.0f;
    }

    void Draw_group(const ShortcutGroup& group, bool is_advanced) {
        ImGui::SeparatorText(group.name);
        const float font_size = ImGui::GetFontSize();
        if (!ImGui::BeginTable(group.name, 2, ImGuiTableFlags_SizingFixedFit, ImVec2(Get_group_width(), 0.0f))) {
            return;
        }
        ImGui::TableSetupColumn("keys", ImGuiTableColumnFlags_WidthFixed, font_size * KEYS_WIDTH);
        ImGui::TableSetupColumn("action", ImGuiTableColumnFlags_WidthFixed, font_size * ACTION_WIDTH);
        for (const Shortcut& shortcut : group.shortcuts) {
            if (shortcut.is_advanced && !is_advanced) {
                continue;
            }
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(shortcut.keys);
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", shortcut.action);
        }
        ImGui::EndTable();
    }
}


namespace ui {

    void Draw_shortcuts_window(bool& is_open, bool is_advanced) {
        if (!is_open) {
            return;
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(viewport->WorkSize.x * 0.9f, viewport->WorkSize.y * 0.9f));
        const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings;
        if (ImGui::Begin("Shortcuts", &is_open, flags)) {
            // Two columns, so it fits on a laptop screen
            if (ImGui::BeginTable("columns", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_PadOuterX)) { // The separators end at the border of the column
                ImGui::TableSetupColumn("left", ImGuiTableColumnFlags_WidthFixed, Get_group_width());
                ImGui::TableSetupColumn("right", ImGuiTableColumnFlags_WidthFixed, Get_group_width());
                const std::size_t half = (shortcut_groups.size() + 1) / 2;
                ImGui::TableNextColumn();
                for (std::size_t i = 0; i < shortcut_groups.size(); i++) {
                    if (i == half) {
                        ImGui::TableNextColumn();
                    }
                    Draw_group(shortcut_groups[i], is_advanced);
                }
                ImGui::EndTable();
            }
            if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                is_open = false;
            }
        }
        ImGui::End();
    }
}
