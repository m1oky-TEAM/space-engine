// File: src/Graphics/ShadowMap.cpp
#include "ShadowMap.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

#if !defined(_WIN32)
#include <dlfcn.h>
#endif

namespace SpaceEngine::Graphics {

namespace {

GLProcs g_GLProcsInstance;
bool g_GLProcsLoaded = false;

void* DefaultSystemGLLoader(const char* name, void*) {
#ifdef _WIN32
    void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
    if (p == nullptr || p == reinterpret_cast<void*>(0x1) ||
        p == reinterpret_cast<void*>(0x2) || p == reinterpret_cast<void*>(0x3) ||
        p == reinterpret_cast<void*>(-1)) {
        static HMODULE glModule = GetModuleHandleA("opengl32.dll");
        if (!glModule) glModule = LoadLibraryA("opengl32.dll");
        if (glModule) {
            p = reinterpret_cast<void*>(GetProcAddress(glModule, name));
        }
    }
    return p;
#else
    return dlsym(RTLD_DEFAULT, name);
#endif
}

template <typename FnPtr>
void LoadGLProc(FnPtr& target, SEGLProcLoader loader, void* userData, const char* name) {
    void* raw = loader ? loader(name, userData) : nullptr;
    if (!raw) {
        raw = DefaultSystemGLLoader(name, nullptr);
    }
    target = reinterpret_cast<FnPtr>(raw);
}

} // namespace

bool InitializeGLProcs(SEGLProcLoader customLoader, void* userData) {
    g_GLProcsLoaded = g_GLProcsInstance.Initialize(customLoader, userData);
    return g_GLProcsLoaded;
}

GLProcs& GetGL() {
    if (!g_GLProcsLoaded) {
        g_GLProcsLoaded = g_GLProcsInstance.Initialize(nullptr, nullptr);
    }
    return g_GLProcsInstance;
}

bool GLProcs::Initialize(SEGLProcLoader customLoader, void* userData) {
    LoadGLProc(GenFramebuffers,                customLoader, userData, "glGenFramebuffers");
    LoadGLProc(DeleteFramebuffers,             customLoader, userData, "glDeleteFramebuffers");
    LoadGLProc(BindFramebuffer,                customLoader, userData, "glBindFramebuffer");
    LoadGLProc(FramebufferTexture2D,           customLoader, userData, "glFramebufferTexture2D");
    LoadGLProc(GenRenderbuffers,               customLoader, userData, "glGenRenderbuffers");
    LoadGLProc(DeleteRenderbuffers,            customLoader, userData, "glDeleteRenderbuffers");
    LoadGLProc(BindRenderbuffer,               customLoader, userData, "glBindRenderbuffer");
    LoadGLProc(RenderbufferStorageMultisample, customLoader, userData, "glRenderbufferStorageMultisample");
    LoadGLProc(FramebufferRenderbuffer,        customLoader, userData, "glFramebufferRenderbuffer");
    LoadGLProc(CheckFramebufferStatus,         customLoader, userData, "glCheckFramebufferStatus");
    LoadGLProc(BlitFramebuffer,                customLoader, userData, "glBlitFramebuffer");

    LoadGLProc(GenVertexArrays,                customLoader, userData, "glGenVertexArrays");
    LoadGLProc(DeleteVertexArrays,             customLoader, userData, "glDeleteVertexArrays");
    LoadGLProc(BindVertexArray,                customLoader, userData, "glBindVertexArray");
    LoadGLProc(GenBuffers,                     customLoader, userData, "glGenBuffers");
    LoadGLProc(DeleteBuffers,                  customLoader, userData, "glDeleteBuffers");
    LoadGLProc(BindBuffer,                     customLoader, userData, "glBindBuffer");
    LoadGLProc(BufferData,                     customLoader, userData, "glBufferData");
    LoadGLProc(EnableVertexAttribArray,        customLoader, userData, "glEnableVertexAttribArray");
    LoadGLProc(VertexAttribPointer,            customLoader, userData, "glVertexAttribPointer");

    LoadGLProc(CreateShader,                   customLoader, userData, "glCreateShader");
    LoadGLProc(ShaderSource,                   customLoader, userData, "glShaderSource");
    LoadGLProc(CompileShader,                  customLoader, userData, "glCompileShader");
    LoadGLProc(GetShaderiv,                    customLoader, userData, "glGetShaderiv");
    LoadGLProc(GetShaderInfoLog,               customLoader, userData, "glGetShaderInfoLog");
    LoadGLProc(DeleteShader,                   customLoader, userData, "glDeleteShader");
    LoadGLProc(CreateProgram,                  customLoader, userData, "glCreateProgram");
    LoadGLProc(AttachShader,                   customLoader, userData, "glAttachShader");
    LoadGLProc(LinkProgram,                    customLoader, userData, "glLinkProgram");
    LoadGLProc(GetProgramiv,                   customLoader, userData, "glGetProgramiv");
    LoadGLProc(GetProgramInfoLog,              customLoader, userData, "glGetProgramInfoLog");
    LoadGLProc(UseProgram,                     customLoader, userData, "glUseProgram");
    LoadGLProc(DeleteProgram,                  customLoader, userData, "glDeleteProgram");

    LoadGLProc(GetUniformLocation,             customLoader, userData, "glGetUniformLocation");
    LoadGLProc(UniformMatrix4fv,               customLoader, userData, "glUniformMatrix4fv");
    LoadGLProc(Uniform2f,                      customLoader, userData, "glUniform2f");
    LoadGLProc(Uniform3f,                      customLoader, userData, "glUniform3f");
    LoadGLProc(Uniform4f,                      customLoader, userData, "glUniform4f");
    LoadGLProc(Uniform3fv,                     customLoader, userData, "glUniform3fv");
    LoadGLProc(Uniform4fv,                     customLoader, userData, "glUniform4fv");
    LoadGLProc(Uniform1fv,                     customLoader, userData, "glUniform1fv");
    LoadGLProc(Uniform1iv,                     customLoader, userData, "glUniform1iv");
    LoadGLProc(Uniform1i,                      customLoader, userData, "glUniform1i");
    LoadGLProc(Uniform1f,                      customLoader, userData, "glUniform1f");
    LoadGLProc(ActiveTexture,                  customLoader, userData, "glActiveTexture");
    LoadGLProc(GenerateMipmap,                 customLoader, userData, "glGenerateMipmap");
    LoadGLProc(DrawBuffers,                    customLoader, userData, "glDrawBuffers");
    LoadGLProc(TexImage2DMultisample,          customLoader, userData, "glTexImage2DMultisample");

    return IsValid();
}

Mat4 MultiplyMat4(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            r.m[col * 4 + row] =
                a.m[0 * 4 + row] * b.m[col * 4 + 0] +
                a.m[1 * 4 + row] * b.m[col * 4 + 1] +
                a.m[2 * 4 + row] * b.m[col * 4 + 2] +
                a.m[3 * 4 + row] * b.m[col * 4 + 3];
        }
    }
    return r;
}

