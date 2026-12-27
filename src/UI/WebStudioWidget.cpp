// File: src/UI/WebStudioWidget.cpp
#include "WebStudioWidget.hpp"
#include "DeepBlackTheme.hpp"
#include "StudioIcons.hpp"
#include "WebViewportWidget.hpp"
#include "../Web/LocalWebServer.hpp"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QMetaObject>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QTabWidget>
#include <QTime>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <cmath>

namespace SpaceEngine::UI {

namespace {

class AspectFrameHost : public QWidget {
public:
    explicit AspectFrameHost(QWidget* child, QWidget* parent = nullptr)
        : QWidget(parent), m_Child(child) {
        setStyleSheet(QStringLiteral("background-color: #050505;"));
        if (m_Child) {
            m_Child->setParent(this);
        }
    }

    void SetAspect(int w, int h) {
        m_AspectW = qMax(1, w);
        m_AspectH = qMax(1, h);
        LayoutChild();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        LayoutChild();
    }

private:
    void LayoutChild() {
        if (!m_Child) return;
        constexpr int pad = 10;
        const int availW = qMax(64, width() - pad * 2);
        const int availH = qMax(64, height() - pad * 2);
        const double targetRatio = static_cast<double>(m_AspectW) / static_cast<double>(m_AspectH);
        const double availRatio = static_cast<double>(availW) / static_cast<double>(availH);

        int drawW = availW;
        int drawH = availH;
        if (availRatio > targetRatio) {
            drawW = qMax(64, static_cast<int>(std::floor(availH * targetRatio)));
        } else {
            drawH = qMax(64, static_cast<int>(std::floor(availW / targetRatio)));
        }
        const int x = (width() - drawW) / 2;
        const int y = (height() - drawH) / 2;
        m_Child->setGeometry(x, y, drawW, drawH);
    }

