// File: src/Graphics/SceneRenderer.cpp
#include "SceneRenderer.hpp"
#include "ShadowRenderer.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
#include <imgui.h>
#include <backends/imgui_impl_opengl3.h>
#endif

namespace SpaceEngine::Graphics {

namespace {

void UploadMeshToVAO(const std::vector<float>& interleavedPosNorm, GLuint& outVAO, GLuint& outVBO, GLsizei& outCount) {
    auto& gl = GetGL();
    outCount = static_cast<GLsizei>(interleavedPosNorm.size() / 6);
    gl.GenVertexArrays(1, &outVAO);
    gl.GenBuffers(1, &outVBO);
    gl.BindVertexArray(outVAO);
    gl.BindBuffer(GL_ARRAY_BUFFER, outVBO);
    gl.BufferData(GL_ARRAY_BUFFER, static_cast<ptrdiff_gl>(interleavedPosNorm.size() * sizeof(float)),
                  interleavedPosNorm.data(), GL_STATIC_DRAW);
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(0));
    gl.EnableVertexAttribArray(1);
    gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    gl.BindVertexArray(0);
}

void AppendTri(std::vector<float>& buf, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& n) {
    const Vec3 pts[3] = {a, b, c};
    for (const auto& p : pts) {
        buf.insert(buf.end(), {p.x, p.y, p.z, n.x, n.y, n.z});
    }
}

std::vector<float> GenerateSphereMesh(int latSegments = 18, int lonSegments = 28) {
    std::vector<float> data;
    constexpr float kPi = 3.14159265358979323846f;
    for (int i = 0; i < latSegments; ++i) {
        float theta1 = (static_cast<float>(i) / latSegments) * kPi;
        float theta2 = (static_cast<float>(i + 1) / latSegments) * kPi;
        for (int j = 0; j < lonSegments; ++j) {
            float phi1 = (static_cast<float>(j) / lonSegments) * 2.0f * kPi;
            float phi2 = (static_cast<float>(j + 1) / lonSegments) * 2.0f * kPi;

            auto pt = [](float th, float ph) -> Vec3 {
                return Vec3{std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph)} * 0.5f;
            };
            Vec3 p00 = pt(theta1, phi1), p10 = pt(theta2, phi1);
            Vec3 p11 = pt(theta2, phi2), p01 = pt(theta1, phi2);

            auto pushV = [&](const Vec3& p) {
                Vec3 n = p.normalized();
                data.insert(data.end(), {p.x, p.y, p.z, n.x, n.y, n.z});
            };
            pushV(p00); pushV(p10); pushV(p11);
            pushV(p00); pushV(p11); pushV(p01);
        }
    }
    return data;
}

std::vector<float> GenerateCylinderMesh(int segments = 28) {
    std::vector<float> data;
    constexpr float kPi = 3.14159265358979323846f;
    for (int i = 0; i < segments; ++i) {
        float a0 = (static_cast<float>(i) / segments) * 2.0f * kPi;
        float a1 = (static_cast<float>(i + 1) / segments) * 2.0f * kPi;
        float x0 = std::cos(a0) * 0.5f, z0 = std::sin(a0) * 0.5f;
        float x1 = std::cos(a1) * 0.5f, z1 = std::sin(a1) * 0.5f;

        Vec3 n0 = Vec3{x0, 0.0f, z0}.normalized();
        Vec3 n1 = Vec3{x1, 0.0f, z1}.normalized();
        auto pushVN = [&](const Vec3& p, const Vec3& n) {
            data.insert(data.end(), {p.x, p.y, p.z, n.x, n.y, n.z});
        };
        pushVN({x0, -0.5f, z0}, n0); pushVN({x1, -0.5f, z1}, n1); pushVN({x1,  0.5f, z1}, n1);
        pushVN({x0, -0.5f, z0}, n0); pushVN({x1,  0.5f, z1}, n1); pushVN({x0,  0.5f, z0}, n0);
        AppendTri(data, {0.0f,  0.5f, 0.0f}, {x1,  0.5f, z1}, {x0,  0.5f, z0}, {0.0f,  1.0f, 0.0f});
        AppendTri(data, {0.0f, -0.5f, 0.0f}, {x0, -0.5f, z0}, {x1, -0.5f, z1}, {0.0f, -1.0f, 0.0f});
    }
    return data;
}

