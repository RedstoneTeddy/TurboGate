#include "user_interface.hpp"

#include <algorithm>
#include <format>
#include <tuple>

#include "imgui/imgui.h"
#include "imgui/imgui_impl_glfw.h"
#include "imgui/imgui_impl_opengl3.h"
#include "imgui/imgui_internal.h" // For the default layout and the status bar

#include "../circuit/pins.hpp"
#include "../circuit/project_file.hpp"
#include "../circuit/validation.hpp"
#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"

// "Library-private" functions
namespace {
    const char* const LIBRARY_TITLE = "Library";
    const char* const PROPERTIES_TITLE = "Properties";
    const char* const PROBLEMS_TITLE = "Problems###problems";
    const ImVec4 ERROR_COLOR = ImVec4(0.8f, 0.1f, 0.1f, 1.0f);
    const ImVec4 WARNING_COLOR = ImVec4(0.6f, 0.4f, 0.0f, 1.0f);

    struct LibraryGroup {
        const char* name;
        std::vector<const char*> components;
    };

    const std::vector<LibraryGroup> library_groups = {
        {"Gates", {"AND", "OR", "XOR", "NAND", "NOR", "XNOR", "NOT", "Buffer"}},
        {"Cables", {"Splitter", "Merger"}},
        {"Sources", {"Constant", "Clock", "Switch", "Button"}},
        {"Outputs", {"Lamp", "Number Display"}},
        {"Memory", {"RAM", "ROM"}},
        {"Module Pins", {"Module Input", "Module Output"}}
    };

    // Makes the string longer while the user types. ImGui itself only knows char arrays.
    int Resize_text(ImGuiInputTextCallbackData* data) {
        if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
            std::string* text = static_cast<std::string*>(data->UserData);
            text->resize(static_cast<std::size_t>(data->BufTextLen));
            data->Buf = text->data();
        }
        return 0;
    }

    void Text_row(const char* name, const std::string& value) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", name);
        ImGui::TableNextColumn();
        ImGui::TextWrapped("%s", value.c_str());
    }
}


namespace ui {

