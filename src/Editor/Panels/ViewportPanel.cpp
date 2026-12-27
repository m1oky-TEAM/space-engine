// File: src/Editor/Panels/ViewportPanel.cpp
#include "ViewportPanel.hpp"
#include "../../Graphics/ShadowRenderer.hpp"
#include <imgui.h>
#include <cmath>
#include <algorithm>
#include <vector>

namespace SpaceEngine::Editor {

using namespace SpaceEngine::Core;
using namespace SpaceEngine::Graphics;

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
        // Боковая стенка
        pushVN({x0, -0.5f, z0}, n0); pushVN({x1, -0.5f, z1}, n1); pushVN({x1,  0.5f, z1}, n1);
        pushVN({x0, -0.5f, z0}, n0); pushVN({x1,  0.5f, z1}, n1); pushVN({x0,  0.5f, z0}, n0);
        // Верхняя и нижняя крышки
        AppendTri(data, {0.0f,  0.5f, 0.0f}, {x1,  0.5f, z1}, {x0,  0.5f, z0}, {0.0f,  1.0f, 0.0f});
        AppendTri(data, {0.0f, -0.5f, 0.0f}, {x0, -0.5f, z0}, {x1, -0.5f, z1}, {0.0f, -1.0f, 0.0f});
    }
    return data;
}

std::vector<float> GenerateWedgeMesh() {
    std::vector<float> data;
    Vec3 b0{-0.5f, -0.5f, -0.5f}, b1{0.5f, -0.5f, -0.5f}, b2{0.5f, -0.5f, 0.5f}, b3{-0.5f, -0.5f, 0.5f};
    Vec3 t0{-0.5f,  0.5f, -0.5f}, t1{0.5f,  0.5f, -0.5f};
    // Дно
    AppendTri(data, b0, b1, b2, {0.0f, -1.0f, 0.0f});
    AppendTri(data, b0, b2, b3, {0.0f, -1.0f, 0.0f});
    // Задняя вертикальная стенка (z = -0.5)
    AppendTri(data, b0, t0, t1, {0.0f, 0.0f, -1.0f});
    AppendTri(data, b0, t1, b1, {0.0f, 0.0f, -1.0f});
    // Наклонная рампа
    Vec3 slopeNorm = Vec3{0.0f, 1.0f, 1.0f}.normalized();
    AppendTri(data, t0, b3, b2, slopeNorm);
    AppendTri(data, t0, b2, t1, slopeNorm);
    // Боковые треугольники
    AppendTri(data, b0, b3, t0, {-1.0f, 0.0f, 0.0f});
    AppendTri(data, b1, t1, b2, { 1.0f, 0.0f, 0.0f});
    return data;
}

float DistancePointToSegment2D(const Vec2& p, const Vec2& a, const Vec2& b) {
    Vec2 ab = b - a;
    float lenSq = ab.x * ab.x + ab.y * ab.y;
    if (lenSq < 1e-4f) return std::hypot(p.x - a.x, p.y - a.y);
    float t = std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / lenSq, 0.0f, 1.0f);
    Vec2 proj = a + ab * t;
    return std::hypot(p.x - proj.x, p.y - proj.y);
}

bool IntersectRayAABB(const Vec3& orig, const Vec3& dir,
                      const Vec3& boxMin, const Vec3& boxMax, float& outT) {
    float tMin = 0.001f, tMax = 1e30f;
    const float o[3] = {orig.x, orig.y, orig.z};
    const float d[3] = {dir.x, dir.y, dir.z};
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

} // namespace

ViewportPanel::~ViewportPanel() {
    auto& gl = GetGL();
    if (m_ResolveColorTex) glDeleteTextures(1, &m_ResolveColorTex);
    if (m_MultisampleColorRBO && gl.DeleteRenderbuffers) gl.DeleteRenderbuffers(1, &m_MultisampleColorRBO);
    if (m_MultisampleDepthRBO && gl.DeleteRenderbuffers) gl.DeleteRenderbuffers(1, &m_MultisampleDepthRBO);
    if (m_MultisampleFBO && gl.DeleteFramebuffers) gl.DeleteFramebuffers(1, &m_MultisampleFBO);
    if (m_ResolveFBO && gl.DeleteFramebuffers) gl.DeleteFramebuffers(1, &m_ResolveFBO);
}

