// File: src/Editor/Panels/PropertiesPanel.hpp
#pragma once

#include "../../../Engine/Scene/DataModel/DataModel.hpp"
#include <memory>
#include <string>

namespace SpaceEngine::Editor {

class PropertiesPanel {
public:
    PropertiesPanel() = default;

    void OnImGuiRender(const std::shared_ptr<Scene::Instance>& selectedInstance);

private:
    static bool DrawVec3Control(const std::string& label, Core::Vec3& values, float resetValue = 0.0f);
};

} // namespace SpaceEngine::Editor