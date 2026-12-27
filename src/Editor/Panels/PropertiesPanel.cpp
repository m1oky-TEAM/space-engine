// File: src/Editor/Panels/PropertiesPanel.cpp
#include "PropertiesPanel.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <cstring>

namespace SpaceEngine::Editor {

bool PropertiesPanel::DrawVec3Control(const std::string& label, Core::Vec3& values, float resetValue) {
    bool changed = false;
    ImGui::PushID(label.c_str());

    float lineHeight = ImGui::GetFrameHeight();
    ImVec2 buttonSize = { lineHeight + 2.0f, lineHeight };
    float availWidth = ImGui::GetContentRegionAvail().x;
    float fieldWidth = (availWidth - buttonSize.x * 3.0f - 12.0f) / 3.0f;
    if (fieldWidth < 30.0f) fieldWidth = 30.0f;

    // Ось X — Красный
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.18f, 0.20f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.90f, 0.25f, 0.28f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.12f, 0.15f, 1.0f));
    if (ImGui::Button("X", buttonSize)) { values.x = resetValue; changed = true; }
    ImGui::PopStyleColor(3);

    ImGui::SameLine(0.0f, 2.0f);
    ImGui::SetNextItemWidth(fieldWidth);
    if (ImGui::DragFloat("##X", &values.x, 0.1f, 0.0f, 0.0f, "%.2f")) changed = true;
    ImGui::SameLine(0.0f, 4.0f);

    // Ось Y — Зеленый
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.68f, 0.24f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.78f, 0.32f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.15f, 0.55f, 0.18f, 1.00f));
    if (ImGui::Button("Y", buttonSize)) { values.y = resetValue; changed = true; }
    ImGui::PopStyleColor(3);

    ImGui::SameLine(0.0f, 2.0f);
    ImGui::SetNextItemWidth(fieldWidth);
    if (ImGui::DragFloat("##Y", &values.y, 0.1f, 0.0f, 0.0f, "%.2f")) changed = true;
    ImGui::SameLine(0.0f, 4.0f);

    // Ось Z — Синий
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.46f, 0.85f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.56f, 0.95f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.12f, 0.36f, 0.72f, 1.0f));
    if (ImGui::Button("Z", buttonSize)) { values.z = resetValue; changed = true; }
    ImGui::PopStyleColor(3);

    ImGui::SameLine(0.0f, 2.0f);
    ImGui::SetNextItemWidth(fieldWidth);
    if (ImGui::DragFloat("##Z", &values.z, 0.1f, 0.0f, 0.0f, "%.2f")) changed = true;

    ImGui::PopID();
    return changed;
}

void PropertiesPanel::OnImGuiRender(const std::shared_ptr<Scene::Instance>& selectedInstance) {
    ImGui::Begin("Properties");

    if (!selectedInstance) {
        ImGui::TextDisabled("Select an object in Explorer or Viewport to inspect properties.");
        ImGui::End();
        return;
    }

    ImGui::TextColored(ImVec4(0.35f, 0.75f, 1.0f, 1.0f), "[%s]", selectedInstance->className().c_str());
    ImGui::SameLine();
    ImGui::Text("%s (UUID: %llu)", selectedInstance->name().c_str(),
                static_cast<unsigned long long>(selectedInstance->uuid()));
    ImGui::Separator();

    const ImGuiTableFlags tableFlags = ImGuiTableFlags_BordersInnerV |
                                       ImGuiTableFlags_BordersOuterH |
                                       ImGuiTableFlags_Resizable |
                                       ImGuiTableFlags_RowBg |
                                       ImGuiTableFlags_SizingStretchProp;

    if (ImGui::BeginTable("PropertiesGridTable", 2, tableFlags)) {
        ImGui::TableSetupColumn("Property", ImGuiTableColumnFlags_WidthStretch, 0.36f);
        ImGui::TableSetupColumn("Value",    ImGuiTableColumnFlags_WidthStretch, 0.64f);
        ImGui::TableHeadersRow();

        for (const auto& prop : selectedInstance->properties()) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(prop.name.c_str());

            ImGui::TableSetColumnIndex(1);
            ImGui::PushID(prop.name.c_str());

            Scene::PropertyValue currentVal = prop.getter();

            if (auto* strVal = std::get_if<std::string>(&currentVal)) {
                char buffer[256]{};
                std::strncpy(buffer, strVal->c_str(), sizeof(buffer) - 1);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputText("##StrProp", buffer, sizeof(buffer))) {
                    prop.setter(std::string(buffer));
                }
            } else if (auto* boolVal = std::get_if<bool>(&currentVal)) {
                bool b = *boolVal;
                if (ImGui::Checkbox("##BoolProp", &b)) {
                    prop.setter(b);
                }
            } else if (auto* floatVal = std::get_if<float>(&currentVal)) {
                float f = *floatVal;
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::DragFloat("##FloatProp", &f, 0.05f, 0.0f, 100.0f, "%.2f")) {
                    prop.setter(f);
                }
            } else if (auto* intVal = std::get_if<int>(&currentVal)) {
                int i = *intVal;
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::DragInt("##IntProp", &i, 1.0f)) {
                    prop.setter(i);
                }
            } else if (auto* vecVal = std::get_if<Core::Vec3>(&currentVal)) {
                Core::Vec3 v = *vecVal;
                if (prop.name == "Color") {
                    float col[3] = { v.x, v.y, v.z };
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::ColorEdit3("##ColorProp", col)) {
                        prop.setter(Core::Vec3{col[0], col[1], col[2]});
                    }
                } else {
                    float resetDefault = (prop.name == "Size") ? 1.0f : 0.0f;
                    if (DrawVec3Control(prop.name, v, resetDefault)) {
                        prop.setter(v);
                    }
                }
            }

            ImGui::PopID();
        }

        ImGui::EndTable();
    }

    ImGui::End();
}

} // namespace SpaceEngine::Editor