std::vector<float> GenerateWedgeMesh() {
    std::vector<float> data;
    Vec3 b0{-0.5f, -0.5f, -0.5f}, b1{0.5f, -0.5f, -0.5f}, b2{0.5f, -0.5f, 0.5f}, b3{-0.5f, -0.5f, 0.5f};
    Vec3 t0{-0.5f,  0.5f, -0.5f}, t1{0.5f,  0.5f, -0.5f};
    AppendTri(data, b0, b1, b2, {0.0f, -1.0f, 0.0f});
    AppendTri(data, b0, b2, b3, {0.0f, -1.0f, 0.0f});
    AppendTri(data, b0, t0, t1, {0.0f, 0.0f, -1.0f});
    AppendTri(data, b0, t1, b1, {0.0f, 0.0f, -1.0f});
    Vec3 slopeNorm = Vec3{0.0f, 1.0f, 1.0f}.normalized();
    AppendTri(data, t0, b3, b2, slopeNorm);
    AppendTri(data, t0, b2, t1, slopeNorm);
    AppendTri(data, b0, b3, t0, {-1.0f, 0.0f, 0.0f});
    AppendTri(data, b1, t1, b2, { 1.0f, 0.0f, 0.0f});
    return data;
}

void CopyCString(char* dst, std::size_t dstSize, const std::string& src) {
    if (!dst || dstSize == 0) return;
    std::size_t n = std::min(src.size(), dstSize - 1);
    std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

} // namespace

SceneRenderer::~SceneRenderer() {
    ShutdownGPU();
}

bool SceneRenderer::IsImGuiDebugCompiled() {
#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
    return true;
#else
    return false;
#endif
}

void SceneRenderer::DestroyFramebuffers() {
    auto& gl = GetGL();
    if (m_ResolveColorTex) {
        glDeleteTextures(1, &m_ResolveColorTex);
        m_ResolveColorTex = 0;
    }
    if (m_MultisampleColorRBO && gl.DeleteRenderbuffers) {
        gl.DeleteRenderbuffers(1, &m_MultisampleColorRBO);
        m_MultisampleColorRBO = 0;
    }
    if (m_MultisampleDepthRBO && gl.DeleteRenderbuffers) {
        gl.DeleteRenderbuffers(1, &m_MultisampleDepthRBO);
        m_MultisampleDepthRBO = 0;
    }
    if (m_MultisampleFBO && gl.DeleteFramebuffers) {
        gl.DeleteFramebuffers(1, &m_MultisampleFBO);
        m_MultisampleFBO = 0;
    }
    if (m_ResolveFBO && gl.DeleteFramebuffers) {
        gl.DeleteFramebuffers(1, &m_ResolveFBO);
        m_ResolveFBO = 0;
    }
    m_Width = 0;
    m_Height = 0;
}

void SceneRenderer::ShutdownGPU() {
    if (!m_Initialized) return;

#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
    if (m_ImGuiInitialized) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui::DestroyContext();
        m_ImGuiInitialized = false;
    }
#endif

    DestroyFramebuffers();
    m_ShadowMap.Shutdown();

    auto& gl = GetGL();
    auto delVAO = [&](GLuint& vao, GLuint& vbo) {
        if (vao && gl.DeleteVertexArrays) { gl.DeleteVertexArrays(1, &vao); vao = 0; }
        if (vbo && gl.DeleteBuffers) { gl.DeleteBuffers(1, &vbo); vbo = 0; }
    };
    delVAO(m_CubeVAO, m_CubeVBO);
    delVAO(m_SphereVAO, m_SphereVBO);
    delVAO(m_CylinderVAO, m_CylinderVBO);
    delVAO(m_WedgeVAO, m_WedgeVBO);
    delVAO(m_QuadVAO, m_QuadVBO);

    auto delProg = [&](GLuint& prog) {
        if (prog && gl.DeleteProgram) { gl.DeleteProgram(prog); prog = 0; }
    };
    delProg(m_LitSceneProgram);
    delProg(m_SkyboxProgram);
    delProg(m_Grid2DProgram);

    m_Initialized = false;
}

