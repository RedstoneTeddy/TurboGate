#include "user_interface.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "imgui/imgui.h"
#include "imgui/imgui_impl_glfw.h"
#include "imgui/imgui_impl_opengl3.h"
#include "imgui/imgui_internal.h" // For the default layout and the status bar

#include "../circuit/instances.hpp"
#include "../editor/actions.hpp"
#include "../editor/module_extraction.hpp"
#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"
#include "library_panel.hpp"
#include "widgets.hpp"

using dEditor::Mode;

// "Library-private" functions
namespace {
    const char* const LIBRARY_TITLE = "Library";
    const char* const PROPERTIES_TITLE = "Properties";
    const char* const TESTS_TITLE = "Tests";
    const char* const METERS_TITLE = "Signal Meters";
    const char* const SETTINGS_TITLE = "Settings";
    const char* const MAKE_MODULE_TITLE = "Make Module";
    const char* const DELETE_MODULE_TITLE = "Delete Module";

    bool Is_new_comment(const editor::ModuleEditor& module_editor) { // Only this one is selected
        const dEditor::Selection& selection = module_editor.Get_selection();
        if (selection.components.size() != 1 || !selection.wires.empty()) {
            return false;
        }
        const dCircuit::Component& component = module_editor.Get_module().components.at(*selection.components.begin());
        return component.type == dCircuit::ComponentType::COMMENT && component.label == editor::NEW_COMMENT_TEXT;
    }

    std::filesystem::path Get_settings_path() {
        return util::Get_program_folder() / "settings.json";
    }

    // What the user can do right now, for the status bar
    const char* Get_hint(const editor::ModuleEditor* module_editor) {
        if (module_editor == nullptr) {
            return "Click on a module in the library to open it";
        }
        switch (module_editor->Get_mode()) {
            case Mode::FLOATING: return "Click: place    Shift+Click: place more than one    R: rotate    Esc: cancel";
            case Mode::WIRE: return "Click on a pin: connect    Click somewhere else: add a corner    Esc: cancel";
            default: break; // It depends on the selection
        }
        const dEditor::Selection& selection = module_editor->Get_selection();
        if (selection.components.empty() && selection.wires.size() == 1) {
            return "Drag the wire: move it    Right-click: label and color    Del: delete";
        }
        if (selection.components.size() > 1) {
            return "Drag: move    R: rotate    Del: delete    Ctrl+C, Ctrl+V: copy    Ctrl+G: make a module";
        }
        if (!selection.Is_empty()) {
            return "Drag: move    R: rotate    Del: delete    Ctrl+C, Ctrl+V: copy";
        }
        return "Drag from a pin or a wire: new wire    Right mouse button: move    Mouse wheel: zoom    F: show everything";
    }
}


namespace ui {

    UserInterface::UserInterface(engine::Window& window)
        : window(window), controls(document, simulation), project_files(window, document, message, [this] { this->Show_project(); }), memory_files(window, document, message) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        this->layout_path = util::Path_to_text(util::Get_program_folder() / "layout.ini");
        io.IniFilename = this->layout_path.c_str(); // Remembers the positions of the panels

        ImGui::StyleColorsLight();
        ImGuiStyle& style = ImGui::GetStyle();
        style.FrameRounding = 4.0f;
        style.TabRounding = 4.0f;
        style.Colors[ImGuiCol_WindowBg] = ImVec4(0.97f, 0.97f, 0.98f, 1.0f);
        ImGui_ImplGlfw_InitForOpenGL(window.Get_window(), true); // Has to be before the scale is read, or it crashes on Linux
        const float scale = ImGui_ImplGlfw_GetContentScaleForWindow(window.Get_window()); // 1.5 if Windows is set to 150 %
        style.ScaleAllSizes(scale);
        style.FontScaleDpi = scale;

        const std::string font_file = util::Read_file(util::Get_asset_path("fonts/Roboto-Medium.ttf"));
        void* font_data = ImGui::MemAlloc(font_file.size()); // ImGui deletes this itself
        std::copy(font_file.begin(), font_file.end(), static_cast<char*>(font_data));
        io.Fonts->AddFontFromMemoryTTF(font_data, static_cast<int>(font_file.size()), 16.0f);

        ImGui_ImplOpenGL3_Init("#version 430 core");

