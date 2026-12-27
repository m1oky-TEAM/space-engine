// File: src/Core/EngineSession.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include "../../Engine/Scene/DataModel/DataModel.hpp"
#include "../Camera/EditorCamera.hpp"
#include "../Graphics/SceneRenderer.hpp"
#include "../Physics/PhysicsWorld.hpp"
#include "../Project/ProjectManager.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace SpaceEngine::CoreAPI {

class EngineSession {
public:
    explicit EngineSession(const std::string& configDirOverrideUtf8);
    ~EngineSession();

    EngineSession(const EngineSession&) = delete;
    EngineSession& operator=(const EngineSession&) = delete;

    const char* GetLastError() const { return m_LastError.c_str(); }
    void SetError(const std::string& err) { m_LastError = err; }
    void ClearError() { m_LastError.clear(); }

    Project::ProjectManager& Projects() { return m_ProjectManager; }
    const Project::ProjectManager& Projects() const { return m_ProjectManager; }

    SEStatus CreateProject(const SEProjectCreateParams& params, SEProjectInfo* outInfo);
    SEStatus OpenProject(const std::string& pathUtf8, SEProjectInfo* outInfo);
    SEStatus SaveProject();
    SEStatus CloseProject();
    bool IsProjectOpen() const { return m_HasOpenProject && m_DataModel != nullptr; }
    SEStatus GetProjectInfo(SEProjectInfo* outInfo) const;
    SEStatus UpdateProjectSettings(const SEProjectInfo& updatedInfo);

    // GPU / Render
    SEStatus InitializeGPU(SEGLProcLoader loader, void* userData);
    void ShutdownGPU();
    SEStatus ResizeViewport(std::uint32_t width, std::uint32_t height);
    SEStatus RenderViewport(std::uint32_t targetFBO, std::uint32_t width, std::uint32_t height, float dtSeconds);
    SEStatus CaptureViewportRGBA(std::uint8_t* outPixels, std::size_t bufferBytes, std::uint32_t* outW, std::uint32_t* outH);
    SEStatus GetRenderStats(SERenderStats* outStats) const;

    void SetImGuiDebugVisible(bool visible) { m_Renderer.SetImGuiDebugVisible(visible); }
    bool IsImGuiDebugVisible() const { return m_Renderer.IsImGuiDebugVisible(); }

    // Camera & lighting presets
    void ResetCamera();
    void UpdateCamera(const SECameraInput& input);
    void SetShowcaseCameraPreset(SEShowcaseCameraPreset preset);
    void SetShowcaseLightPreset(SEShowcaseLightPreset preset);

    // Gizmo & picking
    void SetGizmoOp(SEGizmoOp op) { m_GizmoOp = op; }
    SEGizmoOp GetGizmoOp() const { return m_GizmoOp; }
    void SetGizmoSnap(bool enabled, float moveStep, float rotateDeg);
    bool IsSnapEnabled() const { return m_SnapEnabled; }
    float GetMoveSnap() const { return m_MoveSnapStep; }
    float GetRotateSnap() const { return m_RotateSnapDeg; }

    bool OnGizmoPointerMove(float localX, float localY, float vpW, float vpH, bool leftDown);
    bool OnGizmoPointerPress(float localX, float localY, float vpW, float vpH);
    void OnGizmoPointerRelease();
    SEStatus GetGizmoRenderState(float vpW, float vpH, SEGizmoRenderState* outState) const;
    std::uint64_t PickPartAt(float localX, float localY, float vpW, float vpH);

    // Simulation
    SEStatus SetSimulationState(SESimulationState state);
    SESimulationState GetSimulationState() const { return m_SimState; }
    void StepSimulation(float dtSeconds);

    // Scene DataModel queries & mutations
    std::size_t GetNodeCount() const;
    SEStatus GetNodeAt(std::size_t index, SENodeInfo* outNode) const;
    std::uint64_t GetSelectedUuid() const { return m_SelectedUuid; }
    void SetSelectedUuid(std::uint64_t uuid);
    std::uint64_t SpawnPart(const std::string& shape);
    std::uint64_t DuplicateNode(std::uint64_t uuid);
    SEStatus DeleteNode(std::uint64_t uuid);
    SEStatus RenameNode(std::uint64_t uuid, const std::string& newName);

    SEStatus GetPartState(std::uint64_t uuid, SEPartState* outState) const;
    SEStatus SetPartState(const SEPartState& state);
    SEStatus GetLightingState(SELightingState* outState) const;
    SEStatus SetLightingState(const SELightingState& state);

    // Video export & Web Animation Studio pipelines
    SEStatus ExportVideoMp4(const std::string& outputMp4PathUtf8,
                            int width, int height, int fps, int durationSeconds, int bitrateKbps);
    SEStatus AudioMixProject(const std::string& projectDirUtf8, int fps, SEAudioMixReport* outReport);
    SEStatus WebBuildAudio(const std::string& projectDirUtf8, int fps, const std::string& providerOverride, SEAudioMixReport* outReport);
    SEStatus WebQaCapture(const std::string& projectDirUtf8, int frameStep, bool makeContactSheets, bool cleanupAfter, SEWebQAReport* outReport);
    SEStatus WebExportMp4(const std::string& projectDirUtf8, const std::string& outputMp4PathUtf8,
                          int width, int height, int fps, int bitrateKbps, int workers = 0);

private:
    void ApplyProjectPresets();
    void RebuildNodeCache() const;
    Graphics::SceneRenderConfig BuildRenderConfig() const;
    std::shared_ptr<Scene::PartInstance> GetSelectedPart() const;
    bool IsAxisAllowedForTemplate(int axisIndex) const;

    Project::ProjectManager m_ProjectManager;
    Project::ProjectConfig  m_ActiveProject;
    bool m_HasOpenProject = false;

    std::shared_ptr<Scene::DataModelRoot> m_DataModel;
    Camera::EditorCamera   m_Camera;
    Physics::PhysicsWorld  m_Physics;
    Graphics::SceneRenderer m_Renderer;

    SESimulationState m_SimState = SE_SIM_EDIT;
    std::uint64_t m_SelectedUuid = 0;

    // Gizmo state
    SEGizmoOp m_GizmoOp = SE_GIZMO_TRANSLATE;
    bool  m_SnapEnabled = true;
    float m_MoveSnapStep = 0.5f;
    float m_RotateSnapDeg = 15.0f;
    int   m_ActiveGizmoAxis = -1;
    int   m_HoveredGizmoAxis = -1;
    bool  m_IsDraggingGizmo = false;
    Core::Vec3 m_DragStartPos{};
    Core::Vec3 m_DragStartSize{};
    Core::Vec3 m_DragStartRot{};
    Core::Vec2 m_DragStartMouse{};

    Core::Vec3 m_LightTint{1.35f, 1.28f, 1.18f};
    mutable std::vector<SENodeInfo> m_NodeCache;
    std::string m_LastError;
};

} // namespace SpaceEngine::CoreAPI

struct SEEngineHandle {
    std::unique_ptr<SpaceEngine::CoreAPI::EngineSession> session;
};