bool SceneRenderer::InitializeGPU(SEGLProcLoader loader, void* userData, std::string* outError) {
    if (m_Initialized) {
        ShutdownGPU();
    }

    if (!InitializeGLProcs(loader, userData)) {
        if (outError) *outError = "Failed to load OpenGL 3.3 Core entry points";
        return false;
    }

    const GLubyte* rendererStr = glGetString(GL_RENDERER);
    m_GLRendererName = rendererStr ? reinterpret_cast<const char*>(rendererStr) : "OpenGL 3.3 Core";

    if (!m_ShadowMap.Initialize(ShadowMap::kDefaultShadowResolution, outError)) {
        return false;
    }

    m_LitSceneProgram = CompileGLSLProgram(
        ShadowRenderer::GetLitSceneVertexShaderGLSL(),
        ShadowRenderer::GetLitSceneFragmentShaderGLSL(),
        outError);
    if (!m_LitSceneProgram) { ShutdownGPU(); return false; }

    m_SkyboxProgram = CompileGLSLProgram(
        ShadowRenderer::GetAtmosphericSkyboxVertexGLSL(),
        ShadowRenderer::GetAtmosphericSkyboxFragmentGLSL(),
        outError);
    if (!m_SkyboxProgram) { ShutdownGPU(); return false; }

    m_Grid2DProgram = CompileGLSLProgram(
        ShadowRenderer::GetGrid2DVertexGLSL(),
        ShadowRenderer::GetGrid2DFragmentGLSL(),
        outError);
    if (!m_Grid2DProgram) { ShutdownGPU(); return false; }

    const std::vector<float> cubeVertices = {
        -0.5f,  0.5f, -0.5f,  0.0f,  1.0f,  0.0f,  -0.5f,  0.5f,  0.5f,  0.0f,  1.0f,  0.0f,   0.5f,  0.5f,  0.5f,  0.0f,  1.0f,  0.0f,
         0.5f,  0.5f,  0.5f,  0.0f,  1.0f,  0.0f,   0.5f,  0.5f, -0.5f,  0.0f,  1.0f,  0.0f,  -0.5f,  0.5f, -0.5f,  0.0f,  1.0f,  0.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, -1.0f,  0.0f,   0.5f, -0.5f, -0.5f,  0.0f, -1.0f,  0.0f,   0.5f, -0.5f,  0.5f,  0.0f, -1.0f,  0.0f,
         0.5f, -0.5f,  0.5f,  0.0f, -1.0f,  0.0f,  -0.5f, -0.5f,  0.5f,  0.0f, -1.0f,  0.0f,  -0.5f, -0.5f, -0.5f,  0.0f, -1.0f,  0.0f,
        -0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  1.0f,   0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  1.0f,   0.5f,  0.5f,  0.5f,  0.0f,  0.0f,  1.0f,
         0.5f,  0.5f,  0.5f,  0.0f,  0.0f,  1.0f,  -0.5f,  0.5f,  0.5f,  0.0f,  0.0f,  1.0f,  -0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  1.0f,
        -0.5f, -0.5f, -0.5f,  0.0f,  0.0f, -1.0f,  -0.5f,  0.5f, -0.5f,  0.0f,  0.0f, -1.0f,   0.5f,  0.5f, -0.5f,  0.0f,  0.0f, -1.0f,
         0.5f,  0.5f, -0.5f,  0.0f,  0.0f, -1.0f,   0.5f, -0.5f, -0.5f,  0.0f,  0.0f, -1.0f,  -0.5f, -0.5f, -0.5f,  0.0f,  0.0f, -1.0f,
        -0.5f,  0.5f,  0.5f, -1.0f,  0.0f,  0.0f,  -0.5f,  0.5f, -0.5f, -1.0f,  0.0f,  0.0f,  -0.5f, -0.5f, -0.5f, -1.0f,  0.0f,  0.0f,
        -0.5f, -0.5f, -0.5f, -1.0f,  0.0f,  0.0f,  -0.5f, -0.5f,  0.5f, -1.0f,  0.0f,  0.0f,  -0.5f,  0.5f,  0.5f, -1.0f,  0.0f,  0.0f,
         0.5f,  0.5f,  0.5f,  1.0f,  0.0f,  0.0f,   0.5f, -0.5f, -0.5f,  1.0f,  0.0f,  0.0f,   0.5f,  0.5f, -0.5f,  1.0f,  0.0f,  0.0f,
         0.5f, -0.5f, -0.5f,  1.0f,  0.0f,  0.0f,   0.5f,  0.5f,  0.5f,  1.0f,  0.0f,  0.0f,   0.5f, -0.5f,  0.5f,  1.0f,  0.0f,  0.0f
    };
    UploadMeshToVAO(cubeVertices,           m_CubeVAO,     m_CubeVBO,     m_CubeVertCount);
    UploadMeshToVAO(GenerateSphereMesh(),   m_SphereVAO,   m_SphereVBO,   m_SphereVertCount);
    UploadMeshToVAO(GenerateCylinderMesh(), m_CylinderVAO, m_CylinderVBO, m_CylinderVertCount);
    UploadMeshToVAO(GenerateWedgeMesh(),    m_WedgeVAO,    m_WedgeVBO,    m_WedgeVertCount);

    auto& gl = GetGL();
    const float skyQuad[] = {
        -1.0f, -1.0f,   1.0f, -1.0f,   1.0f,  1.0f,
        -1.0f, -1.0f,   1.0f,  1.0f,  -1.0f,  1.0f
    };
    gl.GenVertexArrays(1, &m_QuadVAO);
    gl.GenBuffers(1, &m_QuadVBO);
    gl.BindVertexArray(m_QuadVAO);
    gl.BindBuffer(GL_ARRAY_BUFFER, m_QuadVBO);
    gl.BufferData(GL_ARRAY_BUFFER, sizeof(skyQuad), skyQuad, GL_STATIC_DRAW);
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), reinterpret_cast<void*>(0));
    gl.BindVertexArray(0);

    if (!Resize(1280, 720, outError)) {
        ShutdownGPU();
        return false;
    }