void ViewportPanel::InitializeGPU() {
    if (m_Initialized) return;
    auto& gl = GetGL();

    m_ShadowMap.Initialize();

    m_LitSceneProgram = CompileGLSLProgram(
        ShadowRenderer::GetLitSceneVertexShaderGLSL(),
        ShadowRenderer::GetLitSceneFragmentShaderGLSL());
    m_SkyboxProgram = CompileGLSLProgram(
        ShadowRenderer::GetAtmosphericSkyboxVertexGLSL(),
        ShadowRenderer::GetAtmosphericSkyboxFragmentGLSL());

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

    RecreateFramebuffer(1280, 720);
    m_Initialized = true;
}

void ViewportPanel::RecreateFramebuffer(std::uint32_t width, std::uint32_t height) {
    width  = std::clamp(width,  64u, 3840u);
    height = std::clamp(height, 64u, 2160u);
    if (m_Width == width && m_Height == height && m_ResolveColorTex != 0) return;

    m_Width  = width;
    m_Height = height;

    auto& gl = GetGL();
    if (m_ResolveColorTex) glDeleteTextures(1, &m_ResolveColorTex);
    if (m_MultisampleColorRBO) gl.DeleteRenderbuffers(1, &m_MultisampleColorRBO);
    if (m_MultisampleDepthRBO) gl.DeleteRenderbuffers(1, &m_MultisampleDepthRBO);
    if (m_MultisampleFBO) gl.DeleteFramebuffers(1, &m_MultisampleFBO);
    if (m_ResolveFBO) gl.DeleteFramebuffers(1, &m_ResolveFBO);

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
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
}

std::shared_ptr<Scene::PartInstance> ViewportPanel::SpawnPartInFrontOfCamera(
    const std::shared_ptr<Scene::DataModelRoot>& dataModel, const std::string& shapeName) {
    if (!dataModel || !dataModel->workspace()) return nullptr;

    std::uint64_t id = ++m_SpawnCounter;
    auto part = std::make_shared<Scene::PartInstance>(shapeName + "_" + std::to_string(id - 2000), id);
    part->setShape(shapeName);

    Vec3 spawnPos = m_Camera.GetPosition() + m_Camera.GetForward() * 7.5f;
    spawnPos.y = std::max(spawnPos.y, 1.5f);
    // Округляем до шага сетки 0.5 stud
    spawnPos.x = std::round(spawnPos.x * 2.0f) * 0.5f;
    spawnPos.y = std::round(spawnPos.y * 2.0f) * 0.5f;
    spawnPos.z = std::round(spawnPos.z * 2.0f) * 0.5f;

    part->setPosition(spawnPos);
    part->setSize({2.0f, 2.0f, 2.0f});

    if (shapeName == "Sphere")        part->setColor({0.90f, 0.32f, 0.28f});
    else if (shapeName == "Cylinder") part->setColor({0.26f, 0.78f, 0.44f});
    else if (shapeName == "Wedge")    part->setColor({0.92f, 0.72f, 0.22f});
    else                              part->setColor({0.24f, 0.58f, 0.92f});

    part->setParent(dataModel->workspace());
    return part;
}