    QWidget* m_Child = nullptr;
    int m_AspectW = 1920;
    int m_AspectH = 1080;
};

QString FormatTimecode(double sec) {
    if (sec < 0.0 || !std::isfinite(sec)) sec = 0.0;
    const int totalMs = static_cast<int>(std::round(sec * 1000.0));
    const int mins = (totalMs / 60000) % 60;
    const int hrs = totalMs / 3600000;
    const int secs = (totalMs / 1000) % 60;
    const int cs = (totalMs % 1000) / 10;
    if (hrs > 0) {
        return QStringLiteral("%1:%2:%3.%4")
            .arg(hrs, 2, 10, QChar('0'))
            .arg(mins, 2, 10, QChar('0'))
            .arg(secs, 2, 10, QChar('0'))
            .arg(cs, 2, 10, QChar('0'));
    }
    return QStringLiteral("%1:%2.%3")
        .arg(mins, 2, 10, QChar('0'))
        .arg(secs, 2, 10, QChar('0'))
        .arg(cs, 2, 10, QChar('0'));
}

QFrame* MakeVDiv(QWidget* parent) {
    auto* d = new QFrame(parent);
    d->setObjectName("DividerV");
    d->setFixedHeight(20);
    return d;
}

QFrame* MakeHDiv(QWidget* parent) {
    auto* d = new QFrame(parent);
    d->setObjectName("DividerH");
    return d;
}

} // namespace

WebStudioWidget::WebStudioWidget(SEEngineHandle* engine, QWidget* parent)
    : QWidget(parent), m_Engine(engine) {
    setObjectName("EditorRoot");
    m_WebServer = new Web::LocalWebServer(this);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    root->addWidget(BuildToolbar());

    m_MainSplitter = new QSplitter(Qt::Horizontal, this);
    m_MainSplitter->setChildrenCollapsible(false);
    m_MainSplitter->setHandleWidth(1);
    m_MainSplitter->addWidget(BuildStageArea());
    m_MainSplitter->addWidget(BuildInspector());
    m_MainSplitter->setStretchFactor(0, 4);
    m_MainSplitter->setStretchFactor(1, 1);
    m_MainSplitter->setSizes({1080, 340});

    root->addWidget(m_MainSplitter, 1);
    root->addWidget(BuildStatusBar());
}

WebStudioWidget::~WebStudioWidget() {
    JoinWorker();
    if (m_WebServer) {
        m_WebServer->Stop();
    }
}

QWidget* WebStudioWidget::BuildToolbar() {
    auto* bar = new QFrame(this);
    bar->setObjectName("ToolbarFrame");
    bar->setFixedHeight(42);

    auto* lay = new QHBoxLayout(bar);
    lay->setContentsMargins(10, 4, 10, 4);
    lay->setSpacing(6);

    m_ModeBadge = new QLabel(QStringLiteral("WEB ANIM"), bar);
    m_ModeBadge->setProperty("role", "badge");
    m_FormatBadge = new QLabel(QStringLiteral("1920x1080 · 30 FPS"), bar);
    m_FormatBadge->setProperty("role", "badge");
    m_ProjectNameLabel = new QLabel(QStringLiteral("Web Animation Studio"), bar);
    m_ProjectNameLabel->setFont(DeepBlackTheme::UiFont(10, QFont::DemiBold));

    lay->addWidget(m_ModeBadge);
    lay->addWidget(m_FormatBadge);
    lay->addSpacing(6);
    lay->addWidget(m_ProjectNameLabel);
    lay->addSpacing(8);
    lay->addWidget(MakeVDiv(bar));

    auto makeBtn = [&](IconKind icon, const QString& text, const QString& tip) -> QToolButton* {
        auto* b = new QToolButton(bar);
        b->setIcon(StudioIcons::Get(icon, QColor("#E6E6E6"), 14));
        b->setIconSize(QSize(14, 14));
        b->setText(text);
        b->setToolTip(tip);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        return b;
    };

    m_ReloadBtn = makeBtn(IconKind::Refresh, QStringLiteral(" Обновить"), QStringLiteral("Перезагрузить веб-сцену"));
    connect(m_ReloadBtn, &QToolButton::clicked, this, [this]() {
        if (m_WebViewport) m_WebViewport->ReloadScene();
        UpdateAudioSummaryFromDisk();
        AppendLog(QStringLiteral("Сцена перезагружена."));
    });
    lay->addWidget(m_ReloadBtn);

    m_BuildAudioBtn = makeBtn(IconKind::Audio, QStringLiteral(" Озвучка + липсинк"), QStringLiteral("Собрать озвучку, авто-липсинк и 48 кГц микс"));
    connect(m_BuildAudioBtn, &QToolButton::clicked, this, &WebStudioWidget::OnBuildAudioClicked);
    lay->addWidget(m_BuildAudioBtn);

    m_QaCaptureBtn = makeBtn(IconKind::Camera, QStringLiteral(" QA (шаг 5)"), QStringLiteral("Снять каждый 5-й кадр, контакт-листы и прогнать авто-линтер"));
    connect(m_QaCaptureBtn, &QToolButton::clicked, this, &WebStudioWidget::OnQaCaptureClicked);
    lay->addWidget(m_QaCaptureBtn);

    m_AiContextBtn = makeBtn(IconKind::Code, QStringLiteral(" AI-контекст"), QStringLiteral("Скопировать стандарт AI_ANIMATION_STANDARD.md в буфер обмена"));
    connect(m_AiContextBtn, &QToolButton::clicked, this, &WebStudioWidget::CopyAiContextToClipboard);
    lay->addWidget(m_AiContextBtn);

    lay->addStretch(1);

    m_OpenDirBtn = makeBtn(IconKind::Folder, QStringLiteral(" Папка"), QStringLiteral("Открыть каталог проекта"));
    connect(m_OpenDirBtn, &QToolButton::clicked, this, &WebStudioWidget::OnOpenProjectFolderClicked);
    lay->addWidget(m_OpenDirBtn);

    m_SaveBtn = makeBtn(IconKind::Save, QStringLiteral(" Сохранить"), QStringLiteral("Сохранить конфигурацию проекта"));
    connect(m_SaveBtn, &QToolButton::clicked, this, [this]() {
        QString err;
        if (SaveProject(&err)) {
            AppendLog(QStringLiteral("Проект сохранён."));
        } else {
            QMessageBox::critical(this, QStringLiteral("Ошибка сохранения"), err);
        }
    });
    lay->addWidget(m_SaveBtn);

    m_HubBtn = makeBtn(IconKind::Hub, QStringLiteral(" Проекты"), QStringLiteral("Вернуться в Project Hub"));
    connect(m_HubBtn, &QToolButton::clicked, this, &WebStudioWidget::switchProjectRequested);
    lay->addWidget(m_HubBtn);

    return bar;
}

QWidget* WebStudioWidget::BuildStageArea() {
    auto* container = new QWidget(this);
    auto* lay = new QVBoxLayout(container);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    m_WebViewport = new WebViewportWidget(container);
    m_AspectStage = new AspectFrameHost(m_WebViewport, container);

    connect(m_WebViewport, &WebViewportWidget::backendReadyChanged, this, [this](bool ready, const QString& msg) {
        AppendLog(QStringLiteral("[Viewport] %1").arg(msg));
        if (m_StatusWorkerLabel && !m_Busy.load()) {
            m_StatusWorkerLabel->setText(ready ? QStringLiteral("WebView2 готов") : msg);
        }
    });

    connect(m_WebViewport, &WebViewportWidget::playbackStateChanged, this,
            [this](double timeSec, double durationSec, bool playing,
                   const QVariantList& chapters, const QString& activeChapter, const QString& activeEmotion) {
        m_CurrentTimeSec = timeSec;
        if (durationSec > 0.05) {
            m_DurationSec = durationSec;
        }
        m_IsPlaying = playing;

        if (m_PlayPauseBtn) {
            m_PlayPauseBtn->setIcon(StudioIcons::Get(playing ? IconKind::Pause : IconKind::Play,
                                                     playing ? QColor("#E6E6E6") : QColor("#4FA368"), 14));
            m_PlayPauseBtn->setChecked(playing);
        }
        if (m_TimecodeLabel) {
            m_TimecodeLabel->setText(QStringLiteral("%1 / %2")
                                         .arg(FormatTimecode(m_CurrentTimeSec), FormatTimecode(m_DurationSec)));
        }
        if (m_TimelineSlider && !m_UserScrubbing && m_DurationSec > 0.01) {
            const int val = qBound(0, static_cast<int>(std::round((m_CurrentTimeSec / m_DurationSec) * 1000.0)), 1000);
            m_TimelineSlider->blockSignals(true);
            m_TimelineSlider->setValue(val);
            m_TimelineSlider->blockSignals(false);
        }
        if (m_StatusEmotionLabel) {
            const QString ch = activeChapter.isEmpty() ? QStringLiteral("-") : activeChapter;
            const QString em = activeEmotion.isEmpty() ? QStringLiteral("calm") : activeEmotion;
            m_StatusEmotionLabel->setText(QStringLiteral("Глава: %1 · Эмоция: %2").arg(ch, em));
        }
        if (!chapters.isEmpty() && m_ChapterCombo && m_ChapterCombo->count() != chapters.size()) {
            UpdateChaptersUi(chapters);
        }
    });

    connect(m_WebViewport, &WebViewportWidget::sceneConsoleError, this, [this](const QString& msg) {
        AppendLog(QStringLiteral("[JS ERROR] %1").arg(msg));
    });

    lay->addWidget(m_AspectStage, 1);
    lay->addWidget(BuildExternalPlayerBar(), 0);
    return container;
}

QWidget* WebStudioWidget::BuildExternalPlayerBar() {
    // Dedicated external player bar strictly outside the 1920x1080 animation frame
    auto* bar = new QFrame(this);
    bar->setObjectName("PanelSurface");
    bar->setFixedHeight(48);
    bar->setStyleSheet(QStringLiteral("QFrame#PanelSurface { background-color: #0B0B0B; border-top: 1px solid #1E1E1E; border-left: none; border-right: none; border-bottom: none; border-radius: 0px; }"));

    auto* lay = new QHBoxLayout(bar);
    lay->setContentsMargins(12, 6, 12, 6);
    lay->setSpacing(8);

    m_PlayPauseBtn = new QToolButton(bar);
    m_PlayPauseBtn->setProperty("sim", "play");
    m_PlayPauseBtn->setProperty("iconOnly", true);
    m_PlayPauseBtn->setCheckable(true);
    m_PlayPauseBtn->setFixedSize(28, 28);
    m_PlayPauseBtn->setIcon(StudioIcons::Get(IconKind::Play, QColor("#4FA368"), 14));
    m_PlayPauseBtn->setToolTip(QStringLiteral("Play / Pause"));
    connect(m_PlayPauseBtn, &QToolButton::clicked, this, &WebStudioWidget::OnTogglePlayClicked);
    lay->addWidget(m_PlayPauseBtn);

    m_StopBtn = new QToolButton(bar);
    m_StopBtn->setProperty("sim", "stop");
    m_StopBtn->setProperty("iconOnly", true);
    m_StopBtn->setFixedSize(28, 28);
    m_StopBtn->setIcon(StudioIcons::Get(IconKind::Stop, QColor("#C94A4A"), 14));
    m_StopBtn->setToolTip(QStringLiteral("Стоп и перемотка в начало (00:00.00)"));
    connect(m_StopBtn, &QToolButton::clicked, this, &WebStudioWidget::OnStopResetClicked);
    lay->addWidget(m_StopBtn);

    m_TimecodeLabel = new QLabel(QStringLiteral("00:00.00 / 00:18.00"), bar);
    m_TimecodeLabel->setProperty("role", "mono");
    m_TimecodeLabel->setFont(DeepBlackTheme::MonoFont(9));
    m_TimecodeLabel->setMinimumWidth(134);
    lay->addWidget(m_TimecodeLabel);

    m_TimelineSlider = new QSlider(Qt::Horizontal, bar);
    m_TimelineSlider->setRange(0, 1000);
    m_TimelineSlider->setValue(0);
    connect(m_TimelineSlider, &QSlider::sliderPressed, this, [this]() {
        m_UserScrubbing = true;
    });
    connect(m_TimelineSlider, &QSlider::sliderMoved, this, [this](int val) {
        const double target = (static_cast<double>(val) / 1000.0) * m_DurationSec;
        if (m_TimecodeLabel) {
            m_TimecodeLabel->setText(QStringLiteral("%1 / %2").arg(FormatTimecode(target), FormatTimecode(m_DurationSec)));
        }
        if (m_WebViewport) {
            m_WebViewport->SeekTo(target);
        }
    });
    connect(m_TimelineSlider, &QSlider::sliderReleased, this, [this]() {
        m_UserScrubbing = false;
        const double target = (static_cast<double>(m_TimelineSlider->value()) / 1000.0) * m_DurationSec;
        if (m_WebViewport) {
            m_WebViewport->SeekTo(target);
        }
    });
    lay->addWidget(m_TimelineSlider, 1);

    m_ChapterCombo = new QComboBox(bar);
    m_ChapterCombo->setMinimumWidth(164);
    m_ChapterCombo->setMaximumWidth(236);
    m_ChapterCombo->setToolTip(QStringLiteral("Перейти к главе сцены"));
    connect(m_ChapterCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_SyncingChapters || idx < 0) return;
        const double startSec = m_ChapterCombo->itemData(idx).toDouble();
        if (m_WebViewport) m_WebViewport->SeekTo(startSec);
    });
    lay->addWidget(m_ChapterCombo);

    lay->addWidget(MakeVDiv(bar));

    m_MuteBtn = new QToolButton(bar);
    m_MuteBtn->setProperty("iconOnly", true);
    m_MuteBtn->setFixedSize(26, 26);
    m_MuteBtn->setIcon(StudioIcons::Get(IconKind::Volume, QColor("#E6E6E6"), 14));
    m_MuteBtn->setToolTip(QStringLiteral("Включить / выключить звук"));
    connect(m_MuteBtn, &QToolButton::clicked, this, &WebStudioWidget::OnToggleMuteClicked);
    lay->addWidget(m_MuteBtn);

    m_VolumeSlider = new QSlider(Qt::Horizontal, bar);
    m_VolumeSlider->setRange(0, 100);
    m_VolumeSlider->setValue(100);
    m_VolumeSlider->setFixedWidth(74);
    m_VolumeSlider->setToolTip(QStringLiteral("Громкость предпросмотра"));
    connect(m_VolumeSlider, &QSlider::valueChanged, this, [this](int val) {
        if (m_WebViewport) {
            m_WebViewport->SetVolume(static_cast<double>(val) / 100.0);
        }
        if (val == 0 && !m_IsMuted) {
            m_IsMuted = true;
            m_MuteBtn->setIcon(StudioIcons::Get(IconKind::VolumeMute, QColor("#888888"), 14));
        } else if (val > 0 && m_IsMuted) {
            m_IsMuted = false;
            m_MuteBtn->setIcon(StudioIcons::Get(IconKind::Volume, QColor("#E6E6E6"), 14));
            if (m_WebViewport) m_WebViewport->SetMuted(false);
        }
    });
    lay->addWidget(m_VolumeSlider);

    lay->addWidget(MakeVDiv(bar));

    m_PlayerExportBtn = new QPushButton(StudioIcons::Get(IconKind::Export, QColor("#050505"), 13),
                                        QStringLiteral(" Export MP4"), bar);
    m_PlayerExportBtn->setProperty("variant", "primary");
    m_PlayerExportBtn->setFixedHeight(28);
    connect(m_PlayerExportBtn, &QPushButton::clicked, this, &WebStudioWidget::OnExportMp4Clicked);
    lay->addWidget(m_PlayerExportBtn);

    return bar;
}