#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 2.0f;
    style.FrameRounding = 2.0f;
    style.WindowBorderSize = 1.0f;
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.043f, 0.043f, 0.043f, 0.94f);
    style.Colors[ImGuiCol_Border]   = ImVec4(0.118f, 0.118f, 0.118f, 1.0f);
    style.Colors[ImGuiCol_TitleBg]  = ImVec4(0.02f,  0.02f,  0.02f,  1.0f);
    style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.07f, 0.07f, 0.07f, 1.0f);
    style.Colors[ImGuiCol_Text]     = ImVec4(0.94f,  0.94f,  0.94f,  1.0f);
    m_ImGuiInitialized = ImGui_ImplOpenGL3_Init("#version 330");
#endif

    m_Initialized = true;
    return true;
}

bool SceneRenderer::Resize(std::uint32_t width, std::uint32_t height, std::string* outError) {
    width  = std::clamp(width,  64u, 4096u);
    height = std::clamp(height, 64u, 4096u);
    if (m_Width == width && m_Height == height && m_ResolveColorTex != 0) {
        return true;
    }

    DestroyFramebuffers();
    m_Width  = width;
    m_Height = height;

    auto& gl = GetGL();
    if (!gl.IsValid()) {
        if (outError) *outError = "OpenGL procs unavailable for FBO resize";
        return false;
    }

    gl.GenFramebuffers(1, &m_MultisampleFBO);
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_MultisampleFBO);

    gl.GenRenderbuffers(1, &m_MultisampleColorRBO);
    gl.BindRenderbuffer(GL_RENDERBUFFER, m_MultisampleColorRBO);
    gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, static_cast<GLsizei>(m_Width), static_cast<GLsizei>(m_Height));
    gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_MultisampleColorRBO);

    gl.GenRenderbuffers(1, &m_MultisampleDepthRBO);
    gl.BindRenderbuffer(GL_RENDERBUFFER, m_MultisampleDepthRBO);
    gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT24, static_cast<GLsizei>(m_Width), static_cast<GLsizei>(m_Height));
    gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_MultisampleDepthRBO);

    GLenum msStatus = gl.CheckFramebufferStatus(GL_FRAMEBUFFER);

    gl.GenFramebuffers(1, &m_ResolveFBO);
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_ResolveFBO);

    glGenTextures(1, &m_ResolveColorTex);
    glBindTexture(GL_TEXTURE_2D, m_ResolveColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(m_Width), static_cast<GLsizei>(m_Height),
                 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_ResolveColorTex, 0);
    GLenum resStatus = gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);

    if (msStatus != GL_FRAMEBUFFER_COMPLETE || resStatus != GL_FRAMEBUFFER_COMPLETE) {
        if (outError) *outError = "Viewport framebuffer incomplete";
        DestroyFramebuffers();
        return false;
    }
    return true;
}

