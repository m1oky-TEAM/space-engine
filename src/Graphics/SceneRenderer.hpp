// File: src/Graphics/SceneRenderer.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include "../../Engine/Core/MathAndVulkanRAII.hpp"
#include "../../Engine/Scene/DataModel/DataModel.hpp"
#include "../Camera/EditorCamera.hpp"
#include "ShadowMap.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace SpaceEngine::Graphics {

struct SceneRenderConfig {
    SEProjectTemplate templateType = SE_TEMPLATE_3D_PC;
    int shadowQuality = 2; // 2=PCF 5x5 + Poisson, 1=PCF 3x3 Mobile, 0=Off
    bool acesEnabled = true;
    bool showGrid = true;
    float grid2DStep = 1.0f;
    Vec3 lightTint{1.35f, 1.28f, 1.18f};
    float lightBrightness = 2.0f;
    float clockTime = 14.5f;
};

class SceneRenderer {
public:
    SceneRenderer() = default;
    ~SceneRenderer();

    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;

    bool InitializeGPU(SEGLProcLoader loader, void* userData, std::string* outError = nullptr);
    void ShutdownGPU();
    bool IsInitialized() const { return m_Initialized; }

    bool Resize(std::uint32_t width, std::uint32_t height, std::string* outError = nullptr);

    void Render(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                const Camera::EditorCamera& camera,
                std::uint64_t selectedUuid,
                const SceneRenderConfig& config,
                GLuint targetFBO,
                std::uint32_t targetW,
                std::uint32_t targetH,
                float dtSeconds,
                SESimulationState simState);

    bool CaptureResolvedRGBA(std::vector<std::uint8_t>& outRgbaTopDown,
                             std::uint32_t& outWidth,
                             std::uint32_t& outHeight) const;

    void SetImGuiDebugVisible(bool visible) { m_ImGuiDebugVisible = visible; }
    bool IsImGuiDebugVisible() const { return m_ImGuiDebugVisible; }
    static bool IsImGuiDebugCompiled();

    void FillRenderStats(const Camera::EditorCamera& camera,
                         const SceneRenderConfig& config,
                         SERenderStats& outStats) const;

private:
    void DestroyFramebuffers();
    void DrawSceneGeometry(GLuint activeProgram,
                           const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                           std::uint64_t selectedUuid,
                           const SceneRenderConfig& config,
                           bool isShadowPass,
                           std::uint32_t& outDrawCalls,
                           std::uint32_t& outPartCount);

    void RenderImGuiDebugOverlay(const Camera::EditorCamera& camera,
                                 const SceneRenderConfig& config,
                                 std::uint32_t targetW,
                                 std::uint32_t targetH,
                                 float dtSeconds,
                                 SESimulationState simState);

    bool m_Initialized = false;
    std::uint32_t m_Width = 0;
    std::uint32_t m_Height = 0;

    GLuint m_MultisampleFBO = 0;
    GLuint m_MultisampleColorRBO = 0;
    GLuint m_MultisampleDepthRBO = 0;
    GLuint m_ResolveFBO = 0;
    GLuint m_ResolveColorTex = 0;

    GLuint m_LitSceneProgram = 0;
    GLuint m_SkyboxProgram = 0;
    GLuint m_Grid2DProgram = 0;

    GLuint m_CubeVAO = 0,     m_CubeVBO = 0;     GLsizei m_CubeVertCount = 0;
    GLuint m_SphereVAO = 0,   m_SphereVBO = 0;   GLsizei m_SphereVertCount = 0;
    GLuint m_CylinderVAO = 0, m_CylinderVBO = 0; GLsizei m_CylinderVertCount = 0;
    GLuint m_WedgeVAO = 0,    m_WedgeVBO = 0;    GLsizei m_WedgeVertCount = 0;
    GLuint m_QuadVAO = 0,     m_QuadVBO = 0;

    ShadowMap m_ShadowMap;
    std::uint32_t m_LastDrawCalls = 0;
    std::uint32_t m_LastPartCount = 0;
    std::string m_GLRendererName;

    bool m_ImGuiInitialized = false;
    bool m_ImGuiDebugVisible = false;
};

} // namespace SpaceEngine::Graphics