QWidget* WebStudioWidget::BuildInspector() {
    auto* frame = new QFrame(this);
    frame->setObjectName("PanelSurface");
    frame->setMinimumWidth(316);
    frame->setMaximumWidth(440);

    auto* outer = new QVBoxLayout(frame);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    m_InspectorTabs = new QTabWidget(frame);
    m_InspectorTabs->setDocumentMode(true);

    auto* scroll = new QScrollArea(m_InspectorTabs);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* content = new QWidget(scroll);
    auto* lay = new QVBoxLayout(content);
    lay->setContentsMargins(12, 12, 12, 12);
    lay->setSpacing(10);

    // 1. Voice & Audio section
    auto* voiceTitle = new QLabel(QStringLiteral("ОЗВУЧКА И ЛИПСИНК"), content);
    voiceTitle->setProperty("role", "section-title");
    lay->addWidget(voiceTitle);

    auto* provRow = new QHBoxLayout();
    auto* provLbl = new QLabel(QStringLiteral("Провайдер TTS"), content);
    provLbl->setProperty("role", "secondary");
    m_TtsProviderCombo = new QComboBox(content);
    m_TtsProviderCombo->addItem(QStringLiteral("auto (локальный -> edge-tts)"), QStringLiteral("auto"));
    m_TtsProviderCombo->addItem(QStringLiteral("edge-tts (>= 7.3.1)"), QStringLiteral("edge-tts"));
    m_TtsProviderCombo->addItem(QStringLiteral("local (Silero/Piper/XTTS)"), QStringLiteral("local"));
    m_TtsProviderCombo->addItem(QStringLiteral("elevenlabs (API key)"), QStringLiteral("elevenlabs"));
    provRow->addWidget(provLbl);
    provRow->addWidget(m_TtsProviderCombo, 1);
    lay->addLayout(provRow);

    m_AudioSummaryLabel = new QLabel(QStringLiteral("audio/master_mix.wav ещё не собран"), content);
    m_AudioSummaryLabel->setWordWrap(true);
    m_AudioSummaryLabel->setProperty("role", "mono-secondary");
    m_AudioSummaryLabel->setFont(DeepBlackTheme::MonoFont(8));
    lay->addWidget(m_AudioSummaryLabel);

    m_InspectorBuildAudioBtn = new QPushButton(StudioIcons::Get(IconKind::Audio, QColor("#E6E6E6"), 14),
                                               QStringLiteral("  Собрать озвучку и липсинк"), content);
    connect(m_InspectorBuildAudioBtn, &QPushButton::clicked, this, &WebStudioWidget::OnBuildAudioClicked);
    lay->addWidget(m_InspectorBuildAudioBtn);

    lay->addWidget(MakeHDiv(content));

    // 2. Chapters list
    auto* chapTitle = new QLabel(QStringLiteral("ГЛАВЫ СЦЕНЫ"), content);
    chapTitle->setProperty("role", "section-title");
    lay->addWidget(chapTitle);

    m_ChapterList = new QListWidget(content);
    m_ChapterList->setMaximumHeight(110);
    m_ChapterList->setStyleSheet(
        QStringLiteral("QListWidget { background-color: #080808; border: 1px solid #1E1E1E; border-radius: 2px; font-family: \"%1\"; font-size: 11px; }"
                       "QListWidget::item { padding: 4px 6px; }"
                       "QListWidget::item:selected { background-color: #181818; color: #F0F0F0; }")
            .arg(DeepBlackTheme::MonoFont(8).family()));
    connect(m_ChapterList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item || !m_WebViewport) return;
        const double startSec = item->data(Qt::UserRole).toDouble();
        m_WebViewport->SeekTo(startSec);
    });
    lay->addWidget(m_ChapterList);

    lay->addWidget(MakeHDiv(content));

    // 3. MP4 Export section
    auto* expTitle = new QLabel(QStringLiteral("ЭКСПОРТ MP4 (ПОТОКОВЫЙ)"), content);
    expTitle->setProperty("role", "section-title");
    lay->addWidget(expTitle);

    auto* expGrid = new QGridLayout();
    expGrid->setHorizontalSpacing(8);
    expGrid->setVerticalSpacing(6);

    auto makeLbl = [&](const QString& t) {
        auto* l = new QLabel(t, content);
        l->setProperty("role", "secondary");
        return l;
    };

    m_ExportResCombo = new QComboBox(content);
    m_ExportResCombo->setFont(DeepBlackTheme::MonoFont(8));
    m_ExportResCombo->addItem(QStringLiteral("1920x1080 (16:9 FHD)"), QSize(1920, 1080));
    m_ExportResCombo->addItem(QStringLiteral("3840x2160 (16:9 4K)"),  QSize(3840, 2160));
    m_ExportResCombo->addItem(QStringLiteral("1080x1920 (9:16 Vert)"), QSize(1080, 1920));
    m_ExportResCombo->addItem(QStringLiteral("1080x1080 (1:1 Square)"), QSize(1080, 1080));

    m_ExportFpsCombo = new QComboBox(content);
    m_ExportFpsCombo->setFont(DeepBlackTheme::MonoFont(8));
    m_ExportFpsCombo->addItem(QStringLiteral("60 FPS (стандарт)"), 60);
    m_ExportFpsCombo->addItem(QStringLiteral("30 FPS"), 30);

    m_ExportBitrateSpin = new QSpinBox(content);
    m_ExportBitrateSpin->setRange(2000, 100000);
    m_ExportBitrateSpin->setSingleStep(1000);
    m_ExportBitrateSpin->setValue(12000);
    m_ExportBitrateSpin->setSuffix(QStringLiteral(" kbps"));
    m_ExportBitrateSpin->setFont(DeepBlackTheme::MonoFont(8));

    m_ExportWorkersSpin = new QSpinBox(content);
    m_ExportWorkersSpin->setRange(0, 16);
    m_ExportWorkersSpin->setValue(0);
    m_ExportWorkersSpin->setSpecialValueText(QStringLiteral("Авто (CPU/2)"));
    m_ExportWorkersSpin->setToolTip(QStringLiteral("Число параллельных воркеров Chromium + FFmpeg (0 = авто)"));
    m_ExportWorkersSpin->setFont(DeepBlackTheme::MonoFont(8));

    expGrid->addWidget(makeLbl(QStringLiteral("Кадр")), 0, 0);
    expGrid->addWidget(m_ExportResCombo, 0, 1);
    expGrid->addWidget(makeLbl(QStringLiteral("FPS")), 1, 0);
    expGrid->addWidget(m_ExportFpsCombo, 1, 1);
    expGrid->addWidget(makeLbl(QStringLiteral("Битрейт")), 2, 0);
    expGrid->addWidget(m_ExportBitrateSpin, 2, 1);
    expGrid->addWidget(makeLbl(QStringLiteral("Воркеры")), 3, 0);
    expGrid->addWidget(m_ExportWorkersSpin, 3, 1);
    lay->addLayout(expGrid);

    m_FFmpegStatusLabel = new QLabel(content);
    m_FFmpegStatusLabel->setWordWrap(true);
    m_FFmpegStatusLabel->setProperty("role", "mono-secondary");
    m_FFmpegStatusLabel->setFont(DeepBlackTheme::MonoFont(8));
    lay->addWidget(m_FFmpegStatusLabel);

    m_InspectorExportBtn = new QPushButton(StudioIcons::Get(IconKind::Export, QColor("#050505"), 14),
                                           QStringLiteral("  Экспортировать MP4 со звуком"), content);
    m_InspectorExportBtn->setProperty("variant", "primary");
    m_InspectorExportBtn->setMinimumHeight(32);
    connect(m_InspectorExportBtn, &QPushButton::clicked, this, &WebStudioWidget::OnExportMp4Clicked);
    lay->addWidget(m_InspectorExportBtn);

    auto* postRow = new QHBoxLayout();
    postRow->setSpacing(6);
    m_OpenMp4Btn = new QPushButton(QStringLiteral("Открыть MP4"), content);
    m_OpenMp4Btn->setEnabled(false);
    m_OpenMp4Btn->setToolTip(QStringLiteral("Станет доступно после экспорта MP4"));
    connect(m_OpenMp4Btn, &QPushButton::clicked, this, &WebStudioWidget::OnOpenExportedMp4Clicked);

    m_OpenMp4DirBtn = new QPushButton(QStringLiteral("Папка рендера"), content);
    m_OpenMp4DirBtn->setEnabled(false);
    m_OpenMp4DirBtn->setToolTip(QStringLiteral("Станет доступно после экспорта MP4"));
    connect(m_OpenMp4DirBtn, &QPushButton::clicked, this, &WebStudioWidget::OnOpenExportFolderClicked);

    postRow->addWidget(m_OpenMp4Btn, 1);
    postRow->addWidget(m_OpenMp4DirBtn, 1);
    lay->addLayout(postRow);

    lay->addWidget(MakeHDiv(content));

    // 4. Studio log
    auto* logTitle = new QLabel(QStringLiteral("ЖУРНАЛ ПАЙПЛАЙНА"), content);
    logTitle->setProperty("role", "section-title");
    lay->addWidget(logTitle);

    m_LogBox = new QPlainTextEdit(content);
    m_LogBox->setReadOnly(true);
    m_LogBox->setFont(DeepBlackTheme::MonoFont(8));
    m_LogBox->setMinimumHeight(130);
    lay->addWidget(m_LogBox, 1);

    scroll->setWidget(content);
    m_InspectorTabs->addTab(scroll, QStringLiteral("Сцена и экспорт"));
    m_InspectorTabs->addTab(BuildAssetsTab(), QStringLiteral("Модели / Ассеты"));
    outer->addWidget(m_InspectorTabs);
    return frame;
}