void ViewportPanel::DrawSceneGeometry(GLuint activeProgram,
                                      const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                                      const std::shared_ptr<Scene::Instance>& selectedInstance,
                                      bool isShadowPass) {
    if (!dataModel || !dataModel->workspace()) return;
    auto& gl = GetGL();

    GLint locModel       = gl.GetUniformLocation(activeProgram, "uModel");
    GLint locBaseColor   = isShadowPass ? -1 : gl.GetUniformLocation(activeProgram, "uBaseColor");
    GLint locIsBaseplate = isShadowPass ? -1 : gl.GetUniformLocation(activeProgram, "uIsBaseplate");
    GLint locIsSelected  = isShadowPass ? -1 : gl.GetUniformLocation(activeProgram, "uIsSelected");

    for (const auto& child : dataModel->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(child);
        if (!part) continue;

        bool isBaseplate = (part->name() == "Baseplate");
        bool isSelected  = (!isBaseplate && selectedInstance && selectedInstance->uuid() == part->uuid());

        Mat4 modelMat = ShadowRenderer::MakeTransformMatrix(part->position(), part->rotation(), part->size());
        gl.UniformMatrix4fv(locModel, 1, GL_FALSE, modelMat.m.data());

        if (!isShadowPass) {
            Vec3 col = part->color();
            gl.Uniform3f(locBaseColor, col.x, col.y, col.z);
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
    }
    gl.BindVertexArray(0);
}

void ViewportPanel::RenderSceneGPU(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                                   const std::shared_ptr<Scene::Instance>& selectedInstance) {
    auto& gl = GetGL();

    // Центрируем область карты теней вокруг камеры для максимальной четкости PCF 5x5 вблизи
    Vec3 shadowFocus{m_Camera.GetPosition().x, 0.0f, m_Camera.GetPosition().z};
    m_ShadowMap.UpdateLightSpaceMatrix(shadowFocus, 38.0f);

    m_ShadowMap.BeginShadowPass();
    GLint shadowLightMatLoc = gl.GetUniformLocation(m_ShadowMap.GetDepthShaderProgram(), "uLightSpaceMatrix");
    gl.UniformMatrix4fv(shadowLightMatLoc, 1, GL_FALSE, m_ShadowMap.GetLightSpaceMatrix().m.data());
    DrawSceneGeometry(m_ShadowMap.GetDepthShaderProgram(), dataModel, selectedInstance, true);
    m_ShadowMap.EndShadowPass(m_Width, m_Height);

    gl.BindFramebuffer(GL_FRAMEBUFFER, m_MultisampleFBO);
    glViewport(0, 0, static_cast<GLsizei>(m_Width), static_cast<GLsizei>(m_Height));
    glEnable(GL_DEPTH_TEST);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const Vec3& forward = m_Camera.GetForward();
    const Vec3& right   = m_Camera.GetRight();
    const Vec3& up      = m_Camera.GetUp();
    Vec3 lightDir       = m_ShadowMap.GetLightDirection();

    glDepthMask(GL_FALSE);
    gl.UseProgram(m_SkyboxProgram);
    gl.Uniform3f(gl.GetUniformLocation(m_SkyboxProgram, "uCamForward"), forward.x, forward.y, forward.z);
    gl.Uniform3f(gl.GetUniformLocation(m_SkyboxProgram, "uCamRight"),   right.x,   right.y,   right.z);
    gl.Uniform3f(gl.GetUniformLocation(m_SkyboxProgram, "uCamUp"),      up.x,      up.y,      up.z);
    gl.Uniform1f(gl.GetUniformLocation(m_SkyboxProgram, "uAspect"),     m_Camera.GetAspectRatio());
    gl.Uniform3f(gl.GetUniformLocation(m_SkyboxProgram, "uLightDir"),   lightDir.x, lightDir.y, lightDir.z);
    gl.BindVertexArray(m_QuadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDepthMask(GL_TRUE);

    Mat4 viewProj = m_Camera.GetViewProjectionMatrix();
    const Vec3& camPos = m_Camera.GetPosition();

    gl.UseProgram(m_LitSceneProgram);
    gl.UniformMatrix4fv(gl.GetUniformLocation(m_LitSceneProgram, "uViewProj"), 1, GL_FALSE, viewProj.m.data());
    gl.UniformMatrix4fv(gl.GetUniformLocation(m_LitSceneProgram, "uLightSpaceMatrix"), 1, GL_FALSE, m_ShadowMap.GetLightSpaceMatrix().m.data());
    gl.Uniform3f(gl.GetUniformLocation(m_LitSceneProgram, "uCameraPos"), camPos.x, camPos.y, camPos.z);
    gl.Uniform3f(gl.GetUniformLocation(m_LitSceneProgram, "uLightDir"),  lightDir.x, lightDir.y, lightDir.z);

    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_ShadowMap.GetDepthTextureID());
    gl.Uniform1i(gl.GetUniformLocation(m_LitSceneProgram, "uShadowMap"), 0);

    DrawSceneGeometry(m_LitSceneProgram, dataModel, selectedInstance, false);

    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_MultisampleFBO);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, m_ResolveFBO);
    gl.BlitFramebuffer(0, 0, static_cast<GLint>(m_Width), static_cast<GLint>(m_Height),
                       0, 0, static_cast<GLint>(m_Width), static_cast<GLint>(m_Height),
                       GL_COLOR_BUFFER_BIT, GL_LINEAR);
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
}

