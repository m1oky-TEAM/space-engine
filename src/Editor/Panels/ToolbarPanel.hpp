// File: src/Editor/Panels/ToolbarPanel.hpp
#pragma once

#include "../../../Engine/Scene/DataModel/DataModel.hpp"
#include "../../../Engine/Scripting/Python/ScriptingAndGit.hpp"
#include <functional>
#include <string>
#include <memory>

namespace SpaceEngine::Editor {

enum class SimulationState {
    Edit  = 0,
    Play  = 1,
    Pause = 2
};

enum class GizmoOperation {
    Select    = 0,
    Translate = 1, // [W] Move
    Scale     = 2, // [E] Scale
    Rotate    = 3  // [R] Rotate
};

class ToolbarPanel {
public:
    ToolbarPanel() = default;

    void OnImGuiRender(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                       const std::shared_ptr<Scene::Instance>& selectedInstance,
                       const std::function<void(const std::string& shapeName)>& onSpawnShapeCallback,
                       const std::function<void(SimulationState newState)>& onSimStateChangedCallback);

    SimulationState GetSimulationState() const { return m_SimState; }
    GizmoOperation GetGizmoOperation() const { return m_GizmoOp; }
    void SetGizmoOperation(GizmoOperation op) { m_GizmoOp = op; }

    bool IsSnapEnabled() const { return m_SnapEnabled; }
    float GetMoveSnapStep() const { return m_MoveSnapStep; }
    float GetRotateSnapDegrees() const { return m_RotateSnapDegrees; }

private:
    SimulationState m_SimState = SimulationState::Edit;
    GizmoOperation  m_GizmoOp  = GizmoOperation::Translate;
    bool            m_SnapEnabled = true;
    float           m_MoveSnapStep = 0.5f;
    float           m_RotateSnapDegrees = 15.0f;
    Scripting::GitVersionControlSystem m_GitVCS;
    std::string     m_LastCommitStatus = "Git Ready";
};

} // namespace SpaceEngine::Editor