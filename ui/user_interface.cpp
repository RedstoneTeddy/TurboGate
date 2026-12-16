#include "user_interface.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <utility>

#include "imgui/imgui.h"
#include "imgui/imgui_impl_glfw.h"
#include "imgui/imgui_impl_opengl3.h"
#include "imgui/imgui_internal.h" // For the default layout and the status bar

#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"
#include "library_panel.hpp"
#include "widgets.hpp"

using dEditor::Mode;

// "Library-private" functions
namespace {
    const char* const LIBRARY_TITLE = "Library";
    const char* const PROPERTIES_TITLE = "Properties";
    const char* const PROBLEMS_TITLE = "Problems###problems";
    const char* const OPEN_TITLE = "Open Project";
    const char* const SAVE_TITLE = "Save Project As";
    const char* const UNSAVED_TITLE = "Unsaved Changes";
    const std::size_t MAX_RECENT_PROJECTS = 8;
    const std::vector<std::uint64_t> speeds = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 100000, 1000000, dSim::UNLIMITED_SPEED}; // Ticks per second

    // 1234567 -> "1 234 567"
    std::string Format_number(std::uint64_t number) {
        std::string text = std::to_string(number);
        for (std::size_t i = text.size(); i > 3; i -= 3) {
            text.insert(i - 3, " ");
        }
        return text;
    }

    std::string Format_speed(std::uint64_t speed) {
        return speed == dSim::UNLIMITED_SPEED ? "Unlimited" : Format_number(speed) + " ticks/s";
    }

    // A button with an icon in the menu bar. The shortcut is only shown, not handled.
    bool Icon_button(const char* name, const char* shortcut, const render::Icon& icon, bool is_enabled) {
        const float size = ImGui::GetFontSize(); // The icons have 16 pixels, like the font
        ImGui::BeginDisabled(!is_enabled);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        const bool is_clicked = ImGui::ImageButton(name, static_cast<ImTextureID>(icon.Get_texture()), ImVec2(size, size));
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s (%s)", name, shortcut);
        }
        return is_clicked;
    }

    std::filesystem::path Get_recent_projects_path() {
        return util::Get_program_folder() / "recent_projects.txt";
    }

    bool Begin_popup(const char* title) {
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        return ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    }

    // The text field for a folder. Returns true if the user pressed enter.
    bool Draw_path_field(std::string& path_text, const std::string& error) {
        const float width = ImGui::GetFontSize() * 40.0f;
        ImGui::SetNextItemWidth(width);
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        const bool pressed_enter = ui::Input_text("##path", path_text, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PushTextWrapPos(width);
        ui::Error_text(error);
        ImGui::PopTextWrapPos();
        return pressed_enter;
    }

    // What the user can do right now, for the status bar
    const char* Get_hint(const editor::ModuleEditor* module_editor) {
        if (module_editor == nullptr) {
            return "Click on a module in the library to open it";
        }
        switch (module_editor->Get_mode()) {
            case Mode::FLOATING: return "Click: place    Shift+Click: place more than one    R: rotate    Esc: cancel";
            case Mode::WIRE: return "Click on a pin: connect    Click somewhere else: add a corner    Esc: cancel";
            default: break;
        }
        const dEditor::Selection& selection = module_editor->Get_selection();
        if (selection.components.empty() && selection.wires.size() == 1) {
            return "Drag the wire: move it    Del: delete";
        }
        if (!selection.Is_empty()) {
            return "Drag: move    R: rotate    Del: delete    Ctrl+C, Ctrl+V: copy";
        }
        return "Drag from a pin or a wire: new wire    Right mouse button: move    Mouse wheel: zoom    F: show everything";
    }
}


namespace ui {

