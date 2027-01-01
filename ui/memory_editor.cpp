#include "memory_editor.hpp"

#include <algorithm>
#include <format>

#include "imgui/imgui.h"

#include "../utilities/file_handler.hpp"
#include "../utilities/text.hpp"
#include "memory_files.hpp"
#include "widgets.hpp"

// "Library-private" functions
namespace {
    const char* const TITLE = "Memory Editor";

    std::string Get_type_text(dCircuit::ComponentType type) {
        switch (type) {
            case dCircuit::ComponentType::RAM: return "RAM";
            case dCircuit::ComponentType::DISK: return "Disk";
            default: return "ROM";
        }
    }

    // "memory/Program.bin" for a ROM with the name "Program"
    std::string Get_default_path(const dCircuit::Component& memory) {
        return "memory/" + util::To_file_name(memory.label.empty() ? Get_type_text(memory.type) : memory.label) + ".bin";
    }
}


namespace ui {

    void MemoryEditor::Open(dCircuit::ModuleId new_module_id, dCircuit::ComponentId new_component_id) {
        this->module_id = new_module_id;
        this->component_id = new_component_id;
        this->is_open = true;
        this->should_focus = true;
        if (const dCircuit::Component* memory = this->Find_memory()) {
            this->Load(*memory);
        }
    }

    const dCircuit::Component* MemoryEditor::Find_memory() const {
        const auto module = this->document.Get_project().modules.find(this->module_id);
        if (module == this->document.Get_project().modules.end()) {
            return nullptr;
        }
        const auto component = module->second.components.find(this->component_id);
        const bool is_memory = component != module->second.components.end() && std::holds_alternative<dCircuit::MemorySettings>(component->second.settings);
        return is_memory ? &component->second : nullptr;
    }

    std::filesystem::path MemoryEditor::Get_full_path() const {
        const std::filesystem::path path = util::Text_to_path(this->path_text);
        if (path.is_absolute()) {
            return path;
        }
        const std::filesystem::path& folder = this->document.Get_folder();
        return folder.empty() ? std::filesystem::path() : folder / path;
    }

    void MemoryEditor::Load(const dCircuit::Component& memory) {
        const auto& settings = std::get<dCircuit::MemorySettings>(memory.settings);
        this->address_bits = settings.address_bits;
        this->data_bits = settings.data_bits;
        this->path_text = settings.file_path.empty() ? Get_default_path(memory) : settings.file_path;
        this->text.clear();
        this->file_error.clear();
        this->text_note.clear();

        const std::filesystem::path path = this->Get_full_path();
        std::error_code ignored;
        if (!settings.file_path.empty() && !path.empty() && std::filesystem::exists(path, ignored)) {
            try {
                const std::vector<std::uint64_t> words = sim::Load_memory_file(path, settings.address_bits, settings.data_bits);
                const std::filesystem::path text_path = sim::Get_memory_text_path(path);
                const std::optional<std::string> saved_text = util::Try_read_file(text_path);
                if (saved_text && sim::Has_same_words(*saved_text, words, settings.address_bits, settings.data_bits)) {
                    this->text = *saved_text; // With the comments and the lines of the user
                } else {
                    this->text = sim::Memory_to_text(words, settings.address_bits, settings.data_bits);
                    if (saved_text) { // For example a RAM has written to the file, or another program
                        this->text_note = std::format("The file has changed since the last save here, so this is its content without your comments. "
                                                      "Your old text is still in {}.", util::Path_to_text(text_path.filename()));
                    }
                }
            } catch (const std::exception& e) {
                this->file_error = e.what();
            }
        }
        this->Parse();
    }

