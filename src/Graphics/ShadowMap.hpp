// File: src/Graphics/ShadowMap.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include "../../Engine/Core/MathAndVulkanRAII.hpp"
#include <cstddef>
#include <cstdint>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <GL/gl.h>

#ifndef APIENTRY
#define APIENTRY
#endif

namespace SpaceEngine::Graphics {

using namespace SpaceEngine::Core;

// OpenGL 3.3 Core constants (no external GL loader dependency required)
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER                    0x8D40
#define GL_READ_FRAMEBUFFER               0x8CA8
#define GL_DRAW_FRAMEBUFFER               0x8CA9
#define GL_RENDERBUFFER                   0x8D41
#define GL_COLOR_ATTACHMENT0              0x8CE0
#define GL_DEPTH_ATTACHMENT               0x8D00
#define GL_DEPTH_COMPONENT24              0x81A6
#define GL_DEPTH_COMPONENT32F             0x8CAC
#define GL_RGBA8                          0x8058
#define GL_RGBA16F                        0x881A
#define GL_R16F                           0x822D
#define GL_RED                            0x1903
#define GL_HALF_FLOAT                     0x140B
#define GL_CLAMP_TO_EDGE                  0x812F
#define GL_CLAMP_TO_BORDER                0x812D
#define GL_TEXTURE_BORDER_COLOR           0x1004
#define GL_TEXTURE_2D_MULTISAMPLE         0x9100
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#define GL_TEXTURE_MAX_ANISOTROPY_EXT     0x84FE
#define GL_ARRAY_BUFFER                   0x8892
#define GL_STATIC_DRAW                    0x88E4
#define GL_DYNAMIC_DRAW                   0x88E8
#define GL_FRAGMENT_SHADER                0x8B30
#define GL_VERTEX_SHADER                  0x8B31
#define GL_COMPILE_STATUS                 0x8B81
#define GL_LINK_STATUS                    0x8B82
#define GL_TEXTURE0                       0x84C0
#define GL_TEXTURE1                       0x84C1
#define GL_TEXTURE2                       0x84C2
#define GL_TEXTURE3                       0x84C3
#define GL_TEXTURE4                       0x84C4
#define GL_TEXTURE5                       0x84C5
#define GL_TEXTURE6                       0x84C6
#define GL_TEXTURE7                       0x84C7
#define GL_FRAMEBUFFER_COMPLETE           0x8CD5
#define GL_MAJOR_VERSION                  0x821B
#define GL_MINOR_VERSION                  0x821C
#endif

using ptrdiff_gl = std::ptrdiff_t;

struct GLProcs {
    void (APIENTRY* GenFramebuffers)(GLsizei, GLuint*) = nullptr;
    void (APIENTRY* DeleteFramebuffers)(GLsizei, const GLuint*) = nullptr;
    void (APIENTRY* BindFramebuffer)(GLenum, GLuint) = nullptr;
    void (APIENTRY* FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint) = nullptr;
    void (APIENTRY* GenRenderbuffers)(GLsizei, GLuint*) = nullptr;
    void (APIENTRY* DeleteRenderbuffers)(GLsizei, const GLuint*) = nullptr;
    void (APIENTRY* BindRenderbuffer)(GLenum, GLuint) = nullptr;
    void (APIENTRY* RenderbufferStorageMultisample)(GLenum, GLsizei, GLenum, GLsizei, GLsizei) = nullptr;
    void (APIENTRY* FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint) = nullptr;
    GLenum (APIENTRY* CheckFramebufferStatus)(GLenum) = nullptr;
    void (APIENTRY* BlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum) = nullptr;

    void (APIENTRY* GenVertexArrays)(GLsizei, GLuint*) = nullptr;
    void (APIENTRY* DeleteVertexArrays)(GLsizei, const GLuint*) = nullptr;
    void (APIENTRY* BindVertexArray)(GLuint) = nullptr;
    void (APIENTRY* GenBuffers)(GLsizei, GLuint*) = nullptr;
    void (APIENTRY* DeleteBuffers)(GLsizei, const GLuint*) = nullptr;
    void (APIENTRY* BindBuffer)(GLenum, GLuint) = nullptr;
    void (APIENTRY* BufferData)(GLenum, ptrdiff_gl, const void*, GLenum) = nullptr;
    void (APIENTRY* EnableVertexAttribArray)(GLuint) = nullptr;
    void (APIENTRY* VertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) = nullptr;