QWidget* WebStudioWidget::BuildAssetsTab() {
    auto* tab = new QWidget(m_InspectorTabs);
    auto* root = new QVBoxLayout(tab);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    auto* headRow = new QHBoxLayout();
    headRow->setSpacing(6);
    m_AssetScopeCombo = new QComboBox(tab);
    m_AssetScopeCombo->addItem(QStringLiteral("Все модели"), QStringLiteral("all"));
    m_AssetScopeCombo->addItem(QStringLiteral("Проект"), QStringLiteral("project"));
    m_AssetScopeCombo->addItem(QStringLiteral("Библиотека"), QStringLiteral("library"));
    connect(m_AssetScopeCombo, &QComboBox::currentIndexChanged, this, [this]() { RefreshModelsPanel(); });

    auto* refreshBtn = new QToolButton(tab);
    refreshBtn->setIcon(StudioIcons::Get(IconKind::Refresh, QColor("#E6E6E6"), 13));
    refreshBtn->setProperty("iconOnly", true);
    refreshBtn->setToolTip(QStringLiteral("Обновить список сохранённых моделей"));
    connect(refreshBtn, &QToolButton::clicked, this, &WebStudioWidget::RefreshModelsPanel);

    headRow->addWidget(m_AssetScopeCombo, 1);
    headRow->addWidget(refreshBtn);
    root->addLayout(headRow);

    auto* hint = new QLabel(QStringLiteral("Загрузка в сцене: await SpaceAnim.loadModel('<id>')"), tab);
    hint->setProperty("role", "mono-secondary");
    hint->setFont(DeepBlackTheme::MonoFont(8));
    hint->setWordWrap(true);
    root->addWidget(hint);

    auto* scroll = new QScrollArea(tab);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);

    m_AssetListContainer = new QWidget(scroll);
    m_AssetListLayout = new QVBoxLayout(m_AssetListContainer);
    m_AssetListLayout->setContentsMargins(0, 0, 2, 0);
    m_AssetListLayout->setSpacing(8);

    m_AssetEmptyLabel = new QLabel(
        QStringLiteral("Сохранённых моделей пока нет.\nСохраните модель через MCP asset_save_model или в <project>/assets/models/*.model.json."),
        m_AssetListContainer);
    m_AssetEmptyLabel->setProperty("role", "secondary");
    m_AssetEmptyLabel->setWordWrap(true);
    m_AssetEmptyLabel->setAlignment(Qt::AlignCenter);
    m_AssetEmptyLabel->setMinimumHeight(120);
    m_AssetListLayout->addWidget(m_AssetEmptyLabel);
    m_AssetListLayout->addStretch(1);

    scroll->setWidget(m_AssetListContainer);
    root->addWidget(scroll, 1);
    return tab;
}