        this->settings = Load_settings(Get_settings_path());
        this->saved_settings = this->settings;
        this->Show_project();
    }

    UserInterface::~UserInterface() {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
    }



    // Frame
    void UserInterface::Draw_frame() {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        this->window.Set_max_fps(this->settings.limit_fps ? this->settings.max_fps : 0);
        if (this->window.Get_vsync() != this->settings.vsync) {
            this->window.Set_vsync(this->settings.vsync);
        }
        this->document.Update();
        if (this->controls.Update(this->Get_current_tab() != nullptr)) {
            this->problems.Refresh();
        }
        this->Handle_shortcuts();
        this->Draw_menu();
        if (!this->controls.Is_full_window()) {
            this->Draw_status_bar(); // Before the dock space, because it takes some space away from it
        }
        this->Draw_dock_space();

        // The properties have to be the first panel. If the user clicks somewhere else while typing, the text is used before anything else happens.
        if (!this->controls.Is_full_window()) {
            this->Draw_panels();
        }
        // These can close tabs, so they come before the tabs are drawn
        this->project_files.Draw_popups();
        this->memory_files.Draw_popup();
        this->Draw_make_module_popup();
        this->Draw_delete_module_popup();
        this->Draw_canvas();

        // Everything that had to wait until the panels were drawn
        this->project_files.Save_if_requested();
        this->controls.Do_requested_action();
        this->controls.Draw_start_progress();
        this->Draw_settings_window();

        const std::string marker = this->document.Is_modified() ? "* " : "";
        this->window.Set_title(marker + this->document.Get_project().name + " - Logic Gate Simulator");
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        this->Show_file_dialogs();
    }

    // Everything below the menu is one big dock space. The user can move the panels around in it.
    void UserInterface::Draw_dock_space() {
        const unsigned int dock_space = ImGui::GetID("dock_space");
        if (ImGui::DockBuilderGetNode(dock_space) == nullptr) {
            this->Create_default_layout(dock_space); // Only at the very first start
        }
        // In the full window mode it is invisible, but the panels keep their places in it
        ImGui::DockSpaceOverViewport(dock_space, nullptr, this->controls.Is_full_window() ? ImGuiDockNodeFlags_KeepAliveOnly : ImGuiDockNodeFlags_None);
        if (const ImGuiDockNode* central_node = ImGui::DockBuilderGetCentralNode(dock_space)) {
            this->canvas_dock_id = central_node->ID;
        }
    }

    void UserInterface::Draw_panels() {
        const bool can_edit = this->simulation.Can_edit();
        this->properties.Draw(PROPERTIES_TITLE, this->document, this->current_module, can_edit);
        if (this->properties.Get_file_request() != 0) {
            this->memory_files.Ask_for_content(this->current_module, this->properties.Get_file_request());
        }
        this->Handle_library();

        const std::vector<dCircuit::Problem> no_problems;
        const auto& start_problems = this->controls.Is_start_current() ? this->simulation.Get_problems() : no_problems;
        if (const auto clicked_problem = this->problems.Draw(this->document, start_problems, this->settings)) {
            this->Show_problem(*clicked_problem);
        }
        ImGui::SetNextWindowDockID(this->problems.Get_dock_id(), ImGuiCond_FirstUseEver); // For users with a layout from before there were tests
        if (const dCircuit::ModuleId module_id = this->tests.Draw(TESTS_TITLE, this->document, this->current_module, can_edit); module_id != 0) {
            this->Open_module(module_id);
        }
        ImGui::SetNextWindowDockID(this->problems.Get_dock_id(), ImGuiCond_FirstUseEver);
        this->meters.Draw(METERS_TITLE, this->simulation);
    }

    // The tabs, the windows of the memories in front of them, and what the user drags from the library to the canvas
    void UserInterface::Draw_canvas() {
        const bool is_full_window = this->controls.Is_full_window();
        if (std::exchange(this->was_full_window, is_full_window) != is_full_window) {
            this->memories.Show_in_front();
            if (CanvasTab* tab = this->Get_current_tab(); tab != nullptr && !is_full_window) {
                tab->Focus();
            }
        }

        const editor::ModuleEditor* placing_editor = this->Get_current_editor(); // Something hangs on the mouse
        if (placing_editor != nullptr && placing_editor->Get_mode() != Mode::FLOATING) {
            placing_editor = nullptr;
        }
        const std::uint64_t old_edit_count = placing_editor == nullptr ? 0 : placing_editor->Get_edit_count();
        this->Draw_tabs();
        this->memories.Draw(this->simulation, this->document.Get_project());
        if (const auto& request = this->memories.Get_save_request()) {
            this->memory_files.Save_content(this->simulation, *request);
        }

        if (this->is_dragging_from_library && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            this->is_dragging_from_library = false;
            CanvasTab* tab = this->Get_current_tab();
            if (tab != nullptr && tab->Is_hovered()) { // Dropped on the canvas. Otherwise it was just a click, and the next click places it.
                this->Get_current_editor()->Place_floating(ImGui::GetIO().KeyShift);
            }
        }
        if (placing_editor != nullptr && placing_editor == this->Get_current_editor() && placing_editor->Get_mode() == Mode::IDLE
            && placing_editor->Get_edit_count() != old_edit_count && Is_new_comment(*placing_editor)) {
            this->properties.Edit_comment(); // It was just placed, so now it needs a text
        }
    }

    // The program stands still while one of them is open
    void UserInterface::Show_file_dialogs() {
        if (!this->project_files.Wants_file_dialog() && !this->memory_files.Wants_file_dialog()) {
            return;
        }
        try {
            this->project_files.Show_file_dialog();
            this->memory_files.Show_file_dialog();
        } catch (const std::exception& e) {
            util::Log_error("ui/user_interface.cpp", e.what());
            this->message.Show(e.what(), true);
        }
        ImGui::GetIO().ClearEventsQueue(); // Keys and clicks for the dialog are not for this window
        ImGui::GetIO().ClearInputKeys();
        ImGui::GetIO().ClearInputMouse();
    }

    void UserInterface::Create_default_layout(unsigned int dock_space) {
        ImGui::DockBuilderAddNode(dock_space, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dock_space, ImGui::GetMainViewport()->WorkSize);
        unsigned int middle = dock_space;
        const unsigned int left = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Left, 0.16f, nullptr, &middle);
        const unsigned int right = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Right, 0.2f, nullptr, &middle);
        const unsigned int bottom = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Down, 0.18f, nullptr, &middle);
        ImGui::DockBuilderDockWindow(LIBRARY_TITLE, left);
        ImGui::DockBuilderDockWindow(PROPERTIES_TITLE, right);
        ImGui::DockBuilderDockWindow(PROBLEMS_WINDOW, bottom);
        ImGui::DockBuilderDockWindow(TESTS_TITLE, bottom);
        ImGui::DockBuilderDockWindow(METERS_TITLE, bottom);
        ImGui::DockBuilderFinish(dock_space);
    }



    // Tabs
    void UserInterface::Draw_tabs() {
        dCircuit::ModuleId double_clicked_module = 0;
        std::optional<sim::InstanceIndex> requested_instance;
        std::optional<sim::InstanceIndex> last_instance; // Where the user comes from
        bool wants_to_make_module = false;
        for (const auto& tab : this->tabs) {
            if (!this->controls.Is_full_window()) {
                tab->Draw(this->document, this->simulation, this->renderer, this->settings.show_grid, this->canvas_dock_id);
                if (tab->Is_focused()) {
                    this->current_module = tab->Get_module_id();
                }
            } else if (tab->Get_module_id() == this->current_module) {
                tab->Draw_full_window(this->document, this->simulation, this->renderer, this->settings.show_grid);
            } else {
                continue;
            }
            if (tab->Get_double_clicked_module() != 0) {
                double_clicked_module = tab->Get_double_clicked_module();
            }
            if (tab->Wants_to_edit_comment()) {
                this->properties.Edit_comment();
            }
            wants_to_make_module = wants_to_make_module || tab->Wants_to_make_module();
            if (tab->Get_requested_instance()) {
                requested_instance = tab->Get_requested_instance();
                last_instance = tab->Get_instance();
            }
            if (tab->Get_requested_memory()) {
                this->memories.Open(this->simulation, *tab->Get_instance(), *tab->Get_requested_memory());
            }
        }
        std::erase_if(this->tabs, [](const auto& tab) { return !tab->Is_open(); });
        if (wants_to_make_module) {
            this->Ask_to_make_module();
        }
        if (double_clicked_module != 0) {
            this->Open_module(double_clicked_module);
        }
        if (requested_instance) {
            this->Open_instance(*requested_instance, last_instance);
        }
        if (this->Get_current_tab() == nullptr) {
            this->current_module = this->tabs.empty() ? 0 : this->tabs.back()->Get_module_id();
        }
    }

    void UserInterface::Open_instance(sim::InstanceIndex instance, std::optional<sim::InstanceIndex> last_instance) {
        this->Open_module(this->simulation.Get_instance(instance).module_id);
        this->Get_current_tab()->Show_instance(this->simulation, instance);

        // If the user goes back to the outside, select the component they come from
        dEditor::Selection selection;
        while (last_instance && *last_instance != sim::MAIN_INSTANCE) {
            const sim::ModuleInstance& inner = this->simulation.Get_instance(*last_instance);
            if (inner.parent == instance) {
                selection.components.insert(inner.component);
            }
            last_instance = inner.parent;
        }
        this->Get_current_editor()->Select(selection);
    }

    void UserInterface::Open_module(dCircuit::ModuleId module_id) {
        this->current_module = module_id;
        if (CanvasTab* tab = this->Get_current_tab()) {
            tab->Focus();
        } else if (this->document.Get_project().modules.contains(module_id)) {
            this->tabs.push_back(std::make_unique<CanvasTab>(module_id));
        }
    }

    CanvasTab* UserInterface::Get_current_tab() {
        const auto found = std::find_if(this->tabs.begin(), this->tabs.end(), [this](const auto& tab) {
            return tab->Get_module_id() == this->current_module;
        });
        return found == this->tabs.end() ? nullptr : found->get();
    }

    editor::ModuleEditor* UserInterface::Get_current_editor() {
        return this->Get_current_tab() == nullptr ? nullptr : &this->document.Get_editor(this->current_module);
    }

    void UserInterface::Start_floating(const dEditor::Fragment& fragment) {
        if (CanvasTab* tab = this->Get_current_tab()) {
            this->Get_current_editor()->Start_floating(fragment);
            tab->Focus();
        }
    }

    void UserInterface::Copy(bool delete_original) {
        editor::ModuleEditor* module_editor = this->Get_current_editor();
        if (module_editor == nullptr || module_editor->Get_selection().components.empty()) {
            return; // Keep what was copied before
        }
        this->document.clipboard = delete_original ? module_editor->Cut_selected() : module_editor->Copy_selected();
    }

    void UserInterface::Ask_to_make_module() {
        editor::ModuleEditor* module_editor = this->Get_current_editor();
        if (module_editor == nullptr) {
            return;
        }
        const dCircuit::Module& module = module_editor->Get_module();
        const std::unordered_set<dCircuit::ComponentId> selected = module_editor->Get_selected_with_contents();
        const editor::ExtractedModule preview = editor::Extract_module(this->document.Get_project(), module, selected); // Changes nothing
        if (!preview.error.empty()) {
            this->message.Show(preview.error, true);
            return;
        }
        this->new_module_name = "New Module";
        if (const auto& clicked = module_editor->Get_selection().components; clicked.size() == 1) { // Out of a group: use its name
            const dCircuit::Component& component = module.components.at(*clicked.begin());
            if (component.type == dCircuit::ComponentType::GROUP && !component.label.empty()) {
                this->new_module_name = component.label;
            }
        }
        this->new_module_info = std::format("{} will be replaced by one module with {} and {}.", Format_count(preview.components.size(), "component"),
                                            Format_count(preview.inputs.size(), "input"), Format_count(preview.outputs.size(), "output"));
        if (preview.components.size() < selected.size()) {
            this->new_module_info += "\nSwitches, buttons, lamps, displays and module pins stay outside.";
        }
        this->show_make_module_popup = true;
    }

    void UserInterface::Delete_module(dCircuit::ModuleId module_id) {
        const std::vector<circuit::ModuleUser> users = circuit::Find_users(this->document.Get_project(), module_id);
        this->document.Delete_module(module_id);
        std::erase_if(this->tabs, [module_id](const auto& tab) { return tab->Get_module_id() == module_id; });
        if (this->current_module == module_id) { // Continue where it was used, because only there the user can undo it
            this->Open_module(users.empty() ? this->document.Get_project().main_module : users.front().module_id);
        }
    }



    // Keyboard
    void UserInterface::Handle_shortcuts() {
        if (Is_any_popup_open() || this->controls.Handle_shortcuts()) {
            return;
        }
        const auto is_pressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };

        // Files
        if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
            ImGui::ClearActiveID(); // If the user is typing something, it belongs to the project too
            this->project_files.Request_save();
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) {
            ImGui::ClearActiveID();
            this->project_files.Choose_save_folder();
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
            this->project_files.Ask_for_project();
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_Comma)) {
            this->show_settings = !this->show_settings;
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_N)) {
            this->project_files.Ask_for_new_project();
        }

        CanvasTab* tab = this->Get_current_tab();
        editor::ModuleEditor* module_editor = this->Get_current_editor();
        if (tab == nullptr || ImGui::GetIO().WantTextInput) {
            return; // In a text field, these keys change the text
        }
        if (is_pressed(ImGuiKey_F)) {
            tab->Fit_to_view();
        }
        if (!this->simulation.Can_edit()) {
            return; // Everything below changes the circuit
        }
        if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_Z)) {
            module_editor->Undo();
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_Y) || is_pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) {
            module_editor->Redo();
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_C)) {
            this->Copy(false);
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_X)) {
            this->Copy(true);
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_V)) {
            this->Start_floating(this->document.clipboard);
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_D)) {
            this->Start_floating(module_editor->Copy_selected());
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_G)) {
            module_editor->Make_group();
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_G)) {
            this->Ask_to_make_module();
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_A)) {
            module_editor->Select_all();
        } else if (is_pressed(ImGuiKey_Delete) || is_pressed(ImGuiKey_Backspace)) {
            module_editor->Delete_selected();
        } else if (is_pressed(ImGuiKey_R)) {
            module_editor->Rotate();
        } else if (is_pressed(ImGuiKey_LeftArrow)) {
            module_editor->Move_selected({-1, 0});
        } else if (is_pressed(ImGuiKey_RightArrow)) {
            module_editor->Move_selected({1, 0});
        } else if (is_pressed(ImGuiKey_UpArrow)) {
            module_editor->Move_selected({0, -1});
        } else if (is_pressed(ImGuiKey_DownArrow)) {
            module_editor->Move_selected({0, 1});
        } else if (is_pressed(ImGuiKey_Escape)) {
            if (module_editor->Get_mode() == Mode::IDLE) {
                module_editor->Select({});
            } else {
                module_editor->Cancel();
            }
        }
    }



    // Menu
    void UserInterface::Draw_menu() {
        if (!ImGui::BeginMainMenuBar()) {
            return;
        }
        if (this->controls.Is_full_window()) {
            this->controls.Draw_toolbar();
            ImGui::EndMainMenuBar();
            return;
        }
        if (ImGui::BeginMenu("File")) {
            this->Draw_file_menu();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit", this->Get_current_tab() != nullptr && this->simulation.Can_edit())) {
            this->Draw_edit_menu();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            CanvasTab* tab = this->Get_current_tab();
            if (ImGui::MenuItem("Show Whole Circuit", "F", false, tab != nullptr)) {
                tab->Fit_to_view();
            }
            ImGui::MenuItem("Grid", nullptr, &this->settings.show_grid);
            ImGui::EndMenu();
        }
        this->controls.Draw_toolbar();
        ImGui::EndMainMenuBar();
    }

    void UserInterface::Draw_file_menu() {
        if (ImGui::MenuItem("New Project", "Ctrl+N")) {
            this->project_files.Ask_for_new_project();
        }
        if (ImGui::MenuItem("Open Project...", "Ctrl+O")) {
            this->project_files.Ask_for_project();
        }
        if (ImGui::BeginMenu("Open Recent", this->project_files.Has_recent_projects())) {
            this->project_files.Draw_recent_menu();
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Open Example")) {
            this->project_files.Ask_for_example();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S")) {
            this->project_files.Request_save();
        }
        if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S")) {
            this->project_files.Choose_save_folder();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Settings...", "Ctrl+,")) {
            this->show_settings = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Quit")) {
            this->window.Close(); // The main loop asks Request_close
        }
    }

    void UserInterface::Draw_edit_menu() {
        editor::ModuleEditor* module_editor = this->Get_current_editor();
        const bool has_components = !module_editor->Get_selection().components.empty();
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, module_editor->Can_undo())) {
            module_editor->Undo();
        }
        if (ImGui::MenuItem("Redo", "Ctrl+Y", false, module_editor->Can_redo())) {
            module_editor->Redo();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Cut", "Ctrl+X", false, has_components)) {
            this->Copy(true);
        }
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, has_components)) {
            this->Copy(false);
        }
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, !this->document.clipboard.components.empty())) {
            this->Start_floating(this->document.clipboard);
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, has_components)) {
            this->Start_floating(module_editor->Copy_selected());
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Make Module...", "Ctrl+G", false, has_components)) {
            this->Ask_to_make_module();
        }
        if (ImGui::MenuItem("Make Group", "Ctrl+Shift+G", false, has_components)) {
            module_editor->Make_group();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Rotate", "R", false, has_components)) {
            module_editor->Rotate();
        }
        if (ImGui::MenuItem("Delete", "Del", false, !module_editor->Get_selection().Is_empty())) {
            module_editor->Delete_selected();
        }
        if (ImGui::MenuItem("Select All", "Ctrl+A")) {
            module_editor->Select_all();
        }
    }



    // Panels
    void UserInterface::Handle_library() {
        const LibraryAction action = Draw_library(LIBRARY_TITLE, this->document.Get_project(), this->document.Get_unused_modules(), this->current_module, this->simulation.Can_edit());
        if (action.new_component) {
            this->Start_floating(*action.new_component);
            this->is_dragging_from_library = true;
        }
        if (action.open_module != 0) {
            this->Open_module(action.open_module);
        }
        if (action.delete_module != 0) {
            this->module_to_delete = action.delete_module;
            this->show_delete_module_popup = true;
        }
        if (action.create_module) {
            this->Open_module(this->document.Add_module("New Module"));
        }
    }

    // Opens the module and selects what is wrong. A broken wire may be invisible, but it can be deleted like this.
    void UserInterface::Show_problem(const dCircuit::Problem& problem) {
        dEditor::Selection selection;
        if (problem.wire != 0) {
            selection.wires.insert(problem.wire);
        } else if (problem.component != 0) {
            selection.components.insert(problem.component);
            selection.components.insert(problem.more_components.begin(), problem.more_components.end());
        }
        this->Open_module(problem.module_id);
        this->document.Get_editor(problem.module_id).Select(selection);
        this->Get_current_tab()->Show_selection();
    }

    void UserInterface::Draw_status_bar() {
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
        if (ImGui::BeginViewportSideBar("##status_bar", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), flags) && ImGui::BeginMenuBar()) {
            ImGui::Text("%.0f fps", ImGui::GetIO().Framerate);
            ImGui::Separator();
            if (const CanvasTab* tab = this->Get_current_tab()) {
                ImGui::Text("Zoom: %.0f %%", tab->Get_camera().zoom / render::Camera{}.zoom * 100.0);
                ImGui::Separator();
            }
            if (this->message.Is_visible()) {
                ImGui::TextColored(this->message.Is_error() ? ERROR_TEXT_COLOR : READY_TEXT_COLOR, "%s", this->message.Get_text().c_str());
                ImGui::Separator();
            }
            if (this->simulation.Is_active()) {
                this->Draw_simulation_status();
            } else {
                this->Draw_editor_status();
            }
            ImGui::EndMenuBar();
        }
        ImGui::End();
    }

    void UserInterface::Draw_simulation_status() {
        const bool is_running = this->simulation.Get_state() == dSim::RunState::RUNNING;
        ImGui::Text("%s", is_running ? "Running" : "Paused");
        ImGui::Separator();
        ImGui::Text("Tick %s", Format_number(this->simulation.Get_tick()).c_str());
        ImGui::Separator();
        if (is_running) {
            ImGui::Text("%s ticks/s", Format_number(static_cast<std::uint64_t>(this->simulation.Get_measured_speed() + 0.5)).c_str());
            ImGui::Separator();
        }
        if (this->controls.Is_just_ready()) { // Like a receipt for the click on "Run"
            ImGui::TextColored(READY_TEXT_COLOR, "Ready: %s gates, translated in %.1f ms",
                               Format_number(this->simulation.Get_gate_count()).c_str(), this->simulation.Get_start_seconds() * 1000.0);
            ImGui::Separator();
        }
        ImGui::TextDisabled("Click on switches and buttons    Double-click on a module or memory: look inside    F10: 1 tick    Shift+F5: stop and edit");
    }

    void UserInterface::Draw_editor_status() {
        if (this->controls.Has_start_failed()) {
            ImGui::TextColored(ERROR_TEXT_COLOR, "The simulation can not start, look at the problems");
            ImGui::Separator();
        }
        const editor::ModuleEditor* module_editor = this->Get_current_editor();
        if (module_editor != nullptr && !module_editor->Get_message().empty()) {
            ImGui::TextColored(ERROR_TEXT_COLOR, "%s", module_editor->Get_message().c_str());
            ImGui::Separator();
        }
        ImGui::TextDisabled("%s", Get_hint(module_editor));
    }



    // Files
    void UserInterface::Show_project() {
        this->controls.Reset();
        this->tabs.clear();
        this->memories.Close_all();
        this->meters.Reset();
        this->simulation.Forget_meters();
        this->is_dragging_from_library = false;
        this->Open_module(this->document.Get_project().main_module);
    }



    // Popups
    void UserInterface::Draw_settings_window() {
        if (this->show_settings) {
            ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
            if (ImGui::Begin(SETTINGS_TITLE, &this->show_settings, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking)) {
                Draw_settings(this->settings);
            }
            ImGui::End();
        }
        if (this->settings != this->saved_settings && !ImGui::IsAnyItemActive()) { // Not while a slider still moves
            this->saved_settings = this->settings;
            Save_settings(this->settings, Get_settings_path());
        }
    }

    void UserInterface::Draw_make_module_popup() {
        if (!Begin_popup(MAKE_MODULE_TITLE, this->show_make_module_popup)) {
            return;
        }
        ImGui::TextUnformatted(this->new_module_info.c_str());
        ImGui::Spacing();
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f); // Otherwise it is white on white
        const bool pressed_enter = Input_text("Name", this->new_module_name, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        ImGui::PopStyleVar();
        ImGui::BeginDisabled(this->new_module_name.empty());
        const bool is_clicked = ImGui::Button("Make Module");
        ImGui::EndDisabled();
        if (is_clicked || (pressed_enter && !this->new_module_name.empty())) {
            const std::string error = this->document.Make_module(this->current_module, this->new_module_name);
            if (error.empty()) {
                this->message.Show("Done. Double-click on the module to look inside", false);
            } else {
                this->message.Show(error, true);
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (Cancel_button()) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void UserInterface::Draw_delete_module_popup() {
        if (!Begin_popup(DELETE_MODULE_TITLE, this->show_delete_module_popup)) {
            return;
        }
        const dCircuit::Project& project = this->document.Get_project();
        const std::vector<circuit::ModuleUser> users = circuit::Find_users(project, this->module_to_delete);
        ImGui::Text("Do you want to delete the module \"%s\"?", project.modules.at(this->module_to_delete).name.c_str());
        if (users.empty()) {
            ImGui::TextUnformatted("It is not used anywhere. This can not be undone.");
        } else {
            ImGui::TextUnformatted("It will also disappear from the modules that use it:");
            const std::size_t max_lines = 10;
            for (std::size_t i = 0; i < std::min(users.size(), max_lines); i++) {
                ImGui::BulletText("%s (%s)", project.modules.at(users[i].module_id).name.c_str(), Format_count(static_cast<std::size_t>(users[i].instance_count), "time").c_str());
            }
            if (users.size() > max_lines) {
                ImGui::BulletText("and %zu more", users.size() - max_lines);
            }
            ImGui::TextUnformatted(users.size() == 1 ? "To get it back, use Undo in that module." : "To get it back, use Undo in one of them.");
        }
        ImGui::Spacing();
        if (ImGui::Button("Delete")) {
            this->Delete_module(this->module_to_delete);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (Cancel_button()) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
