#include "library_panel.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h" // For ClearActiveID

#include "../circuit/module_folders.hpp"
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
        {"Cables", {ComponentType::SPLITTER, ComponentType::MERGER, ComponentType::CABLE_NODE, ComponentType::UNDERGROUND_IN, ComponentType::UNDERGROUND_OUT}},
        {"Sources", {ComponentType::CONSTANT, ComponentType::CLOCK, ComponentType::SWITCH, ComponentType::BUTTON, ComponentType::KEYPAD}},
        {"Outputs", {ComponentType::LAMP, ComponentType::NUMBER_DISPLAY, ComponentType::SCREEN, ComponentType::METER, ComponentType::NULL_OUTPUT}},
        {"Memory", {ComponentType::RAM, ComponentType::ROM, ComponentType::DISK}},
        {"Module Pins", {ComponentType::MODULE_INPUT, ComponentType::MODULE_OUTPUT}},
        {"Organization", {ComponentType::GROUP, ComponentType::COMMENT}}
    };

    // One or two sentences for the tooltip in the library
    std::string Get_type_explanation(ComponentType type) {
        switch (type) { // Without a default case, so the compiler warns if a type is missing
            case ComponentType::AND: return "1 only if all inputs are 1.";
            case ComponentType::OR: return "1 if at least one input is 1.";
            case ComponentType::XOR: return "1 if an odd number of inputs is 1. With 2 inputs: 1 if they are different.";
            case ComponentType::NAND: return "The opposite of AND: 0 only if all inputs are 1.";
            case ComponentType::NOR: return "The opposite of OR: 1 only if all inputs are 0.";
            case ComponentType::XNOR: return "The opposite of XOR. With 2 inputs: 1 if they are the same.";
            case ComponentType::NOT: return "Turns 1 into 0, and 0 into 1.";
            case ComponentType::BUFFER: return "The output is the same as the input, but later: after 1 tick, or as many as you set. Good for delays.";
            case ComponentType::SPLITTER: return "Splits a wide cable into smaller ones, for example 8 bits into two cables with 4 bits. The lowest bits come first.";
            case ComponentType::MERGER: return "The opposite of a Splitter: puts several cables together into one wide cable.";
            case ComponentType::CABLE_NODE: return "One cable in, as many out as you want. Only to keep the wires tidy, the simulation does not see it.";
            case ComponentType::UNDERGROUND_IN: return "The cable goes under the ground here, and comes out at every Underground Exit with the same name in this module.";
            case ComponentType::UNDERGROUND_OUT: return "Where an Underground Cable comes out again. Choose the name of its entrance.";
            case ComponentType::CONSTANT: return "Always the same value, for example 1, or 42 on an 8-bit cable.";
            case ComponentType::CLOCK:
                return std::format("Turns on and off by itself, every {} ticks. You can change how fast.", dCircuit::ClockSettings{}.half_period);
            case ComponentType::RAM: return "Memory that the circuit can read and write. The address chooses the word.";
            case ComponentType::ROM: return "Memory that the circuit can only read. Its content comes from a file, or from the Memory Editor.";
            case ComponentType::DISK: return "Like a RAM, but every access takes some ticks, and the content stays in its file.";
            case ComponentType::SWITCH: return "Click on it in the simulation to turn it on or off. A wide switch holds a number that you type.";
            case ComponentType::BUTTON: return "On only while you hold the mouse button down on it.";
            case ComponentType::KEYPAD: return "Many keys. A click, or the real keyboard, puts the code of the key into a buffer that the circuit reads.";
            case ComponentType::LAMP: return "Lights up when its input is not 0.";
            case ComponentType::NUMBER_DISPLAY: return "Shows the number at its input.";
            case ComponentType::METER: return "Records its input over time. Look at it in the Signal Meters panel, like a waveform viewer.";
            case ComponentType::NULL_OUTPUT: return "Does nothing with its input. Connect outputs that you do not need, so they give no hint.";
            case ComponentType::SCREEN: return "Many pixels. Each one keeps its color until it gets a new one.";
            case ComponentType::MODULE_INPUT: return "A pin on the left side of this module, where a signal comes in.";
            case ComponentType::MODULE_OUTPUT: return "A pin on the right side of this module, where a signal goes out.";
            case ComponentType::MODULE: return "An instance of another module.";
            case ComponentType::GROUP: return "A colored rectangle with a name, to keep a big circuit organized. Moving it moves everything inside.";
            case ComponentType::COMMENT: return "A box with text, for notes.";
            case ComponentType::COUNT: break;
        }
        return "";
    }

    // Which output a gate with these inputs has, for the truth table
    int Get_gate_output(ComponentType type, int a, int b) {
        switch (type) {
            case ComponentType::AND: return a & b;
            case ComponentType::OR: return a | b;
            case ComponentType::XOR: return a ^ b;
            case ComponentType::NAND: return 1 - (a & b);
            case ComponentType::NOR: return 1 - (a | b);
            case ComponentType::XNOR: return 1 - (a ^ b);
            case ComponentType::NOT: return 1 - a;
            default: return a;
        }
    }

    void Draw_truth_table(ComponentType type) {
        const bool has_two_inputs = type != ComponentType::NOT;
        const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoHostExtendX;
        if (!ImGui::BeginTable("truth_table", has_two_inputs ? 3 : 2, flags)) {
            return;
        }
        ImGui::TableSetupColumn("A");
        if (has_two_inputs) {
            ImGui::TableSetupColumn("B");
        }
        ImGui::TableSetupColumn("Out");
        ImGui::TableHeadersRow();
        for (int row = 0; row < (has_two_inputs ? 4 : 2); row++) {
            const int a = has_two_inputs ? row / 2 : row;
            const int b = row % 2;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%d", a);
            if (has_two_inputs) {
                ImGui::TableNextColumn();
                ImGui::Text("%d", b);
            }
            ImGui::TableNextColumn();
            ImGui::Text("%d", Get_gate_output(type, a, b));
        }
        ImGui::EndTable();
    }

    void Draw_type_tooltip(ComponentType type, bool can_place) {
        if (!ImGui::BeginItemTooltip()) {
            return;
        }
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
        ImGui::TextUnformatted(Get_type_explanation(type).c_str());
        ImGui::PopTextWrapPos();
        if (type <= ComponentType::NOT) { // The gates, but not the Buffer
            Draw_truth_table(type);
            if (type != ComponentType::NOT) {
                ImGui::TextDisabled("More inputs and wider cables: in the properties");
            }
        }
        if (can_place) {
            ImGui::TextDisabled("Drag it to the canvas, or click and then click on the canvas");
        }
        ImGui::EndTooltip();
    }

    // By name, but the main module is always the first one
    std::vector<const dCircuit::Module*> Get_sorted_modules(const dCircuit::Project& project) {
        std::vector<const dCircuit::Module*> modules = circuit::Sort_by_name(project.modules);
        std::stable_partition(modules.begin(), modules.end(), [&project](const dCircuit::Module* module) { return module->id == project.main_module; });
        return modules;
    }

    const char* const RENAME_POPUP = "Rename folder";

    // A name that no other folder has
    std::string Get_new_folder_name(const std::vector<dCircuit::ModuleFolder>& folders) {
        return editor::Find_unique_name("New Folder", [&folders](const std::string& name) {
            return std::any_of(folders.begin(), folders.end(), [&name](const dCircuit::ModuleFolder& folder) { return folder.name == name; });
        });
    }

    // In the window itself, because the context menus are closed when it opens
    void Draw_rename_popup(ui::LibraryState& state, const std::vector<dCircuit::ModuleFolder>& folders, ui::LibraryAction& action) {
        if (std::exchange(state.open_rename_popup, false)) {
            ImGui::OpenPopup(RENAME_POPUP);
        }
        if (!ImGui::BeginPopup(RENAME_POPUP)) {
            return;
        }
        ImGui::TextUnformatted("Name of the folder:");
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        const bool pressed_enter = ui::Input_text("##folder_name", state.folder_name, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        ImGui::SameLine();
        if (ImGui::Button("OK") || pressed_enter) {
            // A new folder is not in "folders" yet, if it was created in the same frame. Then it is in the action.
            std::vector<dCircuit::ModuleFolder> new_folders = action.new_folders.value_or(folders);
            const bool is_blank = state.folder_name.find_first_not_of(' ') == std::string::npos;
            if (state.renamed_folder && *state.renamed_folder < new_folders.size() && !is_blank) {
                new_folders[*state.renamed_folder].name = state.folder_name;
                action.new_folders = std::move(new_folders);
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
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
                               dCircuit::ModuleId current_module, bool can_edit, LibraryState& state) {
        LibraryAction action;
        if (!ImGui::Begin(title)) {
            ImGui::End();
            return action;
        }
        const auto module = project.modules.find(current_module);
        const bool can_place = can_edit && module != project.modules.end();
        bool wants_first = Draw_search(state.search) && !state.search.empty(); // Until the first result has used it
        const bool is_searching = !state.search.empty();
        bool has_results = false;

        for (const LibraryGroup& group : library_groups) {
            std::vector<ComponentType> types = group.types;
            std::erase_if(types, [&](ComponentType type) {
                return !util::Contains_ignoring_case(Get_type_name(type), state.search) || (!project.advanced_mode && dCircuit::Is_advanced_type(type));
            });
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
                Draw_type_tooltip(type, can_place);
                // Already when the button goes down, so it can be dragged to the canvas
                if (can_place && (ImGui::IsItemActivated() || std::exchange(wants_first, false))) {
                    action.new_component = editor::Create_fragment(module->second, type);
                }
            }
            ImGui::EndDisabled();
        }

        std::vector<const dCircuit::Module*> modules = Get_sorted_modules(project);
        std::erase_if(modules, [&state](const dCircuit::Module* other_module) { return !util::Contains_ignoring_case(other_module->name, state.search); });
        has_results = has_results || !modules.empty();
        // Easy Mode shows all modules in one list. The folders stay in the project for the Advanced Mode.
        const std::vector<dCircuit::ModuleFolder> folders = project.advanced_mode ? circuit::Clean_folders(project) : std::vector<dCircuit::ModuleFolder>{};
        const auto change_folders = [&](const auto& change) { // On a copy, the document takes it at the end of the frame
            std::vector<dCircuit::ModuleFolder> new_folders = folders;
            change(new_folders);
            action.new_folders = std::move(new_folders);
        };
        const auto start_renaming = [&state](std::size_t folder, const std::string& name) {
            state.renamed_folder = folder;
            state.folder_name = name;
            state.open_rename_popup = true;
        };

        const auto draw_module = [&](const dCircuit::Module* other_module) {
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
                if (ImGui::MenuItem("Find All Uses")) {
                    action.find_uses = other_module->id;
                }
                ImGui::SetItemTooltip("Where this module is placed in the project, in the Module Uses panel");
                const bool is_main = other_module->id == project.main_module;
                const auto folder = circuit::Find_folder(folders, other_module->id);
                if (!is_main && project.advanced_mode && ImGui::BeginMenu("Move to folder")) {
                    for (std::size_t i = 0; i < folders.size(); i++) {
                        if (ImGui::MenuItem(std::format("{}###folder{}", folders[i].name, i).c_str(), nullptr, folder == i)) {
                            change_folders([&](auto& new_folders) { circuit::Move_to_folder(new_folders, other_module->id, i); });
                        }
                    }
                    if (!folders.empty()) {
                        ImGui::Separator();
                    }
                    if (ImGui::MenuItem("New folder...")) {
                        const std::string folder_name = Get_new_folder_name(folders);
                        change_folders([&](auto& new_folders) {
                            new_folders.push_back(dCircuit::ModuleFolder{folder_name, {}});
                            circuit::Move_to_folder(new_folders, other_module->id, new_folders.size() - 1);
                        });
                        start_renaming(folders.size(), folder_name);
                    }
                    if (folder && ImGui::MenuItem("Out of the folder")) {
                        change_folders([&](auto& new_folders) { circuit::Move_to_folder(new_folders, other_module->id, std::nullopt); });
                    }
                    ImGui::EndMenu();
                }
                if (folder) {
                    const std::vector<dCircuit::ModuleId>& list = folders[*folder].modules;
                    if (ImGui::MenuItem("Move up", nullptr, false, list.front() != other_module->id)) {
                        change_folders([&](auto& new_folders) { circuit::Move_in_folder(new_folders, other_module->id, -1); });
                    }
                    if (ImGui::MenuItem("Move down", nullptr, false, list.back() != other_module->id)) {
                        change_folders([&](auto& new_folders) { circuit::Move_in_folder(new_folders, other_module->id, 1); });
                    }
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Delete...", nullptr, false, can_edit && !is_main)) {
                    action.delete_module = other_module->id;
                }
                ImGui::EndPopup();
            }
        };

        if ((!is_searching || !modules.empty()) && Begin_section("Modules", is_searching)) {
            if (is_searching) { // All results in one list, without the folders
                std::for_each(modules.begin(), modules.end(), draw_module);
            } else {
                // The main module first, then the folders, then the modules without a folder
                if (const auto main = project.modules.find(project.main_module); main != project.modules.end()) {
                    draw_module(&main->second);
                }
                for (std::size_t i = 0; i < folders.size(); i++) {
                    const dCircuit::ModuleFolder& folder = folders[i];
                    ImGui::PushID(static_cast<int>(i));
                    const bool is_open = ImGui::TreeNodeEx("##folder", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth, "%s (%zu)",
                                                           folder.name.c_str(), folder.modules.size());
                    if (ImGui::BeginPopupContextItem()) {
                        if (ImGui::MenuItem("Rename...")) {
                            start_renaming(i, folder.name);
                        }
                        if (ImGui::MenuItem("Move up", nullptr, false, i > 0)) {
                            change_folders([i](auto& new_folders) { circuit::Move_folder(new_folders, i, -1); });
                        }
                        if (ImGui::MenuItem("Move down", nullptr, false, i + 1 < folders.size())) {
                            change_folders([i](auto& new_folders) { circuit::Move_folder(new_folders, i, 1); });
                        }
                        ImGui::Separator();
                        if (ImGui::MenuItem("Delete folder")) {
                            change_folders([i](auto& new_folders) { new_folders.erase(new_folders.begin() + static_cast<std::ptrdiff_t>(i)); });
                        }
                        ImGui::SetItemTooltip("The modules stay, only without a folder");
                        ImGui::EndPopup();
                    }
                    ImGui::SetItemTooltip("Right click: rename, move or delete the folder.\nRight click on a module: move it into a folder.");
                    if (is_open) {
                        for (const dCircuit::ModuleId id : folder.modules) {
                            if (id != project.main_module) { // It is always at the top
                                draw_module(&project.modules.at(id));
                            }
                        }
                        if (folder.modules.empty()) {
                            ImGui::TextDisabled("Empty. Right click on a module to move it here.");
                        }
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                }
                for (const dCircuit::Module* other_module : modules) {
                    if (other_module->id != project.main_module && !circuit::Find_folder(folders, other_module->id)) {
                        draw_module(other_module);
                    }
                }
            }
            if (!is_searching) {
                ImGui::BeginDisabled(!can_edit);
                if (ImGui::Button("New Module")) {
                    action.create_module = true;
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (project.advanced_mode && ImGui::Button("New Folder")) {
                    const std::string folder_name = Get_new_folder_name(folders);
                    change_folders([&folder_name](auto& new_folders) { new_folders.push_back(dCircuit::ModuleFolder{folder_name, {}}); });
                    start_renaming(folders.size(), folder_name);
                }
                if (project.advanced_mode) {
                    ImGui::SetItemTooltip("To sort your modules. Right click on a module to move it into a folder.");
                }
            }
        }
        Draw_rename_popup(state, folders, action);
        if (!has_results) {
            ImGui::TextDisabled("Nothing found");
        }
        if (!project.advanced_mode) { // So the user knows where the rest is
            ImGui::Spacing();
            ImGui::TextDisabled("More components: File > Advanced Mode");
        }
        ImGui::End();
        return action;
    }
}
