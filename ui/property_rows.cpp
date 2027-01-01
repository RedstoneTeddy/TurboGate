#include "property_rows.hpp"

#include <limits>

#include "imgui/imgui.h"

#include "widgets.hpp"

namespace ui {

    bool Begin_property_table(const char* id) {
        if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) {
            return false;
        }
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.58f);
        return true;
    }

    void Begin_row(const char* name) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", name);
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1.0f);
    }

    void Text_row(const char* name, const std::string& value) {
        Begin_row(name);
        ImGui::TextWrapped("%s", value.c_str());
    }

    bool Number_row(const char* name, int& value) {
        Begin_row(name);
        ImGui::InputInt((std::string("##") + name).c_str(), &value);
        return ImGui::IsItemDeactivatedAfterEdit();
    }

    bool Number_row(const char* name, std::uint64_t& value) {
        Begin_row(name);
        ImGui::PushID(name);
        ImGui::BeginGroup(); // So the caller can add one tooltip for everything
        const float button_size = ImGui::GetFrameHeight();
        const float space = ImGui::GetStyle().ItemInnerSpacing.x;
        ImGui::SetNextItemWidth(-2.0f * (button_size + space));
        std::string text = std::to_string(value); // While the user is typing, ImGui remembers the text itself
        std::string error;
        if (Input_text("##value", text, ImGuiInputTextFlags_AutoSelectAll)) {
            value = Text_to_value(text, 64, error).value_or(value);
        }
        bool has_changed = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine(0.0f, space);
        if (ImGui::Button("-", ImVec2(button_size, 0.0f)) && value > 0) {
            value--;
            has_changed = true;
        }
        ImGui::SameLine(0.0f, space);
        if (ImGui::Button("+", ImVec2(button_size, 0.0f)) && value < std::numeric_limits<std::uint64_t>::max()) {
            value++;
            has_changed = true;
        }
        Error_text(error);
        ImGui::EndGroup();
        ImGui::PopID();
        return has_changed;
    }

    bool Shared_number_row(const char* name, std::optional<std::uint64_t>& value) {
        Begin_row(name);
        ImGui::PushID(name);
        ImGui::BeginGroup();
        std::string text = value ? std::to_string(*value) : std::string(); // While the user is typing, ImGui remembers the text itself
        std::string error;
        if (Input_text_with_hint("##value", "different", text, ImGuiInputTextFlags_AutoSelectAll)) {
            const std::optional<std::uint64_t> typed = Text_to_value(text, 64, error);
            value = typed ? typed : value;
        }
        const bool has_changed = ImGui::IsItemDeactivatedAfterEdit() && value.has_value();
        Error_text(error);
        ImGui::EndGroup();
        ImGui::PopID();
        return has_changed;
    }

    bool Input_row(const char* name, std::string& value) {
        Begin_row(name);
        Input_text((std::string("##") + name).c_str(), value);
        return ImGui::IsItemDeactivatedAfterEdit();
    }
}
