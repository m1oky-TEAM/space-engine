// File: src/Editor/Panels/ExplorerPanel.cpp
#include "ExplorerPanel.hpp"
#include <imgui.h>
#include <algorithm>
#include <cctype>

namespace SpaceEngine::Editor {

ExplorerPanel::ExplorerPanel(std::shared_ptr<Scene::DataModelRoot> root)
    : m_DataModelRoot(std::move(root)) {}

void ExplorerPanel::SetContext(std::shared_ptr<Scene::DataModelRoot> root) {
    m_DataModelRoot = std::move(root);
}

std::shared_ptr<Scene::PartInstance> ExplorerPanel::SpawnNewPartInWorkspace() {
    if (!m_DataModelRoot || !m_DataModelRoot->workspace()) return nullptr;

    std::uint64_t id = m_NextDynamicUuid++;
    auto part = std::make_shared<Scene::PartInstance>("Part_" + std::to_string(id - 999), id);
    float offset = static_cast<float>((id - 1000) % 5) * 3.0f - 6.0f;
    part->setPosition({offset, 1.0f, 0.0f});
    part->setSize({2.0f, 2.0f, 2.0f});
    part->setProperty("Color", Core::Vec3{0.22f, 0.58f, 0.92f});
    part->setParent(m_DataModelRoot->workspace());
    m_SelectedInstance = part;
    return part;
}

void ExplorerPanel::DrawClassBadge(const std::string& className) {
    ImVec4 badgeColor(0.60f, 0.60f, 0.65f, 1.0f);
    const char* badgeText = "[I]";

    if (className == "Workspace") {
        badgeColor = ImVec4(0.25f, 0.72f, 0.98f, 1.0f);
        badgeText  = "[W]";
    } else if (className == "Part") {
        badgeColor = ImVec4(0.98f, 0.68f, 0.22f, 1.0f);
        badgeText  = "[P]";
    } else if (className == "Lighting") {
        badgeColor = ImVec4(0.98f, 0.88f, 0.25f, 1.0f);
        badgeText  = "[L]";
    } else if (className == "ReplicatedStorage") {
        badgeColor = ImVec4(0.68f, 0.45f, 0.98f, 1.0f);
        badgeText  = "[R]";
    } else if (className == "Players") {
        badgeColor = ImVec4(0.32f, 0.88f, 0.52f, 1.0f);
        badgeText  = "[U]";
    }

    ImGui::TextColored(badgeColor, "%s", badgeText);
    ImGui::SameLine(0.0f, 6.0f);
}

void ExplorerPanel::OnImGuiRender() {
    ImGui::Begin("Explorer");

    // Строка поиска по объектам сцены + кнопка быстрого добавления Part
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 72.0f);
    ImGui::InputTextWithHint("##ExplorerSearch", "Filter Workspace...", m_SearchFilter, sizeof(m_SearchFilter));
    ImGui::SameLine();
    if (ImGui::Button("+ Part", ImVec2(64.0f, 0.0f))) {
        SpawnNewPartInWorkspace();
    }

    ImGui::Separator();

    ImGui::BeginChild("ExplorerTreeScroll", ImVec2(0, 0), false);
    if (m_DataModelRoot) {
        for (const auto& serviceNode : m_DataModelRoot->children()) {
            DrawNodeRecursive(serviceNode);
        }
    }
    ImGui::EndChild();

    ImGui::End();
}

void ExplorerPanel::DrawNodeRecursive(const std::shared_ptr<Scene::Instance>& node) {
    if (!node) return;

    // Фильтрация по строке поиска
    std::string filterStr(m_SearchFilter);
    if (!filterStr.empty() && node->children().empty()) {
        std::string nodeNameLower = node->name();
        std::transform(nodeNameLower.begin(), nodeNameLower.end(), nodeNameLower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(filterStr.begin(), filterStr.end(), filterStr.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (nodeNameLower.find(filterStr) == std::string::npos) {
            return;
        }
    }

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                               ImGuiTreeNodeFlags_OpenOnDoubleClick |
                               ImGuiTreeNodeFlags_SpanAvailWidth |
                               ImGuiTreeNodeFlags_FramePadding;

    if (m_SelectedInstance && m_SelectedInstance->uuid() == node->uuid()) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }

    bool isLeaf = node->children().empty();
    if (isLeaf) {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (node->className() == "Workspace" || node->className() == "Lighting") {
        flags |= ImGuiTreeNodeFlags_DefaultOpen;
    }

    ImGui::PushID(static_cast<int>(node->uuid()));
    DrawClassBadge(node->className());
    bool opened = ImGui::TreeNodeEx("##Node", flags, "%s", node->name().c_str());

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        m_SelectedInstance = node;
    }

    if (ImGui::BeginPopupContextItem("NodeContextPopup")) {
        if (ImGui::MenuItem("Insert Part into Workspace")) {
            SpawnNewPartInWorkspace();
        }
        ImGui::EndPopup();
    }

    if (opened && !isLeaf) {
        for (const auto& child : node->children()) {
            DrawNodeRecursive(child);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

} // namespace SpaceEngine::Editor