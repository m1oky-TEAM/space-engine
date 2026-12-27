// File: src/Editor/EditorLayer.cpp
#include "EditorLayer.hpp"
#include "Theme/StudioTheme.hpp"
#include <imgui.h>
#include <imgui_internal.h>

namespace SpaceEngine::Editor {

EditorLayer::EditorLayer(std::shared_ptr<Scene::DataModelRoot> dataModel)
    : m_DataModel(std::move(dataModel)), m_ExplorerPanel(m_DataModel) {}

void EditorLayer::OnInitialize() {
    StudioTheme::LoadSmoothFontAndApplyTheme();

    // Создаем стартовый демонстрационный куб на сцене, чтобы сразу увидеть его глубокую тень и 3D-гизмо
    auto starterCube = m_ViewportPanel.SpawnPartInFrontOfCamera(m_DataModel, "Cube");
    if (starterCube) {
        starterCube->setPosition({0.0f, 2.5f, 0.0f});
        m_ExplorerPanel.SetSelectedInstance(starterCube);
    }
}

void EditorLayer::BuildDefaultStudioDockLayout(unsigned int dockspaceId) {
    ImGuiViewport* viewport = ImGui::GetMainViewport();

    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, viewport->WorkSize);

    ImGuiID dockMainId = dockspaceId;
    ImGuiID dockTopToolbarId = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Up, 0.07f, nullptr, &dockMainId);
    ImGuiID dockRightExplorerId = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Right, 0.25f, nullptr, &dockMainId);
    ImGuiID dockRightPropsId = ImGui::DockBuilderSplitNode(dockRightExplorerId, ImGuiDir_Down, 0.54f, nullptr, &dockRightExplorerId);

    ImGui::DockBuilderDockWindow("Toolbar",    dockTopToolbarId);
    ImGui::DockBuilderDockWindow("Viewport",   dockMainId);
    ImGui::DockBuilderDockWindow("Explorer",   dockRightExplorerId);
    ImGui::DockBuilderDockWindow("Properties", dockRightPropsId);

    ImGui::DockBuilderFinish(dockspaceId);
}

void EditorLayer::BeginFullScreenDockSpace() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags hostFlags = ImGuiWindowFlags_MenuBar |
                                 ImGuiWindowFlags_NoDocking |
                                 ImGuiWindowFlags_NoTitleBar |
                                 ImGuiWindowFlags_NoCollapse |
                                 ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus |
                                 ImGuiWindowFlags_NoNavFocus;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    ImGui::Begin("SpaceEngineMainDockHost", nullptr, hostFlags);
    ImGui::PopStyleVar(3);

    if (ImGui::BeginMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Reset Camera")) {
                m_ViewportPanel.GetCamera().Reset();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Insert")) {
            if (ImGui::MenuItem("Cube"))     m_ExplorerPanel.SetSelectedInstance(m_ViewportPanel.SpawnPartInFrontOfCamera(m_DataModel, "Cube"));
            if (ImGui::MenuItem("Sphere"))   m_ExplorerPanel.SetSelectedInstance(m_ViewportPanel.SpawnPartInFrontOfCamera(m_DataModel, "Sphere"));
            if (ImGui::MenuItem("Cylinder")) m_ExplorerPanel.SetSelectedInstance(m_ViewportPanel.SpawnPartInFrontOfCamera(m_DataModel, "Cylinder"));
            if (ImGui::MenuItem("Wedge"))    m_ExplorerPanel.SetSelectedInstance(m_ViewportPanel.SpawnPartInFrontOfCamera(m_DataModel, "Wedge"));
            ImGui::EndMenu();
        }
        ImGui::EndMenuBar();
    }

    ImGuiID dockspaceId = ImGui::GetID("SpaceEngineStudioDockSpace");
    if (!m_DockLayoutInitialized) {
        BuildDefaultStudioDockLayout(dockspaceId);
        m_DockLayoutInitialized = true;
    }

    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);
    ImGui::End();
}

void EditorLayer::OnImGuiRender() {
    // 1. Шаг физического солвера (60 Гц), если нажата кнопка Play
    if (m_ToolbarPanel.GetSimulationState() == SimulationState::Play) {
        m_PhysicsWorld.StepSimulation(m_DataModel, ImGui::GetIO().DeltaTime);
    }

    BeginFullScreenDockSpace();

    auto selected = m_ExplorerPanel.GetSelectedInstance();

    // 2. Верхний Ribbon Toolbar
    m_ToolbarPanel.OnImGuiRender(
        m_DataModel,
        selected,
        [this](const std::string& shapeName) {
            auto spawned = m_ViewportPanel.SpawnPartInFrontOfCamera(m_DataModel, shapeName);
            if (spawned) m_ExplorerPanel.SetSelectedInstance(spawned);
        },
        [this](SimulationState newState) {
            if (newState == SimulationState::Play) {
                m_PhysicsWorld.CaptureInitialState(m_DataModel);
            } else if (newState == SimulationState::Edit) {
                m_PhysicsWorld.RestoreInitialState(m_DataModel);
            }
        }
    );

    // 3. Панель иерархии Explorer
    m_ExplorerPanel.OnImGuiRender();
    selected = m_ExplorerPanel.GetSelectedInstance();

    // 4. Вьюпорт с FBO + 3D Gizmo
    m_ViewportPanel.OnImGuiRender(m_DataModel, selected, m_ToolbarPanel);
    if (selected != m_ExplorerPanel.GetSelectedInstance()) {
        m_ExplorerPanel.SetSelectedInstance(selected);
    }

    // 5. Панель свойств Properties
    m_PropertiesPanel.OnImGuiRender(selected);
}

} // namespace SpaceEngine::Editor