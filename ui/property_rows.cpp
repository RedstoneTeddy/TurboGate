#include "property_rows.hpp"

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
        const std::uint64_t step = 1;
        ImGui::InputScalar((std::string("##") + name).c_str(), ImGuiDataType_U64, &value, &step);
        return ImGui::IsItemDeactivatedAfterEdit();
    }

    bool Input_row(const char* name, std::string& value) {
        Begin_row(name);
        Input_text((std::string("##") + name).c_str(), value);
        return ImGui::IsItemDeactivatedAfterEdit();
    }
}