    UserInterface::UserInterface(engine::Window& window) : window(window) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        this->layout_path = (util::Get_program_folder() / "layout.ini").string();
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
    }

    UserInterface::~UserInterface() {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
    }

    bool UserInterface::Open_project(const std::filesystem::path& folder) {
        try {
            this->project = circuit::Load_project(folder);
        } catch (const std::exception& e) {
            this->open_error = e.what();
            util::Log_warning("ui/user_interface.cpp", e.what());
            return false;
        }
        this->project_folder = folder;
        this->open_error.clear();
        this->problems.clear();
        for (const auto& [id, module] : this->project.modules) {
            const std::vector<dCircuit::Problem> found = circuit::Find_problems(this->project, module);
            this->problems.insert(this->problems.end(), found.begin(), found.end());
        }
        this->tabs.clear();
        this->Open_module(this->project.main_module);
        util::Log_info("ui/user_interface.cpp", "Opened the project " + folder.string());
        return true;
    }

    void UserInterface::Open_module(dCircuit::ModuleId module_id) {
        this->current_module = module_id;
        if (CanvasTab* tab = this->Get_current_tab()) {
            tab->Focus();
        } else {
            this->tabs.push_back(std::make_unique<CanvasTab>(module_id));
        }
    }

    CanvasTab* UserInterface::Get_current_tab() {
        const auto found = std::find_if(this->tabs.begin(), this->tabs.end(), [this](const auto& tab) {
            return tab->Get_module_id() == this->current_module;
        });
        return found == this->tabs.end() ? nullptr : found->get();
    }

    void UserInterface::Draw_frame() {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        this->Draw_menu();
        this->Draw_status_bar(); // Before the dock space, because it takes some space away from it
        const unsigned int dock_space = ImGui::GetID("dock_space");
        if (ImGui::DockBuilderGetNode(dock_space) == nullptr) {
            this->Create_default_layout(dock_space); // Only at the very first start
        }
        ImGui::DockSpaceOverViewport(dock_space);
        if (const ImGuiDockNode* central_node = ImGui::DockBuilderGetCentralNode(dock_space)) {
            this->canvas_dock_id = central_node->ID;
        }

        this->Draw_library();
        this->Draw_properties();
        this->Draw_problems();
        for (const auto& tab : this->tabs) {
            tab->Draw(this->project, this->renderer, this->show_grid, this->canvas_dock_id);
            if (tab->Is_focused()) {
                this->current_module = tab->Get_module_id();
            }
        }
        std::erase_if(this->tabs, [](const auto& tab) { return !tab->Is_open(); });
        if (this->Get_current_tab() == nullptr) {
            this->current_module = this->tabs.empty() ? 0 : this->tabs.back()->Get_module_id();
        }
        this->Draw_open_popup();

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



    void UserInterface::Draw_menu() {
        CanvasTab* tab = this->Get_current_tab();
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
            this->show_open_popup = true;
        }
        if (tab != nullptr && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            tab->Fit_to_view();
        }

        if (!ImGui::BeginMainMenuBar()) {
            return;
        }
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Open Project...", "Ctrl+O")) {
                this->show_open_popup = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Quit")) {
                this->window.Close();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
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
        ImGui::EndMainMenuBar();
    }

    void UserInterface::Draw_open_popup() {
        const char* title = "Open Project";
        if (this->show_open_popup) {
            this->show_open_popup = false;
            this->open_path = this->project_folder.string();
            this->open_error.clear();
            ImGui::OpenPopup(title);
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            return;
        }

        ImGui::TextUnformatted("Folder of the project (the one with project.json in it):");
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 40.0f);
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        const bool pressed_enter = ImGui::InputText("##path", this->open_path.data(), this->open_path.capacity() + 1,
            ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_EnterReturnsTrue, Resize_text, &this->open_path);
        if (!this->open_error.empty()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 40.0f);
            ImGui::TextColored(ERROR_COLOR, "%s", this->open_error.c_str());
            ImGui::PopTextWrapPos();
        }
        if ((ImGui::Button("Open") || pressed_enter) && this->Open_project(this->open_path)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void UserInterface::Draw_library() {
        if (ImGui::Begin(LIBRARY_TITLE)) {
            if (ImGui::CollapsingHeader("Modules", ImGuiTreeNodeFlags_DefaultOpen)) {
                std::vector<const dCircuit::Module*> modules;
                for (const auto& [id, module] : this->project.modules) {
                    modules.push_back(&module);
                }
                std::sort(modules.begin(), modules.end(), [this](const auto* left, const auto* right) {
                    const bool left_is_main = left->id == this->project.main_module;
                    const bool right_is_main = right->id == this->project.main_module;
                    if (left_is_main != right_is_main) {
                        return left_is_main; // The main module is always the first one
                    }
                    return std::tie(left->name, left->id) < std::tie(right->name, right->id);
                });
                for (const dCircuit::Module* module : modules) {
                    const std::string name = std::format("{}##{}", module->name, module->id);
                    if (ImGui::Selectable(name.c_str(), module->id == this->current_module)) {
                        this->Open_module(module->id);
                    }
                }
            }
            // Placing components comes with the editor in milestone 4
            for (const LibraryGroup& group : library_groups) {
                if (ImGui::CollapsingHeader(group.name, ImGuiTreeNodeFlags_DefaultOpen)) {
                    for (const char* component : group.components) {
                        ImGui::TextDisabled("  %s", component);
                    }
                }
            }
        }
        ImGui::End();
    }

    void UserInterface::Draw_properties() {
        if (ImGui::Begin(PROPERTIES_TITLE)) {
            const auto module = this->project.modules.find(this->current_module);
            if (module == this->project.modules.end()) {
                ImGui::TextDisabled("No module is open");
            } else if (ImGui::BeginTable("properties", 2, ImGuiTableFlags_SizingStretchProp)) {
                const auto get_port_names = [&](dCircuit::PinDirection direction) {
                    std::string names;
                    for (const dCircuit::Component* port : circuit::Get_ports(module->second, direction)) {
                        const int bit_width = std::get<dCircuit::PortSettings>(port->settings).bit_width;
                        names += (names.empty() ? "" : "\n") + port->label + (bit_width == 1 ? "" : " [" + std::to_string(bit_width) + "]");
                    }
                    return names.empty() ? std::string("-") : names;
                };
                Text_row("Module", module->second.name);
                Text_row("Components", std::to_string(module->second.components.size()));
                Text_row("Wires", std::to_string(module->second.wires.size()));
                Text_row("Inputs", get_port_names(dCircuit::PinDirection::INPUT));
                Text_row("Outputs", get_port_names(dCircuit::PinDirection::OUTPUT));
                ImGui::EndTable();
            }
        }
        ImGui::End();
    }

    void UserInterface::Draw_problems() {
        const std::string title = this->problems.empty() ? PROBLEMS_TITLE : std::format("Problems ({})###problems", this->problems.size());
        if (ImGui::Begin(title.c_str())) {
            if (this->problems.empty()) {
                ImGui::TextDisabled("No problems");
            }
            ImGuiListClipper clipper; // Only draws the visible lines, in case there are thousands of problems
            clipper.Begin(static_cast<int>(this->problems.size()));
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                    const dCircuit::Problem& problem = this->problems[static_cast<std::size_t>(i)];
                    const bool is_critical = problem.level == dCircuit::ProblemLevel::CRITICAL;
                    const std::string& module_name = this->project.modules.at(problem.module_id).name;
                    const std::string text = std::format("{}: {} (in {})##{}", is_critical ? "Error" : "Warning", problem.message, module_name, i);
                    ImGui::PushStyleColor(ImGuiCol_Text, is_critical ? ERROR_COLOR : WARNING_COLOR);
                    if (ImGui::Selectable(text.c_str())) {
                        this->Open_module(problem.module_id);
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
                ImGui::TextUnformatted(this->project.name.c_str());
                ImGui::SameLine(0.0f, ImGui::GetFontSize() * 2.0f);
                ImGui::TextDisabled("Right mouse button: move    Mouse wheel: zoom    F: show everything");
                ImGui::EndMenuBar();
            }
        }
        ImGui::End();
    }
}