void WebStudioWidget::RefreshModelsPanel() {
    if (!m_AssetListLayout) return;

    while (m_AssetListLayout->count() > 0) {
        QLayoutItem* item = m_AssetListLayout->takeAt(0);
        if (item->widget() && item->widget() != m_AssetEmptyLabel) {
            item->widget()->deleteLater();
        }
        delete item;
    }

    const QString scopeFilter = m_AssetScopeCombo ? m_AssetScopeCombo->currentData().toString() : QStringLiteral("all");
    int cardCount = 0;

    auto addStore = [&](const QString& scopeTag, const QString& folderPath) {
        if (folderPath.isEmpty()) return;
        const QDir dir(folderPath);
        if (!dir.exists()) return;
        const QStringList files = dir.entryList({QStringLiteral("*.model.json")}, QDir::Files, QDir::Name);
        for (const QString& fname : files) {
            const QString fullPath = dir.filePath(fname);
            QFile f(fullPath);
            if (!f.open(QIODevice::ReadOnly)) continue;
            const auto doc = QJsonDocument::fromJson(f.readAll());
            if (!doc.isObject()) continue;
            const QJsonObject obj = doc.object();
            const QString id = obj.value(QStringLiteral("id")).toString(fname.left(fname.size() - 11));
            const QString name = obj.value(QStringLiteral("name")).toString(id);
            const QString cat = obj.value(QStringLiteral("category")).toString(QStringLiteral("character"));
            const QString prevName = obj.value(QStringLiteral("previewImage")).toString(id + QStringLiteral(".png"));
            const QString prevPath = dir.filePath(prevName);

            QStringList tags;
            for (const auto& tv : obj.value(QStringLiteral("tags")).toArray()) {
                tags.push_back(tv.toString());
            }

            auto* card = new QFrame(m_AssetListContainer);
            card->setObjectName("ProjectCard");
            auto* cardRoot = new QVBoxLayout(card);
            cardRoot->setContentsMargins(8, 8, 8, 8);
            cardRoot->setSpacing(6);

            auto* topRow = new QHBoxLayout();
            topRow->setSpacing(8);

            auto* thumb = new QLabel(card);
            thumb->setFixedSize(52, 52);
            thumb->setAlignment(Qt::AlignCenter);
            thumb->setStyleSheet(QStringLiteral("background-color: #08090C; border: 1px solid #1E1E1E; border-radius: 2px;"));
            QPixmap pm;
            if (QFileInfo::exists(prevPath) && pm.load(prevPath)) {
                thumb->setPixmap(pm.scaled(thumb->size() * devicePixelRatioF(),
                                           Qt::KeepAspectRatio,
                                           Qt::SmoothTransformation));
                thumb->setScaledContents(true);
            } else {
                thumb->setText(cat.left(4).toUpper());
                thumb->setProperty("role", "mono-secondary");
            }
            topRow->addWidget(thumb, 0, Qt::AlignTop);

            auto* infoWidget = new QWidget(card);
            infoWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            auto* infoCol = new QVBoxLayout(infoWidget);
            infoCol->setContentsMargins(0, 0, 0, 0);
            infoCol->setSpacing(3);

            auto* titleLbl = new QLabel(name, infoWidget);
            titleLbl->setFont(DeepBlackTheme::UiFont(9, QFont::DemiBold));
            titleLbl->setWordWrap(true);
            infoCol->addWidget(titleLbl);

            auto* idLbl = new QLabel(id, infoWidget);
            idLbl->setProperty("role", "mono-secondary");
            idLbl->setFont(DeepBlackTheme::MonoFont(8));
            idLbl->setWordWrap(true);
            infoCol->addWidget(idLbl);

            auto* badgeRow = new QHBoxLayout();
            badgeRow->setSpacing(4);
            auto* badge = new QLabel(QStringLiteral("%1 · %2").arg(scopeTag, cat.toUpper()), infoWidget);
            badge->setProperty("role", "badge");
            badge->setFont(DeepBlackTheme::MonoFont(7));
            badgeRow->addWidget(badge);
            badgeRow->addStretch(1);
            infoCol->addLayout(badgeRow);

            if (!tags.isEmpty()) {
                auto* tagsLbl = new QLabel(tags.join(QStringLiteral(" · ")), infoWidget);
                tagsLbl->setProperty("role", "mono-secondary");
                tagsLbl->setFont(DeepBlackTheme::MonoFont(7));
                tagsLbl->setWordWrap(true);
                infoCol->addWidget(tagsLbl);
            }

            topRow->addWidget(infoWidget, 1);
            cardRoot->addLayout(topRow);

            auto* btnRow = new QHBoxLayout();
            btnRow->setSpacing(6);
            auto* copyBtn = new QPushButton(QStringLiteral("Копировать ID"), card);
            copyBtn->setFixedHeight(24);
            connect(copyBtn, &QPushButton::clicked, this, [this, id]() {
                if (QClipboard* cb = QApplication::clipboard()) {
                    cb->setText(QStringLiteral("await SpaceAnim.loadModel('%1')").arg(id));
                }
                AppendLog(QStringLiteral("Скопировано: await SpaceAnim.loadModel('%1')").arg(id));
            });
            auto* viewBtn = new QPushButton(QStringLiteral("Параметры"), card);
            viewBtn->setFixedHeight(24);
            connect(viewBtn, &QPushButton::clicked, this, [this, fullPath, prevPath]() {
                ShowModelParametersDialog(fullPath, prevPath);
            });
            btnRow->addWidget(copyBtn, 1);
            btnRow->addWidget(viewBtn, 1);
            cardRoot->addLayout(btnRow);

            m_AssetListLayout->addWidget(card);
            ++cardCount;
        }
    };

    if ((scopeFilter == QStringLiteral("all") || scopeFilter == QStringLiteral("project")) && !m_ProjectRootDir.isEmpty()) {
        addStore(QStringLiteral("PROJ"), QDir(m_ProjectRootDir).filePath(QStringLiteral("assets/models")));
    }
    if ((scopeFilter == QStringLiteral("all") || scopeFilter == QStringLiteral("library")) && !m_StudioLibraryDir.isEmpty()) {
        addStore(QStringLiteral("LIB"), QDir(m_StudioLibraryDir).filePath(QStringLiteral("models")));
    }

    if (m_AssetEmptyLabel) {
        m_AssetEmptyLabel->setVisible(cardCount == 0);
        if (cardCount == 0) {
            m_AssetListLayout->addWidget(m_AssetEmptyLabel);
        }
    }
    m_AssetListLayout->addStretch(1);
}