    void MemoryEditor::Save(const dCircuit::Component& memory, bool can_edit) {
        this->file_error.clear();
        const std::filesystem::path path = this->Get_full_path();
        if (this->path_text.find_first_not_of(' ') == std::string::npos) {
            this->file_error = "Please enter a file name";
            return;
        }
        if (path.empty()) {
            this->file_error = "The project has no folder yet. Save the project first, or enter the complete path of the file.";
            return;
        }
        try {
            std::filesystem::create_directories(path.parent_path());
            sim::Save_memory_words(path, this->parsed.words, this->data_bits);
        } catch (const std::exception& e) {
            this->file_error = e.what();
            return;
        }
        try { // The text with the comments. The memory works without it, so a problem here is only a note.
            util::Write_file(sim::Get_memory_text_path(path), this->text);
            this->text_note.clear();
        } catch (const std::exception& e) {
            this->file_error = std::string("The words are saved, but not the text with the comments: ") + e.what();
        }

        // The memory uses this file from now on
        const std::string saved_path = Get_saved_path(path, this->document.Get_folder());
        const auto& settings = std::get<dCircuit::MemorySettings>(memory.settings);
        std::string note;
        if (saved_path != settings.file_path) {
            dCircuit::Component changed = memory;
            std::get<dCircuit::MemorySettings>(changed.settings).file_path = saved_path;
            if (!can_edit || !this->document.Get_editor(this->module_id).Change_component(changed)) {
                note = ". The memory does not use it yet: stop the simulation and save again, or choose the file in the properties";
            }
        } else if (!can_edit) {
            note = ". It is used at the next start of the simulation";
        }
        this->path_text = saved_path;
        this->message.Show(std::format("Saved {} {} in {}{}", this->parsed.words.size(), this->parsed.words.size() == 1 ? "word" : "words", saved_path, note), false);
    }

    void MemoryEditor::Draw(bool can_edit) {
        if (!this->is_open) {
            return;
        }
        const float font_size = ImGui::GetFontSize();
        ImGui::SetNextWindowSize(ImVec2(font_size * 42.0f, font_size * 28.0f), ImGuiCond_FirstUseEver);
        if (this->should_focus) {
            ImGui::SetNextWindowFocus();
            this->should_focus = false;
        }
        if (!ImGui::Begin(TITLE, &this->is_open)) {
            ImGui::End();
            return;
        }
        const dCircuit::Component* memory = this->Find_memory();
        if (memory == nullptr) {
            ImGui::TextDisabled("This memory does not exist anymore.");
            ImGui::End();
            return;
        }
        const auto& settings = std::get<dCircuit::MemorySettings>(memory->settings);
        if (settings.address_bits != this->address_bits || settings.data_bits != this->data_bits) { // Changed in the properties
            this->address_bits = settings.address_bits;
            this->data_bits = settings.data_bits;
            this->Parse();
        }

        const std::string type = Get_type_text(memory->type);
        const std::string name = memory->label.empty() ? type : std::format("{} \"{}\"", type, memory->label);
        const std::string& module_name = this->document.Get_project().modules.at(this->module_id).name;
        ImGui::Text("%s in %s:  %s", name.c_str(), module_name.c_str(), sim::Get_memory_size_text(settings.address_bits, settings.data_bits).c_str());

        ImGui::SetNextItemWidth(font_size * 24.0f);
        Input_text("File", this->path_text);
        ImGui::SetItemTooltip("Relative to the project folder, or a complete path.\nThe memory uses this file after saving.");
        ImGui::SameLine();
        if (ImGui::Button("Load")) {
            this->Load(*memory);
        }
        ImGui::SetItemTooltip("Loads the file that the memory uses now. Your changes here are lost.");

        if (!this->text_note.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, WARNING_TEXT_COLOR);
            ImGui::TextWrapped("%s", this->text_note.c_str());
            ImGui::PopStyleColor();
        }
        const float bottom_height = ImGui::GetFrameHeightWithSpacing() + ImGui::GetTextLineHeightWithSpacing() * 2.0f;
        const ImVec2 text_size(-1.0f, std::max(ImGui::GetContentRegionAvail().y - bottom_height, font_size * 5.0f));
        if (Input_text_lines("##content", this->text, text_size, ImGuiInputTextFlags_AllowTabInput)) {
            this->Parse();
        }

        if (!this->parsed.error.empty()) {
            ImGui::TextColored(ERROR_TEXT_COLOR, "%s", this->parsed.error.c_str());
        } else {
            const std::size_t count = this->parsed.words.size();
            ImGui::TextDisabled("%zu %s, the rest is 0.   Hex numbers (or binary like 0b1010) separated by spaces or lines.   @20 = continue at address 20.   # = comment",
                                count, count == 1 ? "word" : "words");
        }
        Error_text(this->file_error);
        ImGui::BeginDisabled(!this->parsed.error.empty());
        if (ImGui::Button("Save")) {
            this->Save(*memory, can_edit);
        }
        ImGui::SetItemTooltip("Writes the words into the file of the memory,\nand this text with your comments next to it (the same name with .txt at the end)");
        ImGui::EndDisabled();
        ImGui::End();
    }
}
