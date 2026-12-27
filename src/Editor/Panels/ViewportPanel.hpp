// File: src/Editor/Panels/ViewportPanel.hpp
#pragma once

#include "../../../Engine/Core/MathAndVulkanRAII.hpp"
#include "../../../Engine/Scene/DataModel/DataModel.hpp"
#include "../../Graphics/ShadowMap.hpp"
#include "../../Camera/EditorCamera.hpp"
#include "ToolbarPanel.hpp"
#include <memory>
#include <cstdint>
#include <string>

namespace SpaceEngine::Editor {

class ViewportPanel {
public:
    ViewportPanel() = default;
    ~ViewportPanel();

    void InitializeGPU();
    void RecreateFramebuffer(std::uint32_t width, std::uint32_t height);

    void OnImGuiRender(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                       std::shared_ptr<Scene::Instance>& inoutSelected,
                       ToolbarPanel& toolbar);

    std::shared_ptr<Scene::PartInstance> SpawnPartInFrontOfCamera(
        const std::shared_ptr<Scene::DataModelRoot>& dataModel,
        const std::string& shapeName);

    Camera::EditorCamera& GetCamera() { return m_Camera; }

private:
    void RenderSceneGPU(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                        const std::shared_ptr<Scene::Instance>& selectedInstance);
    void DrawSceneGeometry(GLuint activeProgram,
                           const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                           const std::shared_ptr<Scene::Instance>& selectedInstance,
                           bool isShadowPass);

    // Отрисовка и интерактивная манипуляция 3D Gizmo (Move / Scale / Rotate) поверх FBO текстуры
    bool RenderAndManipulateImGuizmo(const std::shared_ptr<Scene::PartInstance>& selectedPart,
                                     ToolbarPanel& toolbar,
                                     float vpScreenX, float vpScreenY,
                                     float vpWidth, float vpHeight,
                                     bool isViewportHovered);

    std::shared_ptr<Scene::Instance> RaycastPickPart(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                                                     float mouseLocalX, float mouseLocalY,
                                                     float vpWidth, float vpHeight) const;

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

    // Геометрия примитивов (Cube, Sphere, Cylinder, Wedge)
    GLuint m_CubeVAO = 0,     m_CubeVBO = 0;     GLsizei m_CubeVertCount = 0;
    GLuint m_SphereVAO = 0,   m_SphereVBO = 0;   GLsizei m_SphereVertCount = 0;
    GLuint m_CylinderVAO = 0, m_CylinderVBO = 0; GLsizei m_CylinderVertCount = 0;
    GLuint m_WedgeVAO = 0,    m_WedgeVBO = 0;    GLsizei m_WedgeVertCount = 0;
    GLuint m_QuadVAO = 0,     m_QuadVBO = 0;

    Graphics::ShadowMap  m_ShadowMap;
    Camera::EditorCamera m_Camera;

    // Состояние захвата оси 3D-манипулятора Gizmo (-1 = нет, 0 = X, 1 = Y, 2 = Z)
    int  m_ActiveGizmoAxis = -1;
    int  m_HoveredGizmoAxis = -1;
    bool m_IsDraggingGizmo = false;
    Core::Vec3 m_DragStartPartPos;
    Core::Vec3 m_DragStartPartSize;
    Core::Vec3 m_DragStartPartRot;
    Core::Vec2 m_DragStartMouseScreen;
    std::uint64_t m_SpawnCounter = 2000;
};

} // namespace SpaceEngine::Editor