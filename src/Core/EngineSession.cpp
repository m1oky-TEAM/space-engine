// File: src/Core/EngineSession.cpp
#include "EngineSession.hpp"
#include "../Audio/AudioPipeline.hpp"
#include "../Project/CppProjectBuilder.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace SpaceEngine::CoreAPI {

namespace {

void CopyCString(char* dst, std::size_t dstSize, const std::string& src) {
    if (!dst || dstSize == 0) return;
    std::size_t n = std::min(src.size(), dstSize - 1);
    std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

float DistancePointToSegment2D(const Core::Vec2& p, const Core::Vec2& a, const Core::Vec2& b) {
    Core::Vec2 ab = b - a;
    float lenSq = ab.x * ab.x + ab.y * ab.y;
    if (lenSq < 1e-4f) return std::hypot(p.x - a.x, p.y - a.y);
    float t = std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / lenSq, 0.0f, 1.0f);
    Core::Vec2 proj = a + ab * t;
    return std::hypot(p.x - proj.x, p.y - proj.y);
}

bool IntersectRayAABB(const Core::Vec3& orig, const Core::Vec3& dir,
                      const Core::Vec3& boxMin, const Core::Vec3& boxMax, float& outT) {
    float tMin = 0.001f, tMax = 1e30f;
    const float o[3]  = {orig.x, orig.y, orig.z};
    const float d[3]  = {dir.x, dir.y, dir.z};
    const float mn[3] = {boxMin.x, boxMin.y, boxMin.z};
    const float mx[3] = {boxMax.x, boxMax.y, boxMax.z};
    for (int a = 0; a < 3; ++a) {
        if (std::fabs(d[a]) < 1e-6f) {
            if (o[a] < mn[a] || o[a] > mx[a]) return false;
        } else {
            float invD = 1.0f / d[a];
            float t0 = (mn[a] - o[a]) * invD;
            float t1 = (mx[a] - o[a]) * invD;
            if (t0 > t1) std::swap(t0, t1);
            tMin = std::max(tMin, t0);
            tMax = std::min(tMax, t1);
            if (tMax < tMin) return false;
        }
    }
    outT = tMin;
    return true;
}

#ifdef _WIN32
std::wstring Utf8ToWideLocal(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring wide(static_cast<std::size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), len);
    return wide;
}

std::wstring QuoteWinArgLocal(const std::wstring& arg) {
    if (arg.empty()) return L"\"\"";
    if (arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    for (auto it = arg.begin(); ; ++it) {
        std::size_t bs = 0;
        while (it != arg.end() && *it == L'\\') { ++it; ++bs; }
        if (it == arg.end()) { out.append(bs * 2, L'\\'); break; }
        if (*it == L'"') { out.append(bs * 2 + 1, L'\\'); out.push_back(L'"'); }
        else { out.append(bs, L'\\'); out.push_back(*it); }
    }
    out.push_back(L'"');
    return out;
}
#endif

} // namespace

EngineSession::EngineSession(const std::string& configDirOverrideUtf8)
    : m_ProjectManager(configDirOverrideUtf8) {}

EngineSession::~EngineSession() {
    CloseProject();
    ShutdownGPU();
}

void EngineSession::ApplyProjectPresets() {
    if (!m_HasOpenProject) return;

    m_LightTint = {1.35f, 1.28f, 1.18f};
    switch (m_ActiveProject.templateType) {
        case SE_TEMPLATE_3D_PC:
            m_Camera.SetMode(SE_CAM_PERSPECTIVE_FLY);
            m_MoveSnapStep = 0.5f;
            break;
        case SE_TEMPLATE_3D_MOBILE:
            m_Camera.SetMode(SE_CAM_PERSPECTIVE_FLY);
            m_MoveSnapStep = 0.5f;
            break;
        case SE_TEMPLATE_2D_GAME:
            m_Camera.SetMode(SE_CAM_ORTHO_2D);
            m_MoveSnapStep = 0.5f;
            break;
        case SE_TEMPLATE_VIDEO_SIM:
            m_Camera.SetMode(SE_CAM_VIDEO_DIORAMA);
            m_Camera.SetVideoUseOrtho(m_ActiveProject.videoUseOrtho);
            m_MoveSnapStep = 0.5f;
            break;
        case SE_TEMPLATE_SHOWCASE:
            m_Camera.SetMode(SE_CAM_SHOWCASE_ORBIT);
            m_Camera.SetTurntableEnabled(m_ActiveProject.showcaseTurntable);
            m_LightTint = {1.25f, 1.25f, 1.28f};
            m_MoveSnapStep = 0.25f;
            break;
        case SE_TEMPLATE_WEB_ANIM:
            m_Camera.SetMode(SE_CAM_ORTHO_2D);
            m_MoveSnapStep = 0.5f;
            break;
    }

    m_Physics.SetGravityY(m_ActiveProject.simGravity);
    m_Physics.SetTimeScale(m_ActiveProject.simTimeScale);
    m_Physics.SetConstrain2DPlane(m_ActiveProject.templateType == SE_TEMPLATE_2D_GAME);

    // Select first non-Baseplate part by default
    m_SelectedUuid = 0;
    if (m_DataModel && m_DataModel->workspace()) {
        for (const auto& ch : m_DataModel->workspace()->children()) {
            if (ch && ch->name() != "Baseplate") {
                m_SelectedUuid = ch->uuid();
                break;
            }
        }
    }
}

SEStatus EngineSession::CreateProject(const SEProjectCreateParams& params, SEProjectInfo* outInfo) {
    CloseProject();
    ClearError();

    Project::ProjectConfig cfg;
    std::shared_ptr<Scene::DataModelRoot> scene;
    std::string err;
    SEStatus st = m_ProjectManager.CreateProject(params, cfg, scene, err);
    if (st != SE_OK) {
        SetError(err);
        return st;
    }

    m_ActiveProject = std::move(cfg);
    m_DataModel = std::move(scene);
    m_HasOpenProject = true;
    m_SimState = SE_SIM_EDIT;
    m_Scripts.BindScene(m_ActiveProject.rootPath, m_DataModel);
    m_Scripts.BindNetwork(&m_Network);
    m_Network.BindScene(m_DataModel);
    m_Network.SetServerEventHandler([this](std::uint32_t senderPeerId, const std::string& ev, const std::string& payload) {
        m_Scripts.NotifyServerEvent(senderPeerId, ev, payload);
        if (m_UserServerEventCb) m_UserServerEventCb(senderPeerId, ev.c_str(), payload.c_str(), m_UserNetEventData);
    });
    m_Network.SetClientEventHandler([this](const std::string& ev, const std::string& payload) {
        m_Scripts.NotifyClientEvent(ev, payload);
        if (m_UserClientEventCb) m_UserClientEventCb(ev.c_str(), payload.c_str(), m_UserNetEventData);
    });
    m_Physics.SetCollisionCallback([this](std::uint64_t a, std::uint64_t b) {
        m_Scripts.NotifyCollision(a, b);
    });
    ApplyProjectPresets();

    if (outInfo) {
        Project::ProjectManager::FillProjectInfo(m_ActiveProject, *outInfo);
    }
    return SE_OK;
}

SEStatus EngineSession::OpenProject(const std::string& pathUtf8, SEProjectInfo* outInfo) {
    CloseProject();
    ClearError();

    Project::ProjectConfig cfg;
    std::shared_ptr<Scene::DataModelRoot> scene;
    std::string err;
    SEStatus st = m_ProjectManager.OpenProject(pathUtf8, cfg, scene, err);
    if (st != SE_OK) {
        SetError(err);
        return st;
    }

    m_ActiveProject = std::move(cfg);
    m_DataModel = std::move(scene);
    m_HasOpenProject = true;
    m_SimState = SE_SIM_EDIT;
    m_Scripts.BindScene(m_ActiveProject.rootPath, m_DataModel);
    m_Scripts.BindNetwork(&m_Network);
    m_Network.BindScene(m_DataModel);
    m_Network.SetServerEventHandler([this](std::uint32_t senderPeerId, const std::string& ev, const std::string& payload) {
        m_Scripts.NotifyServerEvent(senderPeerId, ev, payload);
        if (m_UserServerEventCb) m_UserServerEventCb(senderPeerId, ev.c_str(), payload.c_str(), m_UserNetEventData);
    });
    m_Network.SetClientEventHandler([this](const std::string& ev, const std::string& payload) {
        m_Scripts.NotifyClientEvent(ev, payload);
        if (m_UserClientEventCb) m_UserClientEventCb(ev.c_str(), payload.c_str(), m_UserNetEventData);
    });
    m_Physics.SetCollisionCallback([this](std::uint64_t a, std::uint64_t b) {
        m_Scripts.NotifyCollision(a, b);
    });
    ApplyProjectPresets();

    if (outInfo) {
        Project::ProjectManager::FillProjectInfo(m_ActiveProject, *outInfo);
    }
    return SE_OK;
}

SEStatus EngineSession::SaveProject() {
    ClearError();
    if (!IsProjectOpen()) {
        SetError("No project is currently open");
        return SE_ERR_STATE;
    }
    if (m_SimState != SE_SIM_EDIT) {
        // Restore edit transforms before saving so play-mode transient motion is never persisted unintentionally
        SetSimulationState(SE_SIM_EDIT);
    }
    std::string err;
    SEStatus st = m_ProjectManager.SaveProject(m_ActiveProject, m_DataModel, err);
    if (st != SE_OK) {
        SetError(err);
    }
    return st;
}

SEStatus EngineSession::CloseProject() {
    if (m_SimState != SE_SIM_EDIT && m_DataModel) {
        m_Scripts.StopAll();
        m_Physics.RestoreInitialState(m_DataModel);
    }
    m_Network.UnbindScene();
    m_Scripts.UnbindScene();
    m_SimState = SE_SIM_EDIT;
    m_Physics.ClearSnapshots();
    m_SelectedUuid = 0;
    m_IsDraggingGizmo = false;
    m_ActiveGizmoAxis = -1;
    m_HoveredGizmoAxis = -1;
    m_NodeCache.clear();
    m_DataModel.reset();
    m_ActiveProject = Project::ProjectConfig{};
    m_HasOpenProject = false;
    return SE_OK;
}

SEStatus EngineSession::GetProjectInfo(SEProjectInfo* outInfo) const {
    if (!outInfo) return SE_ERR_INVALID_ARG;
    if (!IsProjectOpen()) return SE_ERR_STATE;
    Project::ProjectManager::FillProjectInfo(m_ActiveProject, *outInfo);
    return SE_OK;
}

SEStatus EngineSession::UpdateProjectSettings(const SEProjectInfo& updatedInfo) {
    ClearError();
    if (!IsProjectOpen()) {
        SetError("No project is currently open");
        return SE_ERR_STATE;
    }
    if (updatedInfo.targetWidth < 320 || updatedInfo.targetWidth > 7680 ||
        updatedInfo.targetHeight < 240 || updatedInfo.targetHeight > 4320) {
        SetError("Invalid target resolution");
        return SE_ERR_INVALID_ARG;
    }
    if (updatedInfo.targetFps != 0 && updatedInfo.targetFps != 30 && updatedInfo.targetFps != 60) {
        SetError("Target FPS must be 0, 30, or 60");
        return SE_ERR_INVALID_ARG;
    }
    if (!std::isfinite(updatedInfo.simGravity) || updatedInfo.simGravity < -100.0f || updatedInfo.simGravity > 100.0f) {
        SetError("Simulation gravity out of range [-100, 100]");
        return SE_ERR_INVALID_ARG;
    }
    if (!std::isfinite(updatedInfo.simTimeScale) || updatedInfo.simTimeScale < 0.05f || updatedInfo.simTimeScale > 4.0f) {
        SetError("Simulation time scale out of range [0.05, 4.0]");
        return SE_ERR_INVALID_ARG;
    }

    m_ActiveProject.targetWidth = updatedInfo.targetWidth;
    m_ActiveProject.targetHeight = updatedInfo.targetHeight;
    m_ActiveProject.targetFps = updatedInfo.targetFps;
    m_ActiveProject.mobilePortrait = (updatedInfo.mobilePortrait != 0);
    m_ActiveProject.showSafeZones = (updatedInfo.showSafeZones != 0);
    m_ActiveProject.showGrid = (updatedInfo.showGrid != 0);
    m_ActiveProject.videoUseOrtho = (updatedInfo.videoUseOrtho != 0);
    m_ActiveProject.videoBitrateKbps = std::clamp(updatedInfo.videoBitrateKbps, 1000, 100000);
    m_ActiveProject.videoDurationSec = std::max(updatedInfo.videoDurationSec, 1);
    m_ActiveProject.simGravity = updatedInfo.simGravity;
    m_ActiveProject.simTimeScale = updatedInfo.simTimeScale;
    m_ActiveProject.showcaseTurntable = (updatedInfo.showcaseTurntable != 0);

    m_Camera.SetVideoUseOrtho(m_ActiveProject.videoUseOrtho);
    m_Camera.SetTurntableEnabled(m_ActiveProject.showcaseTurntable);
    m_Physics.SetGravityY(m_ActiveProject.simGravity);
    m_Physics.SetTimeScale(m_ActiveProject.simTimeScale);
    return SE_OK;
}

