// File: src/Editor/Panels/ToolbarPanel.cpp
#include "ToolbarPanel.hpp"
#include <imgui.h>

namespace SpaceEngine::Editor {

void ToolbarPanel::OnImGuiRender(
    const std::shared_ptr<Scene::DataModelRoot>& dataModel,
    const std::shared_ptr<Scene::Instance>& selectedInstance,
    const std::function<void(const std::string& shapeName)>& onSpawnShapeCallback,
    const std::function<void(SimulationState newState)>& onSimStateChangedCallback) {

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoScrollWithMouse |
                             ImGuiWindowFlags_NoCollapse;

    ImGui::Begin("Toolbar", nullptr, flags);

    auto drawToolButton = [&](const char* label, GizmoOperation op, float width) {
        bool active = (m_GizmoOp == op);
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.478f, 0.80f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.08f, 0.55f, 0.88f, 1.00f));
        }
        if (ImGui::Button(label, ImVec2(width, 0.0f))) {
            m_GizmoOp = op;
        }
        if (active) {
            ImGui::PopStyleColor(2);
        }
    };

    // 1. Блок инструментов трансформации (Select / Move / Scale / Rotate + Snap)
    drawToolButton("Select",     GizmoOperation::Select,    62.0f); ImGui::SameLine(0.0f, 4.0f);
    drawToolButton("Move [W]",   GizmoOperation::Translate, 78.0f); ImGui::SameLine(0.0f, 4.0f);
    drawToolButton("Scale [E]",  GizmoOperation::Scale,     78.0f); ImGui::SameLine(0.0f, 4.0f);
    drawToolButton("Rotate [R]", GizmoOperation::Rotate,    84.0f); ImGui::SameLine(0.0f, 8.0f);

    ImGui::Checkbox("Snap", &m_SnapEnabled);
    ImGui::SameLine(0.0f, 14.0f);
    ImGui::TextDisabled("|");
    ImGui::SameLine(0.0f, 14.0f);

    // 2. Блок быстрой вставки базовых деталей (+ Part прямо перед камерой)
    if (ImGui::Button("+ Cube", ImVec2(68.0f, 0.0f)) && onSpawnShapeCallback)     onSpawnShapeCallback("Cube");
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("+ Sphere", ImVec2(76.0f, 0.0f)) && onSpawnShapeCallback)   onSpawnShapeCallback("Sphere");
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("+ Cylinder", ImVec2(86.0f, 0.0f)) && onSpawnShapeCallback) onSpawnShapeCallback("Cylinder");
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("+ Wedge", ImVec2(72.0f, 0.0f)) && onSpawnShapeCallback)    onSpawnShapeCallback("Wedge");

    ImGui::SameLine(0.0f, 14.0f);
    ImGui::TextDisabled("|");
    ImGui::SameLine(0.0f, 14.0f);

    // 3. Быстрый чекбокс Anchored для выбранной детали
    auto selectedPart = std::dynamic_pointer_cast<Scene::PartInstance>(selectedInstance);
    bool isAnchored = selectedPart ? selectedPart->anchored() : false;
    ImGui::BeginDisabled(!selectedPart || selectedPart->name() == "Baseplate");
    if (ImGui::Checkbox("Anchored", &isAnchored) && selectedPart) {
        selectedPart->setAnchored(isAnchored);
    }
    ImGui::EndDisabled();

    ImGui::SameLine(0.0f, 14.0f);
    ImGui::TextDisabled("|");
    ImGui::SameLine(0.0f, 14.0f);

    // 4. Блок симуляции физики: Play (зеленый), Pause (желтый), Stop (красный)
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.56f, 0.24f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.68f, 0.30f, 1.0f));
    if (ImGui::Button("Play", ImVec2(64.0f, 0.0f))) {
        if (m_SimState != SimulationState::Play) {
            SimulationState prev = m_SimState;
            m_SimState = SimulationState::Play;
            if (prev == SimulationState::Edit && onSimStateChangedCallback) {
                onSimStateChangedCallback(SimulationState::Play);
            }
        }
    }
    ImGui::PopStyleColor(2);

    ImGui::SameLine(0.0f, 4.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.52f, 0.12f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.84f, 0.62f, 0.16f, 1.0f));
    if (ImGui::Button("Pause", ImVec2(64.0f, 0.0f))) {
        if (m_SimState == SimulationState::Play) {
            m_SimState = SimulationState::Pause;
        }
    }
    ImGui::PopStyleColor(2);

    ImGui::SameLine(0.0f, 4.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.18f, 0.20f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.86f, 0.24f, 0.26f, 1.0f));
    if (ImGui::Button("Stop", ImVec2(64.0f, 0.0f))) {
        if (m_SimState != SimulationState::Edit) {
            m_SimState = SimulationState::Edit;
            if (onSimStateChangedCallback) {
                onSimStateChangedCallback(SimulationState::Edit);
            }
        }
    }
    ImGui::PopStyleColor(2);

    ImGui::SameLine(0.0f, 14.0f);
    if (ImGui::Button("Git Push", ImVec2(78.0f, 0.0f))) {
        auto rec = m_GitVCS.createCommitAndPush("main", "SpaceArchitect", "Scene Update", dataModel);
        m_LastCommitStatus = "Synced [" + rec.commitHashHex.substr(0, 6) + "]";
    }
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.45f, 0.84f, 0.55f, 1.0f), "%s", m_LastCommitStatus.c_str());

    ImGui::End();
}

} // namespace SpaceEngine::Editor