void SceneRenderer::DrawSceneGeometry(GLuint activeProgram,
                                      const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                                      std::uint64_t selectedUuid,
                                      const SceneRenderConfig& config,
                                      bool isShadowPass,
                                      std::uint32_t& outDrawCalls,
                                      std::uint32_t& outPartCount) {
    if (!dataModel || !dataModel->workspace()) return;
    auto& gl = GetGL();

    std::vector<std::shared_ptr<Scene::PartInstance>> parts;
    for (const auto& child : dataModel->workspace()->children()) {
        if (auto part = std::dynamic_pointer_cast<Scene::PartInstance>(child)) {
            parts.push_back(part);
        }
    }

    if (config.templateType == SE_TEMPLATE_2D_GAME) {
        std::stable_sort(parts.begin(), parts.end(),
            [](const auto& a, const auto& b) {
                if (a->layerOrder() != b->layerOrder()) return a->layerOrder() < b->layerOrder();
                return a->uuid() < b->uuid();
            });
    }

    GLint locModel       = gl.GetUniformLocation(activeProgram, "uModel");
    GLint locBaseColor   = isShadowPass ? -1 : gl.GetUniformLocation(activeProgram, "uBaseColor");
    GLint locRoughness   = isShadowPass ? -1 : gl.GetUniformLocation(activeProgram, "uRoughness");
    GLint locIsBaseplate = isShadowPass ? -1 : gl.GetUniformLocation(activeProgram, "uIsBaseplate");
    GLint locIsSelected  = isShadowPass ? -1 : gl.GetUniformLocation(activeProgram, "uIsSelected");

    for (const auto& part : parts) {
        bool isBaseplate = (part->name() == "Baseplate");
        bool isSelected  = (!isBaseplate && selectedUuid != 0 && selectedUuid == part->uuid());

        Vec3 drawPos = part->position();
        if (config.templateType == SE_TEMPLATE_2D_GAME) {
            drawPos.z = static_cast<float>(part->layerOrder()) * 0.05f;
        }

        Mat4 modelMat = ShadowRenderer::MakeTransformMatrix(drawPos, part->rotation(), part->size());
        gl.UniformMatrix4fv(locModel, 1, GL_FALSE, modelMat.m.data());

        if (!isShadowPass) {
            Vec3 col = part->color();
            gl.Uniform3f(locBaseColor, col.x, col.y, col.z);
            gl.Uniform1f(locRoughness, part->roughness());
            gl.Uniform1i(locIsBaseplate, isBaseplate ? 1 : 0);
            gl.Uniform1i(locIsSelected,  isSelected  ? 1 : 0);
        }

        if (isBaseplate) {
            gl.BindVertexArray(m_CubeVAO);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        } else if (part->shape() == "Sphere") {
            gl.BindVertexArray(m_SphereVAO);
            glDrawArrays(GL_TRIANGLES, 0, m_SphereVertCount);
        } else if (part->shape() == "Cylinder") {
            gl.BindVertexArray(m_CylinderVAO);
            glDrawArrays(GL_TRIANGLES, 0, m_CylinderVertCount);
        } else if (part->shape() == "Wedge") {
            gl.BindVertexArray(m_WedgeVAO);
            glDrawArrays(GL_TRIANGLES, 0, m_WedgeVertCount);
        } else {
            gl.BindVertexArray(m_CubeVAO);
            glDrawArrays(GL_TRIANGLES, 0, m_CubeVertCount);
        }

        ++outDrawCalls;
        if (!isShadowPass) ++outPartCount;
    }
    gl.BindVertexArray(0);
}