SEStatus EngineSession::InitializeGPU(SEGLProcLoader loader, void* userData) {
    ClearError();
    std::string err;
    if (!m_Renderer.InitializeGPU(loader, userData, &err)) {
        SetError(err);
        return SE_ERR_GL_INIT;
    }
    return SE_OK;
}

void EngineSession::ShutdownGPU() {
    m_Renderer.ShutdownGPU();
}

SEStatus EngineSession::ResizeViewport(std::uint32_t width, std::uint32_t height) {
    ClearError();
    m_Camera.SetViewportSize(static_cast<float>(std::max(width, 64u)), static_cast<float>(std::max(height, 64u)));
    if (!m_Renderer.IsInitialized()) return SE_OK;
    std::string err;
    if (!m_Renderer.Resize(width, height, &err)) {
        SetError(err);
        return SE_ERR_GL_INIT;
    }
    return SE_OK;
}

Graphics::SceneRenderConfig EngineSession::BuildRenderConfig() const {
    Graphics::SceneRenderConfig cfg;
    cfg.templateType = m_HasOpenProject ? m_ActiveProject.templateType : SE_TEMPLATE_3D_PC;
    cfg.quality = m_RenderQuality;
    cfg.showGrid = m_HasOpenProject ? m_ActiveProject.showGrid : true;
    cfg.grid2DStep = std::max(m_MoveSnapStep, 0.25f);
    cfg.lightTint = m_LightTint;
    cfg.bloomEnabled = (m_PostParams.bloomEnabled != 0);
    cfg.bloomThreshold = m_PostParams.bloomThreshold;
    cfg.bloomIntensity = m_PostParams.bloomIntensity;
    cfg.ssaoEnabled = (m_PostParams.ssaoEnabled != 0);
    cfg.ssaoStrength = m_PostParams.ssaoStrength;
    cfg.exposure = m_PostParams.exposure;

    if (m_DataModel && m_DataModel->lighting()) {
        cfg.clockTime = m_DataModel->lighting()->clockTime();
        cfg.lightBrightness = m_DataModel->lighting()->brightness();
    }

    switch (cfg.templateType) {
        case SE_TEMPLATE_3D_MOBILE:
            cfg.shadowQuality = 1; // Lightweight PCF 3x3 + 1024 shadow map
            cfg.acesEnabled = false;
            break;
        case SE_TEMPLATE_2D_GAME:
            cfg.shadowQuality = 0; // Crisp 2D shading without 3D shadow map distortion
            cfg.acesEnabled = true;
            break;
        default:
            cfg.shadowQuality = 2; // Full PCF 5x5 + Poisson 16-tap + 2048 shadow map
            cfg.acesEnabled = true;
            break;
    }
    return cfg;
}

SEStatus EngineSession::RenderViewport(std::uint32_t targetFBO, std::uint32_t width, std::uint32_t height, float dtSeconds) {
    if (!m_Renderer.IsInitialized()) {
        SetError("GPU renderer not initialized");
        return SE_ERR_STATE;
    }
    m_Camera.SetViewportSize(static_cast<float>(std::max(width, 64u)), static_cast<float>(std::max(height, 64u)));
    if (m_SimState == SE_SIM_PLAY && m_DataModel) {
        m_Physics.StepSimulation(m_DataModel, dtSeconds);
    }

    auto renderCfg = BuildRenderConfig();
    m_Renderer.Render(m_DataModel, m_Camera, m_SelectedUuid, renderCfg, targetFBO, width, height, dtSeconds, m_SimState);
    return SE_OK;
}

SEStatus EngineSession::CaptureViewportRGBA(std::uint8_t* outPixels, std::size_t bufferBytes, std::uint32_t* outW, std::uint32_t* outH) {
    if (!outW || !outH) return SE_ERR_INVALID_ARG;
    std::vector<std::uint8_t> rgba;
    std::uint32_t w = 0, h = 0;
    if (!m_Renderer.CaptureResolvedRGBA(rgba, w, h)) {
        SetError("Unable to capture viewport framebuffer");
        return SE_ERR_STATE;
    }
    *outW = w;
    *outH = h;
    if (!outPixels) return SE_OK; // allow size query
    if (bufferBytes < rgba.size()) {
        SetError("Output pixel buffer too small");
        return SE_ERR_INVALID_ARG;
    }
    std::memcpy(outPixels, rgba.data(), rgba.size());
    return SE_OK;
}

SEStatus EngineSession::GetRenderStats(SERenderStats* outStats) const {
    if (!outStats) return SE_ERR_INVALID_ARG;
    m_Renderer.FillRenderStats(m_Camera, BuildRenderConfig(), *outStats);
    return SE_OK;
}

void EngineSession::ResetCamera() {
    m_Camera.Reset();
}

void EngineSession::UpdateCamera(const SECameraInput& input) {
    m_Camera.OnUpdate(input, m_IsDraggingGizmo);
}

void EngineSession::SetShowcaseCameraPreset(SEShowcaseCameraPreset preset) {
    m_Camera.SetShowcasePreset(preset);
}

void EngineSession::SetShowcaseLightPreset(SEShowcaseLightPreset preset) {
    if (!m_DataModel || !m_DataModel->lighting()) return;
    switch (preset) {
        case SE_SHOWCASE_LIGHT_NEUTRAL:
            m_DataModel->lighting()->setClockTime(13.5f);
            m_DataModel->lighting()->setBrightness(2.2f);
            m_LightTint = {1.25f, 1.25f, 1.28f};
            break;
        case SE_SHOWCASE_LIGHT_WARM:
            m_DataModel->lighting()->setClockTime(16.4f);
            m_DataModel->lighting()->setBrightness(2.4f);
            m_LightTint = {1.44f, 1.22f, 1.00f};
            break;
        case SE_SHOWCASE_LIGHT_COOL:
            m_DataModel->lighting()->setClockTime(10.4f);
            m_DataModel->lighting()->setBrightness(2.1f);
            m_LightTint = {1.06f, 1.22f, 1.42f};
            break;
        case SE_SHOWCASE_LIGHT_DRAMATIC:
            m_DataModel->lighting()->setClockTime(17.6f);
            m_DataModel->lighting()->setBrightness(2.85f);
            m_LightTint = {1.46f, 1.32f, 1.18f};
            break;
    }
}

void EngineSession::SetGizmoSnap(bool enabled, float moveStep, float rotateDeg) {
    m_SnapEnabled = enabled;
    m_MoveSnapStep = std::clamp(moveStep, 0.05f, 16.0f);
    m_RotateSnapDeg = std::clamp(rotateDeg, 1.0f, 90.0f);
}

std::shared_ptr<Scene::PartInstance> EngineSession::GetSelectedPart() const {
    if (!m_DataModel || m_SelectedUuid == 0) return nullptr;
    return std::dynamic_pointer_cast<Scene::PartInstance>(m_DataModel->findByUuid(m_SelectedUuid));
}

bool EngineSession::IsAxisAllowedForTemplate(int axisIndex) const {
    if (!m_HasOpenProject || m_ActiveProject.templateType != SE_TEMPLATE_2D_GAME) {
        return true;
    }
    if (m_GizmoOp == SE_GIZMO_ROTATE) {
        return axisIndex == 2; // 2D rotation around Z axis only
    }
    return axisIndex == 0 || axisIndex == 1; // 2D move/scale on X/Y only
}

SEStatus EngineSession::GetGizmoRenderState(float vpW, float vpH, SEGizmoRenderState* outState) const {
    if (!outState) return SE_ERR_INVALID_ARG;
    std::memset(outState, 0, sizeof(*outState));
    outState->hoveredAxis = -1;
    outState->activeAxis = -1;
    outState->op = m_GizmoOp;
    outState->is2DConstrained = (m_HasOpenProject && m_ActiveProject.templateType == SE_TEMPLATE_2D_GAME) ? 1 : 0;

    auto part = GetSelectedPart();
    if (!part || part->name() == "Baseplate" || m_GizmoOp == SE_GIZMO_SELECT) {
        outState->visible = 0;
        return SE_OK;
    }

    Core::Vec3 originWorld = part->position();
    if (outState->is2DConstrained) {
        originWorld.z = static_cast<float>(part->layerOrder()) * 0.05f;
    }

    Core::Vec2 originScreen{};
    if (!m_Camera.WorldToScreen(originWorld, vpW, vpH, originScreen)) {
        outState->visible = 0;
        return SE_OK;
    }

    float gizmoAxisLen = m_Camera.IsOrthographic()
        ? std::max(m_Camera.GetOrthoHalfHeight() * 0.24f, 1.1f)
        : std::max((originWorld - m_Camera.GetPosition()).length() * 0.16f, 1.4f);

    const Core::Vec3 worldAxes[3] = {
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}
    };

    outState->visible = 1;
    outState->originScreen = {originScreen.x, originScreen.y};
    outState->hoveredAxis = m_HoveredGizmoAxis;
    outState->activeAxis = m_ActiveGizmoAxis;

    for (int a = 0; a < 3; ++a) {
        if (!IsAxisAllowedForTemplate(a)) {
            outState->axisVisible[a] = 0;
            continue;
        }
        Core::Vec2 endScreen{};
        if (m_ActiveProject.templateType == SE_TEMPLATE_2D_GAME && m_GizmoOp == SE_GIZMO_ROTATE && a == 2) {
            // 2D Z-rotation handle positioned diagonally so it is clearly visible in ortho XY plane
            Core::Vec3 handlePos = originWorld + Core::Vec3{0.707f, 0.707f, 0.0f} * gizmoAxisLen;
            m_Camera.WorldToScreen(handlePos, vpW, vpH, endScreen);
        } else {
            m_Camera.WorldToScreen(originWorld + worldAxes[a] * gizmoAxisLen, vpW, vpH, endScreen);
        }
        outState->axisVisible[a] = 1;
        outState->axisEndScreen[a] = {endScreen.x, endScreen.y};
    }

    return SE_OK;
}