    GLuint (APIENTRY* CreateShader)(GLenum) = nullptr;
    void (APIENTRY* ShaderSource)(GLuint, GLsizei, const char* const*, const GLint*) = nullptr;
    void (APIENTRY* CompileShader)(GLuint) = nullptr;
    void (APIENTRY* GetShaderiv)(GLuint, GLenum, GLint*) = nullptr;
    void (APIENTRY* GetShaderInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
    void (APIENTRY* DeleteShader)(GLuint) = nullptr;
    GLuint (APIENTRY* CreateProgram)() = nullptr;
    void (APIENTRY* AttachShader)(GLuint, GLuint) = nullptr;
    void (APIENTRY* LinkProgram)(GLuint) = nullptr;
    void (APIENTRY* GetProgramiv)(GLuint, GLenum, GLint*) = nullptr;
    void (APIENTRY* GetProgramInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
    void (APIENTRY* UseProgram)(GLuint) = nullptr;
    void (APIENTRY* DeleteProgram)(GLuint) = nullptr;

    GLint (APIENTRY* GetUniformLocation)(GLuint, const char*) = nullptr;
    void (APIENTRY* UniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat*) = nullptr;
    void (APIENTRY* Uniform2f)(GLint, GLfloat, GLfloat) = nullptr;
    void (APIENTRY* Uniform3f)(GLint, GLfloat, GLfloat, GLfloat) = nullptr;
    void (APIENTRY* Uniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
    void (APIENTRY* Uniform3fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void (APIENTRY* Uniform4fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void (APIENTRY* Uniform1fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void (APIENTRY* Uniform1iv)(GLint, GLsizei, const GLint*) = nullptr;
    void (APIENTRY* Uniform1i)(GLint, GLint) = nullptr;
    void (APIENTRY* Uniform1f)(GLint, GLfloat) = nullptr;
    void (APIENTRY* ActiveTexture)(GLenum) = nullptr;
    void (APIENTRY* GenerateMipmap)(GLenum) = nullptr;
    void (APIENTRY* DrawBuffers)(GLsizei, const GLenum*) = nullptr;
    void (APIENTRY* TexImage2DMultisample)(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLboolean) = nullptr;

    bool Initialize(SEGLProcLoader customLoader = nullptr, void* userData = nullptr);
    bool IsValid() const { return GenFramebuffers != nullptr && CreateProgram != nullptr && GenVertexArrays != nullptr; }
};

bool InitializeGLProcs(SEGLProcLoader customLoader, void* userData);
GLProcs& GetGL();

// Matrix & shader utilities
Mat4 MakePerspective(float fovRadians, float aspect, float zNear, float zFar);
Mat4 MakeOrtho(float left, float right, float bottom, float top, float zNear, float zFar);
Mat4 MakeLookAt(const Vec3& eye, const Vec3& center, const Vec3& up);
Mat4 MakeModelMatrix(const Vec3& position, const Vec3& scale);
Mat4 MultiplyMat4(const Mat4& a, const Mat4& b);
GLuint CompileGLSLProgram(const std::string& vertSrc, const std::string& fragSrc, std::string* outError = nullptr);

class ShadowMap {
public:
    static constexpr std::uint32_t kDefaultShadowResolution = 2048;
    static constexpr int kCascadeCount = 2;

    ShadowMap() = default;
    ~ShadowMap();

    ShadowMap(const ShadowMap&) = delete;
    ShadowMap& operator=(const ShadowMap&) = delete;

    bool Initialize(std::uint32_t resolution = kDefaultShadowResolution, std::string* outError = nullptr);
    void Shutdown();
    bool SetResolution(std::uint32_t resolution, std::string* outError = nullptr);

    void BeginShadowPass(int cascadeIndex = 0);
    void EndShadowPass(std::uint32_t restoreViewportW, std::uint32_t restoreViewportH, GLuint restoreFBO = 0);

    void SetLightDirection(const Vec3& dir);
    void UpdateLightFromClockTime(float clockTimeHours);
    void UpdateLightSpaceMatrix(const Vec3& sceneCenter, float nearRadius = 24.0f, float farRadius = 95.0f);

    std::uint32_t GetResolution() const { return m_Resolution; }
    GLuint GetDepthTextureID(int cascadeIndex = 0) const {
        return m_DepthTextures[cascadeIndex == 1 ? 1 : 0];
    }
    GLuint GetDepthShaderProgram() const { return m_DepthShaderProgram; }
    GLint GetDepthLightSpaceLoc() const { return m_LocLightSpace; }
    GLint GetDepthModelLoc() const { return m_LocModel; }
    const Mat4& GetLightSpaceMatrix(int cascadeIndex = 0) const {
        return m_LightSpaceMatrices[cascadeIndex == 1 ? 1 : 0];
    }
    float GetCascadeSplitDistance() const { return m_CascadeSplitDist; }
    Vec3 GetLightDirection() const { return m_LightDirection; }

private:
    bool AllocateDepthBuffers(std::uint32_t resolution);
    Mat4 BuildSnappedOrthoMatrix(const Vec3& sceneCenter, float orthoRadius) const;

    std::uint32_t m_Resolution = kDefaultShadowResolution;
    GLuint m_FBOs[kCascadeCount] = {0, 0};
    GLuint m_DepthTextures[kCascadeCount] = {0, 0};
    GLuint m_DepthShaderProgram = 0;
    GLint m_LocLightSpace = -1;
    GLint m_LocModel = -1;
    Vec3 m_LightDirection = Vec3{-0.3f, -1.0f, -0.4f}.normalized();
    Mat4 m_LightSpaceMatrices[kCascadeCount] = { Mat4::identity(), Mat4::identity() };
    float m_CascadeSplitDist = 22.0f;
};

} // namespace SpaceEngine::Graphics
