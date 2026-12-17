#include "user_interface.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <utility>

#include "imgui/imgui.h"
#include "imgui/imgui_impl_glfw.h"
#include "imgui/imgui_impl_opengl3.h"
#include "imgui/imgui_internal.h" // For the default layout and the status bar

#include "../circuit/instances.hpp"
#include "../circuit/validation.hpp"
#include "../editor/actions.hpp"
#include "../editor/module_extraction.hpp"
#include "../engine/file_dialog.hpp"
#include "../simulation/memory_file.hpp"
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
    const char* const TESTS_TITLE = "Tests";
    const char* const METERS_TITLE = "Signal Meters";
    const char* const OPEN_TITLE = "Open Project";
    const char* const SAVE_TITLE = "Save Project As";
    const char* const UNSAVED_TITLE = "Unsaved Changes";
    const char* const SETTINGS_TITLE = "Settings";
    const char* const MAKE_MODULE_TITLE = "Make Module";
    const char* const DELETE_MODULE_TITLE = "Delete Module";
    const char* const SAVE_MEMORY_TITLE = "Save Memory";
    const char* const STEP_POPUP = "step_size";
    const std::size_t MAX_RECENT_PROJECTS = 8;
    const std::uint64_t MAX_STEP_SIZE = 1'000'000;
    const std::vector<std::uint64_t> speeds = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 100000, 1000000, dSim::UNLIMITED_SPEED}; // Ticks per second

    std::string Format_speed(std::uint64_t speed) {
        return speed == dSim::UNLIMITED_SPEED ? "Unlimited" : ui::Format_number(speed) + " ticks/s";
    }

    bool Is_new_comment(const editor::ModuleEditor& module_editor) { // Only this one is selected
        const dEditor::Selection& selection = module_editor.Get_selection();
        if (selection.components.size() != 1 || !selection.wires.empty()) {
            return false;
        }
        const dCircuit::Component& component = module_editor.Get_module().components.at(*selection.components.begin());
        return component.type == dCircuit::ComponentType::COMMENT && component.label == editor::NEW_COMMENT_TEXT;
    }

    // A button with an icon in the menu bar. The shortcut is only shown, not handled.
    bool Icon_button(const std::string& name, const char* shortcut, const render::Icon& icon, bool is_enabled) {
        const float size = ImGui::GetFontSize(); // The icons have 16 pixels, like the font
        ImGui::BeginDisabled(!is_enabled);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        const bool is_clicked = ImGui::ImageButton(std::format("icon_{}", icon.Get_texture()).c_str(), static_cast<ImTextureID>(icon.Get_texture()), ImVec2(size, size));
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s (%s)", name.c_str(), shortcut);
        }
        return is_clicked;
    }

    std::filesystem::path Get_recent_projects_path() {
        return util::Get_program_folder() / "recent_projects.txt";
    }

    std::filesystem::path Get_settings_path() {
        return util::Get_program_folder() / "settings.json";
    }

    bool Begin_popup(const char* title) {
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        return ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    }

    // Where a file dialog starts
    std::filesystem::path Get_start_folder(const std::filesystem::path& wanted_folder) {
        std::error_code ignored;
        return !wanted_folder.empty() && std::filesystem::is_directory(wanted_folder, ignored) ? wanted_folder : util::Get_home_folder();
    }

    // The user selects project.json, but maybe also one of the module files
    std::filesystem::path Get_project_folder(const std::filesystem::path& file) {
        std::error_code ignored;
        const std::filesystem::path folder = file.parent_path();
        const bool is_module = !std::filesystem::exists(folder / "project.json", ignored) && std::filesystem::exists(folder.parent_path() / "project.json", ignored);
        return is_module ? folder.parent_path() : folder;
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

    // "1 input" or "3 inputs"
    std::string Count_text(std::size_t count, const std::string& name) {
        return std::format("{} {}{}", count, name, count == 1 ? "" : "s");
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

        this->window.Set_max_fps(this->settings.limit_fps ? this->settings.max_fps : 0);
        if (this->window.Get_vsync() != this->settings.vsync) {
            this->window.Set_vsync(this->settings.vsync);
        }
        this->document.Update();
        this->Update_simulation();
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
            this->properties.Draw(PROPERTIES_TITLE, this->document, this->current_module, this->simulation.Can_edit());
            if (this->properties.Get_file_request() != 0) {
                this->file_dialog = [this, module_id = this->current_module, component = this->properties.Get_file_request()] { this->Choose_memory_file(module_id, component); };
            }
            this->Handle_library();
            this->Draw_problems();
            ImGui::SetNextWindowDockID(this->problems_dock_id, ImGuiCond_FirstUseEver); // For users with a layout from before there were tests
            if (const dCircuit::ModuleId module_id = this->tests.Draw(TESTS_TITLE, this->document, this->current_module, this->simulation.Can_edit()); module_id != 0) {
                this->Open_module(module_id);
            }
            ImGui::SetNextWindowDockID(this->problems_dock_id, ImGuiCond_FirstUseEver);
            this->meters.Draw(METERS_TITLE, this->simulation);
        }
        // These can close tabs, so they come before the tabs are drawn
        this->Draw_open_popup();
        this->Draw_save_popup();
        this->Draw_unsaved_popup();
        this->Draw_make_module_popup();
        this->Draw_delete_module_popup();
        this->Draw_save_memory_popup();
        const editor::ModuleEditor* placing_editor = this->Get_current_editor(); // Something hangs on the mouse
        if (placing_editor != nullptr && placing_editor->Get_mode() != Mode::FLOATING) {
            placing_editor = nullptr;
        }
        const std::uint64_t old_edit_count = placing_editor == nullptr ? 0 : placing_editor->Get_edit_count();
        this->Draw_tabs();
        if (std::exchange(this->was_full_window, this->is_full_window) != this->is_full_window) {
            this->memories.Show_in_front();
        }
        this->memories.Draw(this->simulation, this->document.Get_project());
        if (this->memories.Get_save_request()) {
            this->Save_memory(*this->memories.Get_save_request());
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
        if (std::exchange(this->save_requested, false)) {
            this->Save();
        }
        if (const std::function<void()> action = std::exchange(this->simulation_action, nullptr)) {
            action();
        }
        this->Draw_start_progress();
        this->Draw_settings_window();

        const std::string marker = this->document.Is_modified() ? "* " : "";
        this->window.Set_title(marker + this->document.Get_project().name + " - Logic Gate Simulator");
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        if (const std::function<void()> action = std::exchange(this->file_dialog, nullptr)) {
            try {
                action();
            } catch (const std::exception& e) {
                util::Log_error("ui/user_interface.cpp", e.what());
                this->after_saving = nullptr;
                this->Show_message(e.what(), true);
            }
            ImGui::GetIO().ClearEventsQueue(); // Keys and clicks for the dialog are not for this window
            ImGui::GetIO().ClearInputKeys();
            ImGui::GetIO().ClearInputMouse();
        }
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
            if (!this->is_full_window) {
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
            this->Show_message(preview.error, true);
            return;
        }
        this->new_module_name = "New Module";
        if (const auto& clicked = module_editor->Get_selection().components; clicked.size() == 1) { // Out of a group: use its name
            const dCircuit::Component& component = module.components.at(*clicked.begin());
            if (component.type == dCircuit::ComponentType::GROUP && !component.label.empty()) {
                this->new_module_name = component.label;
            }
        }
        this->new_module_info = std::format("{} will be replaced by one module with {} and {}.", Count_text(preview.components.size(), "component"),
                                            Count_text(preview.inputs.size(), "input"), Count_text(preview.outputs.size(), "output"));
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



    // Simulation
    void UserInterface::Start_simulation() {
        this->document.Stop_everything();
        this->is_dragging_from_library = false;
        this->failed_revision = 0;
        this->full_window_when_ready = false;
        this->simulation.Start(this->document.Get_project(), this->document.Get_folder());
    }

    void UserInterface::Update_simulation() {
        const bool was_starting = this->simulation.Get_state() == dSim::RunState::STARTING;
        this->simulation.Update();
        if (!was_starting || this->simulation.Get_state() == dSim::RunState::STARTING) {
            return;
        }
        this->started_revision = this->document.Get_revision();
        this->problems_revision = 0;
        const bool wants_full_window = std::exchange(this->full_window_when_ready, false);
        if (this->simulation.Is_active()) {
            this->is_full_window = wants_full_window && this->Get_current_tab() != nullptr;
            this->ready_message_end = ImGui::GetTime() + 4.0;
        } else {
            this->failed_revision = this->document.Get_revision();
        }
    }

    // Small circuits are ready before anybody could see this
    void UserInterface::Draw_start_progress() {
        if (this->simulation.Get_state() != dSim::RunState::STARTING || this->simulation.Get_start_seconds() < 0.1) {
            return;
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Preparing the Simulation", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking
                                                                  | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
            ImGui::TextUnformatted("Translating the circuit for the simulator...");
            ImGui::ProgressBar(static_cast<float>(this->simulation.Get_start_progress()), ImVec2(ImGui::GetFontSize() * 22.0f, 0.0f));
            if (ImGui::Button("Cancel")) {
                this->Stop();
            }
        }
        ImGui::End();
    }

    void UserInterface::Toggle_run() {
        this->simulation_action = [this] {
            if (this->simulation.Get_state() == dSim::RunState::RUNNING) {
                this->simulation.Pause();
                return;
            }
            if (this->simulation.Can_edit()) {
                this->Start_simulation();
            }
            this->simulation.Run();
        };
    }

    void UserInterface::Step() {
        this->simulation_action = [this] {
            if (this->simulation.Can_edit()) {
                this->Start_simulation(); // The first click only starts it, so you can set the switches before anything happens
            } else if (this->simulation.Is_active()) {
                this->simulation.Step(this->step_size);
            }
        };
    }

    void UserInterface::Stop() {
        this->simulation.Stop();
        this->full_window_when_ready = false;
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
            if (this->Get_current_tab() == nullptr) {
                return;
            }
            if (this->simulation.Is_active()) {
                this->is_full_window = true;
                return;
            }
            if (this->simulation.Can_edit()) {
                this->Start_simulation();
            }
            this->simulation.Run();
            this->full_window_when_ready = true;
        };
    }

    bool UserInterface::Handle_simulation_shortcuts() {
        if (ImGui::IsKeyPressed(ImGuiKey_F10, this->step_size == 1)) { // Keep it pressed to do many single steps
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
            this->Choose_save_folder();
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
            this->Ask_to_save([this] { this->Choose_project(); });
        } else if (is_pressed(ImGuiMod_Ctrl | ImGuiKey_Comma)) {
            this->show_settings = !this->show_settings;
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
        if (this->is_full_window) {
            this->Draw_toolbar();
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
        const std::string step_text = Format_number(this->step_size) + (this->step_size == 1 ? " tick" : " ticks");
        if (Icon_button("Step: " + step_text, "F10, right-click to change it", this->step_icon, state != dSim::RunState::STARTING)) {
            this->Step();
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            ImGui::OpenPopup(STEP_POPUP);
        }
        if (this->step_size != 1) { // The icon says 1
            ImGui::TextUnformatted(step_text.c_str());
        }
        this->Draw_step_popup();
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

    void UserInterface::Draw_step_popup() {
        if (!ImGui::BeginPopup(STEP_POPUP)) {
            return;
        }
        ImGui::TextUnformatted("Ticks per step:");
        for (const std::uint64_t size : {1, 10, 100, 1000, 10000}) {
            if (ImGui::Selectable(Format_number(size).c_str(), size == this->step_size)) { // Also closes the popup
                this->step_size = size;
            }
        }
        ImGui::Separator();
        std::uint64_t new_size = this->step_size;
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        const bool pressed_enter = ImGui::InputScalar("##step_size", ImGuiDataType_U64, &new_size, nullptr, nullptr, nullptr, ImGuiInputTextFlags_EnterReturnsTrue);
        if (pressed_enter || ImGui::IsItemDeactivatedAfterEdit()) {
            this->step_size = std::clamp<std::uint64_t>(new_size, 1, MAX_STEP_SIZE);
        }
        if (pressed_enter) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void UserInterface::Draw_file_menu() {
        if (ImGui::MenuItem("New Project", "Ctrl+N")) {
            this->Ask_to_save([this] {
                this->document.New_project();
                this->Show_project();
            });
        }
        if (ImGui::MenuItem("Open Project...", "Ctrl+O")) {
            this->Ask_to_save([this] { this->Choose_project(); });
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
            this->Choose_save_folder();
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

    void UserInterface::Update_problems() {
        if (ImGui::GetTime() >= this->next_file_check && !this->document.Is_dragging()) { // Maybe somebody has created a missing file
            this->next_file_check = ImGui::GetTime() + 1.0;
            this->document.Check_memory_files();
        }
        if (this->problems_revision == this->document.Get_revision()) {
            return;
        }
        // The start of the simulation finds a few more problems than the editor, for example a cable that is a loop
        this->problems_revision = this->document.Get_revision();
        const bool is_still_true = this->started_revision == this->document.Get_revision();
        this->problems = circuit::Merge_problems(this->document.Get_problems(), is_still_true ? this->simulation.Get_problems() : std::vector<dCircuit::Problem>());
    }

    void UserInterface::Draw_problems() {
        this->Update_problems();
        using enum dCircuit::ProblemLevel;
        struct Level {
            dCircuit::ProblemLevel level;
            const char* name;
            const char* plural;
            ImVec4 color;
            bool& is_visible;
        };
        const std::array<Level, 3> levels = {{
            {CRITICAL, "Error", "Errors", ERROR_TEXT_COLOR, this->settings.show_errors},
            {WARNING, "Warning", "Warnings", WARNING_TEXT_COLOR, this->settings.show_warnings},
            {INFO, "Info", "Infos", INFO_TEXT_COLOR, this->settings.show_infos}
        }};
        const auto get_count = [this](dCircuit::ProblemLevel level) {
            return std::count_if(this->problems.begin(), this->problems.end(), [level](const dCircuit::Problem& problem) { return problem.level == level; });
        };

        const auto serious_count = get_count(CRITICAL) + get_count(WARNING); // Infos are normal, so the title does not count them
        const std::string title = serious_count == 0 ? PROBLEMS_TITLE : std::format("Problems ({})###problems", serious_count);
        const bool is_visible = ImGui::Begin(title.c_str());
        this->problems_dock_id = ImGui::GetWindowDockID();
        if (!is_visible) {
            ImGui::End();
            return;
        }

        for (const Level& level : levels) {
            ImGui::PushStyleColor(ImGuiCol_Text, level.color);
            ImGui::Checkbox(std::format("{} ({})###{}", level.plural, get_count(level.level), level.name).c_str(), &level.is_visible);
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("Show or hide them in this list");
            ImGui::SameLine(0.0f, ImGui::GetFontSize());
        }
        ImGui::NewLine();
        ImGui::Separator();

        // They are sorted by level, so this is at most 3 pieces of the list
        std::vector<std::pair<const dCircuit::Problem*, const Level*>> visible;
        for (const dCircuit::Problem& problem : this->problems) {
            const Level& level = *std::find_if(levels.begin(), levels.end(), [&problem](const Level& other) { return other.level == problem.level; });
            if (level.is_visible) {
                visible.emplace_back(&problem, &level);
            }
        }
        if (ImGui::BeginChild("##list")) { // So the checkboxes stay at the top
            if (visible.empty()) {
                ImGui::TextDisabled("%s", this->problems.empty() ? "No problems" : "Everything is hidden or okay");
            }
            ImGuiListClipper clipper; // Only draws the visible lines, in case there are thousands of problems
            clipper.Begin(static_cast<int>(visible.size()));
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                    const auto& [problem, level] = visible[static_cast<std::size_t>(i)];
                    const auto module = this->document.Get_project().modules.find(problem->module_id);
                    const bool has_module = module != this->document.Get_project().modules.end();
                    const std::string text = std::format("{}: {} (in {})###{}", level->name, problem->message, has_module ? module->second.name : "the project", i);
                    ImGui::PushStyleColor(ImGuiCol_Text, level->color);
                    if (ImGui::Selectable(text.c_str()) && has_module) {
                        this->Show_problem(*problem);
                    }
                    ImGui::PopStyleColor();
                }
            }
        }
        ImGui::EndChild();
        ImGui::End();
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
        if (ImGui::BeginViewportSideBar("##status_bar", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), flags)) {
            if (ImGui::BeginMenuBar()) {
                ImGui::Text("%.0f fps", ImGui::GetIO().Framerate);
                if (const CanvasTab* tab = this->Get_current_tab()) {
                    ImGui::Separator();
                    ImGui::Text("Zoom: %.0f %%", tab->Get_camera().zoom / render::Camera{}.zoom * 100.0);
                }
                ImGui::Separator();
                if (ImGui::GetTime() < this->message_end) {
                    ImGui::TextColored(this->message_is_error ? ERROR_TEXT_COLOR : READY_TEXT_COLOR, "%s", this->message.c_str());
                    ImGui::Separator();
                }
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
                    if (ImGui::GetTime() < this->ready_message_end) { // Like a receipt for the click on "Run"
                        ImGui::TextColored(READY_TEXT_COLOR, "Ready: %s gates, translated in %.1f ms",
                                           Format_number(this->simulation.Get_gate_count()).c_str(), this->simulation.Get_start_seconds() * 1000.0);
                        ImGui::Separator();
                    }
                    ImGui::TextDisabled("Click on switches and buttons    Double-click on a module or memory: look inside    F10: 1 tick    Shift+F5: stop and edit");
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

    void UserInterface::Choose_project() {
        if (!engine::Can_show_file_dialog()) {
            this->show_open_popup = true;
            return;
        }
        this->file_dialog = [this] {
            const std::filesystem::path folder = this->recent_projects.empty() ? std::filesystem::path() : this->recent_projects.front().parent_path();
            const auto path = engine::Ask_for_file(this->window, "Open Project: select its project.json", Get_start_folder(folder), {"Logic Gate Projects", "project.json"});
            if (path && !this->Open_project(Get_project_folder(*path))) {
                this->show_open_popup = true; // Shows the error
            }
        };
    }

    void UserInterface::Choose_save_folder() {
        if (!engine::Can_show_file_dialog()) {
            this->show_save_popup = true;
            return;
        }
        this->file_dialog = [this] {
            const std::filesystem::path old_folder = this->document.Get_folder();
            const std::string name = this->document.Get_project().name + (old_folder.empty() ? "" : " Copy");
            const auto path = engine::Ask_for_new_name(this->window, "Save Project: choose a name for its new folder", Get_start_folder(old_folder.parent_path()), name);
            if (!path) {
                this->after_saving = nullptr;
                return;
            }
            try {
                this->document.Save_as(*path);
                this->Finish_save();
            } catch (const std::exception& e) {
                this->file_error = e.what();
                this->path_text = util::Path_to_text(*path);
                this->show_save_popup = true; // Shows the error
            }
        };
    }

    void UserInterface::Choose_memory_file(dCircuit::ModuleId module_id, dCircuit::ComponentId component_id) {
        editor::ModuleEditor& module_editor = this->document.Get_editor(module_id);
        dCircuit::Component component = module_editor.Get_module().components.at(component_id);
        auto& settings = std::get<dCircuit::MemorySettings>(component.settings);
        const std::filesystem::path project_folder = this->document.Get_folder();
        const std::filesystem::path old_path = settings.file_path.empty() ? std::filesystem::path() : project_folder / util::Text_to_path(settings.file_path);
        const std::filesystem::path start_folder = Get_start_folder(old_path.empty() ? project_folder : old_path.parent_path());
        const auto path = engine::Ask_for_file(this->window, "Load Memory Content", start_folder, {"Memory Files (*.bin)", "*.bin"});
        if (!path) {
            return;
        }
        // Files inside of the project get a relative path, so the project also works on another computer
        const std::filesystem::path relative = project_folder.empty() ? std::filesystem::path() : path->lexically_relative(project_folder);
        const bool is_inside = !relative.empty() && *relative.begin() != "..";
        const std::u8string text = is_inside ? relative.generic_u8string() : path->u8string();
        settings.file_path.assign(text.begin(), text.end());
        module_editor.Change_component(component);
    }

    void UserInterface::Save_memory(const MemoryPanel::SaveRequest& request) {
        try {
            this->memory_to_save = this->simulation.Copy_memory(request.node);
        } catch (const std::exception& e) {
            util::Log_error("ui/user_interface.cpp", e.what());
            this->Show_message(e.what(), true);
            return;
        }
        const std::filesystem::path project_folder = this->document.Get_folder();
        std::error_code ignored;
        const bool has_memory_folder = !project_folder.empty() && std::filesystem::is_directory(project_folder / "memory", ignored);
        const std::filesystem::path start_folder = Get_start_folder(has_memory_folder ? project_folder / "memory" : project_folder);
        std::string name = request.name;
        std::replace_if(name.begin(), name.end(), [](char c) { return std::string("/\\:*?\"<>|").find(c) != std::string::npos; }, '_');
        if (!engine::Can_show_file_dialog()) {
            this->file_error.clear();
            this->path_text = util::Path_to_text(start_folder / util::Text_to_path(name));
            this->show_save_memory_popup = true;
            return;
        }
        this->file_dialog = [this, start_folder, name] {
            const auto path = engine::Ask_for_new_name(this->window, "Save Memory Content", start_folder, name);
            if (path) {
                sim::Save_memory_file(*path, this->memory_to_save);
                this->Show_message("Saved the memory content", false);
            }
            this->memory_to_save = {}; // It can be big
        };
    }

    void UserInterface::Show_message(const std::string& text, bool is_error) {
        this->message = text;
        this->message_is_error = is_error;
        this->message_end = ImGui::GetTime() + (is_error ? 15.0 : 4.0);
    }

    void UserInterface::Save_automatically() {
        const double now = glfwGetTime(); // The time of ImGui stands still while the window is minimized
        if (!this->document.Is_modified()) {
            this->modified_since = now;
            return;
        }
        const bool is_time = now - this->modified_since >= this->settings.auto_save_minutes * 60.0;
        if (!this->settings.auto_save || !is_time || this->document.Get_folder().empty() || this->document.Is_dragging()) {
            return;
        }
        this->modified_since = now; // If it fails, try it again later
        try {
            this->document.Save();
            util::Log_info("ui/user_interface.cpp", "Saved automatically");
            this->Show_message("Saved automatically", false);
        } catch (const std::exception& e) {
            util::Log_error("ui/user_interface.cpp", e.what());
            this->Show_message(std::string("Could not save automatically: ") + e.what(), true);
        }
    }

    void UserInterface::Show_project() {
        this->modified_since = glfwGetTime();
        this->Stop();
        this->failed_revision = 0;
        this->started_revision = 0;
        this->tabs.clear();
        this->memories.Close_all();
        this->meters.Reset();
        this->simulation.Forget_meters();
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
            this->Choose_save_folder();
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
        if (std::exchange(this->show_make_module_popup, false)) {
            ImGui::OpenPopup(MAKE_MODULE_TITLE);
        }
        if (!Begin_popup(MAKE_MODULE_TITLE)) {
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
                this->Show_message("Done. Double-click on the module to look inside", false);
            } else {
                this->Show_message(error, true);
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void UserInterface::Draw_delete_module_popup() {
        if (std::exchange(this->show_delete_module_popup, false)) {
            ImGui::OpenPopup(DELETE_MODULE_TITLE);
        }
        if (!Begin_popup(DELETE_MODULE_TITLE)) {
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
                ImGui::BulletText("%s (%s)", project.modules.at(users[i].module_id).name.c_str(), Count_text(static_cast<std::size_t>(users[i].instance_count), "time").c_str());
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
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void UserInterface::Draw_save_memory_popup() {
        if (std::exchange(this->show_save_memory_popup, false)) {
            ImGui::OpenPopup(SAVE_MEMORY_TITLE);
        }
        if (!Begin_popup(SAVE_MEMORY_TITLE)) {
            return;
        }
        ImGui::TextUnformatted("Save the content of this memory in the file:");
        const bool pressed_enter = Draw_path_field(this->path_text, this->file_error);
        bool is_finished = false;
        if (ImGui::Button("Save") || pressed_enter) {
            const std::filesystem::path path = util::Text_to_path(this->path_text);
            std::error_code ignored;
            if (!path.is_absolute()) {
                this->file_error = "Please enter the complete path of a file";
            } else if (std::filesystem::exists(path, ignored)) { // The normal file dialog would ask
                this->file_error = "This file already exists";
            } else {
                try {
                    sim::Save_memory_file(path, this->memory_to_save);
                    this->Show_message("Saved the memory content", false);
                    is_finished = true;
                } catch (const std::exception& e) {
                    this->file_error = e.what();
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            is_finished = true;
        }
        if (is_finished) {
            this->memory_to_save = {}; // It can be big
            this->file_error.clear();
            this->path_text.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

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