bool EngineSession::OnGizmoPointerMove(float localX, float localY, float vpW, float vpH, bool leftDown) {
    auto part = GetSelectedPart();
    if (!part || part->name() == "Baseplate" || m_GizmoOp == SE_GIZMO_SELECT) {
        m_IsDraggingGizmo = false;
        m_ActiveGizmoAxis = -1;
        m_HoveredGizmoAxis = -1;
        return false;
    }

    SEGizmoRenderState gs{};
    GetGizmoRenderState(vpW, vpH, &gs);
    if (!gs.visible) return false;

    Core::Vec2 mouse{localX, localY};
    Core::Vec2 origin{gs.originScreen.x, gs.originScreen.y};

    if (!m_IsDraggingGizmo) {
        m_HoveredGizmoAxis = -1;
        float bestDist = 12.0f;
        for (int a = 0; a < 3; ++a) {
            if (!gs.axisVisible[a]) continue;
            Core::Vec2 endPt{gs.axisEndScreen[a].x, gs.axisEndScreen[a].y};
            float d = DistancePointToSegment2D(mouse, origin, endPt);
            if (d < bestDist) {
                bestDist = d;
                m_HoveredGizmoAxis = a;
            }
        }
        return m_HoveredGizmoAxis != -1;
    }

    if (!leftDown) {
        m_IsDraggingGizmo = false;
        m_ActiveGizmoAxis = -1;
        return false;
    }

    if (m_ActiveGizmoAxis >= 0 && m_ActiveGizmoAxis < 3 && gs.axisVisible[m_ActiveGizmoAxis]) {
        int a = m_ActiveGizmoAxis;
        const Core::Vec3 worldAxes[3] = {
            {1.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f, 1.0f}
        };

        Core::Vec2 endPt{gs.axisEndScreen[a].x, gs.axisEndScreen[a].y};
        Core::Vec2 axisDir2D = endPt - origin;
        float axisLenPx = std::hypot(axisDir2D.x, axisDir2D.y);
        if (axisLenPx > 1.0f) {
            axisDir2D = axisDir2D * (1.0f / axisLenPx);
            Core::Vec2 mouseDelta = mouse - m_DragStartMouse;
            float projectedPx = mouseDelta.x * axisDir2D.x + mouseDelta.y * axisDir2D.y;

            float gizmoAxisLen = m_Camera.IsOrthographic()
                ? std::max(m_Camera.GetOrthoHalfHeight() * 0.24f, 1.1f)
                : std::max((m_DragStartPos - m_Camera.GetPosition()).length() * 0.16f, 1.4f);

            float deltaWorld = projectedPx * (gizmoAxisLen / axisLenPx);

            if (m_GizmoOp == SE_GIZMO_TRANSLATE) {
                if (m_SnapEnabled) {
                    deltaWorld = std::round(deltaWorld / m_MoveSnapStep) * m_MoveSnapStep;
                }
                Core::Vec3 newPos = m_DragStartPos + worldAxes[a] * deltaWorld;
                if (gs.is2DConstrained) {
                    newPos.z = static_cast<float>(part->layerOrder()) * 0.05f;
                }
                part->setPosition(newPos);
            } else if (m_GizmoOp == SE_GIZMO_SCALE) {
                if (m_SnapEnabled) {
                    deltaWorld = std::round(deltaWorld / m_MoveSnapStep) * m_MoveSnapStep;
                }
                Core::Vec3 newSize = m_DragStartSize + worldAxes[a] * deltaWorld;
                part->setSize(newSize);
            } else if (m_GizmoOp == SE_GIZMO_ROTATE) {
                float deltaDeg = projectedPx * 0.65f;
                if (m_SnapEnabled) {
                    deltaDeg = std::round(deltaDeg / m_RotateSnapDeg) * m_RotateSnapDeg;
                }
                Core::Vec3 newRot = m_DragStartRot + worldAxes[a] * deltaDeg;
                if (gs.is2DConstrained) {
                    newRot.x = 0.0f;
                    newRot.y = 0.0f;
                }
                part->setRotation(newRot);
            }
        }
    }
    return true;
}

bool EngineSession::OnGizmoPointerPress(float localX, float localY, float vpW, float vpH) {
    OnGizmoPointerMove(localX, localY, vpW, vpH, false);
    auto part = GetSelectedPart();
    if (!part || m_HoveredGizmoAxis == -1) return false;

    m_IsDraggingGizmo = true;
    m_ActiveGizmoAxis = m_HoveredGizmoAxis;
    m_DragStartPos = part->position();
    m_DragStartSize = part->size();
    m_DragStartRot = part->rotation();
    m_DragStartMouse = {localX, localY};
    return true;
}

void EngineSession::OnGizmoPointerRelease() {
    m_IsDraggingGizmo = false;
    m_ActiveGizmoAxis = -1;
}

std::uint64_t EngineSession::PickPartAt(float localX, float localY, float vpW, float vpH) {
    if (!m_DataModel || !m_DataModel->workspace()) return 0;

    Core::Vec3 rayOrig{}, rayDir{};
    m_Camera.ScreenToWorldRay(localX, localY, vpW, vpH, rayOrig, rayDir);

    bool is2D = (m_HasOpenProject && m_ActiveProject.templateType == SE_TEMPLATE_2D_GAME);
    std::uint64_t bestUuid = 0;
    float closestT = 1e30f;
    int bestLayer = -10000;

    for (const auto& child : m_DataModel->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(child);
        if (!part || part->name() == "Baseplate") continue;
        Core::Vec3 pos = part->position();
        if (is2D) pos.z = static_cast<float>(part->layerOrder()) * 0.05f;
        Core::Vec3 half = part->size() * 0.5f;
        float t = 0.0f;
        if (IntersectRayAABB(rayOrig, rayDir, pos - half, pos + half, t)) {
            if (is2D) {
                if (part->layerOrder() > bestLayer || (part->layerOrder() == bestLayer && t < closestT)) {
                    bestLayer = part->layerOrder();
                    closestT = t;
                    bestUuid = part->uuid();
                }
            } else if (t < closestT) {
                closestT = t;
                bestUuid = part->uuid();
            }
        }
    }
    if (bestUuid != 0) {
        m_SelectedUuid = bestUuid;
    }
    return bestUuid;
}

SEStatus EngineSession::SetSimulationState(SESimulationState state) {
    if (!m_DataModel) return SE_ERR_STATE;
    if (state == m_SimState) return SE_OK;

    if (state == SE_SIM_PLAY) {
        if (m_SimState == SE_SIM_EDIT) {
            m_Physics.CaptureInitialState(m_DataModel);
            m_FixedTimeAccum = 0.0f;
            m_Scripts.ReloadAll();
            m_Scripts.StartAll();
        }
        m_SimState = SE_SIM_PLAY;
    } else if (state == SE_SIM_PAUSE) {
        if (m_SimState == SE_SIM_PLAY) {
            m_SimState = SE_SIM_PAUSE;
        }
    } else if (state == SE_SIM_EDIT) {
        m_Scripts.StopAll();
        m_Physics.RestoreInitialState(m_DataModel);
        m_SimState = SE_SIM_EDIT;
    }
    return SE_OK;
}

void EngineSession::StepSimulation(float dtSeconds) {
    m_Network.Poll(dtSeconds);
    if (m_SimState == SE_SIM_PLAY && m_DataModel) {
        const float dt = std::clamp(dtSeconds, 0.0f, 0.05f);
        m_Scripts.StepUpdate(dt);
        m_FixedTimeAccum += dt;
        constexpr float kFixedDt = 1.0f / 60.0f;
        int sub = 0;
        while (m_FixedTimeAccum >= kFixedDt && sub < 4) {
            m_Scripts.StepFixedUpdate(kFixedDt);
            m_FixedTimeAccum -= kFixedDt;
            ++sub;
        }
        // Only run authoritative physics on Solo or Server (Clients interpolate from Server!)
        if (m_Network.GetRole() != SE_NET_CLIENT) {
            m_Physics.StepSimulation(m_DataModel, dt);
        }
    }
}

void EngineSession::RebuildNodeCache() const {
    m_NodeCache.clear();
    if (!m_DataModel) return;

    bool showcaseMode = (m_HasOpenProject && m_ActiveProject.templateType == SE_TEMPLATE_SHOWCASE);

    std::function<void(const std::shared_ptr<Scene::Instance>&, std::uint64_t)> visit =
        [&](const std::shared_ptr<Scene::Instance>& node, std::uint64_t parentUuid) {
            if (!node) return;
            if (showcaseMode && (node->className() == "ReplicatedStorage" || node->className() == "Players")) {
                return; // Keep Showcase hierarchy focused without game-only services
            }

            SENodeInfo info{};
            info.uuid = node->uuid();
            info.parentUuid = parentUuid;
            CopyCString(info.name, sizeof(info.name), node->name());
            CopyCString(info.className, sizeof(info.className), node->className());
            info.isPart = (std::dynamic_pointer_cast<Scene::PartInstance>(node) != nullptr) ? 1 : 0;
            info.isLighting = (std::dynamic_pointer_cast<Scene::LightingService>(node) != nullptr) ? 1 : 0;
            info.isProtected = (node->uuid() <= 5 || node->name() == "Baseplate") ? 1 : 0;
            info.isLight = (std::dynamic_pointer_cast<Scene::LightInstance>(node) != nullptr) ? 1 : 0;
            m_NodeCache.push_back(info);

            for (const auto& ch : node->children()) {
                visit(ch, node->uuid());
            }
        };

    for (const auto& top : m_DataModel->children()) {
        visit(top, 0);
    }
}

std::size_t EngineSession::GetNodeCount() const {
    RebuildNodeCache();
    return m_NodeCache.size();
}

SEStatus EngineSession::GetNodeAt(std::size_t index, SENodeInfo* outNode) const {
    if (!outNode) return SE_ERR_INVALID_ARG;
    RebuildNodeCache();
    if (index >= m_NodeCache.size()) return SE_ERR_INVALID_ARG;
    *outNode = m_NodeCache[index];
    return SE_OK;
}

void EngineSession::SetSelectedUuid(std::uint64_t uuid) {
    m_SelectedUuid = uuid;
    m_IsDraggingGizmo = false;
    m_ActiveGizmoAxis = -1;
}

std::uint64_t EngineSession::SpawnPart(const std::string& shapeName) {
    if (!m_DataModel || !m_DataModel->workspace()) return 0;
    std::string validShape = (shapeName == "Sphere" || shapeName == "Cylinder" || shapeName == "Wedge") ? shapeName : "Cube";

    std::uint64_t uuid = m_DataModel->allocateUuid();
    auto part = std::make_shared<Scene::PartInstance>(validShape + "_" + std::to_string(uuid - 999), uuid);
    part->setShape(validShape);

    Core::Vec3 spawnPos{};
    if (m_HasOpenProject && m_ActiveProject.templateType == SE_TEMPLATE_2D_GAME) {
        float staggerX = static_cast<float>((uuid % 5) - 2) * 1.5f;
        spawnPos = {m_Camera.GetPosition().x + staggerX, m_Camera.GetPosition().y + 1.5f, 0.10f};
        spawnPos.x = std::round(spawnPos.x / m_MoveSnapStep) * m_MoveSnapStep;
        spawnPos.y = std::round(spawnPos.y / m_MoveSnapStep) * m_MoveSnapStep;
        part->setSize({1.5f, 1.5f, 1.0f});
        part->setLayerOrder(2);
    } else if (m_HasOpenProject && (m_ActiveProject.templateType == SE_TEMPLATE_SHOWCASE || m_ActiveProject.templateType == SE_TEMPLATE_VIDEO_SIM)) {
        float staggerX = static_cast<float>((uuid % 5) - 2) * 1.8f;
        spawnPos = {staggerX, 6.0f, 1.5f};
        part->setSize({1.6f, 1.6f, 1.6f});
    } else {
        spawnPos = m_Camera.GetPosition() + m_Camera.GetForward() * 7.5f;
        spawnPos.y = std::max(spawnPos.y, 2.5f);
        spawnPos.x = std::round(spawnPos.x * 2.0f) * 0.5f;
        spawnPos.y = std::round(spawnPos.y * 2.0f) * 0.5f;
        spawnPos.z = std::round(spawnPos.z * 2.0f) * 0.5f;
        part->setSize({2.0f, 2.0f, 2.0f});
    }

    part->setPosition(spawnPos);
    if (validShape == "Sphere")        part->setColor({0.79f, 0.29f, 0.29f});
    else if (validShape == "Cylinder") part->setColor({0.31f, 0.64f, 0.41f});
    else if (validShape == "Wedge")    part->setColor({0.80f, 0.68f, 0.26f});
    else                               part->setColor({0.29f, 0.51f, 0.79f});

    part->setParent(m_DataModel->workspace());
    m_SelectedUuid = uuid;
    return uuid;
}

std::uint64_t EngineSession::SpawnLight(SELightType lightType) {
    if (!m_DataModel || !m_DataModel->workspace()) return 0;
    std::uint64_t uuid = m_DataModel->allocateUuid();
    const char* prefix = (lightType == SE_LIGHT_SPOT) ? "SpotLight_" :
                         (lightType == SE_LIGHT_DIRECTIONAL) ? "DirLight_" : "PointLight_";
    auto light = std::make_shared<Scene::LightInstance>(prefix + std::to_string(uuid - 999), uuid, static_cast<int>(lightType));
    Core::Vec3 pos = m_Camera.GetPosition() + m_Camera.GetForward() * 6.0f;
    pos.y = std::max(pos.y, 4.0f);
    light->setPosition(pos);
    light->setDirection({0.0f, -1.0f, 0.0f});
    if (lightType == SE_LIGHT_SPOT) {
        light->setColor({1.0f, 0.92f, 0.78f});
        light->setIntensity(14.0f);
        light->setRange(26.0f);
    } else {
        light->setColor({0.95f, 0.86f, 0.72f});
        light->setIntensity(10.0f);
        light->setRange(22.0f);
    }
    light->setParent(m_DataModel->workspace());
    m_SelectedUuid = uuid;
    return uuid;
}