void SceneRenderer::Render(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                           const Camera::EditorCamera& camera,
                           std::uint64_t selectedUuid,
                           const SceneRenderConfig& config,
                           GLuint targetFBO,
                           std::uint32_t targetW,
                           std::uint32_t targetH,
                           float dtSeconds,
                           SESimulationState simState) {
    if (!m_Initialized) return;

    std::uint32_t clampedW = std::clamp(targetW, 64u, 4096u);
    std::uint32_t clampedH = std::clamp(targetH, 64u, 4096u);
    if (clampedW != m_Width || clampedH != m_Height) {
        if (!Resize(clampedW, clampedH)) return;
    }

    std::uint32_t desiredShadowRes = (config.shadowQuality == 1) ? 1024u : 2048u;
    if (config.shadowQuality > 0 && m_ShadowMap.GetResolution() != desiredShadowRes) {
        m_ShadowMap.SetResolution(desiredShadowRes);
    }

    auto& gl = GetGL();
    std::uint32_t drawCalls = 0;
    std::uint32_t partCount = 0;

    m_ShadowMap.UpdateLightFromClockTime(config.clockTime);
    if (config.shadowQuality > 0) {
        Vec3 shadowFocus = (config.templateType == SE_TEMPLATE_SHOWCASE || config.templateType == SE_TEMPLATE_VIDEO_SIM)
            ? Vec3{0.0f, 0.0f, 0.0f}
            : Vec3{camera.GetPosition().x, 0.0f, camera.GetPosition().z};
        float shadowRadius = (config.templateType == SE_TEMPLATE_SHOWCASE) ? 20.0f : 38.0f;
        m_ShadowMap.UpdateLightSpaceMatrix(shadowFocus, shadowRadius);

        m_ShadowMap.BeginShadowPass();
        GLint shadowLightMatLoc = gl.GetUniformLocation(m_ShadowMap.GetDepthShaderProgram(), "uLightSpaceMatrix");
        gl.UniformMatrix4fv(shadowLightMatLoc, 1, GL_FALSE, m_ShadowMap.GetLightSpaceMatrix().m.data());
        DrawSceneGeometry(m_ShadowMap.GetDepthShaderProgram(), dataModel, selectedUuid, config, true, drawCalls, partCount);
        m_ShadowMap.EndShadowPass(m_Width, m_Height, targetFBO);
    }

    gl.BindFramebuffer(GL_FRAMEBUFFER, m_MultisampleFBO);
    glViewport(0, 0, static_cast<GLsizei>(m_Width), static_cast<GLsizei>(m_Height));
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glClearColor(0.02f, 0.02f, 0.02f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const Vec3& forward = camera.GetForward();
    const Vec3& right   = camera.GetRight();
    const Vec3& up      = camera.GetUp();
    Vec3 lightDir       = m_ShadowMap.GetLightDirection();

    int backdropMode = 0;
    if (config.templateType == SE_TEMPLATE_SHOWCASE || config.templateType == SE_TEMPLATE_VIDEO_SIM) {
        backdropMode = 1;
    } else if (config.templateType == SE_TEMPLATE_2D_GAME) {
        backdropMode = 2;
    }

    glDepthMask(GL_FALSE);
    if (config.templateType == SE_TEMPLATE_2D_GAME && config.showGrid) {
        gl.UseProgram(m_Grid2DProgram);
        const Vec3& cp = camera.GetPosition();
        gl.Uniform3f(gl.GetUniformLocation(m_Grid2DProgram, "uCamPos"), cp.x, cp.y, cp.z);
        gl.Uniform1f(gl.GetUniformLocation(m_Grid2DProgram, "uOrthoHalfH"), camera.GetOrthoHalfHeight());
        gl.Uniform1f(gl.GetUniformLocation(m_Grid2DProgram, "uAspect"), camera.GetAspectRatio());
        gl.Uniform1f(gl.GetUniformLocation(m_Grid2DProgram, "uGridStep"), config.grid2DStep);
        gl.BindVertexArray(m_QuadVAO);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        ++drawCalls;
    } else {
        gl.UseProgram(m_SkyboxProgram);
        gl.Uniform3f(gl.GetUniformLocation(m_SkyboxProgram, "uCamForward"), forward.x, forward.y, forward.z);
        gl.Uniform3f(gl.GetUniformLocation(m_SkyboxProgram, "uCamRight"),   right.x,   right.y,   right.z);
        gl.Uniform3f(gl.GetUniformLocation(m_SkyboxProgram, "uCamUp"),      up.x,      up.y,      up.z);
        gl.Uniform1f(gl.GetUniformLocation(m_SkyboxProgram, "uAspect"),     camera.GetAspectRatio());
        gl.Uniform1f(gl.GetUniformLocation(m_SkyboxProgram, "uFovDegrees"), camera.GetFovDegrees());
        gl.Uniform3f(gl.GetUniformLocation(m_SkyboxProgram, "uLightDir"),   lightDir.x, lightDir.y, lightDir.z);
        gl.Uniform1i(gl.GetUniformLocation(m_SkyboxProgram, "uBackdropMode"), backdropMode);
        gl.BindVertexArray(m_QuadVAO);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        ++drawCalls;
    }
    glDepthMask(GL_TRUE);

    Mat4 viewProj = camera.GetViewProjectionMatrix();
    const Vec3& camPos = camera.GetPosition();

    gl.UseProgram(m_LitSceneProgram);
    gl.UniformMatrix4fv(gl.GetUniformLocation(m_LitSceneProgram, "uViewProj"), 1, GL_FALSE, viewProj.m.data());
    gl.UniformMatrix4fv(gl.GetUniformLocation(m_LitSceneProgram, "uLightSpaceMatrix"), 1, GL_FALSE, m_ShadowMap.GetLightSpaceMatrix().m.data());
    gl.Uniform3f(gl.GetUniformLocation(m_LitSceneProgram, "uCameraPos"), camPos.x, camPos.y, camPos.z);
    gl.Uniform3f(gl.GetUniformLocation(m_LitSceneProgram, "uLightDir"),  lightDir.x, lightDir.y, lightDir.z);
    gl.Uniform3f(gl.GetUniformLocation(m_LitSceneProgram, "uLightTint"), config.lightTint.x, config.lightTint.y, config.lightTint.z);
    gl.Uniform1f(gl.GetUniformLocation(m_LitSceneProgram, "uLightBrightness"), config.lightBrightness);
    gl.Uniform1i(gl.GetUniformLocation(m_LitSceneProgram, "uShowGrid"), config.showGrid ? 1 : 0);
    gl.Uniform1i(gl.GetUniformLocation(m_LitSceneProgram, "uShadowQuality"), config.shadowQuality);
    gl.Uniform1i(gl.GetUniformLocation(m_LitSceneProgram, "uEnableACES"), config.acesEnabled ? 1 : 0);
    gl.Uniform1i(gl.GetUniformLocation(m_LitSceneProgram, "uBackdropMode"), backdropMode);

    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_ShadowMap.GetDepthTextureID());
    gl.Uniform1i(gl.GetUniformLocation(m_LitSceneProgram, "uShadowMap"), 0);

    DrawSceneGeometry(m_LitSceneProgram, dataModel, selectedUuid, config, false, drawCalls, partCount);

    // Resolve MSAA -> 2D color texture (used for preview/video capture)
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_MultisampleFBO);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, m_ResolveFBO);
    gl.BlitFramebuffer(0, 0, static_cast<GLint>(m_Width), static_cast<GLint>(m_Height),
                       0, 0, static_cast<GLint>(m_Width), static_cast<GLint>(m_Height),
                       GL_COLOR_BUFFER_BIT, GL_LINEAR);

    // Present resolved buffer to host framebuffer (Qt QOpenGLWidget defaultFramebufferObject)
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_ResolveFBO);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);
    gl.BlitFramebuffer(0, 0, static_cast<GLint>(m_Width), static_cast<GLint>(m_Height),
                       0, 0, static_cast<GLint>(targetW), static_cast<GLint>(targetH),
                       GL_COLOR_BUFFER_BIT, GL_LINEAR);
    gl.BindFramebuffer(GL_FRAMEBUFFER, targetFBO);
    glViewport(0, 0, static_cast<GLsizei>(targetW), static_cast<GLsizei>(targetH));

    m_LastDrawCalls = drawCalls;
    m_LastPartCount = partCount;

    if (m_ImGuiDebugVisible) {
        RenderImGuiDebugOverlay(camera, config, targetW, targetH, dtSeconds, simState);
    }

    gl.UseProgram(0);
    gl.BindVertexArray(0);
}

