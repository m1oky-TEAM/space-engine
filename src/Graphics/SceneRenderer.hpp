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
#include <unordered_map>
#include <vector>

namespace SpaceEngine::Graphics {

struct SceneRenderConfig {
    SEProjectTemplate templateType = SE_TEMPLATE_3D_PC;
    SERenderQuality quality = SE_QUALITY_HIGH;
    int shadowQuality = 2; // 2=CSM 2048 Poisson/PCF, 1=PCF 3x3, 0=Off
    bool acesEnabled = true;
    bool showGrid = true;
    float grid2DStep = 1.0f;
    Vec3 lightTint{1.35f, 1.28f, 1.18f};
    float lightBrightness = 2.0f;
    float clockTime = 14.5f;

    // Post-process controls
    bool bloomEnabled = true;
    float bloomThreshold = 1.05f;
    float bloomIntensity = 0.35f;
    bool ssaoEnabled = true;
    float ssaoStrength = 0.45f;
    float exposure = 1.0f;
};

class SceneRenderer {
public:
    static constexpr int kMaxDynamicLights = 16;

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
    struct FrustumPlane {
        float a = 0.0f, b = 0.0f, c = 0.0f, d = 0.0f;
    };

    struct RenderItem {
        const Scene::PartInstance* part = nullptr;
        int meshType = 0; // 0=Cube, 1=Sphere, 2=Cylinder, 3=Wedge
        bool isBaseplate = false;
        bool isSelected = false;
        Mat4 model{};
        Vec3 worldCenter{};
        float boundingRadius = 1.0f;
    };

    struct LitUniforms {
        GLint view = -1;
        GLint projection = -1;
        GLint lightSpace0 = -1;
        GLint lightSpace1 = -1;
        GLint cascadeSplit = -1;
        GLint useSecondCascade = -1;
        GLint model = -1;
        GLint objectColor = -1;
        GLint roughness = -1;
        GLint metallic = -1;
        GLint ao = -1;
        GLint emissiveColor = -1;
        GLint emissiveStrength = -1;
        GLint normalStrength = -1;
        GLint useNormalMap = -1;
        GLint normalMap = -1;
        GLint isBaseplate = -1;
        GLint isSelected = -1;
        GLint lightDir = -1;
        GLint lightColor = -1;
        GLint viewPos = -1;
        GLint clockTime = -1;
        GLint shadowQuality = -1;
        GLint shadowMap0 = -1;
        GLint shadowMap1 = -1;
        GLint lightCount = -1;
        GLint lightPosType = -1;     // vec4[16]: xyz=pos, w=type (0=dir,1=point,2=spot)
        GLint lightDirRange = -1;    // vec4[16]: xyz=dir, w=range
        GLint lightColorInt = -1;    // vec4[16]: rgb=color, w=intensity
        GLint lightCone = -1;        // vec4[16]: x=cosInner, y=cosOuter
    };

    struct SkyUniforms {
        GLint invViewProj = -1;
        GLint sunDir = -1;
        GLint clockTime = -1;
        GLint is2D = -1;
    };

    struct GridUniforms {
        GLint viewProj = -1;
        GLint gridStep = -1;
    };

    struct SsaoUniforms {
        GLint depthTex = -1;
        GLint proj = -1;
        GLint invProj = -1;
        GLint texelSize = -1;
        GLint sampleCount = -1;
    };

    struct BlurUniforms {
        GLint inputTex = -1;
        GLint direction = -1;
    };

    struct BloomBrightUniforms {
        GLint hdrTex = -1;
        GLint threshold = -1;
    };

    struct PostUniforms {
        GLint hdrTex = -1;
        GLint bloomTex = -1;
        GLint ssaoTex = -1;
        GLint acesEnabled = -1;
        GLint bloomEnabled = -1;
        GLint bloomIntensity = -1;
        GLint ssaoEnabled = -1;
        GLint ssaoStrength = -1;
        GLint exposure = -1;
    };

    void DestroyFramebuffers();
    bool AllocateFramebuffers(std::uint32_t width, std::uint32_t height, bool useMsaa, std::string* outError);
    void CacheAllUniformLocations();
    GLuint GetOrLoadNormalMap(const std::string& path);
    GLuint CreateDefaultFlatNormalTexture();
    GLuint CreateProceduralNormalTexture(const std::string& kind);

    static void ExtractFrustumPlanes(const Mat4& vp, FrustumPlane outPlanes[6]);
    static bool IsSphereInFrustum(const FrustumPlane planes[6], const Vec3& center, float radius);
    static Mat4 BuildPartModelMatrix(const Scene::PartInstance& part);