void WebStudioWidget::ShowModelParametersDialog(const QString& modelFilePath, const QString& previewPath) {
    QFile f(modelFilePath);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QString jsonText = QString::fromUtf8(f.readAll());

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Параметры модели — %1").arg(QFileInfo(modelFilePath).fileName()));
    dlg.resize(620, 520);
    DeepBlackTheme::ApplyNativeDarkTitleBar(&dlg);

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(14, 14, 14, 14);
    lay->setSpacing(10);

    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(12);
    if (QFileInfo::exists(previewPath)) {
        QPixmap pm(previewPath);
        if (!pm.isNull()) {
            auto* img = new QLabel(&dlg);
            img->setFixedSize(128, 128);
            img->setStyleSheet(QStringLiteral("background-color: #08090C; border: 1px solid #1E1E1E; border-radius: 2px;"));
            img->setPixmap(pm.scaled(img->size() * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            img->setScaledContents(true);
            topRow->addWidget(img);
        }
    }
    auto* pathLbl = new QLabel(QStringLiteral("Файл:\n%1").arg(modelFilePath), &dlg);
    pathLbl->setProperty("role", "mono-secondary");
    pathLbl->setFont(DeepBlackTheme::MonoFont(8));
    pathLbl->setWordWrap(true);
    topRow->addWidget(pathLbl, 1);
    lay->addLayout(topRow);

    auto* box = new QPlainTextEdit(&dlg);
    box->setReadOnly(true);
    box->setFont(DeepBlackTheme::MonoFont(9));
    box->setPlainText(jsonText);
    lay->addWidget(box, 1);

    auto* closeBtn = new QPushButton(QStringLiteral("Закрыть"), &dlg);
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    lay->addWidget(closeBtn, 0, Qt::AlignRight);

    dlg.exec();
}

QWidget* WebStudioWidget::BuildStatusBar() {
    auto* bar = new QFrame(this);
    bar->setObjectName("StatusBarFrame");
    bar->setFixedHeight(26);

    auto* lay = new QHBoxLayout(bar);
    lay->setContentsMargins(10, 0, 10, 0);
    lay->setSpacing(12);

    m_StatusServerLabel = new QLabel(QStringLiteral("HTTP: не запущен"), bar);
    m_StatusServerLabel->setProperty("role", "mono-secondary");
    m_StatusServerLabel->setFont(DeepBlackTheme::MonoFont(8));

    m_StatusEmotionLabel = new QLabel(QStringLiteral("Глава: - · Эмоция: calm"), bar);
    m_StatusEmotionLabel->setProperty("role", "mono");
    m_StatusEmotionLabel->setFont(DeepBlackTheme::MonoFont(8));

    m_StatusWorkerLabel = new QLabel(QStringLiteral("Готово"), bar);
    m_StatusWorkerLabel->setProperty("role", "mono-secondary");
    m_StatusWorkerLabel->setFont(DeepBlackTheme::MonoFont(8));

    m_StatusGitBtn = new QPushButton(StudioIcons::Get(IconKind::Git, QColor("#888888"), 12),
                                     QStringLiteral(" Git"), bar);
    m_StatusGitBtn->setProperty("variant", "ghost");
    m_StatusGitBtn->setFont(DeepBlackTheme::MonoFont(8));
    connect(m_StatusGitBtn, &QPushButton::clicked, this, &WebStudioWidget::sourceControlRequested);

    lay->addWidget(m_StatusServerLabel);
    lay->addWidget(MakeVDiv(bar));
    lay->addWidget(m_StatusEmotionLabel);
    lay->addStretch(1);
    lay->addWidget(m_StatusWorkerLabel);
    lay->addWidget(MakeVDiv(bar));
    lay->addWidget(m_StatusGitBtn);

    return bar;
}

void WebStudioWidget::OnProjectOpened() {
    SyncFromProject();
    UpdateFFmpegStatus();
    UpdateAudioSummaryFromDisk();
    RefreshGitStatus();

    char sdkBuf[512]{};
    se_locate_studio_asset("assets/web_studio/sdk", sdkBuf, sizeof(sdkBuf));
    const QString sdkDir = QString::fromUtf8(sdkBuf);

    char libBuf[512]{};
    if (se_locate_studio_asset("assets/library", libBuf, sizeof(libBuf)) == SE_OK) {
        m_StudioLibraryDir = QString::fromUtf8(libBuf);
    } else if (!sdkDir.isEmpty()) {
        m_StudioLibraryDir = QDir(sdkDir).filePath(QStringLiteral("../../library"));
        m_StudioLibraryDir = QDir::cleanPath(m_StudioLibraryDir);
    }
    RefreshModelsPanel();

    QString serverErr;
    if (m_WebServer->Start(m_ProjectRootDir, sdkDir, m_StudioLibraryDir, &serverErr)) {
        const QUrl url = m_WebServer->EntryUrl(QStringLiteral("/web/index.html"));
        if (m_StatusServerLabel) {
            m_StatusServerLabel->setText(QStringLiteral("HTTP: %1").arg(m_WebServer->BaseUrlString()));
        }
        AppendLog(QStringLiteral("Локальный сервер запущен: %1").arg(url.toString()));
        if (m_WebViewport) {
            m_WebViewport->LoadUrl(url);
        }
    } else {
        AppendLog(QStringLiteral("Ошибка HTTP-сервера: %1").arg(serverErr));
        if (m_StatusServerLabel) {
            m_StatusServerLabel->setText(QStringLiteral("HTTP: ошибка"));
        }
    }
}

void WebStudioWidget::OnProjectClosed() {
    JoinWorker();
    if (m_WebViewport) {
        m_WebViewport->Unload();
    }
    if (m_WebServer) {
        m_WebServer->Stop();
    }
    m_ProjectRootDir.clear();
    m_LastExportedMp4.clear();
    if (m_OpenMp4Btn) m_OpenMp4Btn->setEnabled(false);
    if (m_OpenMp4DirBtn) m_OpenMp4DirBtn->setEnabled(false);
    if (m_ChapterCombo) m_ChapterCombo->clear();
    if (m_ChapterList) m_ChapterList->clear();
}

bool WebStudioWidget::SaveProject(QString* outError) {
    if (!m_Engine || !se_project_is_open(m_Engine)) return true;

    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) == SE_OK) {
        if (m_ExportResCombo) {
            const QSize sz = m_ExportResCombo->currentData().toSize();
            if (sz.isValid()) {
                info.targetWidth = sz.width();
                info.targetHeight = sz.height();
            }
        }
        if (m_ExportFpsCombo) {
            info.targetFps = m_ExportFpsCombo->currentData().toInt();
        }
        if (m_ExportBitrateSpin) {
            info.videoBitrateKbps = m_ExportBitrateSpin->value();
        }
        se_project_update_settings(m_Engine, &info);
    }

    if (se_project_save(m_Engine) != SE_OK) {
        if (outError) *outError = QString::fromUtf8(se_get_last_error(m_Engine));
        return false;
    }
    return true;
}

void WebStudioWidget::CopyAiContextToClipboard() {
    char docPath[512]{};
    if (se_locate_studio_asset("AI_ANIMATION_STANDARD.md", docPath, sizeof(docPath)) != SE_OK) {
        AppendLog(QStringLiteral("AI_ANIMATION_STANDARD.md не найден рядом с приложением."));
        return;
    }
    QFile f(QString::fromUtf8(docPath));
    if (!f.open(QIODevice::ReadOnly)) {
        AppendLog(QStringLiteral("Не удалось прочитать %1").arg(QString::fromUtf8(docPath)));
        return;
    }
    const QString text = QString::fromUtf8(f.readAll());
    if (QClipboard* cb = QApplication::clipboard()) {
        cb->setText(text);
    }
    AppendLog(QStringLiteral("AI_ANIMATION_STANDARD.md (%1 симв.) скопирован в буфер обмена.").arg(text.size()));
}

void WebStudioWidget::RefreshGitStatus() {
    if (!m_Engine || !m_StatusGitBtn || m_ProjectRootDir.isEmpty()) return;
    SEGitStatusInfo st{};
    se_git_query_status(m_Engine, m_ProjectRootDir.toUtf8().constData(), &st);
    m_StatusGitBtn->setText(QStringLiteral(" %1").arg(QString::fromUtf8(st.summary)));
}

