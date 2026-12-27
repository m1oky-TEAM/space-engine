// File: src/UI/WebStudioWidget.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <QVariantList>
#include <QWidget>
#include <atomic>
#include <thread>

class QComboBox;
class QFrame;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QSplitter;
class QTabWidget;
class QToolButton;
class QVBoxLayout;

namespace SpaceEngine::Web {
class LocalWebServer;
}

namespace SpaceEngine::UI {

class WebViewportWidget;

class WebStudioWidget : public QWidget {
    Q_OBJECT
public:
    explicit WebStudioWidget(SEEngineHandle* engine, QWidget* parent = nullptr);
    ~WebStudioWidget() override;

    void OnProjectOpened();
    void OnProjectClosed();
    bool SaveProject(QString* outError = nullptr);
    void CopyAiContextToClipboard();
    void RefreshGitStatus();

    WebViewportWidget* webViewport() const { return m_WebViewport; }

signals:
    void switchProjectRequested();
    void sourceControlRequested();

private:
    QWidget* BuildToolbar();
    QWidget* BuildStageArea();
    QWidget* BuildExternalPlayerBar();
    QWidget* BuildInspector();
    QWidget* BuildAssetsTab();
    QWidget* BuildStatusBar();

    void SyncFromProject();
    void UpdateFFmpegStatus();
    void UpdateAudioSummaryFromDisk();
    void RefreshModelsPanel();
    void ShowModelParametersDialog(const QString& modelFilePath, const QString& previewPath);
    void UpdateChaptersUi(const QVariantList& chapters);
    void SetBusy(bool busy, const QString& statusText = QString());
    void AppendLog(const QString& line);
    void JoinWorker();

    void OnBuildAudioClicked();
    void OnQaCaptureClicked();
    void OnExportMp4Clicked();
    void OnOpenProjectFolderClicked();
    void OnOpenExportedMp4Clicked();
    void OnOpenExportFolderClicked();
    void OnTogglePlayClicked();
    void OnStopResetClicked();
    void OnToggleMuteClicked();

    SEEngineHandle* m_Engine = nullptr;
    Web::LocalWebServer* m_WebServer = nullptr;

    QSplitter* m_MainSplitter = nullptr;
    QWidget* m_AspectStage = nullptr;
    WebViewportWidget* m_WebViewport = nullptr;

    // Top toolbar
    QLabel* m_ModeBadge = nullptr;
    QLabel* m_FormatBadge = nullptr;
    QLabel* m_ProjectNameLabel = nullptr;
    QToolButton* m_ReloadBtn = nullptr;
    QToolButton* m_BuildAudioBtn = nullptr;
    QToolButton* m_QaCaptureBtn = nullptr;
    QToolButton* m_AiContextBtn = nullptr;
    QToolButton* m_OpenDirBtn = nullptr;
    QToolButton* m_SaveBtn = nullptr;
    QToolButton* m_HubBtn = nullptr;

    // External bottom player bar (strictly outside viewport frame)
    QToolButton* m_PlayPauseBtn = nullptr;
    QToolButton* m_StopBtn = nullptr;
    QLabel* m_TimecodeLabel = nullptr;
    QSlider* m_TimelineSlider = nullptr;
    QComboBox* m_ChapterCombo = nullptr;
    QToolButton* m_MuteBtn = nullptr;
    QSlider* m_VolumeSlider = nullptr;
    QPushButton* m_PlayerExportBtn = nullptr;

    // Right inspector
    QTabWidget* m_InspectorTabs = nullptr;
    QComboBox* m_TtsProviderCombo = nullptr;
    QLabel* m_AudioSummaryLabel = nullptr;
    QPushButton* m_InspectorBuildAudioBtn = nullptr;
    QListWidget* m_ChapterList = nullptr;

    // Models / Assets tab
    QComboBox* m_AssetScopeCombo = nullptr;
    QWidget* m_AssetListContainer = nullptr;
    QVBoxLayout* m_AssetListLayout = nullptr;
    QLabel* m_AssetEmptyLabel = nullptr;
    QString m_StudioLibraryDir;

    QComboBox* m_ExportResCombo = nullptr;
    QComboBox* m_ExportFpsCombo = nullptr;
    QSpinBox* m_ExportBitrateSpin = nullptr;
    QSpinBox* m_ExportWorkersSpin = nullptr;
    QLabel* m_FFmpegStatusLabel = nullptr;
    QPushButton* m_InspectorExportBtn = nullptr;
    QPushButton* m_OpenMp4Btn = nullptr;
    QPushButton* m_OpenMp4DirBtn = nullptr;
    QPlainTextEdit* m_LogBox = nullptr;

    // Status bar
    QLabel* m_StatusServerLabel = nullptr;
    QLabel* m_StatusEmotionLabel = nullptr;
    QLabel* m_StatusWorkerLabel = nullptr;
    QPushButton* m_StatusGitBtn = nullptr;

    // Playback state
    QString m_ProjectRootDir;
    QString m_LastExportedMp4;
    double m_CurrentTimeSec = 0.0;
    double m_DurationSec = 18.0;
    bool m_IsPlaying = false;
    bool m_IsMuted = false;
    bool m_UserScrubbing = false;
    bool m_SyncingChapters = false;
    int m_AspectW = 1920;
    int m_AspectH = 1080;

    std::atomic<bool> m_Busy{false};
    std::thread m_Worker;
};

} // namespace SpaceEngine::UI
