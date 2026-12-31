#include "library_panel.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h" // For ClearActiveID

#include "../circuit/sorting.hpp"
#include "../editor/actions.hpp"
#include "../utilities/text.hpp"
#include "widgets.hpp"

using dCircuit::ComponentType;

// "Library-private" functions
namespace {
    struct LibraryGroup {
        const char* name;
        std::vector<ComponentType> types;
    };

    const std::vector<LibraryGroup> library_groups = {
        {"Gates", {
            ComponentType::AND, ComponentType::OR, ComponentType::XOR, ComponentType::NAND,
            ComponentType::NOR, ComponentType::XNOR, ComponentType::NOT, ComponentType::BUFFER
        }},
        {"Cables", {ComponentType::SPLITTER, ComponentType::MERGER, ComponentType::CABLE_NODE}},
        {"Sources", {ComponentType::CONSTANT, ComponentType::CLOCK, ComponentType::SWITCH, ComponentType::BUTTON, ComponentType::KEYPAD}},
        {"Outputs", {ComponentType::LAMP, ComponentType::NUMBER_DISPLAY, ComponentType::SCREEN, ComponentType::METER, ComponentType::NULL_OUTPUT}},
        {"Memory", {ComponentType::RAM, ComponentType::ROM, ComponentType::DISK}},
        {"Module Pins", {ComponentType::MODULE_INPUT, ComponentType::MODULE_OUTPUT}},
        {"Organization", {ComponentType::GROUP, ComponentType::COMMENT}}
    };

    // By name, but the main module is always the first one
    std::vector<const dCircuit::Module*> Get_sorted_modules(const dCircuit::Project& project) {
        std::vector<const dCircuit::Module*> modules = circuit::Sort_by_name(project.modules);
        std::stable_partition(modules.begin(), modules.end(), [&project](const dCircuit::Module* module) { return module->id == project.main_module; });
        return modules;
    }

    // While searching, all results are visible, and the headers stay open or closed for later
    bool Begin_section(const char* name, bool is_searching) {
        if (is_searching) {
            ImGui::SeparatorText(name);
            return true;
        }
        return ImGui::CollapsingHeader(name, ImGuiTreeNodeFlags_DefaultOpen);
    }

    // The search field and a button to clear it. Returns true if the user pressed enter.
    bool Draw_search(std::string& search) {
        const float button_width = search.empty() ? 0.0f : ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
        ImGui::SetNextItemWidth(-button_width - 1.0f); // Minus = up to this distance from the right border
        const bool pressed_enter = ui::Search_field("Search", search);
        if (!ImGui::IsItemActive()) { // While typing it would cover the results
            ImGui::SetItemTooltip("Enter: take the first result\nCtrl+F: search in the whole project");
        }
        if (button_width > 0.0f) {
            ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            if (ImGui::Button("x", ImVec2(ImGui::GetFrameHeight(), 0.0f))) {
                search.clear();
            }
        }
        return pressed_enter;
    }
}


namespace ui {

    LibraryAction Draw_library(const char* title, const dCircuit::Project& project, const std::unordered_set<dCircuit::ModuleId>& unused_modules,
                               dCircuit::ModuleId current_module, bool can_edit, std::string& search) {
        LibraryAction action;
        if (!ImGui::Begin(title)) {
            ImGui::End();
            return action;
        }
        const auto module = project.modules.find(current_module);
        const bool can_place = can_edit && module != project.modules.end();
        bool wants_first = Draw_search(search) && !search.empty(); // Until the first result has used it
        const bool is_searching = !search.empty();
        bool has_results = false;

        for (const LibraryGroup& group : library_groups) {
            std::vector<ComponentType> types = group.types;
            std::erase_if(types, [&search](ComponentType type) { return !util::Contains_ignoring_case(Get_type_name(type), search); });
            if (types.empty()) {
                continue;
            }
            has_results = true;
            if (!Begin_section(group.name, is_searching)) {
                continue;
            }
            const bool is_allowed = current_module != project.main_module || !dCircuit::Is_module_pin(group.types.front());
            if (!is_allowed) {
                ImGui::TextDisabled("  Not in the main module");
                continue;
            }
            ImGui::BeginDisabled(!can_place);
            for (const ComponentType type : types) {
                ImGui::Selectable(std::format("  {}", Get_type_name(type)).c_str());
                // Already when the button goes down, so it can be dragged to the canvas
                if (can_place && (ImGui::IsItemActivated() || std::exchange(wants_first, false))) {
                    action.new_component = editor::Create_fragment(module->second, type);
                }
            }
            ImGui::EndDisabled();
        }

        std::vector<const dCircuit::Module*> modules = Get_sorted_modules(project);
        std::erase_if(modules, [&search](const dCircuit::Module* other_module) { return !util::Contains_ignoring_case(other_module->name, search); });
        has_results = has_results || !modules.empty();
        if ((!is_searching || !modules.empty()) && Begin_section("Modules", is_searching)) {
            for (const dCircuit::Module* other_module : modules) {
                const std::string name = std::format("{}###{}", other_module->name, other_module->id);
                const bool is_unused = unused_modules.contains(other_module->id);
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(is_unused ? ImGuiCol_TextDisabled : ImGuiCol_Text));
                if (ImGui::Selectable(name.c_str(), other_module->id == current_module) || std::exchange(wants_first, false)) {
                    action.open_module = other_module->id;
                }
                ImGui::PopStyleColor();
                // A click opens the module, so it is only placed after the mouse has left the name
                if (can_place && ImGui::IsItemActive() && !ImGui::IsItemHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                    action.new_component = editor::Create_fragment(module->second, ComponentType::MODULE, dCircuit::ModuleSettings{other_module->id});
                    ImGui::ClearActiveID();
                }
                ImGui::SetItemTooltip("%s%s", can_edit ? "Click to open, drag it to the canvas to place it" : "Click to open", is_unused ? "\nThe main module does not use it" : "");
                if (ImGui::BeginPopupContextItem()) {
                    if (ImGui::MenuItem("Open")) {
                        action.open_module = other_module->id;
                    }
                    if (ImGui::MenuItem("Delete...", nullptr, false, can_edit && other_module->id != project.main_module)) {
                        action.delete_module = other_module->id;
                    }
                    ImGui::EndPopup();
                }
            }
            ImGui::BeginDisabled(!can_edit);
            if (!is_searching && ImGui::Button("New Module")) {
                action.create_module = true;
            }
            ImGui::EndDisabled();
        }
        if (!has_results) {
            ImGui::TextDisabled("Nothing found");
        }
        ImGui::End();
        return action;
    }
}
