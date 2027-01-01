#include "user_interface.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "imgui/imgui.h"
#include "imgui/imgui_impl_glfw.h"
#include "imgui/imgui_impl_opengl3.h"
#include "imgui/imgui_internal.h" // For the default layout

#include "../circuit/instances.hpp"
#include "../editor/actions.hpp"
#include "../engine/file_dialog.hpp"
#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"
#include "../utilities/png_file.hpp"
#include "../utilities/text.hpp"
#include "shortcuts_window.hpp"
#include "start_page.hpp"
#include "status_bar.hpp"
#include "widgets.hpp"

using dEditor::Mode;

// "Library-private" functions
namespace {
    const char* const LIBRARY_TITLE = "Library";
    const char* const PROPERTIES_TITLE = "Properties";
    const char* const TESTS_TITLE = "Tests";
    const char* const METERS_TITLE = "Signal Meters";
    const char* const USES_TITLE = "Module Uses";
    const char* const SETTINGS_TITLE = "Settings";
    const std::size_t MAX_PLACES = 50; // For back and forward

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

    // Colors and sizes. "dpi_scale" comes from the operating system, "ui_scale" from the settings.
    void Set_style(float dpi_scale, float ui_scale) {
        ImGuiStyle& style = ImGui::GetStyle();
        const float font_size = style.FontSizeBase;
        style = ImGuiStyle(); // ScaleAllSizes multiplies, so always start from the normal sizes
        style.FontSizeBase = font_size;
        ImGui::StyleColorsLight(&style);
        style.FrameRounding = 4.0f;
        style.TabRounding = 4.0f;
        style.Colors[ImGuiCol_WindowBg] = ImVec4(0.97f, 0.97f, 0.98f, 1.0f);
        style.ScaleAllSizes(dpi_scale * ui_scale);
        style.FontScaleDpi = dpi_scale;
        style.FontScaleMain = ui_scale;
    }

    // The font and the connection to the window. ImGui only keeps a pointer to the path. Returns the scale of the operating system.
    float Set_up_imgui(GLFWwindow* window, const std::string& layout_path) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.IniFilename = layout_path.c_str(); // Remembers the positions of the panels
        ImGui_ImplGlfw_InitForOpenGL(window, true); // Has to be before the scale is read, or it crashes on Linux
        const float scale = ImGui_ImplGlfw_GetContentScaleForWindow(window); // 1.5 if Windows is set to 150 %

        const std::string font_file = util::Read_file(util::Get_asset_path("fonts/Roboto-Medium.ttf"));
        void* font_data = ImGui::MemAlloc(font_file.size()); // ImGui deletes this itself
        std::copy(font_file.begin(), font_file.end(), static_cast<char*>(font_data));
        io.Fonts->AddFontFromMemoryTTF(font_data, static_cast<int>(font_file.size()), 16.0f);

        ImGui_ImplOpenGL3_Init("#version 430 core");
        return scale;
    }

    bool Is_same_place(const render::Camera& a, const render::Camera& b) {
        return a.center == b.center && a.zoom == b.zoom;
    }
}


namespace ui {