std::uint64_t EngineSession::DuplicateNode(std::uint64_t uuid) {
    if (!m_DataModel || !m_DataModel->workspace()) return 0;
    auto orig = std::dynamic_pointer_cast<Scene::PartInstance>(m_DataModel->findByUuid(uuid));
    if (!orig || orig->name() == "Baseplate") return 0;

    std::uint64_t newUuid = m_DataModel->allocateUuid();
    auto copy = std::make_shared<Scene::PartInstance>(orig->name() + "_Copy", newUuid);
    copy->setShape(orig->shape());
    Core::Vec3 offset = (m_HasOpenProject && m_ActiveProject.templateType == SE_TEMPLATE_2D_GAME)
        ? Core::Vec3{1.5f, 0.0f, 0.0f}
        : Core::Vec3{1.5f, 0.0f, 1.5f};
    copy->setPosition(orig->position() + offset);
    copy->setRotation(orig->rotation());
    copy->setSize(orig->size());
    copy->setColor(orig->color());
    copy->setAnchored(orig->anchored());
    copy->setRoughness(orig->roughness());
    copy->setMetallic(orig->metallic());
    copy->setAo(orig->ao());
    copy->setEmissiveColor(orig->emissiveColor());
    copy->setEmissiveStrength(orig->emissiveStrength());
    copy->setNormalMapPath(orig->normalMapPath());
    copy->setNormalStrength(orig->normalStrength());
    copy->setLayerOrder(orig->layerOrder());
    copy->setParent(m_DataModel->workspace());
    m_SelectedUuid = newUuid;
    return newUuid;
}

SEStatus EngineSession::DeleteNode(std::uint64_t uuid) {
    ClearError();
    if (!m_DataModel) return SE_ERR_STATE;
    auto node = m_DataModel->findByUuid(uuid);
    if (!node) {
        SetError("Node not found");
        return SE_ERR_NOT_FOUND;
    }
    if (node->uuid() <= 5 || node->name() == "Baseplate") {
        SetError("Core services and Baseplate cannot be deleted");
        return SE_ERR_INVALID_ARG;
    }
    if (!m_DataModel->removeChildByUuid(uuid)) {
        SetError("Failed to remove node");
        return SE_ERR_INTERNAL;
    }
    if (m_SelectedUuid == uuid) {
        m_SelectedUuid = 0;
    }
    return SE_OK;
}

SEStatus EngineSession::RenameNode(std::uint64_t uuid, const std::string& newName) {
    ClearError();
    if (!m_DataModel) return SE_ERR_STATE;
    if (newName.empty()) {
        SetError("Node name cannot be empty");
        return SE_ERR_INVALID_ARG;
    }
    auto node = m_DataModel->findByUuid(uuid);
    if (!node) return SE_ERR_NOT_FOUND;
    if (node->uuid() <= 5 || node->name() == "Baseplate") {
        SetError("Core services and Baseplate cannot be renamed");
        return SE_ERR_INVALID_ARG;
    }
    node->setName(newName);
    return SE_OK;
}

SEStatus EngineSession::GetPartState(std::uint64_t uuid, SEPartState* outState) const {
    if (!outState || !m_DataModel) return SE_ERR_INVALID_ARG;
    auto part = std::dynamic_pointer_cast<Scene::PartInstance>(m_DataModel->findByUuid(uuid));
    if (!part) return SE_ERR_NOT_FOUND;

    std::memset(outState, 0, sizeof(*outState));
    outState->uuid = part->uuid();
    CopyCString(outState->name, sizeof(outState->name), part->name());
    CopyCString(outState->shape, sizeof(outState->shape), part->shape());
    outState->position = {part->position().x, part->position().y, part->position().z};
    outState->rotation = {part->rotation().x, part->rotation().y, part->rotation().z};
    outState->size     = {part->size().x, part->size().y, part->size().z};
    outState->color    = {part->color().x, part->color().y, part->color().z};
    outState->anchored = part->anchored() ? 1 : 0;
    outState->roughness = part->roughness();
    outState->layerOrder = part->layerOrder();
    outState->isBaseplate = (part->name() == "Baseplate") ? 1 : 0;
    outState->metallic = part->metallic();
    outState->ao = part->ao();
    outState->emissiveColor = {part->emissiveColor().x, part->emissiveColor().y, part->emissiveColor().z};
    outState->emissiveStrength = part->emissiveStrength();
    outState->normalStrength = part->normalStrength();
    CopyCString(outState->normalMapPath, sizeof(outState->normalMapPath), part->normalMapPath());
    outState->scriptLanguage = part->scriptLanguage();
    outState->scriptEnabled = part->scriptEnabled() ? 1 : 0;
    CopyCString(outState->scriptPath, sizeof(outState->scriptPath), part->scriptPath());
    outState->netId = part->netId();
    outState->ownerPeerId = part->ownerPeerId();
    outState->replicateTransform = part->replicateTransform() ? 1 : 0;
    outState->replicateProperties = part->replicateProperties() ? 1 : 0;
    return SE_OK;
}

SEStatus EngineSession::SetPartState(const SEPartState& state) {
    ClearError();
    if (!m_DataModel) return SE_ERR_STATE;
    auto part = std::dynamic_pointer_cast<Scene::PartInstance>(m_DataModel->findByUuid(state.uuid));
    if (!part) return SE_ERR_NOT_FOUND;

    bool isBaseplate = (part->name() == "Baseplate");
    if (!isBaseplate && state.name[0] != '\0') {
        part->setName(state.name);
    }
    if (!isBaseplate && state.shape[0] != '\0') {
        std::string sh(state.shape);
        if (sh == "Cube" || sh == "Sphere" || sh == "Cylinder" || sh == "Wedge") {
            part->setShape(sh);
        }
    }

    Core::Vec3 pos{state.position.x, state.position.y, state.position.z};
    Core::Vec3 rot{state.rotation.x, state.rotation.y, state.rotation.z};
    Core::Vec3 size{state.size.x, state.size.y, state.size.z};
    Core::Vec3 col{state.color.x, state.color.y, state.color.z};

    if (m_HasOpenProject && m_ActiveProject.templateType == SE_TEMPLATE_2D_GAME) {
        part->setLayerOrder(state.layerOrder);
        pos.z = static_cast<float>(part->layerOrder()) * 0.05f;
        rot.x = 0.0f;
        rot.y = 0.0f;
    } else {
        part->setLayerOrder(state.layerOrder);
    }

    part->setPosition(pos);
    part->setRotation(rot);
    part->setSize(size);
    part->setColor(col);
    if (!isBaseplate) {
        part->setAnchored(state.anchored != 0);
    }
    part->setRoughness(state.roughness);
    part->setMetallic(state.metallic);
    part->setAo(state.ao);
    part->setEmissiveColor({state.emissiveColor.x, state.emissiveColor.y, state.emissiveColor.z});
    part->setEmissiveStrength(state.emissiveStrength);
    part->setNormalStrength(state.normalStrength);
    part->setNormalMapPath(state.normalMapPath);
    part->setScriptLanguage(state.scriptLanguage);
    part->setScriptEnabled(state.scriptEnabled != 0);
    part->setScriptPath(state.scriptPath);
    if (state.netId != 0) part->setNetId(state.netId);
    part->setOwnerPeerId(state.ownerPeerId);
    part->setReplicateTransform(state.replicateTransform != 0);
    part->setReplicateProperties(state.replicateProperties != 0);
    return SE_OK;
}

SEStatus EngineSession::GetLightState(std::uint64_t uuid, SELightState* outState) const {
    if (!outState || !m_DataModel) return SE_ERR_INVALID_ARG;
    auto light = std::dynamic_pointer_cast<Scene::LightInstance>(m_DataModel->findByUuid(uuid));
    if (!light) return SE_ERR_NOT_FOUND;
    std::memset(outState, 0, sizeof(*outState));
    outState->uuid = light->uuid();
    CopyCString(outState->name, sizeof(outState->name), light->name());
    outState->lightType = static_cast<SELightType>(light->lightType());
    outState->position = {light->position().x, light->position().y, light->position().z};
    outState->direction = {light->direction().x, light->direction().y, light->direction().z};
    outState->color = {light->color().x, light->color().y, light->color().z};
    outState->intensity = light->intensity();
    outState->range = light->range();
    outState->innerConeDeg = light->innerConeDeg();
    outState->outerConeDeg = light->outerConeDeg();
    outState->enabled = light->enabled() ? 1 : 0;
    return SE_OK;
}

SEStatus EngineSession::SetLightState(const SELightState& state) {
    ClearError();
    if (!m_DataModel) return SE_ERR_STATE;
    auto light = std::dynamic_pointer_cast<Scene::LightInstance>(m_DataModel->findByUuid(state.uuid));
    if (!light) return SE_ERR_NOT_FOUND;
    if (state.name[0] != '\0') light->setName(state.name);
    light->setLightType(static_cast<int>(state.lightType));
    light->setPosition({state.position.x, state.position.y, state.position.z});
    light->setDirection({state.direction.x, state.direction.y, state.direction.z});
    light->setColor({state.color.x, state.color.y, state.color.z});
    light->setIntensity(state.intensity);
    light->setRange(state.range);
    light->setInnerConeDeg(state.innerConeDeg);
    light->setOuterConeDeg(state.outerConeDeg);
    light->setEnabled(state.enabled != 0);
    return SE_OK;
}

SEStatus EngineSession::BuildCppProject(const std::string& projectDirUtf8,
                                        const std::string& outputDirOverrideUtf8,
                                        SEBuildLogCallback logCb,
                                        void* userData,
                                        std::string& outExePathUtf8) {
    ClearError();
    std::string dir = projectDirUtf8;
    if (dir.empty() && m_HasOpenProject) {
        SaveProject();
        dir = Project::ProjectManager::PathToUtf8(m_ActiveProject.rootPath);
    }
    std::string err;
    SEStatus st = Project::CppProjectBuilder::BuildStandaloneExecutable(
        dir, outputDirOverrideUtf8, logCb, userData, outExePathUtf8, err);
    if (st != SE_OK) {
        SetError(err);
    }
    return st;
}

SEStatus EngineSession::ReloadAllScripts() {
    ClearError();
    if (!IsProjectOpen()) { SetError("No project open"); return SE_ERR_STATE; }
    return m_Scripts.ReloadAll();
}

SEStatus EngineSession::CreateScriptTemplate(int32_t language, const std::string& name, std::string& outRelPath) {
    ClearError();
    if (!IsProjectOpen()) { SetError("No project open"); return SE_ERR_STATE; }
    std::string err;
    SEStatus st = m_Scripts.CreateScriptTemplate(static_cast<SEScriptLanguage>(language), name, outRelPath, err);
    if (st != SE_OK) SetError(err);
    return st;
}

SEStatus EngineSession::GetScriptRuntimeStatus(SEScriptRuntimeStatus* outStatus) const {
    if (!outStatus) return SE_ERR_INVALID_ARG;
    m_Scripts.FillRuntimeStatus(*outStatus);
    return SE_OK;
}

std::size_t EngineSession::GetScriptLogCount() const {
    return m_Scripts.GetLogCount();
}

SEStatus EngineSession::GetScriptLogEntry(std::size_t index, SEScriptLogEntry* outEntry) const {
    if (!outEntry) return SE_ERR_INVALID_ARG;
    return m_Scripts.GetLogEntry(index, *outEntry) ? SE_OK : SE_ERR_INVALID_ARG;
}

void EngineSession::ClearScriptLogs() {
    m_Scripts.ClearLogs();
}

void EngineSession::SetInputKeyState(int32_t keyCode, bool down) {
    m_Scripts.SetKeyState(keyCode, down);
}

void EngineSession::SetInputMouseDelta(float dx, float dy) {
    m_Scripts.SetMouseDelta(dx, dy);
}

SEStatus EngineSession::NetStartServer(uint16_t port, uint32_t maxClients, uint32_t tickRateHz) {
    ClearError();
    if (!m_DataModel) { SetError("No open scene"); return SE_ERR_STATE; }
    m_Network.BindScene(m_DataModel);
    std::string err;
    SEStatus st = m_Network.StartServer(port, maxClients, tickRateHz, err);
    if (st != SE_OK) SetError(err);
    return st;
}

