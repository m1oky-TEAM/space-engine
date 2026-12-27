// File: src/Camera/EditorCamera.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include "../../Engine/Core/MathAndVulkanRAII.hpp"

namespace SpaceEngine::Camera {

using namespace SpaceEngine::Core;

class EditorCamera {
public:
    EditorCamera();

    void Reset();
    void SetMode(SECameraMode mode);
    SECameraMode GetMode() const { return m_Mode; }

    void SetVideoUseOrtho(bool useOrtho);
    bool IsVideoOrtho() const { return m_VideoUseOrtho; }

    void SetShowcasePreset(SEShowcaseCameraPreset preset);
    void SetTurntableEnabled(bool enabled) { m_TurntableEnabled = enabled; }
    bool IsTurntableEnabled() const { return m_TurntableEnabled; }

    void SetViewportSize(float width, float height);
    void OnUpdate(const SECameraInput& input, bool isGizmoDragging);

    const Mat4& GetViewMatrix() const { return m_ViewMatrix; }
    const Mat4& GetProjectionMatrix() const { return m_ProjMatrix; }
    Mat4 GetViewProjectionMatrix() const;

    const Vec3& GetPosition() const { return m_Position; }
    const Vec3& GetForward() const { return m_Forward; }
    const Vec3& GetRight() const { return m_Right; }
    const Vec3& GetUp() const { return m_Up; }
    float GetAspectRatio() const { return m_AspectRatio; }
    float GetFovDegrees() const { return m_FovDegrees; }
    float GetOrthoHalfHeight() const { return m_OrthoHalfHeight; }
    bool IsOrthographic() const;

    // Raycast origin & direction from screen coordinates [0..width, 0..height]
    void ScreenToWorldRay(float mouseX, float mouseY, float viewportW, float viewportH,
                          Vec3& outOrigin, Vec3& outDir) const;
    Vec3 ScreenToWorldRay(float mouseX, float mouseY, float viewportW, float viewportH) const;

    bool WorldToScreen(const Vec3& worldPos, float viewportW, float viewportH, Vec2& outScreenPos) const;

private:
    void RecalculateVectorsAndMatrices();
    void ApplyOrbitPosition();

    SECameraMode m_Mode = SE_CAM_PERSPECTIVE_FLY;
    bool m_VideoUseOrtho = false;
    bool m_TurntableEnabled = false;

    Vec3 m_Position{0.0f, 6.5f, 14.0f};
    Vec3 m_Forward{0.0f, 0.0f, -1.0f};
    Vec3 m_Right{1.0f, 0.0f, 0.0f};
    Vec3 m_Up{0.0f, 1.0f, 0.0f};
    const Vec3 m_WorldUp{0.0f, 1.0f, 0.0f};

    // Orbit target for Showcase & Diorama modes
    Vec3  m_OrbitTarget{0.0f, 2.0f, 0.0f};
    float m_OrbitDistance = 14.0f;
    float m_OrbitYawDeg   = 38.0f;
    float m_OrbitPitchDeg = 22.0f;

    float m_YawDegrees   = -90.0f;
    float m_PitchDegrees = -18.0f;
    float m_FovDegrees   = 60.0f;
    float m_AspectRatio  = 16.0f / 9.0f;
    float m_NearClip     = 0.1f;
    float m_FarClip      = 800.0f;
    float m_OrthoHalfHeight = 8.0f;

    float m_MouseSensitivity = 0.22f;
    float m_BaseMoveSpeed    = 12.0f;

    Mat4 m_ViewMatrix = Mat4::identity();
    Mat4 m_ProjMatrix = Mat4::identity();
};

} // namespace SpaceEngine::Camera
