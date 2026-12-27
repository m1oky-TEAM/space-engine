// File: src/UI/EditorWidget.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <QWidget>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QSpinBox;
class QSplitter;
class QStackedWidget;
class QToolButton;

namespace SpaceEngine::UI {

class ExplorerWidget;
class PropertiesWidget;
class ViewportWidget;

class EditorWidget : public QWidget {
    Q_OBJECT
public:
    explicit EditorWidget(SEEngineHandle* engine, QWidget* parent = nullptr);

    void OnProjectOpened();
    void OnProjectClosed();
    void ResetLayout();

    bool SaveProjectAndPreview(QString* outError = nullptr);
    bool CapturePreviewOnly();
    void SpawnPrimitive(const QString& shape);
    void SpawnLight(SELightType lightType);
    void DuplicateSelected();
    void DeleteSelected();
    void ResetCamera();
    void ToggleGrid(bool enabled);
    void ToggleSafeZones(bool enabled);
    void ToggleHotkeysOverlay(bool enabled);
    void RefreshGitStatus();

    ViewportWidget* viewport() const { return m_Viewport; }

protected:
    void resizeEvent(QResizeEvent* event) override;

signals:
    void switchProjectRequested();
    void sourceControlRequested();
    void statusMessageRequested(const QString& msg);

private:
    QWidget* BuildToolbar();
    QWidget* BuildStatusBar();
    QWidget* BuildScriptConsole();
    QWidget* BuildTemplateInspector();
    void RefreshScriptConsole();
    QWidget* BuildVideoSimPanel();
    QWidget* BuildShowcasePanel();

    void SyncToolbarFromEngine();
    void UpdateToolbarDensity();
    void SyncGizmoButtons(SEGizmoOp op);
    void SyncSimButtons(SESimulationState st);
    void SyncTemplateInspectorFromEngine();
    void UpdateFFmpegPanelStatus();
    void OnExportVideoClicked();
    void OpenHostJoinDialog();
    void StopMultiplayerTestClients();
    void RefreshNetworkDiagnostics();

    SEEngineHandle* m_Engine = nullptr;
    bool m_SyncingControls = false;

    QSplitter* m_MainSplitter = nullptr;
    QSplitter* m_LeftSplitter = nullptr;
    QSplitter* m_RightSplitter = nullptr;
    QPlainTextEdit* m_ScriptConsoleView = nullptr;
    QLabel* m_ScriptRuntimeLabel = nullptr;
    std::size_t m_LastConsoleLogCount = 0;

    ViewportWidget*   m_Viewport = nullptr;
    ExplorerWidget*   m_Explorer = nullptr;
    PropertiesWidget* m_Properties = nullptr;

    // Toolbar controls
    QToolButton* m_SelectToolBtn = nullptr;
    QToolButton* m_MoveToolBtn = nullptr;
    QToolButton* m_ScaleToolBtn = nullptr;
    QToolButton* m_RotateToolBtn = nullptr;
    QToolButton* m_SnapToggleBtn = nullptr;
    QComboBox*   m_SnapStepCombo = nullptr;

    QToolButton* m_PlayBtn = nullptr;
    QToolButton* m_PauseBtn = nullptr;
    QToolButton* m_StopBtn = nullptr;
    QComboBox*   m_PlayModeCombo = nullptr;
    QVector<QProcess*> m_TestClientProcs;

    QLabel*      m_ModeBadge = nullptr;
    QLabel*      m_FormatBadge = nullptr;
    QToolButton* m_MobileOrientBtn = nullptr;
    QToolButton* m_SafeZoneBtn = nullptr;
    QComboBox*   m_VideoAspectCombo = nullptr;
    QToolButton* m_VideoOrthoBtn = nullptr;
    QToolButton* m_ShowcaseTurntableBtn = nullptr;
    QToolButton* m_SaveBtn = nullptr;
    QToolButton* m_HubBtn = nullptr;
    QComboBox*   m_QualityCombo = nullptr;

    // Template-specific inspector (only visible for Video & Showcase)
    QFrame*         m_TemplatePanelFrame = nullptr;
    QStackedWidget* m_TemplatePanelStack = nullptr;

    // Video & Simulation controls
    QDoubleSpinBox* m_SimGravitySpin = nullptr;
    QDoubleSpinBox* m_SimTimeScaleSpin = nullptr;
    QSpinBox*       m_VideoDurationSpin = nullptr;
    QSpinBox*       m_VideoBitrateSpin = nullptr;
    QComboBox*      m_VideoFpsCombo = nullptr;
    QLineEdit*      m_VideoFFmpegEdit = nullptr;
    QLabel*         m_VideoFFmpegStatus = nullptr;
    QPushButton*    m_ExportMp4Btn = nullptr;

    // Showcase controls
    QCheckBox*      m_ShowcaseTurntableCheck = nullptr;

    // Status bar
    QLabel*      m_StatusFpsLabel = nullptr;
    QLabel*      m_StatusRenderLabel = nullptr;
    QLabel*      m_StatusResLabel = nullptr;
    QLabel*      m_StatusTemplateLabel = nullptr;
    QLabel*      m_StatusNetLabel = nullptr;
    QPushButton* m_StatusGitBtn = nullptr;
    QToolButton* m_StatusHotkeysBtn = nullptr;
};

} // namespace SpaceEngine::UI
