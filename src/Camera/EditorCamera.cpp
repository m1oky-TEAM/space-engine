// File: src/Camera/EditorCamera.cpp
#include "EditorCamera.hpp"
#include "../Graphics/ShadowMap.hpp"
#include <algorithm>
#include <cmath>

namespace SpaceEngine::Camera {

namespace {
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
}

EditorCamera::EditorCamera() {
    Reset();
}

bool EditorCamera::IsOrthographic() const {
    return m_Mode == SE_CAM_ORTHO_2D || (m_Mode == SE_CAM_VIDEO_DIORAMA && m_VideoUseOrtho);
}

void EditorCamera::SetMode(SECameraMode mode) {
    m_Mode = mode;
    Reset();
}

void EditorCamera::SetVideoUseOrtho(bool useOrtho) {
    m_VideoUseOrtho = useOrtho;
    RecalculateVectorsAndMatrices();
}

void EditorCamera::Reset() {
    switch (m_Mode) {
        case SE_CAM_PERSPECTIVE_FLY:
            m_Position     = {0.0f, 6.5f, 14.0f};
            m_YawDegrees   = -90.0f;
            m_PitchDegrees = -18.0f;
            m_FovDegrees   = 60.0f;
            m_NearClip     = 0.1f;
            m_FarClip      = 800.0f;
            break;

        case SE_CAM_ORTHO_2D:
            m_Position        = {0.0f, 2.5f, 25.0f};
            m_YawDegrees      = -90.0f;
            m_PitchDegrees    = 0.0f;
            m_OrthoHalfHeight = 7.5f;
            m_NearClip        = 0.1f;
            m_FarClip         = 200.0f;
            break;

        case SE_CAM_VIDEO_DIORAMA:
            m_OrbitTarget     = {0.0f, 2.2f, 0.0f};
            m_OrbitDistance   = 20.0f;
            m_OrbitYawDeg     = 0.0f;
            m_OrbitPitchDeg   = 10.0f;
            m_FovDegrees      = 28.0f;
            m_OrthoHalfHeight = 5.5f;
            m_NearClip        = 0.1f;
            m_FarClip         = 500.0f;
            ApplyOrbitPosition();
            break;

        case SE_CAM_SHOWCASE_ORBIT:
            m_OrbitTarget   = {0.0f, 2.2f, 0.0f};
            m_OrbitDistance = 12.5f;
            m_OrbitYawDeg   = 36.0f;
            m_OrbitPitchDeg = 20.0f;
            m_FovDegrees    = 42.0f;
            m_NearClip      = 0.1f;
            m_FarClip       = 500.0f;
            ApplyOrbitPosition();
            break;
    }
    RecalculateVectorsAndMatrices();
}

void EditorCamera::SetShowcasePreset(SEShowcaseCameraPreset preset) {
    m_OrbitTarget = {0.0f, 2.2f, 0.0f};
    switch (preset) {
        case SE_SHOWCASE_CAM_HERO:
            m_OrbitYawDeg = 36.0f; m_OrbitPitchDeg = 20.0f; m_OrbitDistance = 12.5f; m_FovDegrees = 42.0f;
            break;
        case SE_SHOWCASE_CAM_FRONT:
            m_OrbitYawDeg = 0.0f; m_OrbitPitchDeg = 8.0f; m_OrbitDistance = 12.0f; m_FovDegrees = 38.0f;
            break;
        case SE_SHOWCASE_CAM_SIDE:
            m_OrbitYawDeg = 90.0f; m_OrbitPitchDeg = 10.0f; m_OrbitDistance = 12.0f; m_FovDegrees = 38.0f;
            break;
        case SE_SHOWCASE_CAM_TOP:
            m_OrbitYawDeg = 0.0f; m_OrbitPitchDeg = 78.0f; m_OrbitDistance = 15.0f; m_FovDegrees = 40.0f;
            break;
        case SE_SHOWCASE_CAM_LOW:
            m_OrbitYawDeg = -28.0f; m_OrbitPitchDeg = 4.0f; m_OrbitDistance = 10.5f; m_FovDegrees = 48.0f;
            break;
    }
    ApplyOrbitPosition();
    RecalculateVectorsAndMatrices();
}

void EditorCamera::SetViewportSize(float width, float height) {
    if (width <= 1.0f || height <= 1.0f) return;
    m_AspectRatio = width / height;
    RecalculateVectorsAndMatrices();
}

void EditorCamera::ApplyOrbitPosition() {
    float yawRad   = m_OrbitYawDeg * kDegToRad;
    float pitchRad = m_OrbitPitchDeg * kDegToRad;
    Vec3 offset{
        std::sin(yawRad) * std::cos(pitchRad) * m_OrbitDistance,
        std::sin(pitchRad) * m_OrbitDistance,
        std::cos(yawRad) * std::cos(pitchRad) * m_OrbitDistance
    };
    m_Position = m_OrbitTarget + offset;
    Vec3 dir = (m_OrbitTarget - m_Position).normalized();
    m_Forward = dir;
    m_Right = m_Forward.cross(m_WorldUp).normalized();
    if (m_Right.lengthSq() < 1e-5f) {
        m_Right = {1.0f, 0.0f, 0.0f};
    }
    m_Up = m_Right.cross(m_Forward).normalized();
}

void EditorCamera::OnUpdate(const SECameraInput& input, bool isGizmoDragging) {
    float dt = std::clamp(input.dt, 0.0f, 0.1f);
    bool changed = false;

    if (m_Mode == SE_CAM_SHOWCASE_ORBIT && m_TurntableEnabled && !input.rmbDown && !input.mmbDown && !isGizmoDragging) {
        m_OrbitYawDeg += 18.0f * dt;
        if (m_OrbitYawDeg > 360.0f) m_OrbitYawDeg -= 360.0f;
        ApplyOrbitPosition();
        changed = true;
    }

    if (isGizmoDragging) {
        if (changed) RecalculateVectorsAndMatrices();
        return;
    }

    bool active = (input.viewportHovered != 0 || input.viewportFocused != 0);
    if (!active) {
        if (changed) RecalculateVectorsAndMatrices();
        return;
    }

    if (m_Mode == SE_CAM_ORTHO_2D) {
        // Locked Z orthographic 2D camera: pan X/Y + zoom only
        if (input.viewportHovered && (input.rmbDown || input.mmbDown)) {
            float panScale = (m_OrthoHalfHeight * 2.0f) / 600.0f;
            m_Position.x -= input.mouseDeltaX * panScale;
            m_Position.y += input.mouseDeltaY * panScale;
            changed = true;
        }
        if (input.viewportHovered && std::fabs(input.wheelDelta) > 1e-4f) {
            float zoomFactor = std::pow(0.88f, input.wheelDelta);
            m_OrthoHalfHeight = std::clamp(m_OrthoHalfHeight * zoomFactor, 1.5f, 40.0f);
            changed = true;
        }
        float panSpeed = (input.keyShift ? 18.0f : 9.0f) * dt;
        if (input.keyW) { m_Position.y += panSpeed; changed = true; }
        if (input.keyS) { m_Position.y -= panSpeed; changed = true; }
        if (input.keyD) { m_Position.x += panSpeed; changed = true; }
        if (input.keyA) { m_Position.x -= panSpeed; changed = true; }
        m_Position.z = 25.0f;
        m_YawDegrees = -90.0f;
        m_PitchDegrees = 0.0f;
    } else if (m_Mode == SE_CAM_SHOWCASE_ORBIT || m_Mode == SE_CAM_VIDEO_DIORAMA) {
        if (input.viewportHovered && input.rmbDown) {
            m_OrbitYawDeg   -= input.mouseDeltaX * 0.30f;
            m_OrbitPitchDeg += input.mouseDeltaY * 0.25f;
            m_OrbitPitchDeg  = std::clamp(m_OrbitPitchDeg, -20.0f, 82.0f);
            changed = true;
        }
        if (input.viewportHovered && input.mmbDown) {
            float panScale = (IsOrthographic() ? (m_OrthoHalfHeight * 2.0f) : m_OrbitDistance) * 0.0018f;
            m_OrbitTarget -= m_Right * (input.mouseDeltaX * panScale);
            m_OrbitTarget += m_Up    * (input.mouseDeltaY * panScale);
            changed = true;
        }
        if (input.viewportHovered && std::fabs(input.wheelDelta) > 1e-4f) {
            if (IsOrthographic()) {
                float zoomFactor = std::pow(0.88f, input.wheelDelta);
                m_OrthoHalfHeight = std::clamp(m_OrthoHalfHeight * zoomFactor, 1.5f, 35.0f);
            } else {
                m_OrbitDistance = std::clamp(m_OrbitDistance * std::pow(0.90f, input.wheelDelta), 3.0f, 80.0f);
            }
            changed = true;
        }
        float panSpeed = (input.keyShift ? 14.0f : 7.0f) * dt;
        if (input.keyW) { m_OrbitTarget += m_Up    * panSpeed; changed = true; }
        if (input.keyS) { m_OrbitTarget -= m_Up    * panSpeed; changed = true; }
        if (input.keyD) { m_OrbitTarget += m_Right * panSpeed; changed = true; }
        if (input.keyA) { m_OrbitTarget -= m_Right * panSpeed; changed = true; }
        if (changed) {
            ApplyOrbitPosition();
        }
    } else {
        // Perspective Fly (existing exact non-inverted behavior)
        if (input.viewportHovered && input.rmbDown) {
            m_YawDegrees   += input.mouseDeltaX * m_MouseSensitivity;
            m_PitchDegrees -= input.mouseDeltaY * m_MouseSensitivity;
            m_PitchDegrees  = std::clamp(m_PitchDegrees, -89.0f, 89.0f);
            changed = true;
        }

        RecalculateVectorsAndMatrices();

        if (input.viewportHovered && std::fabs(input.wheelDelta) > 1e-4f) {
            m_Position += m_Forward * (input.wheelDelta * 1.8f);
            changed = true;
        }

        float speed = (input.keyShift ? m_BaseMoveSpeed * 2.4f : m_BaseMoveSpeed) * dt;
        if (input.keyW) { m_Position += m_Forward * speed; changed = true; }
        if (input.keyS) { m_Position -= m_Forward * speed; changed = true; }
        if (input.keyD) { m_Position += m_Right   * speed; changed = true; }
        if (input.keyA) { m_Position -= m_Right   * speed; changed = true; }
        if (input.keyE) { m_Position += m_WorldUp * speed; changed = true; }
        if (input.keyQ) { m_Position -= m_WorldUp * speed; changed = true; }
    }

    if (changed) {
        RecalculateVectorsAndMatrices();
    }
}

void EditorCamera::RecalculateVectorsAndMatrices() {
    if (m_Mode == SE_CAM_SHOWCASE_ORBIT || m_Mode == SE_CAM_VIDEO_DIORAMA) {
        ApplyOrbitPosition();
    } else {
        float yawRad   = m_YawDegrees   * kDegToRad;
        float pitchRad = m_PitchDegrees * kDegToRad;

        Vec3 front{
            std::cos(yawRad) * std::cos(pitchRad),
            std::sin(pitchRad),
            std::sin(yawRad) * std::cos(pitchRad)
        };
        m_Forward = front.normalized();
        m_Right   = m_Forward.cross(m_WorldUp).normalized();
        m_Up      = m_Right.cross(m_Forward).normalized();
    }

    m_ViewMatrix = Graphics::MakeLookAt(m_Position, m_Position + m_Forward, m_Up);

    if (IsOrthographic()) {
        float halfH = std::max(m_OrthoHalfHeight, 0.5f);
        float halfW = halfH * std::max(m_AspectRatio, 0.1f);
        m_ProjMatrix = Graphics::MakeOrtho(-halfW, halfW, -halfH, halfH, m_NearClip, m_FarClip);
    } else {
        m_ProjMatrix = Graphics::MakePerspective(m_FovDegrees * kDegToRad, std::max(m_AspectRatio, 0.1f), m_NearClip, m_FarClip);
    }
}

Mat4 EditorCamera::GetViewProjectionMatrix() const {
    return Graphics::MultiplyMat4(m_ProjMatrix, m_ViewMatrix);
}

void EditorCamera::ScreenToWorldRay(float mouseX, float mouseY, float viewportW, float viewportH,
                                    Vec3& outOrigin, Vec3& outDir) const {
    float ndcX = (2.0f * mouseX) / std::max(viewportW, 1.0f) - 1.0f;
    float ndcY = 1.0f - (2.0f * mouseY) / std::max(viewportH, 1.0f);

    if (IsOrthographic()) {
        float halfH = std::max(m_OrthoHalfHeight, 0.5f);
        float halfW = halfH * std::max(m_AspectRatio, 0.1f);
        outOrigin = m_Position + m_Right * (ndcX * halfW) + m_Up * (ndcY * halfH);
        outDir = m_Forward;
    } else {
        float tanHalfFov = std::tan(m_FovDegrees * 0.5f * kDegToRad);
        outOrigin = m_Position;
        outDir = (m_Forward
                 + m_Right * (ndcX * m_AspectRatio * tanHalfFov)
                 + m_Up    * (ndcY * tanHalfFov)).normalized();
    }
}

Vec3 EditorCamera::ScreenToWorldRay(float mouseX, float mouseY, float viewportW, float viewportH) const {
    Vec3 origin{};
    Vec3 dir{};
    ScreenToWorldRay(mouseX, mouseY, viewportW, viewportH, origin, dir);
    return dir;
}

bool EditorCamera::WorldToScreen(const Vec3& worldPos, float viewportW, float viewportH, Vec2& outScreenPos) const {
    Mat4 vp = GetViewProjectionMatrix();
    Vec4 clip = vp.multiply(Vec4{worldPos, 1.0f});
    if (!IsOrthographic() && clip.w <= 0.05f) return false;
    float invW = (std::fabs(clip.w) > 1e-6f) ? (1.0f / clip.w) : 1.0f;

    float ndcX = clip.x * invW;
    float ndcY = clip.y * invW;

    outScreenPos.x = (ndcX * 0.5f + 0.5f) * viewportW;
    outScreenPos.y = (1.0f - (ndcY * 0.5f + 0.5f)) * viewportH;
    return true;
}

} // namespace SpaceEngine::Camera