SEStatus EngineSession::NetConnectClient(const std::string& ipUtf8, uint16_t port) {
    ClearError();
    if (!m_DataModel) { SetError("No open scene"); return SE_ERR_STATE; }
    m_Network.BindScene(m_DataModel);
    std::string err;
    SEStatus st = m_Network.ConnectClient(ipUtf8, port, err);
    if (st != SE_OK) SetError(err);
    return st;
}

void EngineSession::NetStop() { m_Network.Stop(); }
void EngineSession::NetPoll(float dtSeconds) { m_Network.Poll(dtSeconds); }

SEStatus EngineSession::NetSendClientInput(float moveX, float moveY, float moveZ, float yawDeg, uint32_t buttons) {
    return m_Network.SendClientInput(moveX, moveY, moveZ, yawDeg, buttons);
}

SEStatus EngineSession::NetGetStats(SENetStats* outStats) const {
    if (!outStats) return SE_ERR_INVALID_ARG;
    m_Network.FillStats(*outStats);
    return SE_OK;
}

SEStatus EngineSession::NetFireServer(const std::string& eventName, const std::string& payload) {
    return m_Network.FireServer(eventName, payload) ? SE_OK : SE_ERR_STATE;
}

SEStatus EngineSession::NetFireClient(uint32_t peerId, const std::string& eventName, const std::string& payload) {
    return m_Network.FireClient(peerId, eventName, payload) ? SE_OK : SE_ERR_STATE;
}

SEStatus EngineSession::NetFireAllClients(const std::string& eventName, const std::string& payload) {
    return m_Network.FireAllClients(eventName, payload) ? SE_OK : SE_ERR_STATE;
}

void EngineSession::NetSetEventCallbacks(SENetServerEventCb serverCb, SENetClientEventCb clientCb, void* userData) {
    m_UserServerEventCb = serverCb;
    m_UserClientEventCb = clientCb;
    m_UserNetEventData = userData;
}

SEStatus EngineSession::GetLightingState(SELightingState* outState) const {
    if (!outState || !m_DataModel || !m_DataModel->lighting()) return SE_ERR_STATE;
    outState->clockTime = m_DataModel->lighting()->clockTime();
    outState->brightness = m_DataModel->lighting()->brightness();
    outState->sdfGiEnabled = m_DataModel->lighting()->sdfGiEnabled() ? 1 : 0;
    return SE_OK;
}

SEStatus EngineSession::SetLightingState(const SELightingState& state) {
    if (!m_DataModel || !m_DataModel->lighting()) return SE_ERR_STATE;
    m_DataModel->lighting()->setClockTime(state.clockTime);
    m_DataModel->lighting()->setBrightness(state.brightness);
    m_DataModel->lighting()->setSdfGiEnabled(state.sdfGiEnabled != 0);
    return SE_OK;
}

SEStatus EngineSession::ExportVideoMp4(const std::string& outputMp4PathUtf8,
                                       int width, int height, int fps, int durationSeconds, int bitrateKbps) {
    ClearError();
    if (!IsProjectOpen() || !m_Renderer.IsInitialized()) {
        SetError("Open a project with an active viewport before exporting video");
        return SE_ERR_STATE;
    }
    if (outputMp4PathUtf8.empty() || width < 320 || width > 3840 || height < 240 || height > 2160 ||
        fps < 15 || fps > 120 || durationSeconds < 1) {
        SetError("Invalid video export parameters (durationSeconds must be >= 1)");
        return SE_ERR_INVALID_ARG;
    }
    // H.264 requires even dimensions
    width  = (width / 2) * 2;
    height = (height / 2) * 2;

    SEFFmpegStatusInfo ffInfo{};
    std::string probeErr;
    SEStatus probeSt = Project::ProjectManager::ProbeFFmpeg(m_ProjectManager.GetGlobalSettings().ffmpegPathUtf8, ffInfo, probeErr);
    if (probeSt != SE_OK || !ffInfo.available) {
        SetError(probeErr);
        return SE_ERR_EXTERNAL_TOOL;
    }

    const int64_t totalFrames = static_cast<int64_t>(fps) * static_cast<int64_t>(durationSeconds);
    const float frameDt = 1.0f / static_cast<float>(fps);
    const std::string sizeStr = std::to_string(width) + "x" + std::to_string(height);
    const std::string fpsStr  = std::to_string(fps);
    const std::string brStr   = std::to_string(std::clamp(bitrateKbps, 1000, 100000)) + "k";

    std::vector<std::string> args = {
        ffInfo.resolvedPath,
        "-y",
        "-f", "rawvideo",
        "-pixel_format", "rgba",
        "-video_size", sizeStr,
        "-framerate", fpsStr,
        "-i", "-",
        "-c:v", "libx264",
        "-pix_fmt", "yuv420p",
        "-b:v", brStr,
        outputMp4PathUtf8
    };

    // Snapshot physics state, step cleanly during streaming export (O(1) RAM regardless of duration), restore afterwards
    SESimulationState prevSim = m_SimState;
    m_Physics.CaptureInitialState(m_DataModel);
    m_Camera.SetViewportSize(static_cast<float>(width), static_cast<float>(height));
    m_Renderer.Resize(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    auto renderCfg = BuildRenderConfig();

    bool pipeOk = false;
    int exitCode = -1;

#ifdef _WIN32
    std::wstring cmdLine;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0) cmdLine += L" ";
        cmdLine += QuoteWinArgLocal(Utf8ToWideLocal(args[i]));
    }
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE stdinRead = nullptr, stdinWrite = nullptr;
    if (CreatePipe(&stdinRead, &stdinWrite, &sa, 0)) {
        SetHandleInformation(stdinWrite, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdInput = stdinRead;
        si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        si.hStdError  = GetStdHandle(STD_ERROR_HANDLE);
        PROCESS_INFORMATION pi{};
        std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
        mutableCmd.push_back(L'\0');
        if (CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            CloseHandle(stdinRead);
            pipeOk = true;
            std::vector<std::uint8_t> rgba;
            std::uint32_t capW = 0, capH = 0;
            for (int64_t f = 0; f < totalFrames; ++f) {
                m_Physics.StepSimulation(m_DataModel, frameDt);
                m_Renderer.Render(m_DataModel, m_Camera, 0, renderCfg, 0,
                                  static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                                  frameDt, SE_SIM_PLAY);
                if (!m_Renderer.CaptureResolvedRGBA(rgba, capW, capH)) {
                    pipeOk = false;
                    break;
                }
                DWORD written = 0;
                if (!WriteFile(stdinWrite, rgba.data(), static_cast<DWORD>(rgba.size()), &written, nullptr) ||
                    written != rgba.size()) {
                    pipeOk = false;
                    break;
                }
            }
            CloseHandle(stdinWrite);
            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            exitCode = static_cast<int>(code);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        } else {
            CloseHandle(stdinRead);
            CloseHandle(stdinWrite);
        }
    }
#else
    std::string cmd;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0) cmd += " ";
        cmd += "'" + args[i] + "'";
    }
    FILE* pipe = popen(cmd.c_str(), "w");
    if (pipe) {
        pipeOk = true;
        std::vector<std::uint8_t> rgba;
        std::uint32_t capW = 0, capH = 0;
        for (int64_t f = 0; f < totalFrames; ++f) {
            m_Physics.StepSimulation(m_DataModel, frameDt);
            m_Renderer.Render(m_DataModel, m_Camera, 0, renderCfg, 0,
                              static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                              frameDt, SE_SIM_PLAY);
            if (!m_Renderer.CaptureResolvedRGBA(rgba, capW, capH) ||
                std::fwrite(rgba.data(), 1, rgba.size(), pipe) != rgba.size()) {
                pipeOk = false;
                break;
            }
        }
        int st = pclose(pipe);
        exitCode = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    }
#endif

    m_Physics.RestoreInitialState(m_DataModel);
    m_SimState = prevSim;

    if (!pipeOk || exitCode != 0) {
        SetError("FFmpeg encoding failed (exit code " + std::to_string(exitCode) + ")");
        return SE_ERR_EXTERNAL_TOOL;
    }
    return SE_OK;
}

SEStatus EngineSession::AudioMixProject(const std::string& projectDirUtf8, int fps, SEAudioMixReport* outReport) {
    ClearError();
    std::string dir = projectDirUtf8;
    if (dir.empty() && m_HasOpenProject) {
        dir = Project::ProjectManager::PathToUtf8(m_ActiveProject.rootPath);
    }
    if (dir.empty()) {
        SetError("Project directory is required for audio mixing");
        return SE_ERR_INVALID_ARG;
    }
    std::error_code absEc;
    const auto absDir = std::filesystem::weakly_canonical(std::filesystem::absolute(Project::ProjectManager::Utf8ToPath(dir), absEc), absEc);
    dir = Project::ProjectManager::PathToUtf8(absDir);

    Audio::AudioMixReport report{};
    std::string err;
    SEStatus st = Audio::AudioPipeline::BuildFromProjectManifest(
        Project::ProjectManager::Utf8ToPath(dir),
        fps > 0 ? fps : 30,
        report,
        err);
    if (st != SE_OK) {
        SetError(err);
        return st;
    }
    if (outReport) {
        outReport->totalDurationSec = report.totalDurationSec;
        outReport->masterRms = report.masterRms;
        outReport->masterPeak = report.masterPeak;
        outReport->voiceLineCount = report.voiceLineCount;
        outReport->lipSyncFrameCount = report.lipSyncFrameCount;
    }
    return SE_OK;
}

SEStatus EngineSession::WebBuildAudio(const std::string& projectDirUtf8,
                                      int fps,
                                      const std::string& providerOverride,
                                      SEAudioMixReport* outReport) {
    ClearError();
    std::string dir = projectDirUtf8;
    if (dir.empty() && m_HasOpenProject) {
        dir = Project::ProjectManager::PathToUtf8(m_ActiveProject.rootPath);
    }
    if (dir.empty()) {
        SetError("Project directory is required for Web Audio build");
        return SE_ERR_INVALID_ARG;
    }
    std::error_code absEc;
    dir = Project::ProjectManager::PathToUtf8(
        std::filesystem::weakly_canonical(std::filesystem::absolute(Project::ProjectManager::Utf8ToPath(dir), absEc), absEc));

    std::filesystem::path scriptPath;
    if (!Project::ProjectManager::LocateStudioAsset("assets/web_studio/tools/tts_bridge.py", scriptPath)) {
        SetError("Missing Studio tool: assets/web_studio/tools/tts_bridge.py");
        return SE_ERR_NOT_FOUND;
    }

    SEFFmpegStatusInfo ffInfo{};
    std::string ffErr;
    Project::ProjectManager::ProbeFFmpeg(m_ProjectManager.GetGlobalSettings().ffmpegPathUtf8, ffInfo, ffErr);

    const auto& gs = m_ProjectManager.GetGlobalSettings();
    const std::string provider = providerOverride.empty() ? gs.ttsProviderUtf8 : providerOverride;

    std::vector<std::string> args = {
        "python",
        Project::ProjectManager::PathToUtf8(scriptPath),
        "--project", dir,
        "--provider", provider
    };
    if (ffInfo.available && ffInfo.resolvedPath[0] != '\0') {
        args.push_back("--ffmpeg");
        args.push_back(ffInfo.resolvedPath);
    }
    if (!gs.localTtsEndpointUtf8.empty()) {
        args.push_back("--local-endpoint");
        args.push_back(gs.localTtsEndpointUtf8);
    }
    if (!gs.elevenLabsApiKeyUtf8.empty()) {
        args.push_back("--elevenlabs-key");
        args.push_back(gs.elevenLabsApiKeyUtf8);
    }

    int exitCode = -1;
    std::string output;
    SEStatus st = Project::ProjectManager::RunProcessWithArgs(args, dir, exitCode, output);
    if (st != SE_OK) {
        SetError("Voice/SFX synthesis failed (exit " + std::to_string(exitCode) + "): " + output);
        return SE_ERR_EXTERNAL_TOOL;
    }

    // Now run pure C++ 48kHz mixer, hard anti-silence gate & spectral lip-sync analyzer
    return AudioMixProject(dir, fps, outReport);
}