    UserInterface::UserInterface(engine::Window& window)
        : window(window), controls(document, simulation), project_files(window, document, message, [this] { this->Show_project(); }),
          memory_files(window, document, message), memory_editor(document, message), module_popups(document, message, [this](dCircuit::ModuleId module_id) { this->Delete_module(module_id); }) {
        this->layout_path = util::Path_to_text(util::Get_program_folder() / "layout.ini");
        this->dpi_scale = Set_up_imgui(window.Get_window(), this->layout_path);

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
    void UserInterface::Open_last_project() {
        this->project_files.Open_last_project();
        if (this->settings.show_start_page) {
            this->tabs.clear(); // The start page is shown when no module is open
        }
    }

    void UserInterface::Draw_frame() {
        if (this->applied_ui_scale != this->settings.ui_scale) { // Only between two frames
            this->applied_ui_scale = this->settings.ui_scale;
            Set_style(this->dpi_scale, static_cast<float>(this->settings.ui_scale) / 100.0f);
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        this->window.Set_max_fps(this->settings.limit_fps ? this->settings.max_fps : 0);
        if (this->window.Get_vsync() != this->settings.vsync) {
            this->window.Set_vsync(this->settings.vsync);
        }
        this->document.Update();
        this->controls.Set_advanced_mode(this->document.Get_project().advanced_mode);
        if (this->controls.Update(this->Get_current_tab() != nullptr)) {
            this->problems.Refresh();
        }
        const CanvasTab* current_tab = this->Get_current_tab();
        this->keyboard.Update(this->simulation, this->document.Get_project(), current_tab != nullptr && current_tab->Is_focused() && !Is_any_popup_open());
        this->Handle_shortcuts();
        this->Draw_menu();
        if (!this->controls.Is_full_window()) {
            // Before the dock space, because it takes some space away from it
            Draw_status_bar(this->Get_current_tab(), this->Get_current_editor(), this->simulation, this->controls, this->message, this->keyboard.Is_capturing());
        }
        this->Draw_dock_space();

        // The properties have to be the first panel. If the user clicks somewhere else while typing, the text is used before anything else happens.
        if (!this->controls.Is_full_window()) {
            this->Draw_panels();
        }
        this->Draw_popups(); // They can close tabs, so they come before the tabs are drawn
        this->Draw_canvas();

        // Everything that had to wait until the panels were drawn
        this->project_files.Save_if_requested();
        this->controls.Do_requested_action();
        this->controls.Draw_start_progress();
        this->Draw_settings_window();
        Draw_shortcuts_window(this->show_shortcuts, this->document.Get_project().advanced_mode);

        const std::string marker = this->document.Is_modified() ? "* " : "";
        this->window.Set_title(marker + this->document.Get_project().name + " - TurboGate");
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
        if (this->properties.Get_edit_request() != 0) {
            this->memory_editor.Open(this->current_module, this->properties.Get_edit_request());
        }
        this->memory_editor.Draw(can_edit);
        this->Handle_library();

        const std::vector<dCircuit::Problem> no_problems;
        const auto& start_problems = this->controls.Is_start_current() ? this->simulation.Get_problems() : no_problems;
        if (const auto clicked_problem = this->problems.Draw(this->document, start_problems, this->settings, can_edit)) {
            this->Show_problem(*clicked_problem);
        }
        ImGui::SetNextWindowDockID(this->problems.Get_dock_id(), ImGuiCond_FirstUseEver); // For users with a layout from before there were tests
        if (this->document.Get_project().advanced_mode) { // The tests of modules are not for beginners
            if (const dCircuit::ModuleId module_id = this->tests.Draw(TESTS_TITLE, this->document, this->current_module, can_edit); module_id != 0) {
                this->Open_module(module_id);
            }
        }
        ImGui::SetNextWindowDockID(this->problems.Get_dock_id(), ImGuiCond_FirstUseEver);
        this->meters.Draw(METERS_TITLE, this->simulation);
        ImGui::SetNextWindowDockID(this->problems.Get_dock_id(), ImGuiCond_FirstUseEver); // For layouts from before this panel
        const ModuleUsesAction uses_action = this->module_uses.Draw(USES_TITLE, this->document, this->current_module);
        if (uses_action.open_module != 0) {
            this->Open_module(uses_action.open_module);
        }
        if (uses_action.show_module != 0) {
            dEditor::Selection selection;
            selection.components.insert(uses_action.show_component);
            this->Show_items(uses_action.show_module, selection);
        }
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
        if (this->tabs.empty() && !is_full_window) {
            this->Draw_start_page();
        }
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
        if (!this->project_files.Wants_file_dialog() && !this->memory_files.Wants_file_dialog() && this->picture_dialog == nullptr) {
            return;
        }
        try {
            this->project_files.Show_file_dialog();
            this->memory_files.Show_file_dialog();
            if (const std::function<void()> action = std::exchange(this->picture_dialog, nullptr)) {
                action();
            }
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
        ImGui::DockBuilderDockWindow(USES_TITLE, bottom);
        ImGui::DockBuilderFinish(dock_space);
    }



    // Tabs
    // Every tab can be closed with Ctrl+W, except the one of the main module, which is where the user always starts
    bool UserInterface::Can_close_current_tab() {
        const CanvasTab* tab = this->Get_current_tab();
        return tab != nullptr && tab->Get_module_id() != this->document.Get_project().main_module && !this->controls.Is_full_window();
    }

    void UserInterface::Close_current_tab() {
        if (this->Can_close_current_tab()) {
            this->Get_current_tab()->Close();
        }
    }

    void UserInterface::Draw_tabs() {
        dCircuit::ModuleId double_clicked_module = 0;
        std::optional<sim::InstanceIndex> requested_instance;
        std::optional<sim::InstanceIndex> last_instance; // Where the user comes from
        bool wants_to_make_module = false;
        const dCircuit::ModuleId shown_module = this->current_module; // Before the user clicked on another tab
        for (const auto& tab : this->tabs) {
            tab->Show_pressed_keys(this->keyboard.Get_pressed_keys());
            tab->Show_minimap(this->settings.show_minimap);
            tab->Set_scene_options(render::SceneOptions{this->settings.delay_inside_buffers});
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
            if (tab->Get_uses_request() != 0) {
                this->module_uses.Show(tab->Get_uses_request());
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
        if (this->current_module != shown_module && !this->is_going_to_place) {
            this->Remember_place(shown_module);
        }
        std::erase_if(this->tabs, [](const auto& tab) { return !tab->Is_open(); });
        if (wants_to_make_module && this->Get_current_tab() != nullptr) {
            this->module_popups.Ask_to_make(*this->Get_current_editor());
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
        if (module_id != this->current_module && !this->is_going_to_place) {
            this->Remember_place(this->current_module);
        }
        this->current_module = module_id;
        if (CanvasTab* tab = this->Get_current_tab()) {
            tab->Focus();
        } else if (this->document.Get_project().modules.contains(module_id)) {
            this->tabs.push_back(std::make_unique<CanvasTab>(module_id));
        }
    }

    CanvasTab* UserInterface::Get_current_tab() {
        return this->Find_tab(this->current_module);
    }

    CanvasTab* UserInterface::Find_tab(dCircuit::ModuleId module_id) {
        const auto found = std::find_if(this->tabs.begin(), this->tabs.end(), [module_id](const auto& tab) { return tab->Get_module_id() == module_id; });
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

    void UserInterface::Delete_module(dCircuit::ModuleId module_id) {
        const std::vector<circuit::ModuleUser> users = circuit::Find_users(this->document.Get_project(), module_id);
        this->document.Delete_module(module_id);
        std::erase_if(this->tabs, [module_id](const auto& tab) { return tab->Get_module_id() == module_id; });
        if (this->current_module == module_id) { // Continue where it was used, because only there the user can undo it
            this->Open_module(users.empty() ? this->document.Get_project().main_module : users.front().module_id);
        }
    }



    // Back and forward
    void UserInterface::Remember_place(dCircuit::ModuleId module_id) {
        const CanvasTab* tab = this->Find_tab(module_id);
        if (tab == nullptr) {
            return;
        }
        const Place place{module_id, tab->Get_camera()};
        if (!this->back_places.empty() && this->back_places.back().module_id == module_id && Is_same_place(this->back_places.back().camera, place.camera)) {
            return; // For example Show_items, which also opens the module
        }
        this->back_places.push_back(place);
        if (this->back_places.size() > MAX_PLACES) {
            this->back_places.erase(this->back_places.begin());
        }
        this->forward_places.clear();
    }

    // Goes to the last place of "from", and remembers the current place in "to"
    void UserInterface::Go_to_place(std::vector<Place>& from, std::vector<Place>& to) {
        while (!from.empty()) {
            const Place place = from.back();
            from.pop_back();
            if (!this->document.Get_project().modules.contains(place.module_id)) {
                continue; // Deleted in the meantime
            }
            if (const CanvasTab* tab = this->Get_current_tab()) {
                to.push_back(Place{this->current_module, tab->Get_camera()});
            }
            this->is_going_to_place = true;
            this->Open_module(place.module_id);
            this->is_going_to_place = false;
            if (CanvasTab* tab = this->Get_current_tab()) {
                tab->Set_camera(place.camera);
            }
            return;
        }
    }



    // Keyboard
    void UserInterface::Handle_shortcuts() {
        if (Is_any_popup_open() || this->controls.Handle_shortcuts(!this->keyboard.Catches("Esc"))) {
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
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_F)) {
            this->search_popup.Open();
        } else if (is_pressed(ImGuiKey_F1)) {
            this->show_shortcuts = !this->show_shortcuts;
        }
        if (ImGui::GetIO().WantTextInput) {
            return; // In a text field, the keys below change the text
        }
        // Also the side buttons of the mouse
        if ((is_pressed(ImGuiMod_Alt | ImGuiKey_LeftArrow) && !this->keyboard.Catches("Left")) || ImGui::IsMouseClicked(3)) {
            this->Go_to_place(this->back_places, this->forward_places);
        } else if ((is_pressed(ImGuiMod_Alt | ImGuiKey_RightArrow) && !this->keyboard.Catches("Right")) || ImGui::IsMouseClicked(4)) {
            this->Go_to_place(this->forward_places, this->back_places);
        }

        CanvasTab* tab = this->Get_current_tab();
        editor::ModuleEditor* module_editor = this->Get_current_editor();
        if (tab == nullptr) {
            return;
        }
        if (is_pressed(ImGuiKey_F) && !this->keyboard.Catches("F")) { // A keypad can have the key F
            tab->Fit_to_view();
        } else if (is_pressed(ImGuiMod_Shift | ImGuiKey_F) && this->document.Get_project().advanced_mode && !this->keyboard.Catches("F")) {
            tab->Fit_selection();
        }
        if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_W)) {
            this->Close_current_tab();
        }
        if (!this->simulation.Can_edit()) {
            return; // Everything below changes the circuit
        }
        const bool presses_ctrl = ImGui::IsKeyPressed(ImGuiKey_LeftCtrl, false) || ImGui::IsKeyPressed(ImGuiKey_RightCtrl, false);
        if (presses_ctrl && module_editor->Get_mode() == Mode::WIRE && !module_editor->Is_advanced()) { // Maybe the user knows it from another project
            this->message.Show("Many wires at once (Ctrl) is part of the Advanced Mode: File > Advanced Mode", false);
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
            this->module_popups.Ask_to_make(*module_editor);
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_A)) {
            module_editor->Select_all();
        } else if (is_pressed(ImGuiKey_Delete) || is_pressed(ImGuiKey_Backspace)) {
            module_editor->Delete_selected();
        } else if (is_pressed(ImGuiKey_R)) {
            module_editor->Rotate();
        } else if (is_pressed(ImGuiMod_Shift | ImGuiKey_R)) {
            module_editor->Rotate(true);
        } else if (is_pressed(ImGuiKey_LeftArrow)) {
            module_editor->Move_selected({-1, 0});
        } else if (is_pressed(ImGuiKey_RightArrow)) {
            module_editor->Move_selected({1, 0});
        } else if (is_pressed(ImGuiKey_UpArrow)) {
            module_editor->Move_selected({0, -1});
        } else if (is_pressed(ImGuiKey_DownArrow)) {
            module_editor->Move_selected({0, 1});
        } else if (is_pressed(ImGuiKey_Space) && module_editor->Get_mode() == Mode::IDLE && (tab->Is_hovered() || tab->Is_focused())) {
            if (module_editor->Is_advanced()) {
                this->quick_place.Open();
            } else {
                this->message.Show("Quick place (Space) is part of the Advanced Mode: File > Advanced Mode", false);
            }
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
            if (this->document.Get_project().advanced_mode) {
                const editor::ModuleEditor* module_editor = this->Get_current_editor();
                const bool has_selection = tab != nullptr && module_editor != nullptr && !module_editor->Get_selection().Is_empty();
                if (ImGui::MenuItem("Zoom to Selection", "Shift+F", false, has_selection)) {
                    tab->Fit_selection();
                }
            }
            if (ImGui::MenuItem("Close Tab", "Ctrl+W", false, this->Can_close_current_tab())) {
                this->Close_current_tab();
            }
            if (ImGui::MenuItem("Find...", "Ctrl+F")) {
                this->search_popup.Open();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Back", "Alt+Left", false, !this->back_places.empty())) {
                this->Go_to_place(this->back_places, this->forward_places);
            }
            if (ImGui::MenuItem("Forward", "Alt+Right", false, !this->forward_places.empty())) {
                this->Go_to_place(this->forward_places, this->back_places);
            }
            ImGui::Separator();
            ImGui::MenuItem("Grid", nullptr, &this->settings.show_grid);
            ImGui::MenuItem("Minimap", nullptr, &this->settings.show_minimap);
            ImGui::MenuItem("Ticks Inside Buffers", nullptr, &this->settings.delay_inside_buffers);
            ImGui::SetItemTooltip("A buffer with a longer delay shows its number of ticks inside of it, and not above it");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Help")) {
            this->Draw_help_menu();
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
        if (ImGui::BeginMenu("Open Example")) {
            for (const std::filesystem::path& example : Get_examples()) {
                if (ImGui::MenuItem(util::Path_to_text(example.filename()).c_str())) {
                    this->project_files.Ask_for_example(example);
                }
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S")) {
            this->project_files.Request_save();
        }
        if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S")) {
            this->project_files.Choose_save_folder();
        }
        if (this->document.Get_project().advanced_mode && ImGui::BeginMenu("Save Picture", this->Get_current_tab() != nullptr)) {
            if (ImGui::MenuItem("Whole Module...")) {
                this->Save_picture(true);
            }
            ImGui::SetItemTooltip("Everything in this module, sharp and without the selection");
            if (ImGui::MenuItem("Visible Part...")) {
                this->Save_picture(false);
            }
            ImGui::SetItemTooltip("Exactly what the canvas shows right now");
            ImGui::EndMenu();
        }
        ImGui::Separator();
        const bool is_advanced = this->document.Get_project().advanced_mode;
        if (ImGui::MenuItem("Advanced Mode", nullptr, is_advanced)) {
            this->document.Set_advanced_mode(!is_advanced);
        }
        ImGui::SetItemTooltip("Only for this project.\n"
                              "Off: the editor only offers the basic components and tools, so beginners are not confused.\n"
                              "On: also Underground Cables, Cable Nodes, RAM, ROM, Disks, Screens, Keypads, Null Outputs,\n"
                              "module tests, module folders, quick place (Space), many wires at once (Ctrl) and more.\n"
                              "Components that are already there always stay and keep working.");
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
            this->module_popups.Ask_to_make(*module_editor);
        }
        if (ImGui::MenuItem("Make Group", "Ctrl+Shift+G", false, has_components)) {
            module_editor->Make_group();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Rotate", "R", false, has_components)) {
            module_editor->Rotate();
        }
        if (ImGui::MenuItem("Rotate Back", "Shift+R", false, has_components)) {
            module_editor->Rotate(true);
        }
        if (ImGui::MenuItem("Delete", "Del", false, !module_editor->Get_selection().Is_empty())) {
            module_editor->Delete_selected();
        }
        if (ImGui::MenuItem("Select All", "Ctrl+A")) {
            module_editor->Select_all();
        }
    }



    void UserInterface::Draw_help_menu() {
        if (ImGui::MenuItem("Shortcuts", "F1", this->show_shortcuts)) {
            this->show_shortcuts = !this->show_shortcuts;
        }
        if (ImGui::MenuItem("Start Page", nullptr, false, !this->tabs.empty() && !this->controls.Is_full_window())) {
            this->Remember_place(this->current_module); // Back comes back here
            this->tabs.clear();
        }
    }

    void UserInterface::Draw_start_page() {
        const StartPageAction action = ui::Draw_start_page(this->canvas_dock_id, this->document.Get_project().name, this->document.Get_folder(),
                                                           this->project_files.Get_recent_projects(), Get_examples(), this->settings.show_start_page);
        if (action.continue_project) {
            this->Open_module(this->document.Get_project().main_module);
        } else if (action.new_project) {
            this->project_files.Ask_for_new_project();
        } else if (action.open_project) {
            this->project_files.Ask_for_project();
        } else if (action.open_folder) {
            this->project_files.Ask_to_open(*action.open_folder);
        } else if (action.open_example) {
            this->project_files.Ask_for_example(*action.open_example);
        }
    }



    // Panels
    void UserInterface::Handle_library() {
        const LibraryAction action = Draw_library(LIBRARY_TITLE, this->document.Get_project(), this->document.Get_unused_modules(), this->current_module,
                                                  this->simulation.Can_edit(), this->library);
        if (action.new_component) {
            this->Start_floating(*action.new_component);
            this->is_dragging_from_library = ImGui::IsMouseDown(ImGuiMouseButton_Left); // It can also be taken with the keyboard
        }
        if (action.open_module != 0) {
            this->Open_module(action.open_module);
        }
        if (action.delete_module != 0) {
            this->module_popups.Ask_to_delete(action.delete_module);
        }
        if (action.find_uses != 0) {
            this->module_uses.Show(action.find_uses);
        }
        if (action.new_folders) {
            this->document.Set_module_folders(*action.new_folders);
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
        this->Show_items(problem.module_id, selection);
    }

    void UserInterface::Show_items(dCircuit::ModuleId module_id, const dEditor::Selection& items) {
        this->Remember_place(this->current_module); // Also in the same module, because the camera moves
        this->Open_module(module_id);
        this->document.Get_editor(module_id).Select(items);
        this->Get_current_tab()->Show_selection();
    }



    // Files
    void UserInterface::Show_project() {
        this->controls.Reset();
        this->tabs.clear();
        this->memories.Close_all();
        this->meters.Reset();
        this->module_uses.Reset();
        this->simulation.Forget_meters();
        this->is_dragging_from_library = false;
        this->back_places.clear();
        this->forward_places.clear();
        this->current_module = 0; // So the old project is not remembered as a place
        this->Open_module(this->document.Get_project().main_module);
    }



    // Popups
    void UserInterface::Draw_popups() {
        const bool is_focus_moving = std::any_of(this->tabs.begin(), this->tabs.end(), [](const auto& tab) { return tab->Wants_focus(); });
        if (is_focus_moving) {
            return; // A tab comes to the front in this frame. ImGui would close a new popup because of that, so open it in the next frame.
        }
        this->project_files.Draw_popups();
        this->memory_files.Draw_popup();
        this->module_popups.Draw();
        if (const auto result = this->search_popup.Draw(this->document, this->current_module)) {
            this->Show_items(result->module_id, result->items);
        }
        if (const auto fragment = this->quick_place.Draw(this->document, this->current_module); fragment && this->simulation.Can_edit()) {
            this->Start_floating(*fragment);
        }
        this->Draw_breakpoint_popup();
        if (const std::optional<std::string> error = this->simulation.Take_disk_error()) {
            this->message.Show("A disk was not saved: " + *error, true);
        }
    }

    void UserInterface::Draw_breakpoint_popup() {
        if (std::exchange(this->seen_breakpoint_hits, this->simulation.Get_breakpoint_hits()) != this->seen_breakpoint_hits && this->seen_breakpoint_hits != 0) {
            this->open_breakpoint_popup = true; // 0 = a new start
        }
        if (!Begin_popup("Breakpoint", this->open_breakpoint_popup)) {
            return;
        }
        const std::optional<sim::Breakpoint> breakpoint = this->simulation.Get_last_breakpoint();
        if (!breakpoint || !this->simulation.Is_active()) { // Stopped in the meantime
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }
        const dCircuit::Module& module = this->document.Get_project().modules.at(this->simulation.Get_instance(breakpoint->instance).module_id);
        const auto lamp = module.components.find(breakpoint->lamp);
        const std::string name = lamp == module.components.end() || lamp->second.label.empty() ? "A lamp" : "The lamp \"" + lamp->second.label + "\"";
        ImGui::Text("The simulation is paused in tick %s.", Format_number(breakpoint->tick).c_str());
        ImGui::Text("%s in \"%s\" has turned on.", name.c_str(), module.name.c_str());
        ImGui::TextDisabled("Run (F5) continues. It pauses again the next time a breakpoint lamp turns on.");
        ImGui::Spacing();

        if (ImGui::Button("Show the lamp")) {
            ImGui::CloseCurrentPopup();
            this->Show_lamp(*breakpoint);
        }
        ImGui::SameLine();
        if (ImGui::Button("OK") || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // With the colors of the simulation if it is active
    void UserInterface::Save_picture(bool whole_module) {
        CanvasTab* tab = this->Get_current_tab();
        const auto module = this->document.Get_project().modules.find(this->current_module);
        if (tab == nullptr || module == this->document.Get_project().modules.end()) {
            return;
        }
        render::Image picture = whole_module ? tab->Draw_whole_picture(this->simulation, this->renderer, this->settings.show_grid) : tab->Get_picture();
        if (picture.pixels.empty()) {
            this->message.Show("There is nothing to save in this module", true);
            return;
        }
        const std::string name = util::To_file_name(module->second.name) + ".png";
        const std::filesystem::path project_folder = this->document.Get_folder();

        if (!engine::Can_show_file_dialog()) { // Then it goes next to the project, with a number if the name is taken
            std::filesystem::path path = (project_folder.empty() ? util::Get_home_folder() : project_folder) / util::Text_to_path(name);
            std::error_code ignored;
            for (int number = 2; std::filesystem::exists(path, ignored); number++) {
                path.replace_filename(util::Text_to_path(std::format("{} {}.png", name.substr(0, name.size() - 4), number)));
            }
            this->Write_picture(path, picture);
            return;
        }
        const std::filesystem::path start_folder = engine::Get_start_folder(project_folder);
        this->picture_dialog = [this, picture = std::move(picture), start_folder, name] {
            if (auto path = engine::Ask_for_new_name(this->window, "Save Picture", start_folder, name)) {
                if (path->extension() != ".png" && path->extension() != ".PNG") {
                    *path += ".png";
                }
                this->Write_picture(*path, picture);
            }
        };
    }

    void UserInterface::Write_picture(const std::filesystem::path& path, const render::Image& picture) {
        try {
            util::Save_png(path, picture.width, picture.height, picture.pixels);
            this->message.Show("Saved the picture " + util::Path_to_text(path.filename()), false);
        } catch (const std::exception& e) {
            util::Log_error("ui/user_interface.cpp", e.what());
            this->message.Show(std::string("The picture was not saved: ") + e.what(), true);
        }
    }

    // Opens the instance where the lamp is, and moves the camera to it
    void UserInterface::Show_lamp(const sim::Breakpoint& breakpoint) {
        this->Remember_place(this->current_module);
        this->Open_instance(breakpoint.instance, std::nullopt);
        dEditor::Selection selection;
        selection.components.insert(breakpoint.lamp);
        this->Get_current_editor()->Select(selection);
        this->Get_current_tab()->Show_selection();
    }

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
}
