// File: src/UI/ProjectHubWidget.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <QVector>
#include <QWidget>

class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QSplitter;
class QStackedWidget;
class QVBoxLayout;

namespace SpaceEngine::UI {

class TemplateCardWidget;

class ProjectHubWidget : public QWidget {
    Q_OBJECT
public:
    explicit ProjectHubWidget(SEEngineHandle* engine, QWidget* parent = nullptr);

    void RefreshAll();
    void SelectSection(int index); // 0 = Projects, 1 = Templates, 2 = Settings
    void SelectTemplate(SEProjectTemplate tpl);

signals:
    void projectReadyToOpen(const QString& rootPath);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void BuildUi();
    QWidget* BuildSidebar();
    QWidget* BuildProjectsPage();
    QWidget* BuildTemplatesPage();
    QWidget* BuildSettingsPage();
    QWidget* BuildCreatePanel();

    void RefreshRecentProjects();
    void RefreshSettingsUi();
    void RelayoutTemplateGrid();
    void ApplyTemplateDefaultsToForm(SEProjectTemplate tpl);
    void ApplyResolutionPreset(int presetIndex);
    void ValidateCreateForm();
    void OnCreateProjectClicked();
    void OnOpenExistingClicked();
    void OnProbeFFmpegClicked();

    SEEngineHandle* m_Engine = nullptr;

    QPushButton* m_NavProjectsBtn = nullptr;
    QPushButton* m_NavTemplatesBtn = nullptr;
    QPushButton* m_NavSettingsBtn = nullptr;

    QSplitter* m_MainSplitter = nullptr;
    QStackedWidget* m_CenterStack = nullptr;
    QWidget* m_CreatePanelContainer = nullptr;

    // Projects page
    QLineEdit* m_SearchEdit = nullptr;
    QComboBox* m_FilterTemplateCombo = nullptr;
    QWidget* m_RecentListContainer = nullptr;
    QVBoxLayout* m_RecentListLayout = nullptr;
    QLabel* m_RecentEmptyLabel = nullptr;

    // Templates page
    QWidget* m_TemplateGridHost = nullptr;
    QGridLayout* m_TemplateGridLayout = nullptr;
    QVector<TemplateCardWidget*> m_TemplateCards;
    int m_LastTemplateCols = 0;

    // Create panel
    QLineEdit* m_NameEdit = nullptr;
    QLineEdit* m_DirEdit = nullptr;
    QLabel* m_FullPathPreviewLabel = nullptr;
    QComboBox* m_TemplateCombo = nullptr;
    QComboBox* m_PlatformCombo = nullptr;
    QComboBox* m_ResolutionPresetCombo = nullptr;
    QSpinBox* m_WidthSpin = nullptr;
    QSpinBox* m_HeightSpin = nullptr;
    QComboBox* m_FpsCombo = nullptr;
    QLabel* m_ValidationLabel = nullptr;
    QPushButton* m_CreateBtn = nullptr;
    bool m_SyncingForm = false;

    // Settings page
    QLineEdit* m_DefaultDirEdit = nullptr;
    QLineEdit* m_FFmpegPathEdit = nullptr;
    QLabel* m_FFmpegStatusLabel = nullptr;
    QComboBox* m_DefaultFpsCombo = nullptr;
    QComboBox* m_TtsProviderCombo = nullptr;
    QLineEdit* m_LocalTtsEndpointEdit = nullptr;
    QLineEdit* m_ElevenLabsKeyEdit = nullptr;
    QLabel* m_SettingsStatusLabel = nullptr;
};

} // namespace SpaceEngine::UI