void SceneRenderer::RenderImGuiDebugOverlay(const Camera::EditorCamera& camera,
                                            const SceneRenderConfig& config,
                                            std::uint32_t targetW,
                                            std::uint32_t targetH,
                                            float dtSeconds,
                                            SESimulationState simState) {
#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
    if (!m_ImGuiInitialized) return;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(targetW), static_cast<float>(targetH));
    io.DeltaTime = std::clamp(dtSeconds, 1.0f / 240.0f, 0.1f);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(300.0f, 0.0f), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("Engine Debug Overlay (ImGui)", nullptr, flags)) {
        ImGui::Text("Renderer: %s", m_GLRendererName.c_str());
        ImGui::Text("Viewport FBO: %ux%u (4x MSAA)", m_Width, m_Height);
        ImGui::Text("Shadow Map: %u (%s)",
                    m_ShadowMap.GetResolution(),
                    config.shadowQuality == 2 ? "PCF 5x5 + Poisson" : (config.shadowQuality == 1 ? "PCF 3x3 Mobile" : "Off"));
        ImGui::Text("Tonemap: %s", config.acesEnabled ? "ACES Filmic" : "Lightweight Reinhard");
        ImGui::Text("Draw Calls: %u | Parts: %u", m_LastDrawCalls, m_LastPartCount);
        const Vec3& cp = camera.GetPosition();
        ImGui::Text("Camera: %.2f, %.2f, %.2f (%s)", cp.x, cp.y, cp.z, camera.IsOrthographic() ? "Ortho" : "Persp");
        const char* simStr = (simState == SE_SIM_PLAY) ? "Play" : (simState == SE_SIM_PAUSE ? "Pause" : "Edit");
        ImGui::Text("Physics: %s | Frame: %.2f ms", simStr, dtSeconds * 1000.0f);
    }
    ImGui::End();

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#else
    (void)camera; (void)config; (void)targetW; (void)targetH; (void)dtSeconds; (void)simState;
