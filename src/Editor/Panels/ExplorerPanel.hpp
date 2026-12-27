// File: src/Editor/Panels/ExplorerPanel.hpp
#pragma once

#include "../../../Engine/Scene/DataModel/DataModel.hpp"
#include <memory>
#include <string>

namespace SpaceEngine::Editor {

class ExplorerPanel {
public:
    ExplorerPanel() = default;
    explicit ExplorerPanel(std::shared_ptr<Scene::DataModelRoot> root);

    void SetContext(std::shared_ptr<Scene::DataModelRoot> root);
    void OnImGuiRender();

    std::shared_ptr<Scene::Instance> GetSelectedInstance() const { return m_SelectedInstance; }
    void SetSelectedInstance(std::shared_ptr<Scene::Instance> instance) { m_SelectedInstance = std::move(instance); }

    std::shared_ptr<Scene::PartInstance> SpawnNewPartInWorkspace();

private:
    void DrawNodeRecursive(const std::shared_ptr<Scene::Instance>& node);
    static void DrawClassBadge(const std::string& className);

    std::shared_ptr<Scene::DataModelRoot> m_DataModelRoot;
    std::shared_ptr<Scene::Instance> m_SelectedInstance;
    char m_SearchFilter[128] = "";
    std::uint64_t m_NextDynamicUuid = 1000;
};

} // namespace SpaceEngine::Editor