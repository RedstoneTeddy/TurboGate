#include "library_panel.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <tuple>
#include <vector>

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h" // For ClearActiveID

#include "../circuit/validation.hpp"
#include "../editor/actions.hpp"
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
        {"Cables", {ComponentType::SPLITTER, ComponentType::MERGER}},
        {"Sources", {ComponentType::CONSTANT, ComponentType::CLOCK, ComponentType::SWITCH, ComponentType::BUTTON}},
        {"Outputs", {ComponentType::LAMP, ComponentType::NUMBER_DISPLAY, ComponentType::METER}},
        {"Memory", {ComponentType::RAM, ComponentType::ROM}},
        {"Module Pins", {ComponentType::MODULE_INPUT, ComponentType::MODULE_OUTPUT}},
        {"Organization", {ComponentType::GROUP, ComponentType::COMMENT}}
    };

    std::vector<const dCircuit::Module*> Get_sorted_modules(const dCircuit::Project& project) {
        std::vector<const dCircuit::Module*> modules;
        for (const auto& [id, module] : project.modules) {
            modules.push_back(&module);
        }
        std::sort(modules.begin(), modules.end(), [&project](const auto* left, const auto* right) {
            const bool left_is_main = left->id == project.main_module;
            const bool right_is_main = right->id == project.main_module;
            if (left_is_main != right_is_main) {
                return left_is_main; // The main module is always the first one
            }
            return std::tie(left->name, left->id) < std::tie(right->name, right->id);
        });
        return modules;
    }
}


namespace ui {

    LibraryAction Draw_library(const char* title, const dCircuit::Project& project, const std::unordered_set<dCircuit::ModuleId>& unused_modules, dCircuit::ModuleId current_module, bool can_edit) {
        LibraryAction action;
        if (!ImGui::Begin(title)) {
            ImGui::End();
            return action;
        }
        const auto module = project.modules.find(current_module);
        const bool can_place = can_edit && module != project.modules.end();

        for (const LibraryGroup& group : library_groups) {
            if (!ImGui::CollapsingHeader(group.name, ImGuiTreeNodeFlags_DefaultOpen)) {
                continue;
            }
            const bool is_allowed = current_module != project.main_module || !circuit::Is_module_pin(group.types.front());
            if (!is_allowed) {
                ImGui::TextDisabled("  Not in the main module");
                continue;
            }
            ImGui::BeginDisabled(!can_place);
            for (const ComponentType type : group.types) {
                ImGui::Selectable(std::format("  {}", Get_type_name(type)).c_str());
                if (ImGui::IsItemActivated()) { // Already when the button goes down, so it can be dragged to the canvas
                    action.new_component = editor::Create_fragment(module->second, type);
                }
            }
            ImGui::EndDisabled();
        }

        if (ImGui::CollapsingHeader("Modules", ImGuiTreeNodeFlags_DefaultOpen)) {
            for (const dCircuit::Module* other_module : Get_sorted_modules(project)) {
                const std::string name = std::format("{}###{}", other_module->name, other_module->id);
                const bool is_unused = unused_modules.contains(other_module->id);
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(is_unused ? ImGuiCol_TextDisabled : ImGuiCol_Text));
                if (ImGui::Selectable(name.c_str(), other_module->id == current_module)) {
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
            if (ImGui::Button("New Module")) {
                action.create_module = true;
            }
            ImGui::EndDisabled();
        }
        ImGui::End();
        return action;
    }
}