    UserInterface::UserInterface(engine::Window& window) : window(window) {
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
        const float scale = ImGui_ImplGlfw_GetContentScaleForWindow(window.Get_window()); // 1.5 if Windows is set to 150 %
        style.ScaleAllSizes(scale);
        style.FontScaleDpi = scale;

        const std::string font_file = util::Read_file(util::Get_asset_path("fonts/Roboto-Medium.ttf"));
        void* font_data = ImGui::MemAlloc(font_file.size()); // ImGui deletes this itself
        std::copy(font_file.begin(), font_file.end(), static_cast<char*>(font_data));
        io.Fonts->AddFontFromMemoryTTF(font_data, static_cast<int>(font_file.size()), 16.0f);

        ImGui_ImplGlfw_InitForOpenGL(window.Get_window(), true);
        ImGui_ImplOpenGL3_Init("#version 430 core");

        this->Load_recent_projects();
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

        this->document.Update();
        this->simulation.Update();
        this->Handle_shortcuts();
        this->Draw_menu();
        if (!this->is_full_window) {
            this->Draw_status_bar(); // Before the dock space, because it takes some space away from it
        }
        const unsigned int dock_space = ImGui::GetID("dock_space");
        if (ImGui::DockBuilderGetNode(dock_space) == nullptr) {
            this->Create_default_layout(dock_space); // Only at the very first start
        }
        // In the full window mode it is invisible, but the panels keep their places in it
        ImGui::DockSpaceOverViewport(dock_space, nullptr, this->is_full_window ? ImGuiDockNodeFlags_KeepAliveOnly : ImGuiDockNodeFlags_None);
        if (const ImGuiDockNode* central_node = ImGui::DockBuilderGetCentralNode(dock_space)) {
            this->canvas_dock_id = central_node->ID;
        }

        // The properties have to be the first panel. If the user clicks somewhere else while typing, the text is used before anything else happens.
        if (!this->is_full_window) {
            this->properties.Draw(PROPERTIES_TITLE, this->document, this->current_module, !this->simulation.Is_active());
            this->Handle_library();
            this->Draw_problems();
        }
        this->Draw_tabs();

        if (this->is_dragging_from_library && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            this->is_dragging_from_library = false;
            CanvasTab* tab = this->Get_current_tab();
            if (tab != nullptr && tab->Is_hovered()) { // Dropped on the canvas. Otherwise it was just a click, and the next click places it.
                this->Get_current_editor()->Place_floating(ImGui::GetIO().KeyShift);
            }
        }
        if (std::exchange(this->save_requested, false)) {
            this->Save();
        }
        if (const std::function<void()> action = std::exchange(this->simulation_action, nullptr)) {
            action();
        }
        this->Draw_open_popup();
        this->Draw_save_popup();
        this->Draw_unsaved_popup();

        const std::string marker = this->document.Is_modified() ? "* " : "";
        this->window.Set_title(marker + this->document.Get_project().name + " - Logic Gate Simulator");
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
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
        ImGui::DockBuilderDockWindow(PROBLEMS_TITLE, bottom);
        ImGui::DockBuilderFinish(dock_space);
    }



    // Tabs
    void UserInterface::Draw_tabs() {
        dCircuit::ModuleId double_clicked_module = 0;
        std::optional<sim::InstanceIndex> requested_instance;
        for (const auto& tab : this->tabs) {
            if (!this->is_full_window) {
                tab->Draw(this->document, this->simulation, this->renderer, this->show_grid, this->canvas_dock_id);
                if (tab->Is_focused()) {
                    this->current_module = tab->Get_module_id();
                }
            } else if (tab->Get_module_id() == this->current_module) {
                tab->Draw_full_window(this->document, this->simulation, this->renderer, this->show_grid);
            } else {
                continue;
            }
            if (tab->Get_double_clicked_module() != 0) {
                double_clicked_module = tab->Get_double_clicked_module();
            }
            if (tab->Get_requested_instance()) {
                requested_instance = tab->Get_requested_instance();
            }
        }
        std::erase_if(this->tabs, [](const auto& tab) { return !tab->Is_open(); });
        if (double_clicked_module != 0) {
            this->Open_module(double_clicked_module);
        }
        if (requested_instance) {
            this->Open_instance(*requested_instance);
        }
        if (this->Get_current_tab() == nullptr) {
            this->current_module = this->tabs.empty() ? 0 : this->tabs.back()->Get_module_id();
        }
    }

    void UserInterface::Open_instance(sim::InstanceIndex instance) {
        this->Open_module(this->simulation.Get_instance(instance).module_id);
        this->Get_current_tab()->Show_instance(this->simulation, instance);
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
        this->document.clipboard = module_editor->Copy_selected();
        if (delete_original) {
            module_editor->Delete_selected();
        }
    }



    // Simulation
    bool UserInterface::Start_simulation() {
        if (this->simulation.Is_active()) {
            return true;
        }
        this->document.Stop_everything();
        this->is_dragging_from_library = false;
        if (!this->simulation.Start(this->document.Get_project(), this->document.Get_folder())) {
            this->failed_revision = this->document.Get_revision();
            return false;
        }
        this->failed_revision = 0;
        return true;
    }