SEStatus EngineSession::WebQaCapture(const std::string& projectDirUtf8,
                                     int frameStep,
                                     bool makeContactSheets,
                                     bool cleanupAfter,
                                     SEWebQAReport* outReport) {
    ClearError();
    if (outReport) std::memset(outReport, 0, sizeof(*outReport));

    std::string dir = projectDirUtf8;
    if (dir.empty() && m_HasOpenProject) {
        dir = Project::ProjectManager::PathToUtf8(m_ActiveProject.rootPath);
    }
    if (dir.empty()) {
        SetError("Project directory is required for QA capture");
        return SE_ERR_INVALID_ARG;
    }
    std::error_code absEc;
    dir = Project::ProjectManager::PathToUtf8(
        std::filesystem::weakly_canonical(std::filesystem::absolute(Project::ProjectManager::Utf8ToPath(dir), absEc), absEc));

    std::filesystem::path scriptPath;
    if (!Project::ProjectManager::LocateStudioAsset("assets/web_studio/tools/web_renderer.py", scriptPath)) {
        SetError("Missing Studio tool: assets/web_studio/tools/web_renderer.py");
        return SE_ERR_NOT_FOUND;
    }
    std::filesystem::path sdkPath;
    if (!Project::ProjectManager::LocateStudioAsset("assets/web_studio/sdk", sdkPath)) {
        SetError("Missing Studio SDK directory: assets/web_studio/sdk");
        return SE_ERR_NOT_FOUND;
    }

    const std::filesystem::path reportFile = Project::ProjectManager::Utf8ToPath(dir) / "_qa_report.json";
    std::vector<std::string> args = {
        "python",
        Project::ProjectManager::PathToUtf8(scriptPath),
        "qa-capture",
        "--project", dir,
        "--sdk-dir", Project::ProjectManager::PathToUtf8(sdkPath),
        "--step", std::to_string(std::max(frameStep, 1)),
        "--report-json", Project::ProjectManager::PathToUtf8(reportFile)
    };
    if (makeContactSheets) args.push_back("--contact-sheet");
    if (cleanupAfter) args.push_back("--cleanup");

    int exitCode = -1;
    std::string output;
    SEStatus st = Project::ProjectManager::RunProcessWithArgs(args, dir, exitCode, output);

    // Parse report even if linter failed so UI/CLI receives exact diagnostics
    std::ifstream ifs(reportFile, std::ios::binary);
    if (ifs.is_open() && outReport) {
        std::ostringstream ss;
        ss << ifs.rdbuf();
        auto doc = nlohmann::json::parse(ss.str(), nullptr, false);
        if (doc.is_object()) {
            outReport->passed = doc.value("passed", false) ? 1 : 0;
            outReport->capturedFrames = doc.value("capturedFrames", 0);
            outReport->contactSheetCount = doc.value("contactSheetCount", 0);
            outReport->jsErrorCount = doc.value("jsErrorCount", 0);
            outReport->nanDetected = doc.value("nanDetected", false) ? 1 : 0;
            outReport->audioValid = doc.value("audioValid", false) ? 1 : 0;
            outReport->subtitleOverlapCount = doc.value("subtitleOverlapCount", 0);
            CopyCString(outReport->outputDir, sizeof(outReport->outputDir), doc.value("outputDir", std::string{}));
            CopyCString(outReport->summary, sizeof(outReport->summary), doc.value("summary", output));
        }
    }
    std::error_code ec;
    std::filesystem::remove(reportFile, ec);

    if (st != SE_OK) {
        SetError("QA capture/linter failed: " + output);
        return SE_ERR_STATE;
    }
    return SE_OK;
}

SEStatus EngineSession::WebExportMp4(const std::string& projectDirUtf8,
                                     const std::string& outputMp4PathUtf8,
                                     int width, int height, int fps, int bitrateKbps, int workers) {
    ClearError();
    std::string dir = projectDirUtf8;
    if (dir.empty() && m_HasOpenProject) {
        dir = Project::ProjectManager::PathToUtf8(m_ActiveProject.rootPath);
    }
    if (dir.empty() || outputMp4PathUtf8.empty()) {
        SetError("Project directory and output MP4 path are required");
        return SE_ERR_INVALID_ARG;
    }
    std::error_code absEc;
    dir = Project::ProjectManager::PathToUtf8(
        std::filesystem::weakly_canonical(std::filesystem::absolute(Project::ProjectManager::Utf8ToPath(dir), absEc), absEc));
    const std::string absOutMp4 = Project::ProjectManager::PathToUtf8(
        std::filesystem::absolute(Project::ProjectManager::Utf8ToPath(outputMp4PathUtf8), absEc));

    SEFFmpegStatusInfo ffInfo{};
    std::string ffErr;
    if (Project::ProjectManager::ProbeFFmpeg(m_ProjectManager.GetGlobalSettings().ffmpegPathUtf8, ffInfo, ffErr) != SE_OK || !ffInfo.available) {
        SetError(ffErr);
        return SE_ERR_EXTERNAL_TOOL;
    }

    std::filesystem::path scriptPath;
    if (!Project::ProjectManager::LocateStudioAsset("assets/web_studio/tools/web_renderer.py", scriptPath)) {
        SetError("Missing Studio tool: assets/web_studio/tools/web_renderer.py");
        return SE_ERR_NOT_FOUND;
    }
    std::filesystem::path sdkPath;
    if (!Project::ProjectManager::LocateStudioAsset("assets/web_studio/sdk", sdkPath)) {
        SetError("Missing Studio SDK directory: assets/web_studio/sdk");
        return SE_ERR_NOT_FOUND;
    }

    std::vector<std::string> args = {
        "python",
        Project::ProjectManager::PathToUtf8(scriptPath),
        "export-mp4",
        "--project", dir,
        "--sdk-dir", Project::ProjectManager::PathToUtf8(sdkPath),
        "--output", absOutMp4,
        "--ffmpeg", ffInfo.resolvedPath,
        "--width", std::to_string(std::clamp(width, 320, 3840)),
        "--height", std::to_string(std::clamp(height, 240, 2160)),
        "--fps", std::to_string(std::clamp(fps, 15, 120)),
        "--bitrate", std::to_string(std::clamp(bitrateKbps, 1000, 100000)),
        "--workers", std::to_string(std::clamp(workers, 0, 16))
    };

    int exitCode = -1;
    std::string output;
    SEStatus st = Project::ProjectManager::RunProcessWithArgs(args, dir, exitCode, output);
    if (st != SE_OK) {
        SetError("Web MP4 export failed (exit " + std::to_string(exitCode) + "): " + output);
        return SE_ERR_EXTERNAL_TOOL;
    }
    return SE_OK;
}

} // namespace SpaceEngine::CoreAPI

// ======================= Pure C ABI Implementation =======================

using SpaceEngine::CoreAPI::EngineSession;

namespace {
EngineSession* AsSession(SEEngineHandle* h) {
    return (h && h->session) ? h->session.get() : nullptr;
}
const EngineSession* AsSession(const SEEngineHandle* h) {
    return (h && h->session) ? h->session.get() : nullptr;
}
} // namespace