void WebStudioWidget::SyncFromProject() {
    if (!m_Engine) return;
    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) != SE_OK) return;

    m_ProjectRootDir = QString::fromUtf8(info.rootPath);
    m_AspectW = qMax(320, info.targetWidth);
    m_AspectH = qMax(240, info.targetHeight);

    if (auto* host = dynamic_cast<AspectFrameHost*>(m_AspectStage)) {
        host->SetAspect(m_AspectW, m_AspectH);
    }

    if (m_ProjectNameLabel) m_ProjectNameLabel->setText(QString::fromUtf8(info.name));
    if (m_FormatBadge) {
        m_FormatBadge->setText(QStringLiteral("%1x%2 · %3 FPS")
                                   .arg(info.targetWidth)
                                   .arg(info.targetHeight)
                                   .arg(info.targetFps > 0 ? info.targetFps : 30));
    }
    if (m_ExportResCombo) {
        for (int i = 0; i < m_ExportResCombo->count(); ++i) {
            if (m_ExportResCombo->itemData(i).toSize() == QSize(info.targetWidth, info.targetHeight)) {
                m_ExportResCombo->setCurrentIndex(i);
                break;
            }
        }
    }
    if (m_ExportFpsCombo) {
        const int idx = m_ExportFpsCombo->findData(info.targetFps == 30 ? 30 : 60);
        if (idx >= 0) m_ExportFpsCombo->setCurrentIndex(idx);
    }
    if (m_ExportBitrateSpin) {
        m_ExportBitrateSpin->setValue(qBound(2000, info.videoBitrateKbps > 0 ? info.videoBitrateKbps : 12000, 100000));
    }

    char provBuf[64]{};
    if (se_get_tts_provider(m_Engine, provBuf, sizeof(provBuf)) == SE_OK && m_TtsProviderCombo) {
        const int idx = m_TtsProviderCombo->findData(QString::fromUtf8(provBuf));
        if (idx >= 0) m_TtsProviderCombo->setCurrentIndex(idx);
    }

    // Check if an existing mp4 export is already in project root
    const QDir dir(m_ProjectRootDir);
    const QStringList mp4s = dir.entryList({QStringLiteral("*.mp4")}, QDir::Files, QDir::Time);
    if (!mp4s.isEmpty()) {
        m_LastExportedMp4 = dir.filePath(mp4s.first());
        if (m_OpenMp4Btn) m_OpenMp4Btn->setEnabled(true);
        if (m_OpenMp4DirBtn) m_OpenMp4DirBtn->setEnabled(true);
    }
}

void WebStudioWidget::UpdateFFmpegStatus() {
    if (!m_Engine || !m_FFmpegStatusLabel) return;
    SEFFmpegStatusInfo info{};
    SEStatus st = se_probe_ffmpeg(m_Engine, "", &info);
    if (st == SE_OK && info.available) {
        m_FFmpegStatusLabel->setProperty("role", "ok");
        m_FFmpegStatusLabel->setText(QString::fromUtf8(info.versionLine));
    } else {
        m_FFmpegStatusLabel->setProperty("role", "error");
        m_FFmpegStatusLabel->setText(QString::fromUtf8(info.errorMessage));
    }
    m_FFmpegStatusLabel->style()->unpolish(m_FFmpegStatusLabel);
    m_FFmpegStatusLabel->style()->polish(m_FFmpegStatusLabel);
}

void WebStudioWidget::UpdateAudioSummaryFromDisk() {
    if (!m_AudioSummaryLabel || m_ProjectRootDir.isEmpty()) return;
    const QFileInfo mixInfo(QDir(m_ProjectRootDir).filePath(QStringLiteral("audio/master_mix.wav")));
    const QFileInfo lipInfo(QDir(m_ProjectRootDir).filePath(QStringLiteral("audio/lipsync.json")));
    const QFileInfo subInfo(QDir(m_ProjectRootDir).filePath(QStringLiteral("audio/subtitles.json")));

    if (!mixInfo.exists() || mixInfo.size() <= 44) {
        m_AudioSummaryLabel->setProperty("role", "mono-secondary");
        m_AudioSummaryLabel->setText(QStringLiteral("audio/master_mix.wav отсутствует — нажмите «Собрать озвучку и липсинк»."));
    } else {
        QString extra;
        QFile lf(lipInfo.filePath());
        if (lf.open(QIODevice::ReadOnly)) {
            const auto doc = QJsonDocument::fromJson(lf.readAll());
            if (doc.isObject()) {
                const double dur = doc.object().value(QStringLiteral("durationSec")).toDouble(0.0);
                const int fps = doc.object().value(QStringLiteral("fps")).toInt(30);
                extra = QStringLiteral(" · %1s @ %2 FPS").arg(dur, 0, 'f', 2).arg(fps);
            }
        }
        m_AudioSummaryLabel->setProperty("role", "ok");
        m_AudioSummaryLabel->setText(QStringLiteral("48 kHz Stereo WAV (%1 KB)%2 · Subtitles: %3")
                                         .arg(mixInfo.size() / 1024)
                                         .arg(extra)
                                         .arg(subInfo.exists() ? QStringLiteral("OK") : QStringLiteral("нет")));
    }
    m_AudioSummaryLabel->style()->unpolish(m_AudioSummaryLabel);
    m_AudioSummaryLabel->style()->polish(m_AudioSummaryLabel);
}

void WebStudioWidget::UpdateChaptersUi(const QVariantList& chapters) {
    m_SyncingChapters = true;
    if (m_ChapterCombo) m_ChapterCombo->clear();
    if (m_ChapterList) m_ChapterList->clear();

    for (const QVariant& v : chapters) {
        const QVariantMap m = v.toMap();
        const QString title = m.contains(QStringLiteral("label"))
            ? m.value(QStringLiteral("label")).toString()
            : m.value(QStringLiteral("title")).toString();
        const double start = m.contains(QStringLiteral("time"))
            ? m.value(QStringLiteral("time")).toDouble()
            : m.value(QStringLiteral("start")).toDouble();
        const QString label = QStringLiteral("[%1] %2").arg(FormatTimecode(start), title);

        if (m_ChapterCombo) {
            m_ChapterCombo->addItem(title, start);
        }
        if (m_ChapterList) {
            auto* item = new QListWidgetItem(label, m_ChapterList);
            item->setData(Qt::UserRole, start);
        }
    }
    m_SyncingChapters = false;
}

void WebStudioWidget::SetBusy(bool busy, const QString& statusText) {
    m_Busy.store(busy);
    if (m_BuildAudioBtn) m_BuildAudioBtn->setEnabled(!busy);
    if (m_InspectorBuildAudioBtn) m_InspectorBuildAudioBtn->setEnabled(!busy);
    if (m_QaCaptureBtn) m_QaCaptureBtn->setEnabled(!busy);
    if (m_PlayerExportBtn) m_PlayerExportBtn->setEnabled(!busy);
    if (m_InspectorExportBtn) m_InspectorExportBtn->setEnabled(!busy);
    if (m_HubBtn) m_HubBtn->setEnabled(!busy);
    if (m_StatusWorkerLabel && !statusText.isEmpty()) {
        m_StatusWorkerLabel->setText(statusText);
    }
}

void WebStudioWidget::AppendLog(const QString& line) {
    if (!m_LogBox) return;
    const QString ts = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
    m_LogBox->appendPlainText(QStringLiteral("[%1] %2").arg(ts, line));
}

void WebStudioWidget::JoinWorker() {
    if (m_Worker.joinable()) {
        m_Worker.join();
    }
}

