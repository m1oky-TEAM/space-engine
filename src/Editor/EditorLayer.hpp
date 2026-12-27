// File: src/Editor/EditorLayer.hpp
#pragma once

#include "Panels/ExplorerPanel.hpp"
#include "Panels/PropertiesPanel.hpp"
#include "Panels/ViewportPanel.hpp"
#include "Panels/ToolbarPanel.hpp"
#include "../Physics/PhysicsWorld.hpp"
#include "../../Engine/Scene/DataModel/DataModel.hpp"
#include <memory>

namespace SpaceEngine::Editor {

class EditorLayer {
public:
    explicit EditorLayer(std::shared_ptr<Scene::DataModelRoot> dataModel);

    void OnInitialize();
    void OnImGuiRender();

private:
    void BeginFullScreenDockSpace();
    void BuildDefaultStudioDockLayout(unsigned int dockspaceId);

    std::shared_ptr<Scene::DataModelRoot> m_DataModel;
    ExplorerPanel         m_ExplorerPanel;
    PropertiesPanel       m_PropertiesPanel;
    ViewportPanel         m_ViewportPanel;
    ToolbarPanel          m_ToolbarPanel;
    Physics::PhysicsWorld m_PhysicsWorld;
    bool                  m_DockLayoutInitialized = false;
};

} // namespace SpaceEngine::Editor