bool ViewportPanel::RenderAndManipulateImGuizmo(
    const std::shared_ptr<Scene::PartInstance>& selectedPart,
    ToolbarPanel& toolbar,
    float vpScreenX, float vpScreenY,
    float vpWidth, float vpHeight,
    bool isViewportHovered) {

    if (!selectedPart || selectedPart->name() == "Baseplate" || toolbar.GetGizmoOperation() == GizmoOperation::Select) {
        m_IsDraggingGizmo = false;
        m_ActiveGizmoAxis = -1;
        return false;
    }

    Vec3 originWorld = selectedPart->position();
    Vec2 originLocal{};
    if (!m_Camera.WorldToScreen(originWorld, vpWidth, vpHeight, originLocal)) {
        return false;
    }

    float camDist = (originWorld - m_Camera.GetPosition()).length();
    float gizmoAxisLen = std::max(camDist * 0.16f, 1.4f);

    const Vec3 worldAxes[3] = {
        {1.0f, 0.0f, 0.0f}, // X (Red)
        {0.0f, 1.0f, 0.0f}, // Y (Green)
        {0.0f, 0.0f, 1.0f}  // Z (Blue)
    };
    const ImU32 axisColors[3] = {
        IM_COL32(235, 64, 68, 255),
        IM_COL32(68, 215, 88, 255),
        IM_COL32(58, 142, 245, 255)
    };
    const ImU32 axisHoverColor = IM_COL32(255, 230, 75, 255);

    Vec2 endLocal[3]{};
    for (int a = 0; a < 3; ++a) {
        m_Camera.WorldToScreen(originWorld + worldAxes[a] * gizmoAxisLen, vpWidth, vpHeight, endLocal[a]);
    }

    ImGuiIO& io = ImGui::GetIO();
    Vec2 mouseLocal{io.MousePos.x - vpScreenX, io.MousePos.y - vpScreenY};

    // Определяем наведение курсора на ось гизмо
    if (!m_IsDraggingGizmo) {
        m_HoveredGizmoAxis = -1;
        float bestDist = 11.0f; // Радиус захвата оси в пикселях
        for (int a = 0; a < 3; ++a) {
            float d = DistancePointToSegment2D(mouseLocal, originLocal, endLocal[a]);
            if (d < bestDist) {
                bestDist = d;
                m_HoveredGizmoAxis = a;
            }
        }

        if (isViewportHovered && m_HoveredGizmoAxis != -1 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            m_IsDraggingGizmo      = true;
            m_ActiveGizmoAxis      = m_HoveredGizmoAxis;
            m_DragStartPartPos     = selectedPart->position();
            m_DragStartPartSize    = selectedPart->size();
            m_DragStartPartRot     = selectedPart->rotation();
            m_DragStartMouseScreen = mouseLocal;
        }
    } else {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_IsDraggingGizmo = false;
            m_ActiveGizmoAxis = -1;
        } else if (m_ActiveGizmoAxis >= 0 && m_ActiveGizmoAxis < 3) {
            int a = m_ActiveGizmoAxis;
            Vec2 axisDir2D = endLocal[a] - originLocal;
            float axisLenPx = std::hypot(axisDir2D.x, axisDir2D.y);
            if (axisLenPx > 1.0f) {
                axisDir2D = axisDir2D * (1.0f / axisLenPx);
                Vec2 mouseDelta = mouseLocal - m_DragStartMouseScreen;
                float projectedPixels = mouseDelta.x * axisDir2D.x + mouseDelta.y * axisDir2D.y;
                float worldUnitsPerPixel = gizmoAxisLen / axisLenPx;
                float deltaWorld = projectedPixels * worldUnitsPerPixel;

                GizmoOperation op = toolbar.GetGizmoOperation();
                if (op == GizmoOperation::Translate) {
                    if (toolbar.IsSnapEnabled()) {
                        float step = toolbar.GetMoveSnapStep();
                        deltaWorld = std::round(deltaWorld / step) * step;
                    }
                    Vec3 newPos = m_DragStartPartPos + worldAxes[a] * deltaWorld;
                    selectedPart->setPosition(newPos);
                } else if (op == GizmoOperation::Scale) {
                    if (toolbar.IsSnapEnabled()) {
                        float step = toolbar.GetMoveSnapStep();
                        deltaWorld = std::round(deltaWorld / step) * step;
                    }
                    Vec3 newSize = m_DragStartPartSize + worldAxes[a] * deltaWorld;
                    selectedPart->setSize(newSize);
                } else if (op == GizmoOperation::Rotate) {
                    float deltaDeg = projectedPixels * 0.65f;
                    if (toolbar.IsSnapEnabled()) {
                        float snapDeg = toolbar.GetRotateSnapDegrees();
                        deltaDeg = std::round(deltaDeg / snapDeg) * snapDeg;
                    }
                    Vec3 newRot = m_DragStartPartRot + worldAxes[a] * deltaDeg;
                    selectedPart->setRotation(newRot);
                }
            }
        }
    }

    // Отрисовка 3D Gizmo поверх текстуры Viewport через ImDrawList
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 pOrigin(vpScreenX + originLocal.x, vpScreenY + originLocal.y);
    GizmoOperation op = toolbar.GetGizmoOperation();

    for (int a = 0; a < 3; ++a) {
        bool highlighted = (m_ActiveGizmoAxis == a) || (!m_IsDraggingGizmo && m_HoveredGizmoAxis == a);
        ImU32 col = highlighted ? axisHoverColor : axisColors[a];
        ImVec2 pEnd(vpScreenX + endLocal[a].x, vpScreenY + endLocal[a].y);

        drawList->AddLine(pOrigin, pEnd, col, highlighted ? 4.2f : 3.0f);

        if (op == GizmoOperation::Translate) {
            // Стрелки перемещения (Move)
            Vec2 dir = (endLocal[a] - originLocal);
            float l = std::max(std::hypot(dir.x, dir.y), 1.0f);
            dir = dir * (1.0f / l);
            Vec2 perp{-dir.y, dir.x};
            ImVec2 tip = pEnd;
            ImVec2 leftWing(pEnd.x - dir.x * 13.0f + perp.x * 6.0f, pEnd.y - dir.y * 13.0f + perp.y * 6.0f);
            ImVec2 rightWing(pEnd.x - dir.x * 13.0f - perp.x * 6.0f, pEnd.y - dir.y * 13.0f - perp.y * 6.0f);
            drawList->AddTriangleFilled(tip, leftWing, rightWing, col);
        } else if (op == GizmoOperation::Scale) {
            // Кубические маркеры масштаба (Scale)
            drawList->AddRectFilled(ImVec2(pEnd.x - 5.5f, pEnd.y - 5.5f),
                                    ImVec2(pEnd.x + 5.5f, pEnd.y + 5.5f), col, 1.5f);
        } else if (op == GizmoOperation::Rotate) {
            // Кольцевые маркеры вращения (Rotate)
            drawList->AddCircle(pEnd, 7.0f, col, 16, 2.5f);
        }
    }
    drawList->AddCircleFilled(pOrigin, 5.0f, IM_COL32(245, 245, 250, 255));

    return m_IsDraggingGizmo || (m_HoveredGizmoAxis != -1);
}