Mat4 MakePerspective(float fovRadians, float aspect, float zNear, float zFar) {
    Mat4 res{};
    float tanHalf = std::tan(fovRadians * 0.5f);
    res.m[0]  = 1.0f / (aspect * tanHalf);
    res.m[5]  = 1.0f / tanHalf;
    res.m[10] = -(zFar + zNear) / (zFar - zNear);
    res.m[11] = -1.0f;
    res.m[14] = -(2.0f * zFar * zNear) / (zFar - zNear);
    return res;
}

Mat4 MakeOrtho(float left, float right, float bottom, float top, float zNear, float zFar) {
    Mat4 res = Mat4::identity();
    res.m[0]  = 2.0f / (right - left);
    res.m[5]  = 2.0f / (top - bottom);
    res.m[10] = -2.0f / (zFar - zNear);
    res.m[12] = -(right + left) / (right - left);
    res.m[13] = -(top + bottom) / (top - bottom);
    res.m[14] = -(zFar + zNear) / (zFar - zNear);
    return res;
}

Mat4 MakeLookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
    Vec3 f = (center - eye).normalized();
    Vec3 s = f.cross(up).normalized();
    if (s.lengthSq() < 1e-6f) {
        s = Vec3{1.0f, 0.0f, 0.0f};
    }
    Vec3 u = s.cross(f);

    Mat4 res = Mat4::identity();
    res.m[0] = s.x;  res.m[4] = s.y;  res.m[8]  = s.z;
    res.m[1] = u.x;  res.m[5] = u.y;  res.m[9]  = u.z;
    res.m[2] = -f.x; res.m[6] = -f.y; res.m[10] = -f.z;
    res.m[12] = -s.dot(eye);
    res.m[13] = -u.dot(eye);
    res.m[14] = f.dot(eye);
    return res;
}

Mat4 MakeModelMatrix(const Vec3& position, const Vec3& scale) {
    Mat4 res = Mat4::identity();
    res.m[0]  = scale.x;
    res.m[5]  = scale.y;
    res.m[10] = scale.z;
    res.m[12] = position.x;
    res.m[13] = position.y;
    res.m[14] = position.z;
    return res;
}