void WebStudioWidget::OnBuildAudioClicked() {
    if (!m_Engine || m_ProjectRootDir.isEmpty() || m_Busy.load()) return;
    JoinWorker();

    const QString projectDir = m_ProjectRootDir;
    const int fps = m_ExportFpsCombo ? m_ExportFpsCombo->currentData().toInt() : 30;
    const QString provider = m_TtsProviderCombo ? m_TtsProviderCombo->currentData().toString() : QStringLiteral("auto");

    SetBusy(true, QStringLiteral("Генерация озвучки и авто-липсинка..."));
    AppendLog(QStringLiteral("Запуск Voice & Audio Manager (provider=%1, fps=%2)...").arg(provider).arg(fps));

    m_Worker = std::thread([this, projectDir, fps, provider]() {
        SEAudioMixReport report{};
        const QByteArray dirUtf8 = projectDir.toUtf8();
        const QByteArray provUtf8 = provider.toUtf8();
        const SEStatus st = se_web_build_audio(m_Engine, dirUtf8.constData(), fps, provUtf8.constData(), &report);
        const QString err = (st == SE_OK) ? QString() : QString::fromUtf8(se_get_last_error(m_Engine));

        QMetaObject::invokeMethod(this, [this, st, report, err]() {
            SetBusy(false, st == SE_OK ? QStringLiteral("Озвучка и липсинк готовы") : QStringLiteral("Ошибка озвучки"));
            if (st == SE_OK) {
                AppendLog(QStringLiteral("OK: длительность=%1s, RMS=%2, Peak=%3, реплик=%4, кадров липсинка=%5")
                              .arg(report.totalDurationSec, 0, 'f', 2)
                              .arg(report.masterRms, 0, 'f', 4)
                              .arg(report.masterPeak, 0, 'f', 4)
                              .arg(report.voiceLineCount)
                              .arg(report.lipSyncFrameCount));
                UpdateAudioSummaryFromDisk();
                if (m_WebViewport) m_WebViewport->ReloadScene();
            } else {
                AppendLog(QStringLiteral("ERROR: %1").arg(err));
                QMessageBox::critical(this, QStringLiteral("Ошибка озвучки / аудиомикса"), err);
            }
        }, Qt::QueuedConnection);
    });
}

void WebStudioWidget::OnQaCaptureClicked() {
    if (!m_Engine || m_ProjectRootDir.isEmpty() || m_Busy.load()) return;
    JoinWorker();

    const QString projectDir = m_ProjectRootDir;
    SetBusy(true, QStringLiteral("QA-сэмплер: захват каждого 5-го кадра..."));
    AppendLog(QStringLiteral("Запуск QA-сэмплера (step=5, contact_sheet=true)..."));

    m_Worker = std::thread([this, projectDir]() {
        SEWebQAReport report{};
        const QByteArray dirUtf8 = projectDir.toUtf8();
        const SEStatus st = se_web_qa_capture(m_Engine, dirUtf8.constData(), 5, 1, 0, &report);
        const QString err = (st == SE_OK) ? QString() : QString::fromUtf8(se_get_last_error(m_Engine));

        QMetaObject::invokeMethod(this, [this, st, report, err]() {
            SetBusy(false, st == SE_OK && report.passed ? QStringLiteral("QA пройден") : QStringLiteral("QA: есть замечания"));
            if (st == SE_OK) {
                AppendLog(QStringLiteral("QA: %1 | Контакт-листы: %2 | Каталог: %3")
                              .arg(QString::fromUtf8(report.summary))
                              .arg(report.contactSheetCount)
                              .arg(QString::fromUtf8(report.outputDir)));
                const QString outDir = QString::fromUtf8(report.outputDir);
                if (!outDir.isEmpty() && QFileInfo::exists(outDir)) {
                    QDesktopServices::openUrl(QUrl::fromLocalFile(outDir));
                }
            } else {
                AppendLog(QStringLiteral("QA ERROR: %1").arg(err));
                QMessageBox::warning(this, QStringLiteral("QA-проверка"), err);
            }
        }, Qt::QueuedConnection);
    });
}

void WebStudioWidget::OnExportMp4Clicked() {
    if (!m_Engine || m_ProjectRootDir.isEmpty() || m_Busy.load()) return;

    const QString defaultOut = QDir(m_ProjectRootDir).filePath(QStringLiteral("render_export.mp4"));
    const QString outPath = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Экспорт анимации в MP4"),
        defaultOut,
        QStringLiteral("MP4 Video (*.mp4)"));
    if (outPath.isEmpty()) return;

    JoinWorker();
    const QString projectDir = m_ProjectRootDir;
    const QSize sz = m_ExportResCombo ? m_ExportResCombo->currentData().toSize() : QSize(1920, 1080);
    const int fps = m_ExportFpsCombo ? m_ExportFpsCombo->currentData().toInt() : 60;
    const int bitrate = m_ExportBitrateSpin ? m_ExportBitrateSpin->value() : 12000;
    const int workers = m_ExportWorkersSpin ? m_ExportWorkersSpin->value() : 0;

    SetBusy(true, QStringLiteral("Многопоточный рендер MP4 (%1x%2 @ %3 FPS)...").arg(sz.width()).arg(sz.height()).arg(fps));
    AppendLog(QStringLiteral("Старт экспорта MP4 -> %1 (%2x%3, %4 FPS, %5 kbps, workers=%6)")
                  .arg(outPath)
                  .arg(sz.width())
                  .arg(sz.height())
                  .arg(fps)
                  .arg(bitrate)
                  .arg(workers == 0 ? QStringLiteral("auto") : QString::number(workers)));

    m_Worker = std::thread([this, projectDir, outPath, sz, fps, bitrate, workers]() {
        const QByteArray dirUtf8 = projectDir.toUtf8();
        const QByteArray outUtf8 = outPath.toUtf8();
        const SEStatus st = se_web_export_mp4_ex(m_Engine, dirUtf8.constData(), outUtf8.constData(),
                                                 sz.width(), sz.height(), fps, bitrate, workers);
        const QString err = (st == SE_OK) ? QString() : QString::fromUtf8(se_get_last_error(m_Engine));

        QMetaObject::invokeMethod(this, [this, st, outPath, err]() {
            SetBusy(false, st == SE_OK ? QStringLiteral("MP4 готов") : QStringLiteral("Ошибка экспорта MP4"));
            if (st == SE_OK) {
                m_LastExportedMp4 = outPath;
                if (m_OpenMp4Btn) m_OpenMp4Btn->setEnabled(true);
                if (m_OpenMp4DirBtn) m_OpenMp4DirBtn->setEnabled(true);
                const qint64 kb = QFileInfo(outPath).size() / 1024;
                AppendLog(QStringLiteral("MP4 успешно сохранён: %1 (%2 KB)").arg(outPath).arg(kb));
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(outPath).absolutePath()));
            } else {
                AppendLog(QStringLiteral("EXPORT ERROR: %1").arg(err));
                QMessageBox::critical(this, QStringLiteral("Ошибка экспорта MP4"), err);
            }
        }, Qt::QueuedConnection);
    });
}

void WebStudioWidget::OnOpenProjectFolderClicked() {
    if (!m_ProjectRootDir.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_ProjectRootDir));
    }
}

void WebStudioWidget::OnOpenExportedMp4Clicked() {
    if (!m_LastExportedMp4.isEmpty() && QFileInfo::exists(m_LastExportedMp4)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_LastExportedMp4));
    }
}

void WebStudioWidget::OnOpenExportFolderClicked() {
    if (!m_LastExportedMp4.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_LastExportedMp4).absolutePath()));
    }
}

void WebStudioWidget::OnTogglePlayClicked() {
    if (!m_WebViewport) return;
    if (m_IsPlaying) {
        m_WebViewport->Pause();
    } else {
        m_WebViewport->Play();
    }
}

void WebStudioWidget::OnStopResetClicked() {
    if (!m_WebViewport) return;
    m_WebViewport->Pause();
    m_WebViewport->SeekTo(0.0);
}

void WebStudioWidget::OnToggleMuteClicked() {
    m_IsMuted = !m_IsMuted;
    if (m_MuteBtn) {
        m_MuteBtn->setIcon(StudioIcons::Get(m_IsMuted ? IconKind::VolumeMute : IconKind::Volume,
                                            m_IsMuted ? QColor("#888888") : QColor("#E6E6E6"), 14));
    }
    if (m_WebViewport) {
        m_WebViewport->SetMuted(m_IsMuted);
    }
}

} // namespace SpaceEngine::UI