    void UserInterface::Toggle_run() {
        this->simulation_action = [this] {
            if (this->simulation.Get_state() == dSim::RunState::RUNNING) {
                this->simulation.Pause();
            } else if (this->Start_simulation()) {
                this->simulation.Run();
            }
        };
    }

    void UserInterface::Step() {
        this->simulation_action = [this] {
            const bool was_active = this->simulation.Is_active();
            if (this->Start_simulation() && was_active) { // The first click only starts it, so you can set the switches before anything happens
                this->simulation.Step();
            }
        };
    }

    void UserInterface::Stop() {
        this->simulation.Stop();
        if (std::exchange(this->is_full_window, false)) {
            if (CanvasTab* tab = this->Get_current_tab()) {
                tab->Focus();
            }
        }
    }

    void UserInterface::Toggle_full_window() {
        if (this->is_full_window) {
            this->is_full_window = false;
            this->Get_current_tab()->Focus();
            return;
        }
        this->simulation_action = [this] {
            const bool was_active = this->simulation.Is_active();
            if (this->Get_current_tab() != nullptr && this->Start_simulation()) {
                this->is_full_window = true;
                if (!was_active) {
                    this->simulation.Run();
                }
            }
        };
    }

    bool UserInterface::Handle_simulation_shortcuts() {
        if (ImGui::IsKeyPressed(ImGuiKey_F10)) { // Keep it pressed to do many steps
            this->Step();
        } else if (ImGui::IsKeyChordPressed(ImGuiKey_F5)) {
            this->Toggle_run();
        } else if (ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiKey_F5)) {
            this->Stop();
        } else if (ImGui::IsKeyChordPressed(ImGuiKey_F11)) {
            this->Toggle_full_window();
        } else if (this->is_full_window && ImGui::IsKeyChordPressed(ImGuiKey_Escape)) {
            this->Toggle_full_window();
        } else {
            return false;
        }
        ImGui::ClearActiveID(); // If the user is typing something, it belongs to the project too
        return true;
    }



    // Keyboard
    void UserInterface::Handle_shortcuts() {
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            return;
        }
        if (this->Handle_simulation_shortcuts()) {
            return;
        }
        const auto is_pressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };

        // Files
        if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
            ImGui::ClearActiveID(); // If the user is typing something, it belongs to the project too
            this->save_requested = true;
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) {
            ImGui::ClearActiveID();
            this->show_save_popup = true;
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
            this->Ask_to_save([this] { this->show_open_popup = true; });
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_N)) {
            this->Ask_to_save([this] {
                this->document.New_project();
                this->Show_project();
            });
        }

        CanvasTab* tab = this->Get_current_tab();
        editor::ModuleEditor* module_editor = this->Get_current_editor();
        if (tab == nullptr || ImGui::GetIO().WantTextInput) {
            return; // In a text field, these keys change the text
        }
        if (is_pressed(ImGuiKey_F)) {
            tab->Fit_to_view();
        }
        if (this->simulation.Is_active()) {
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
        if (this->is_full_window) {
            this->Draw_toolbar();
            ImGui::EndMainMenuBar();
            return;
        }
        if (ImGui::BeginMenu("File")) {
            this->Draw_file_menu();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit", this->Get_current_tab() != nullptr && !this->simulation.Is_active())) {
            this->Draw_edit_menu();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            CanvasTab* tab = this->Get_current_tab();
            if (ImGui::MenuItem("Show Whole Circuit", "F", false, tab != nullptr)) {
                tab->Fit_to_view();
            }
            ImGui::MenuItem("Grid", nullptr, &this->show_grid);
            bool vsync = this->window.Get_vsync();
            if (ImGui::MenuItem("V-Sync", nullptr, &vsync)) {
                this->window.Set_vsync(vsync);
            }
            ImGui::EndMenu();
        }
        this->Draw_toolbar();
        ImGui::EndMainMenuBar();
    }

    void UserInterface::Draw_toolbar() {
        const dSim::RunState state = this->simulation.Get_state();
        const bool is_running = state == dSim::RunState::RUNNING;
        const bool is_active = state != dSim::RunState::STOPPED;
        ImGui::Separator();
        if (Icon_button("Run", "F5", this->start_icon, !is_running)) {
            this->Toggle_run();
        }
        if (Icon_button("Pause", "F5", this->pause_icon, is_running)) {
            this->Toggle_run();
        }
        if (Icon_button("Step: 1 tick", "F10", this->step_icon, true)) {
            this->Step();
        }
        if (Icon_button("Stop", "Shift+F5", this->stop_icon, is_active)) {
            this->Stop();
        }

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
        if (ImGui::BeginCombo("##speed", Format_speed(this->simulation.Get_speed()).c_str(), ImGuiComboFlags_HeightLargest)) {
            for (const std::uint64_t speed : speeds) {
                if (ImGui::Selectable(Format_speed(speed).c_str(), speed == this->simulation.Get_speed())) {
                    this->simulation.Set_speed(speed);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Speed. Every gate needs 1 tick.");
        if (ImGui::Button(this->is_full_window ? "Back (Esc)" : "Full Window")) {
            this->Toggle_full_window();
        }
        if (!this->is_full_window) {
            ImGui::SetItemTooltip("Shows only the circuit and starts the simulation (F11)");
        } else {
            ImGui::TextDisabled("Tick %s", Format_number(this->simulation.Get_tick()).c_str());
        }
    }

    void UserInterface::Draw_file_menu() {
        if (ImGui::MenuItem("New Project", "Ctrl+N")) {
            this->Ask_to_save([this] {
                this->document.New_project();
                this->Show_project();
            });
        }
        if (ImGui::MenuItem("Open Project...", "Ctrl+O")) {
            this->Ask_to_save([this] { this->show_open_popup = true; });
        }
        if (ImGui::BeginMenu("Open Recent", !this->recent_projects.empty())) {
            const std::vector<std::filesystem::path> folders = this->recent_projects; // A copy, because opening one changes the list
            for (const std::filesystem::path& folder : folders) {
                if (ImGui::MenuItem(util::Path_to_text(folder).c_str())) {
                    this->Ask_to_save([this, folder] { this->show_open_popup = !this->Open_project(folder); }); // The popup shows the error
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Open Example")) {
            this->Ask_to_save([this] { this->Open_project(util::Get_asset_path("examples") / "Counter", true); });
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S")) {
            this->save_requested = true;
        }
        if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S")) {
            this->show_save_popup = true;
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
        const LibraryAction action = Draw_library(LIBRARY_TITLE, this->document.Get_project(), this->current_module, !this->simulation.Is_active());
        if (action.new_component) {
            this->Start_floating(*action.new_component);
            this->is_dragging_from_library = true;
        }
        if (action.open_module != 0) {
            this->Open_module(action.open_module);
        }
        if (action.create_module) {
            this->Open_module(this->document.Add_module("New Module"));
        }
    }

    void UserInterface::Draw_problems() {
        // The compiler finds a few more problems than the editor, for example a missing memory file
        const bool has_failed = this->failed_revision == this->document.Get_revision();
        const std::vector<dCircuit::Problem>& problems = has_failed ? this->simulation.Get_problems() : this->document.Get_problems();
        const std::string title = problems.empty() ? PROBLEMS_TITLE : std::format("Problems ({})###problems", problems.size());
        if (ImGui::Begin(title.c_str())) {
            if (problems.empty()) {
                ImGui::TextDisabled("No problems");
            }
            ImGuiListClipper clipper; // Only draws the visible lines, in case there are thousands of problems
            clipper.Begin(static_cast<int>(problems.size()));
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                    const dCircuit::Problem& problem = problems[static_cast<std::size_t>(i)];
                    const bool is_critical = problem.level == dCircuit::ProblemLevel::CRITICAL;
                    const std::string& module_name = this->document.Get_project().modules.at(problem.module_id).name;
                    const std::string text = std::format("{}: {} (in {})###{}", is_critical ? "Error" : "Warning", problem.message, module_name, i);
                    ImGui::PushStyleColor(ImGuiCol_Text, is_critical ? ERROR_TEXT_COLOR : WARNING_TEXT_COLOR);
                    if (ImGui::Selectable(text.c_str())) {
                        // Open the module and select what is wrong. A broken wire may be invisible, but it can be deleted like this.
                        dEditor::Selection selection;
                        if (problem.wire != 0) {
                            selection.wires.insert(problem.wire);
                        } else if (problem.component != 0) {
                            selection.components.insert(problem.component);
                        }
                        this->Open_module(problem.module_id);
                        this->document.Get_editor(problem.module_id).Select(selection);
                        this->Get_current_tab()->Show_selection();
                    }
                    ImGui::PopStyleColor();
                }
            }
        }
        ImGui::End();
    }

    void UserInterface::Draw_status_bar() {
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
        if (ImGui::BeginViewportSideBar("##status_bar", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), flags)) {
            if (ImGui::BeginMenuBar()) {
                ImGui::Text("%.0f fps", ImGui::GetIO().Framerate);
                if (const CanvasTab* tab = this->Get_current_tab()) {
                    ImGui::Separator();
                    ImGui::Text("Zoom: %.0f %%", tab->Get_camera().zoom / render::Camera{}.zoom * 100.0);
                }
                ImGui::Separator();
                if (this->simulation.Is_active()) {
                    const bool is_running = this->simulation.Get_state() == dSim::RunState::RUNNING;
                    ImGui::Text("%s", is_running ? "Running" : "Paused");
                    ImGui::Separator();
                    ImGui::Text("Tick %s", Format_number(this->simulation.Get_tick()).c_str());
                    ImGui::Separator();
                    if (is_running) {
                        ImGui::Text("%s ticks/s", Format_number(static_cast<std::uint64_t>(this->simulation.Get_measured_speed() + 0.5)).c_str());
                        ImGui::Separator();
                    }
                    ImGui::TextDisabled("Click on switches and buttons    Double-click on a module: look inside    F10: 1 tick    Shift+F5: stop and edit");
                    ImGui::EndMenuBar();
                    ImGui::End();
                    return;
                }
                if (this->failed_revision == this->document.Get_revision()) {
                    ImGui::TextColored(ERROR_TEXT_COLOR, "The simulation can not start, look at the problems");
                    ImGui::Separator();
                }
                const editor::ModuleEditor* module_editor = this->Get_current_editor();
                if (module_editor != nullptr && !module_editor->Get_message().empty()) {
                    ImGui::TextColored(ERROR_TEXT_COLOR, "%s", module_editor->Get_message().c_str());
                    ImGui::Separator();
                }
                ImGui::TextDisabled("%s", Get_hint(module_editor));
                ImGui::EndMenuBar();
            }
        }
        ImGui::End();
    }



    // Files
    bool UserInterface::Open_project(const std::filesystem::path& project_folder, bool is_example) {
        const std::filesystem::path folder = project_folder.lexically_normal().make_preferred(); // So the same folder always looks the same
        try {
            this->document.Open(folder, is_example);
        } catch (const std::exception& e) {
            this->file_error = e.what();
            this->path_text = util::Path_to_text(folder);
            util::Log_warning("ui/user_interface.cpp", e.what());
            return false;
        }
        util::Log_info("ui/user_interface.cpp", "Opened the project " + util::Path_to_text(folder));
        this->Show_project();
        this->Remember_project();
        return true;
    }

    void UserInterface::Open_last_project() {
        for (const std::filesystem::path& folder : std::vector<std::filesystem::path>(this->recent_projects)) {
            if (std::filesystem::exists(folder / "project.json")) {
                if (this->Open_project(folder)) {
                    return;
                }
                this->show_open_popup = true; // Shows the error
                break;
            }
        }
        const std::string error = std::exchange(this->file_error, "");
        const std::string path = std::exchange(this->path_text, "");
        this->Open_project(util::Get_asset_path("examples") / "Counter", true);
        this->file_error = error;
        this->path_text = path;
    }

    void UserInterface::Show_project() {
        this->Stop();
        this->failed_revision = 0;
        this->tabs.clear();
        this->file_error.clear();
        this->path_text.clear();
        this->is_dragging_from_library = false;
        this->Open_module(this->document.Get_project().main_module);
    }

    void UserInterface::Ask_to_save(const std::function<void()>& next_action) {
        if (!this->document.Is_modified()) {
            next_action();
            return;
        }
        this->after_saving = next_action;
        this->show_unsaved_popup = true;
    }

    bool UserInterface::Request_close() {
        if (!this->document.Is_modified()) {
            return true;
        }
        this->window.Keep_open();
        if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) { // Maybe it is already asking something
            this->Ask_to_save([this] {
                this->document.New_project(); // Nothing is left to save
                this->window.Close();
            });
        }
        return false;
    }

    void UserInterface::Save() {
        if (this->document.Get_folder().empty()) {
            this->show_save_popup = true;
            return;
        }
        try {
            this->document.Save();
            this->Finish_save();
        } catch (const std::exception& e) {
            util::Log_error("ui/user_interface.cpp", e.what());
            this->file_error = e.what();
            this->path_text = util::Path_to_text(this->document.Get_folder());
            this->show_save_popup = true; // Maybe another folder works
        }
    }

    void UserInterface::Finish_save() {
        util::Log_info("ui/user_interface.cpp", "Saved the project " + util::Path_to_text(this->document.Get_folder()));
        this->file_error.clear();
        this->path_text.clear();
        this->Remember_project();
        if (const std::function<void()> next_action = std::exchange(this->after_saving, nullptr)) {
            next_action();
        }
    }

    void UserInterface::Load_recent_projects() {
        std::ifstream file(Get_recent_projects_path(), std::ios::binary);
        std::string line;
        while (std::getline(file, line) && this->recent_projects.size() < MAX_RECENT_PROJECTS) {
            if (!line.empty()) {
                this->recent_projects.push_back(util::Text_to_path(line));
            }
        }
    }

    void UserInterface::Remember_project() {
        const std::filesystem::path folder = this->document.Get_folder();
        if (folder.empty()) {
            return; // The example
        }
        std::erase(this->recent_projects, folder);
        this->recent_projects.insert(this->recent_projects.begin(), folder);
        this->recent_projects.resize(std::min(this->recent_projects.size(), MAX_RECENT_PROJECTS));

        std::ofstream file(Get_recent_projects_path(), std::ios::binary);
        for (const std::filesystem::path& recent_folder : this->recent_projects) {
            file << util::Path_to_text(recent_folder) << "\n";
        }
    }



    // Popups
    void UserInterface::Draw_open_popup() {
        if (std::exchange(this->show_open_popup, false)) {
            if (this->path_text.empty()) {
                this->path_text = util::Path_to_text(this->document.Get_folder());
            }
            ImGui::OpenPopup(OPEN_TITLE);
        }
        if (!Begin_popup(OPEN_TITLE)) {
            return;
        }
        ImGui::TextUnformatted("Folder of the project (the one with project.json in it):");
        const bool pressed_enter = Draw_path_field(this->path_text, this->file_error);
        if (ImGui::Button("Open") || pressed_enter) {
            if (this->Open_project(util::Text_to_path(this->path_text))) {
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            this->file_error.clear();
            this->path_text.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void UserInterface::Draw_save_popup() {
        if (std::exchange(this->show_save_popup, false)) {
            if (this->path_text.empty()) {
                const std::filesystem::path folder = this->document.Get_folder();
                const std::filesystem::path parent = folder.empty() ? util::Get_home_folder() / "Logic Gate Projects" : folder.parent_path();
                const std::string name = this->document.Get_project().name;
                this->path_text = util::Path_to_text(parent / util::Text_to_path(folder.empty() ? name : name + " Copy"));
            }
            ImGui::OpenPopup(SAVE_TITLE);
        }
        if (!Begin_popup(SAVE_TITLE)) {
            return;
        }
        ImGui::TextUnformatted("New folder for the project. The project gets the same name:");
        const bool pressed_enter = Draw_path_field(this->path_text, this->file_error);
        if (ImGui::Button("Save") || pressed_enter) {
            try {
                this->document.Save_as(util::Text_to_path(this->path_text));
                this->Finish_save();
                ImGui::CloseCurrentPopup();
            } catch (const std::exception& e) {
                this->file_error = e.what();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            this->file_error.clear();
            this->path_text.clear();
            this->after_saving = nullptr;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void UserInterface::Draw_unsaved_popup() {
        if (std::exchange(this->show_unsaved_popup, false)) {
            ImGui::OpenPopup(UNSAVED_TITLE);
        }
        if (!Begin_popup(UNSAVED_TITLE)) {
            return;
        }
        ImGui::Text("Do you want to save the changes of \"%s\"?", this->document.Get_project().name.c_str());
        ImGui::Spacing();
        if (ImGui::Button("Save")) {
            ImGui::CloseCurrentPopup();
            this->save_requested = true; // Continues with "after_saving" when it is done
        }
        ImGui::SameLine();
        if (ImGui::Button("Don't Save")) {
            ImGui::CloseCurrentPopup();
            if (const std::function<void()> next_action = std::exchange(this->after_saving, nullptr)) {
                next_action();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            this->after_saving = nullptr;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