#endif
}

bool SceneRenderer::CaptureResolvedRGBA(std::vector<std::uint8_t>& outRgbaTopDown,
                                        std::uint32_t& outWidth,
                                        std::uint32_t& outHeight) const {
    if (!m_Initialized || m_ResolveFBO == 0 || m_Width == 0 || m_Height == 0) {
        return false;
    }

    auto& gl = GetGL();
    std::vector<std::uint8_t> bottomUp(static_cast<std::size_t>(m_Width) * m_Height * 4u);

    GLint prevReadFBO = 0;
    glGetIntegerv(0x8CA8 /* GL_READ_FRAMEBUFFER_BINDING */, &prevReadFBO);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_ResolveFBO);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, static_cast<GLsizei>(m_Width), static_cast<GLsizei>(m_Height),
                 GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.data());
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(prevReadFBO));

    outRgbaTopDown.resize(bottomUp.size());
    const std::size_t rowBytes = static_cast<std::size_t>(m_Width) * 4u;
    for (std::uint32_t y = 0; y < m_Height; ++y) {
        const std::uint8_t* srcRow = bottomUp.data() + static_cast<std::size_t>(m_Height - 1u - y) * rowBytes;
        std::uint8_t* dstRow = outRgbaTopDown.data() + static_cast<std::size_t>(y) * rowBytes;
        std::memcpy(dstRow, srcRow, rowBytes);
    }
    outWidth = m_Width;
    outHeight = m_Height;
    return true;
}

void SceneRenderer::FillRenderStats(const Camera::EditorCamera& camera,
                                    const SceneRenderConfig& config,
                                    SERenderStats& outStats) const {
    std::memset(&outStats, 0, sizeof(outStats));
    outStats.viewportWidth = m_Width;
    outStats.viewportHeight = m_Height;
    outStats.shadowMapResolution = m_ShadowMap.GetResolution();
    outStats.drawCalls = m_LastDrawCalls;
    outStats.partCount = m_LastPartCount;
    outStats.shadowQuality = config.shadowQuality;
    outStats.acesEnabled = config.acesEnabled ? 1 : 0;
    outStats.imguiDebugAvailable = IsImGuiDebugCompiled() ? 1 : 0;
    outStats.imguiDebugVisible = m_ImGuiDebugVisible ? 1 : 0;
    outStats.cameraPosition = {camera.GetPosition().x, camera.GetPosition().y, camera.GetPosition().z};

    std::string summary;
    if (config.templateType == SE_TEMPLATE_2D_GAME) {
        summary = "OpenGL 3.3 | 2D Ortho | Layer Sort";
    } else if (config.shadowQuality == 1) {
        summary = "OpenGL 3.3 | PCF 3x3 Mobile | Lightweight";
    } else {
        summary = "OpenGL 3.3 | PCF 5x5 + ACES";
    }
    CopyCString(outStats.renderSummary, sizeof(outStats.renderSummary), summary);
    CopyCString(outStats.glRenderer, sizeof(outStats.glRenderer), m_GLRendererName);
}

} // namespace SpaceEngine::Graphics