GLuint CompileGLSLProgram(const std::string& vertSrc, const std::string& fragSrc, std::string* outError) {
    auto& gl = GetGL();
    if (!gl.IsValid()) {
        if (outError) *outError = "OpenGL 3.3 procedures not initialized";
        return 0;
    }

    auto compileStage = [&](GLenum type, const std::string& src, const char* label) -> GLuint {
        GLuint s = gl.CreateShader(type);
        const char* ptr = src.c_str();
        gl.ShaderSource(s, 1, &ptr, nullptr);
        gl.CompileShader(s);
        GLint ok = 0;
        gl.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024]{};
            gl.GetShaderInfoLog(s, sizeof(log), nullptr, log);
            std::string err = std::string(label) + " shader compile error: " + log;
            std::cerr << "[SpaceEngine] " << err << "\n";
            if (outError) *outError = err;
            gl.DeleteShader(s);
            return 0;
        }
        return s;
    };

    GLuint vs = compileStage(GL_VERTEX_SHADER, vertSrc, "Vertex");
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragSrc, "Fragment");
    if (!vs || !fs) {
        if (vs) gl.DeleteShader(vs);
        if (fs) gl.DeleteShader(fs);
        return 0;
    }

    GLuint prog = gl.CreateProgram();
    gl.AttachShader(prog, vs);
    gl.AttachShader(prog, fs);
    gl.LinkProgram(prog);
    gl.DeleteShader(vs);
    gl.DeleteShader(fs);

    GLint linked = 0;
    gl.GetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024]{};
        gl.GetProgramInfoLog(prog, sizeof(log), nullptr, log);
        std::string err = std::string("Program link error: ") + log;
        std::cerr << "[SpaceEngine] " << err << "\n";
        if (outError) *outError = err;
        gl.DeleteProgram(prog);
        return 0;
    }

    return prog;
}

// ======================= ShadowMap Implementation =======================

ShadowMap::~ShadowMap() {
    Shutdown();
}

void ShadowMap::Shutdown() {
    auto& gl = GetGL();
    for (int i = 0; i < kCascadeCount; ++i) {
        if (m_DepthTextures[i]) {
            glDeleteTextures(1, &m_DepthTextures[i]);
            m_DepthTextures[i] = 0;
        }
        if (m_FBOs[i] && gl.DeleteFramebuffers) {
            gl.DeleteFramebuffers(1, &m_FBOs[i]);
            m_FBOs[i] = 0;
        }
    }
    if (m_DepthShaderProgram && gl.DeleteProgram) {
        gl.DeleteProgram(m_DepthShaderProgram);
        m_DepthShaderProgram = 0;
    }
    m_LocLightSpace = -1;
    m_LocModel = -1;
}

bool ShadowMap::AllocateDepthBuffers(std::uint32_t resolution) {
    auto& gl = GetGL();
    if (!gl.IsValid()) return false;

    resolution = std::clamp(resolution, 512u, 4096u);
    m_Resolution = resolution;

    for (int i = 0; i < kCascadeCount; ++i) {
        if (m_DepthTextures[i]) {
            glDeleteTextures(1, &m_DepthTextures[i]);
            m_DepthTextures[i] = 0;
        }
        if (m_FBOs[i]) {
            gl.DeleteFramebuffers(1, &m_FBOs[i]);
            m_FBOs[i] = 0;
        }

        gl.GenFramebuffers(1, &m_FBOs[i]);
        glGenTextures(1, &m_DepthTextures[i]);
        glBindTexture(GL_TEXTURE_2D, m_DepthTextures[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24,
                     static_cast<GLsizei>(m_Resolution), static_cast<GLsizei>(m_Resolution), 0,
                     GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        const float borderCol[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderCol);

        gl.BindFramebuffer(GL_FRAMEBUFFER, m_FBOs[i]);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_DepthTextures[i], 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        GLenum status = gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            return false;
        }
    }
    return true;
}

bool ShadowMap::Initialize(std::uint32_t resolution, std::string* outError) {
    Shutdown();
    if (!AllocateDepthBuffers(resolution)) {
        if (outError) *outError = "Failed to create cascaded shadow map framebuffers";
        return false;
    }

    const char* depthVert = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uLightSpaceMatrix;
uniform mat4 uModel;
void main() {
    gl_Position = uLightSpaceMatrix * uModel * vec4(aPos, 1.0);
})";

    const char* depthFrag = R"(#version 330 core
void main() {
})";

    m_DepthShaderProgram = CompileGLSLProgram(depthVert, depthFrag, outError);
    if (!m_DepthShaderProgram) {
        Shutdown();
        return false;
    }

    auto& gl = GetGL();
    m_LocLightSpace = gl.GetUniformLocation(m_DepthShaderProgram, "uLightSpaceMatrix");
    m_LocModel = gl.GetUniformLocation(m_DepthShaderProgram, "uModel");

    UpdateLightSpaceMatrix({0.0f, 0.0f, 0.0f}, 24.0f, 95.0f);
    return true;
}