extern "C" {

SPACE_ENGINE_API SEEngineHandle* se_engine_create(const char* configDirOverrideUtf8) {
    try {
        auto* handle = new SEEngineHandle();
        handle->session = std::make_unique<EngineSession>(configDirOverrideUtf8 ? std::string(configDirOverrideUtf8) : std::string{});
        return handle;
    } catch (...) {
        return nullptr;
    }
}

SPACE_ENGINE_API void se_engine_destroy(SEEngineHandle* engine) {
    delete engine;
}

SPACE_ENGINE_API const char* se_get_last_error(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->GetLastError() : "Null engine handle";
}

SPACE_ENGINE_API SEStatus se_locate_studio_asset(const char* relativePathUtf8, char* outBuf, size_t bufSize) {
    if (!relativePathUtf8 || !outBuf || bufSize == 0) return SE_ERR_INVALID_ARG;
    std::filesystem::path resolved;
    if (!SpaceEngine::Project::ProjectManager::LocateStudioAsset(relativePathUtf8, resolved)) {
        return SE_ERR_NOT_FOUND;
    }
    std::string utf8 = SpaceEngine::Project::ProjectManager::PathToUtf8(resolved);
    std::size_t n = std::min(utf8.size(), bufSize - 1);
    std::memcpy(outBuf, utf8.data(), n);
    outBuf[n] = '\0';
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_get_default_projects_dir(const SEEngineHandle* engine, char* outBuf, size_t bufSize) {
    const auto* s = AsSession(engine);
    if (!s || !outBuf || bufSize == 0) return SE_ERR_INVALID_ARG;
    const auto& dir = s->Projects().GetGlobalSettings().defaultProjectsDirUtf8;
    std::size_t n = std::min(dir.size(), bufSize - 1);
    std::memcpy(outBuf, dir.data(), n);
    outBuf[n] = '\0';
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_set_default_projects_dir(SEEngineHandle* engine, const char* dirUtf8) {
    auto* s = AsSession(engine);
    if (!s || !dirUtf8) return SE_ERR_INVALID_ARG;
    std::string err;
    if (!s->Projects().SetDefaultProjectsDir(dirUtf8, err)) {
        s->SetError(err);
        return SE_ERR_IO;
    }
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_get_ffmpeg_path(const SEEngineHandle* engine, char* outBuf, size_t bufSize) {
    const auto* s = AsSession(engine);
    if (!s || !outBuf || bufSize == 0) return SE_ERR_INVALID_ARG;
    const auto& p = s->Projects().GetGlobalSettings().ffmpegPathUtf8;
    std::size_t n = std::min(p.size(), bufSize - 1);
    std::memcpy(outBuf, p.data(), n);
    outBuf[n] = '\0';
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_set_ffmpeg_path(SEEngineHandle* engine, const char* pathUtf8) {
    auto* s = AsSession(engine);
    if (!s || !pathUtf8) return SE_ERR_INVALID_ARG;
    std::string err;
    if (!s->Projects().SetFFmpegPath(pathUtf8, err)) {
        s->SetError(err);
        return SE_ERR_IO;
    }
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_get_tts_provider(const SEEngineHandle* engine, char* outBuf, size_t bufSize) {
    const auto* s = AsSession(engine);
    if (!s || !outBuf || bufSize == 0) return SE_ERR_INVALID_ARG;
    const auto& p = s->Projects().GetGlobalSettings().ttsProviderUtf8;
    std::size_t n = std::min(p.size(), bufSize - 1);
    std::memcpy(outBuf, p.data(), n);
    outBuf[n] = '\0';
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_set_tts_provider(SEEngineHandle* engine, const char* providerUtf8) {
    auto* s = AsSession(engine);
    if (!s || !providerUtf8) return SE_ERR_INVALID_ARG;
    std::string err;
    if (!s->Projects().SetTtsProvider(providerUtf8, err)) {
        s->SetError(err);
        return SE_ERR_INVALID_ARG;
    }
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_get_local_tts_endpoint(const SEEngineHandle* engine, char* outBuf, size_t bufSize) {
    const auto* s = AsSession(engine);
    if (!s || !outBuf || bufSize == 0) return SE_ERR_INVALID_ARG;
    const auto& p = s->Projects().GetGlobalSettings().localTtsEndpointUtf8;
    std::size_t n = std::min(p.size(), bufSize - 1);
    std::memcpy(outBuf, p.data(), n);
    outBuf[n] = '\0';
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_set_local_tts_endpoint(SEEngineHandle* engine, const char* endpointUtf8) {
    auto* s = AsSession(engine);
    if (!s || !endpointUtf8) return SE_ERR_INVALID_ARG;
    std::string err;
    if (!s->Projects().SetLocalTtsEndpoint(endpointUtf8, err)) {
        s->SetError(err);
        return SE_ERR_IO;
    }
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_get_elevenlabs_api_key(const SEEngineHandle* engine, char* outBuf, size_t bufSize) {
    const auto* s = AsSession(engine);
    if (!s || !outBuf || bufSize == 0) return SE_ERR_INVALID_ARG;
    const auto& p = s->Projects().GetGlobalSettings().elevenLabsApiKeyUtf8;
    std::size_t n = std::min(p.size(), bufSize - 1);
    std::memcpy(outBuf, p.data(), n);
    outBuf[n] = '\0';
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_set_elevenlabs_api_key(SEEngineHandle* engine, const char* keyUtf8) {
    auto* s = AsSession(engine);
    if (!s || !keyUtf8) return SE_ERR_INVALID_ARG;
    std::string err;
    if (!s->Projects().SetElevenLabsApiKey(keyUtf8, err)) {
        s->SetError(err);
        return SE_ERR_IO;
    }
    return SE_OK;
}

SPACE_ENGINE_API int32_t se_get_default_target_fps(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->Projects().GetGlobalSettings().defaultTargetFps : 60;
}

SPACE_ENGINE_API SEStatus se_set_default_target_fps(SEEngineHandle* engine, int32_t fps) {
    auto* s = AsSession(engine);
    if (!s) return SE_ERR_INVALID_ARG;
    std::string err;
    if (!s->Projects().SetDefaultTargetFps(fps, err)) {
        s->SetError(err);
        return SE_ERR_INVALID_ARG;
    }
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_probe_ffmpeg(const SEEngineHandle* engine, const char* pathOverrideUtf8, SEFFmpegStatusInfo* outInfo) {
    const auto* s = AsSession(engine);
    if (!outInfo) return SE_ERR_INVALID_ARG;
    std::string pathToTest = (pathOverrideUtf8 && pathOverrideUtf8[0] != '\0')
        ? std::string(pathOverrideUtf8)
        : (s ? s->Projects().GetGlobalSettings().ffmpegPathUtf8 : std::string{});
    std::string err;
    return SpaceEngine::Project::ProjectManager::ProbeFFmpeg(pathToTest, *outInfo, err);
}

SPACE_ENGINE_API size_t se_recent_project_count(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->Projects().GetGlobalSettings().recentProjects.size() : 0;
}

SPACE_ENGINE_API SEStatus se_recent_project_get(const SEEngineHandle* engine, size_t index, SEProjectInfo* outInfo) {
    const auto* s = AsSession(engine);
    if (!s || !outInfo) return SE_ERR_INVALID_ARG;
    const auto& list = s->Projects().GetGlobalSettings().recentProjects;
    if (index >= list.size()) return SE_ERR_INVALID_ARG;
    SpaceEngine::Project::ProjectManager::FillRecentInfo(list[index], *outInfo);
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_recent_project_remove(SEEngineHandle* engine, const char* rootPathUtf8, int32_t deleteFromDisk) {
    auto* s = AsSession(engine);
    if (!s || !rootPathUtf8) return SE_ERR_INVALID_ARG;
    std::string err;
    if (!s->Projects().RemoveRecentProject(rootPathUtf8, deleteFromDisk != 0, err)) {
        s->SetError(err);
        return SE_ERR_IO;
    }
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_validate_project_create(const SEEngineHandle* engine, const SEProjectCreateParams* params) {
    const auto* s = AsSession(engine);
    if (!s || !params) return SE_ERR_INVALID_ARG;
    std::string err;
    SEStatus st = s->Projects().ValidateCreateParams(*params, err);
    if (st != SE_OK) {
        const_cast<EngineSession*>(s)->SetError(err);
    }
    return st;
}

SPACE_ENGINE_API SEStatus se_project_create(SEEngineHandle* engine, const SEProjectCreateParams* params, SEProjectInfo* outInfo) {
    auto* s = AsSession(engine);
    if (!s || !params) return SE_ERR_INVALID_ARG;
    return s->CreateProject(*params, outInfo);
}

SPACE_ENGINE_API SEStatus se_project_open(SEEngineHandle* engine, const char* pathUtf8, SEProjectInfo* outInfo) {
    auto* s = AsSession(engine);
    if (!s || !pathUtf8) return SE_ERR_INVALID_ARG;
    return s->OpenProject(pathUtf8, outInfo);
}

SPACE_ENGINE_API SEStatus se_project_save(SEEngineHandle* engine) {
    auto* s = AsSession(engine);
    return s ? s->SaveProject() : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_project_close(SEEngineHandle* engine) {
    auto* s = AsSession(engine);
    return s ? s->CloseProject() : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API int32_t se_project_is_open(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return (s && s->IsProjectOpen()) ? 1 : 0;
}

SPACE_ENGINE_API SEStatus se_project_get_info(const SEEngineHandle* engine, SEProjectInfo* outInfo) {
    const auto* s = AsSession(engine);
    return s ? s->GetProjectInfo(outInfo) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_project_update_settings(SEEngineHandle* engine, const SEProjectInfo* updatedInfo) {
    auto* s = AsSession(engine);
    if (!s || !updatedInfo) return SE_ERR_INVALID_ARG;
    return s->UpdateProjectSettings(*updatedInfo);
}

SPACE_ENGINE_API SEStatus se_gpu_initialize(SEEngineHandle* engine, SEGLProcLoader loader, void* userData) {
    auto* s = AsSession(engine);
    return s ? s->InitializeGPU(loader, userData) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API void se_gpu_shutdown(SEEngineHandle* engine) {
    if (auto* s = AsSession(engine)) s->ShutdownGPU();
}

SPACE_ENGINE_API SEStatus se_viewport_resize(SEEngineHandle* engine, uint32_t width, uint32_t height) {
    auto* s = AsSession(engine);
    return s ? s->ResizeViewport(width, height) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_viewport_render(SEEngineHandle* engine, uint32_t targetFramebufferId, uint32_t viewportWidth, uint32_t viewportHeight, float dtSeconds) {
    auto* s = AsSession(engine);
    return s ? s->RenderViewport(targetFramebufferId, viewportWidth, viewportHeight, dtSeconds) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_viewport_capture_rgba(SEEngineHandle* engine, uint8_t* outPixels, size_t bufferBytes, uint32_t* outWidth, uint32_t* outHeight) {
    auto* s = AsSession(engine);
    return s ? s->CaptureViewportRGBA(outPixels, bufferBytes, outWidth, outHeight) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_get_render_stats(const SEEngineHandle* engine, SERenderStats* outStats) {
    const auto* s = AsSession(engine);
    return s ? s->GetRenderStats(outStats) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API int32_t se_imgui_debug_is_compiled(void) {
    return SpaceEngine::Graphics::SceneRenderer::IsImGuiDebugCompiled() ? 1 : 0;
}

SPACE_ENGINE_API void se_imgui_debug_set_visible(SEEngineHandle* engine, int32_t visible) {
    if (auto* s = AsSession(engine)) s->SetImGuiDebugVisible(visible != 0);
}

SPACE_ENGINE_API int32_t se_imgui_debug_is_visible(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return (s && s->IsImGuiDebugVisible()) ? 1 : 0;
}

SPACE_ENGINE_API void se_camera_reset(SEEngineHandle* engine) {
    if (auto* s = AsSession(engine)) s->ResetCamera();
}

SPACE_ENGINE_API void se_camera_update(SEEngineHandle* engine, const SECameraInput* input) {
    if (auto* s = AsSession(engine); s && input) s->UpdateCamera(*input);
}

SPACE_ENGINE_API void se_camera_set_showcase_preset(SEEngineHandle* engine, SEShowcaseCameraPreset preset) {
    if (auto* s = AsSession(engine)) s->SetShowcaseCameraPreset(preset);
}

SPACE_ENGINE_API void se_lighting_set_showcase_preset(SEEngineHandle* engine, SEShowcaseLightPreset preset) {
    if (auto* s = AsSession(engine)) s->SetShowcaseLightPreset(preset);
}

SPACE_ENGINE_API void se_gizmo_set_op(SEEngineHandle* engine, SEGizmoOp op) {
    if (auto* s = AsSession(engine)) s->SetGizmoOp(op);
}

SPACE_ENGINE_API SEGizmoOp se_gizmo_get_op(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->GetGizmoOp() : SE_GIZMO_SELECT;
}

SPACE_ENGINE_API void se_gizmo_set_snap(SEEngineHandle* engine, int32_t enabled, float moveStep, float rotateDeg) {
    if (auto* s = AsSession(engine)) s->SetGizmoSnap(enabled != 0, moveStep, rotateDeg);
}

SPACE_ENGINE_API int32_t se_gizmo_is_snap_enabled(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return (s && s->IsSnapEnabled()) ? 1 : 0;
}

SPACE_ENGINE_API float se_gizmo_get_move_snap(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->GetMoveSnap() : 0.5f;
}

SPACE_ENGINE_API float se_gizmo_get_rotate_snap(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->GetRotateSnap() : 15.0f;
}

SPACE_ENGINE_API int32_t se_gizmo_on_pointer_move(SEEngineHandle* engine, float localX, float localY, float vpW, float vpH, int32_t leftButtonDown) {
    auto* s = AsSession(engine);
    return (s && s->OnGizmoPointerMove(localX, localY, vpW, vpH, leftButtonDown != 0)) ? 1 : 0;
}

SPACE_ENGINE_API int32_t se_gizmo_on_pointer_press(SEEngineHandle* engine, float localX, float localY, float vpW, float vpH) {
    auto* s = AsSession(engine);
    return (s && s->OnGizmoPointerPress(localX, localY, vpW, vpH)) ? 1 : 0;
}

SPACE_ENGINE_API void se_gizmo_on_pointer_release(SEEngineHandle* engine) {
    if (auto* s = AsSession(engine)) s->OnGizmoPointerRelease();
}

SPACE_ENGINE_API SEStatus se_gizmo_get_render_state(const SEEngineHandle* engine, float vpW, float vpH, SEGizmoRenderState* outState) {
    const auto* s = AsSession(engine);
    return s ? s->GetGizmoRenderState(vpW, vpH, outState) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API uint64_t se_viewport_pick(SEEngineHandle* engine, float localX, float localY, float vpW, float vpH) {
    auto* s = AsSession(engine);
    return s ? s->PickPartAt(localX, localY, vpW, vpH) : 0;
}

SPACE_ENGINE_API SEStatus se_sim_set_state(SEEngineHandle* engine, SESimulationState state) {
    auto* s = AsSession(engine);
    return s ? s->SetSimulationState(state) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SESimulationState se_sim_get_state(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->GetSimulationState() : SE_SIM_EDIT;
}

SPACE_ENGINE_API void se_sim_step(SEEngineHandle* engine, float dtSeconds) {
    if (auto* s = AsSession(engine)) s->StepSimulation(dtSeconds);
}

SPACE_ENGINE_API size_t se_scene_node_count(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->GetNodeCount() : 0;
}

SPACE_ENGINE_API SEStatus se_scene_node_get(const SEEngineHandle* engine, size_t index, SENodeInfo* outNode) {
    const auto* s = AsSession(engine);
    return s ? s->GetNodeAt(index, outNode) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API uint64_t se_scene_get_selected(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->GetSelectedUuid() : 0;
}

SPACE_ENGINE_API void se_scene_set_selected(SEEngineHandle* engine, uint64_t uuid) {
    if (auto* s = AsSession(engine)) s->SetSelectedUuid(uuid);
}

SPACE_ENGINE_API uint64_t se_scene_spawn_part(SEEngineHandle* engine, const char* shapeUtf8) {
    auto* s = AsSession(engine);
    return s ? s->SpawnPart(shapeUtf8 ? shapeUtf8 : "Cube") : 0;
}

SPACE_ENGINE_API uint64_t se_scene_duplicate_node(SEEngineHandle* engine, uint64_t uuid) {
    auto* s = AsSession(engine);
    return s ? s->DuplicateNode(uuid) : 0;
}

SPACE_ENGINE_API SEStatus se_scene_delete_node(SEEngineHandle* engine, uint64_t uuid) {
    auto* s = AsSession(engine);
    return s ? s->DeleteNode(uuid) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_scene_rename_node(SEEngineHandle* engine, uint64_t uuid, const char* newNameUtf8) {
    auto* s = AsSession(engine);
    if (!s || !newNameUtf8) return SE_ERR_INVALID_ARG;
    return s->RenameNode(uuid, newNameUtf8);
}

SPACE_ENGINE_API SEStatus se_part_get_state(const SEEngineHandle* engine, uint64_t uuid, SEPartState* outState) {
    const auto* s = AsSession(engine);
    return s ? s->GetPartState(uuid, outState) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_part_set_state(SEEngineHandle* engine, const SEPartState* state) {
    auto* s = AsSession(engine);
    if (!s || !state) return SE_ERR_INVALID_ARG;
    return s->SetPartState(*state);
}

SPACE_ENGINE_API SEStatus se_lighting_get_state(const SEEngineHandle* engine, SELightingState* outState) {
    const auto* s = AsSession(engine);
    return s ? s->GetLightingState(outState) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_lighting_set_state(SEEngineHandle* engine, const SELightingState* state) {
    auto* s = AsSession(engine);
    if (!s || !state) return SE_ERR_INVALID_ARG;
    return s->SetLightingState(*state);
}

SPACE_ENGINE_API SEStatus se_git_query_status(SEEngineHandle* engine, const char* directoryUtf8, SEGitStatusInfo* outInfo) {
    auto* s = AsSession(engine);
    if (!outInfo) return SE_ERR_INVALID_ARG;
    std::string err;
    SEStatus st = SpaceEngine::Project::ProjectManager::QueryGitStatus(directoryUtf8 ? directoryUtf8 : "", *outInfo, err);
    if (st != SE_OK && s) s->SetError(err);
    return st;
}

SPACE_ENGINE_API SEStatus se_git_init_repo(SEEngineHandle* engine, const char* directoryUtf8) {
    auto* s = AsSession(engine);
    if (!directoryUtf8) return SE_ERR_INVALID_ARG;
    std::string err;
    SEStatus st = SpaceEngine::Project::ProjectManager::GitInitRepo(directoryUtf8, err);
    if (st != SE_OK && s) s->SetError(err);
    return st;
}

SPACE_ENGINE_API SEStatus se_git_commit_all(SEEngineHandle* engine, const char* directoryUtf8, const char* messageUtf8, char* outCommitHash, size_t hashBufSize) {
    auto* s = AsSession(engine);
    if (!directoryUtf8 || !messageUtf8) return SE_ERR_INVALID_ARG;
    std::string hash, err;
    SEStatus st = SpaceEngine::Project::ProjectManager::GitCommitAll(directoryUtf8, messageUtf8, hash, err);
    if (st != SE_OK) {
        if (s) s->SetError(err);
        return st;
    }
    if (outCommitHash && hashBufSize > 0) {
        std::size_t n = std::min(hash.size(), hashBufSize - 1);
        std::memcpy(outCommitHash, hash.data(), n);
        outCommitHash[n] = '\0';
    }
    return SE_OK;
}

SPACE_ENGINE_API SEStatus se_video_export_mp4(SEEngineHandle* engine, const char* outputMp4PathUtf8, int32_t width, int32_t height, int32_t fps, int32_t durationSeconds, int32_t bitrateKbps) {
    auto* s = AsSession(engine);
    if (!s || !outputMp4PathUtf8) return SE_ERR_INVALID_ARG;
    return s->ExportVideoMp4(outputMp4PathUtf8, width, height, fps, durationSeconds, bitrateKbps);
}

SPACE_ENGINE_API SEStatus se_audio_mix_project(SEEngineHandle* engine, const char* projectDirUtf8, int32_t fps, SEAudioMixReport* outReport) {
    auto* s = AsSession(engine);
    if (!s) return SE_ERR_INVALID_ARG;
    return s->AudioMixProject(projectDirUtf8 ? projectDirUtf8 : "", fps, outReport);
}

SPACE_ENGINE_API SEStatus se_web_build_audio(SEEngineHandle* engine, const char* projectDirUtf8, int32_t fps, const char* providerOverrideUtf8, SEAudioMixReport* outReport) {
    auto* s = AsSession(engine);
    if (!s) return SE_ERR_INVALID_ARG;
    return s->WebBuildAudio(projectDirUtf8 ? projectDirUtf8 : "", fps, providerOverrideUtf8 ? providerOverrideUtf8 : "", outReport);
}

SPACE_ENGINE_API SEStatus se_web_qa_capture(SEEngineHandle* engine, const char* projectDirUtf8, int32_t frameStep, int32_t makeContactSheets, int32_t cleanupAfter, SEWebQAReport* outReport) {
    auto* s = AsSession(engine);
    if (!s) return SE_ERR_INVALID_ARG;
    return s->WebQaCapture(projectDirUtf8 ? projectDirUtf8 : "", frameStep, makeContactSheets != 0, cleanupAfter != 0, outReport);
}

SPACE_ENGINE_API SEStatus se_web_export_mp4(SEEngineHandle* engine, const char* projectDirUtf8, const char* outputMp4PathUtf8, int32_t width, int32_t height, int32_t fps, int32_t bitrateKbps) {
    auto* s = AsSession(engine);
    if (!s || !outputMp4PathUtf8) return SE_ERR_INVALID_ARG;
    return s->WebExportMp4(projectDirUtf8 ? projectDirUtf8 : "", outputMp4PathUtf8, width, height, fps, bitrateKbps, 0);
}

SPACE_ENGINE_API SEStatus se_web_export_mp4_ex(SEEngineHandle* engine, const char* projectDirUtf8, const char* outputMp4PathUtf8, int32_t width, int32_t height, int32_t fps, int32_t bitrateKbps, int32_t workers) {
    auto* s = AsSession(engine);
    if (!s || !outputMp4PathUtf8) return SE_ERR_INVALID_ARG;
    return s->WebExportMp4(projectDirUtf8 ? projectDirUtf8 : "", outputMp4PathUtf8, width, height, fps, bitrateKbps, workers);
}

SPACE_ENGINE_API void se_renderer_set_quality(SEEngineHandle* engine, SERenderQuality quality) {
    if (auto* s = AsSession(engine)) s->SetRenderQuality(quality);
}

SPACE_ENGINE_API SERenderQuality se_renderer_get_quality(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->GetRenderQuality() : SE_QUALITY_HIGH;
}

SPACE_ENGINE_API void se_renderer_set_post_params(SEEngineHandle* engine, const SEPostProcessParams* params) {
    if (auto* s = AsSession(engine); s && params) s->SetPostProcessParams(*params);
}

SPACE_ENGINE_API SEStatus se_renderer_get_post_params(const SEEngineHandle* engine, SEPostProcessParams* outParams) {
    const auto* s = AsSession(engine);
    if (!s || !outParams) return SE_ERR_INVALID_ARG;
    *outParams = s->GetPostProcessParams();
    return SE_OK;
}

SPACE_ENGINE_API uint64_t se_scene_spawn_light(SEEngineHandle* engine, SELightType lightType) {
    auto* s = AsSession(engine);
    return s ? s->SpawnLight(lightType) : 0;
}

SPACE_ENGINE_API SEStatus se_light_get_state(const SEEngineHandle* engine, uint64_t uuid, SELightState* outState) {
    const auto* s = AsSession(engine);
    return s ? s->GetLightState(uuid, outState) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_light_set_state(SEEngineHandle* engine, const SELightState* state) {
    auto* s = AsSession(engine);
    if (!s || !state) return SE_ERR_INVALID_ARG;
    return s->SetLightState(*state);
}

SPACE_ENGINE_API SEStatus se_project_build_cpp(SEEngineHandle* engine, const char* projectDirUtf8, const char* outputDirOverrideUtf8, SEBuildLogCallback logCb, void* userData, char* outExePathBuf, size_t outExePathBufSize) {
    auto* s = AsSession(engine);
    if (!s) return SE_ERR_INVALID_ARG;
    std::string exePath;
    SEStatus st = s->BuildCppProject(projectDirUtf8 ? projectDirUtf8 : "",
                                     outputDirOverrideUtf8 ? outputDirOverrideUtf8 : "",
                                     logCb, userData, exePath);
    if (st == SE_OK && outExePathBuf && outExePathBufSize > 0) {
        std::size_t n = std::min(exePath.size(), outExePathBufSize - 1);
        std::memcpy(outExePathBuf, exePath.data(), n);
        outExePathBuf[n] = '\0';
    }
    return st;
}

SPACE_ENGINE_API SEStatus se_script_reload_all(SEEngineHandle* engine) {
    auto* s = AsSession(engine);
    return s ? s->ReloadAllScripts() : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_script_create_template(SEEngineHandle* engine, int32_t language, const char* scriptNameUtf8, char* outRelPathBuf, size_t outBufSize) {
    auto* s = AsSession(engine);
    if (!s || !scriptNameUtf8) return SE_ERR_INVALID_ARG;
    std::string rel;
    SEStatus st = s->CreateScriptTemplate(language, scriptNameUtf8, rel);
    if (st == SE_OK && outRelPathBuf && outBufSize > 0) {
        std::size_t n = std::min(rel.size(), outBufSize - 1);
        std::memcpy(outRelPathBuf, rel.data(), n);
        outRelPathBuf[n] = '\0';
    }
    return st;
}

SPACE_ENGINE_API SEStatus se_script_get_runtime_status(const SEEngineHandle* engine, SEScriptRuntimeStatus* outStatus) {
    const auto* s = AsSession(engine);
    return s ? s->GetScriptRuntimeStatus(outStatus) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API size_t se_script_get_log_count(const SEEngineHandle* engine) {
    const auto* s = AsSession(engine);
    return s ? s->GetScriptLogCount() : 0;
}

SPACE_ENGINE_API SEStatus se_script_get_log_entry(const SEEngineHandle* engine, size_t index, SEScriptLogEntry* outEntry) {
    const auto* s = AsSession(engine);
    return s ? s->GetScriptLogEntry(index, outEntry) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API void se_script_clear_logs(SEEngineHandle* engine) {
    if (auto* s = AsSession(engine)) s->ClearScriptLogs();
}

SPACE_ENGINE_API void se_input_set_key_state(SEEngineHandle* engine, int32_t keyCode, int32_t down) {
    if (auto* s = AsSession(engine)) s->SetInputKeyState(keyCode, down != 0);
}

SPACE_ENGINE_API void se_input_set_mouse_delta(SEEngineHandle* engine, float dx, float dy) {
    if (auto* s = AsSession(engine)) s->SetInputMouseDelta(dx, dy);
}

SPACE_ENGINE_API SEStatus se_net_start_server(SEEngineHandle* engine, uint16_t port, uint32_t maxClients, uint32_t tickRateHz) {
    auto* s = AsSession(engine);
    return s ? s->NetStartServer(port, maxClients, tickRateHz) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_net_connect_client(SEEngineHandle* engine, const char* ipUtf8, uint16_t port) {
    auto* s = AsSession(engine);
    return (s && ipUtf8) ? s->NetConnectClient(ipUtf8, port) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API void se_net_stop(SEEngineHandle* engine) {
    if (auto* s = AsSession(engine)) s->NetStop();
}

SPACE_ENGINE_API void se_net_poll(SEEngineHandle* engine, float dtSeconds) {
    if (auto* s = AsSession(engine)) s->NetPoll(dtSeconds);
}

SPACE_ENGINE_API SEStatus se_net_send_client_input(SEEngineHandle* engine, float moveX, float moveY, float moveZ, float yawDeg, uint32_t buttons) {
    auto* s = AsSession(engine);
    return s ? s->NetSendClientInput(moveX, moveY, moveZ, yawDeg, buttons) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_net_get_stats(const SEEngineHandle* engine, SENetStats* outStats) {
    const auto* s = AsSession(engine);
    return s ? s->NetGetStats(outStats) : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_net_fire_server(SEEngineHandle* engine, const char* eventNameUtf8, const char* payloadUtf8) {
    auto* s = AsSession(engine);
    return (s && eventNameUtf8) ? s->NetFireServer(eventNameUtf8, payloadUtf8 ? payloadUtf8 : "") : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_net_fire_client(SEEngineHandle* engine, uint32_t peerId, const char* eventNameUtf8, const char* payloadUtf8) {
    auto* s = AsSession(engine);
    return (s && eventNameUtf8) ? s->NetFireClient(peerId, eventNameUtf8, payloadUtf8 ? payloadUtf8 : "") : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API SEStatus se_net_fire_all_clients(SEEngineHandle* engine, const char* eventNameUtf8, const char* payloadUtf8) {
    auto* s = AsSession(engine);
    return (s && eventNameUtf8) ? s->NetFireAllClients(eventNameUtf8, payloadUtf8 ? payloadUtf8 : "") : SE_ERR_INVALID_ARG;
}

SPACE_ENGINE_API void se_net_set_event_callbacks(SEEngineHandle* engine, SENetServerEventCb serverCb, SENetClientEventCb clientCb, void* userData) {
    if (auto* s = AsSession(engine)) s->NetSetEventCallbacks(serverCb, clientCb, userData);
}

} // extern "C"