    void CollectVisibleParts(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                             std::uint64_t selectedUuid,
                             const FrustumPlane planes[6],
                             std::uint32_t& outTotalParts,
                             std::uint32_t& outCulledParts);

    void DrawShadowCascade(int cascadeIndex,
                           const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                           const Vec3& focusCenter,
                           float cascadeRadius,
                           std::uint32_t& outDrawCalls);

    void DrawMainPbrPass(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                         const Camera::EditorCamera& camera,
                         const SceneRenderConfig& config,
                         bool useSecondCascade,
                         std::uint32_t& outDrawCalls);

    void RunSsaoPass(const Mat4& proj, const Mat4& invProj, int sampleCount);
    void RunBloomPass(float threshold, int blurIterations);
    void RunPostCompositePass(const SceneRenderConfig& config, bool doBloom, bool doSsao);

    void RenderImGuiDebugOverlay(const Camera::EditorCamera& camera,
                                 const SceneRenderConfig& config,
                                 std::uint32_t targetW,
                                 std::uint32_t targetH,
                                 float dtSeconds,
                                 SESimulationState simState);

    bool m_Initialized = false;
    std::uint32_t m_Width = 0;
    std::uint32_t m_Height = 0;
    bool m_AllocatedMsaa = false;

    // HDR 4x MSAA FBO (High quality)
    GLuint m_MsaaHdrFBO = 0;
    GLuint m_MsaaHdrColorRBO = 0;
    GLuint m_MsaaHdrDepthRBO = 0;

    // Resolved HDR FBO (RGBA16F color + Depth24 texture for SSAO)
    GLuint m_HdrFBO = 0;
    GLuint m_HdrColorTex = 0;
    GLuint m_HdrDepthTex = 0;

    // Half-res Bloom & SSAO ping-pong FBOs
    std::uint32_t m_HalfWidth = 0;
    std::uint32_t m_HalfHeight = 0;
    GLuint m_BloomFBO[2] = {0, 0};
    GLuint m_BloomTex[2] = {0, 0};
    GLuint m_SsaoFBO[2] = {0, 0};
    GLuint m_SsaoTex[2] = {0, 0};

    // Final LDR Resolve FBO (RGBA8, used for blitting to target & PNG/preview capture)
    GLuint m_ResolveFBO = 0;
    GLuint m_ResolveColorTex = 0;

    // Programs & cached uniforms
    GLuint m_LitSceneProgram = 0;
    GLuint m_SkyboxProgram = 0;
    GLuint m_Grid2DProgram = 0;
    GLuint m_SsaoProgram = 0;
    GLuint m_SsaoBlurProgram = 0;
    GLuint m_BloomBrightProgram = 0;
    GLuint m_BloomBlurProgram = 0;
    GLuint m_PostCompositeProgram = 0;

    LitUniforms m_LitLoc{};
    SkyUniforms m_SkyLoc{};
    GridUniforms m_GridLoc{};
    SsaoUniforms m_SsaoLoc{};
    BlurUniforms m_SsaoBlurLoc{};
    BloomBrightUniforms m_BloomBrightLoc{};
    BlurUniforms m_BloomBlurLoc{};
    PostUniforms m_PostLoc{};

    // Geometry VAOs (pos3, norm3, uv2, tan3 = 11 floats)
    GLuint m_CubeVAO = 0,     m_CubeVBO = 0;     GLsizei m_CubeVertCount = 0;
    GLuint m_SphereVAO = 0,   m_SphereVBO = 0;   GLsizei m_SphereVertCount = 0;
    GLuint m_CylinderVAO = 0, m_CylinderVBO = 0; GLsizei m_CylinderVertCount = 0;
    GLuint m_WedgeVAO = 0,    m_WedgeVBO = 0;    GLsizei m_WedgeVertCount = 0;
    GLuint m_QuadVAO = 0,     m_QuadVBO = 0;

    // Normal map texture cache
    GLuint m_DefaultFlatNormalTex = 0;
    std::unordered_map<std::string, GLuint> m_NormalMapCache;

    ShadowMap m_ShadowMap;
    std::vector<RenderItem> m_RenderQueue;
    std::uint32_t m_LastDrawCalls = 0;
    std::uint32_t m_LastPartCount = 0;
    std::uint32_t m_LastCulledCount = 0;
    std::uint32_t m_LastLightCount = 0;
    std::string m_GLRendererName;

    bool m_ImGuiInitialized = false;
    bool m_ImGuiDebugVisible = false;
};

} // namespace SpaceEngine::Graphics