bool ShadowMap::SetResolution(std::uint32_t resolution, std::string* outError) {
    if (resolution == m_Resolution && m_FBOs[0] != 0 && m_DepthTextures[0] != 0) {
        return true;
    }
    if (!AllocateDepthBuffers(resolution)) {
        if (outError) *outError = "Failed to resize cascaded shadow map framebuffers";
        return false;
    }
    return true;
}

void ShadowMap::SetLightDirection(const Vec3& dir) {
    if (dir.lengthSq() > 1e-5f) {
        m_LightDirection = dir.normalized();
    }
}

void ShadowMap::UpdateLightFromClockTime(float clockTimeHours) {
    // Map [0..24] clock time smoothly to directional sunlight vector, preserving
    // classic (-0.3, -1.0, -0.4) feel around default 14.5h
    float t = std::clamp(clockTimeHours, 0.0f, 24.0f);
    float sunAngle = ((t - 6.0f) / 12.0f) * 3.14159265f;
    float elevation = std::max(std::sin(sunAngle), 0.22f);
    float azimuthX = -std::cos(sunAngle) * 0.55f;
    float azimuthZ = -0.42f;
    m_LightDirection = Vec3{azimuthX, -elevation, azimuthZ}.normalized();
}

Mat4 ShadowMap::BuildSnappedOrthoMatrix(const Vec3& sceneCenter, float orthoRadius) const {
    const float dist = orthoRadius * 2.2f + 25.0f;
    Vec3 lightPos = sceneCenter - m_LightDirection * dist;
    Mat4 lightView = MakeLookAt(lightPos, sceneCenter, {0.0f, 1.0f, 0.0f});

    // Snap world origin into shadow texel increments to eliminate shadow swimming
    const float texelSize = (2.0f * orthoRadius) / static_cast<float>(std::max(m_Resolution, 1u));
    float cx = lightView.m[12];
    float cy = lightView.m[13];
    lightView.m[12] = std::floor(cx / texelSize) * texelSize;
    lightView.m[13] = std::floor(cy / texelSize) * texelSize;

    Mat4 lightProj = MakeOrtho(-orthoRadius, orthoRadius, -orthoRadius, orthoRadius, 1.0f, dist * 2.2f);
    return MultiplyMat4(lightProj, lightView);
}

void ShadowMap::UpdateLightSpaceMatrix(const Vec3& sceneCenter, float nearRadius, float farRadius) {
    m_CascadeSplitDist = nearRadius * 0.90f;
    m_LightSpaceMatrices[0] = BuildSnappedOrthoMatrix(sceneCenter, nearRadius);
    m_LightSpaceMatrices[1] = BuildSnappedOrthoMatrix(sceneCenter, farRadius);
}

void ShadowMap::BeginShadowPass(int cascadeIndex) {
    const int idx = (cascadeIndex == 1) ? 1 : 0;
    auto& gl = GetGL();
    glViewport(0, 0, static_cast<GLsizei>(m_Resolution), static_cast<GLsizei>(m_Resolution));
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_FBOs[idx]);
    glEnable(GL_DEPTH_TEST);
    glClear(GL_DEPTH_BUFFER_BIT);
    gl.UseProgram(m_DepthShaderProgram);
    if (m_LocLightSpace >= 0) {
        gl.UniformMatrix4fv(m_LocLightSpace, 1, GL_FALSE, m_LightSpaceMatrices[idx].m.data());
    }
}

void ShadowMap::EndShadowPass(std::uint32_t restoreViewportW, std::uint32_t restoreViewportH, GLuint restoreFBO) {
    auto& gl = GetGL();
    gl.BindFramebuffer(GL_FRAMEBUFFER, restoreFBO);
    glViewport(0, 0, static_cast<GLsizei>(restoreViewportW), static_cast<GLsizei>(restoreViewportH));
}

} // namespace SpaceEngine::Graphics