std::shared_ptr<Scene::Instance> ViewportPanel::RaycastPickPart(
    const std::shared_ptr<Scene::DataModelRoot>& dataModel,
    float mouseLocalX, float mouseLocalY,
    float vpWidth, float vpHeight) const {

    if (!dataModel || !dataModel->workspace()) return nullptr;
    Vec3 rayDir = m_Camera.ScreenToWorldRay(mouseLocalX, mouseLocalY, vpWidth, vpHeight);
    const Vec3& rayOrig = m_Camera.GetPosition();

    std::shared_ptr<Scene::Instance> bestHit = nullptr;
    float closestT = 1e30f;

    for (const auto& child : dataModel->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(child);
        if (!part || part->name() == "Baseplate") continue;
        Vec3 half = part->size() * 0.5f;
        float t = 0.0f;
        if (IntersectRayAABB(rayOrig, rayDir, part->position() - half, part->position() + half, t) && t < closestT) {
            closestT = t;
            bestHit = part;
        }
    }
    return bestHit;
}

void ViewportPanel::OnImGuiRender(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                                  std::shared_ptr<Scene::Instance>& inoutSelected,
                                  ToolbarPanel& toolbar) {
    if (!m_Initialized) {
        InitializeGPU();
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Viewport");

    const bool isHovered = ImGui::IsWindowHovered();
    const bool isFocused = ImGui::IsWindowFocused();

    // Горячие клавиши переключения режимов 3D-манипулятора (когда ПКМ не зажата для полета камеры)
    if ((isHovered || isFocused) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        if (ImGui::IsKeyPressed(ImGuiKey_1)) toolbar.SetGizmoOperation(GizmoOperation::Select);
        if (ImGui::IsKeyPressed(ImGuiKey_W)) toolbar.SetGizmoOperation(GizmoOperation::Translate);
        if (ImGui::IsKeyPressed(ImGuiKey_E)) toolbar.SetGizmoOperation(GizmoOperation::Scale);
        if (ImGui::IsKeyPressed(ImGuiKey_R)) toolbar.SetGizmoOperation(GizmoOperation::Rotate);
    }

    ImVec2 viewSize = ImGui::GetContentRegionAvail();
    std::uint32_t targetW = static_cast<std::uint32_t>(std::max(viewSize.x, 64.0f));
    std::uint32_t targetH = static_cast<std::uint32_t>(std::max(viewSize.y, 64.0f));

    if (targetW != m_Width || targetH != m_Height) {
        RecreateFramebuffer(targetW, targetH);
    }
    m_Camera.SetViewportSize(static_cast<float>(m_Width), static_cast<float>(m_Height));
    m_Camera.OnUpdate(ImGui::GetIO().DeltaTime, isHovered, isFocused, m_IsDraggingGizmo);

    RenderSceneGPU(dataModel, inoutSelected);

    ImVec2 imageScreenPos = ImGui::GetCursorScreenPos();
    ImGui::Image(
        reinterpret_cast<ImTextureID>(static_cast<std::uintptr_t>(m_ResolveColorTex)),
        viewSize,
        ImVec2(0.0f, 1.0f),
        ImVec2(1.0f, 0.0f)
    );

    auto selectedPart = std::dynamic_pointer_cast<Scene::PartInstance>(inoutSelected);
    bool gizmoConsumedClick = RenderAndManipulateImGuizmo(
        selectedPart, toolbar, imageScreenPos.x, imageScreenPos.y, viewSize.x, viewSize.y, isHovered);

    // Выбор детали кликом ЛКМ (если мышь не тянет стрелку Gizmo)
    if (isHovered && !gizmoConsumedClick && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        ImVec2 mousePos = ImGui::GetMousePos();
        float localX = mousePos.x - imageScreenPos.x;
        float localY = mousePos.y - imageScreenPos.y;
        if (auto hit = RaycastPickPart(dataModel, localX, localY, viewSize.x, viewSize.y)) {
            inoutSelected = hit;
        }
    }

    ImGui::SetCursorScreenPos(ImVec2(imageScreenPos.x + 14.0f, imageScreenPos.y + 12.0f));
    ImGui::TextColored(ImVec4(0.92f, 0.95f, 1.0f, 0.90f),
                       "%.1f FPS | RMB+WASD: Fly | [W] Move [E] Scale [R] Rotate | Shadows PCF 5x5 + ACES",
                       ImGui::GetIO().Framerate);

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace SpaceEngine::Editor