// File: src/UI/ProjectHubWidget.cpp
#include "ProjectHubWidget.hpp"
#include "DeepBlackTheme.hpp"
#include "StudioIcons.hpp"
#include "TemplateCardWidget.hpp"

#include <QButtonGroup>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace SpaceEngine::UI {

namespace {

struct ResolutionPreset {
    const char* label;
    int w;
    int h;
};

constexpr ResolutionPreset kResPresets[] = {
    {"16:9  1920x1080 (Full HD)", 1920, 1080},
    {"16:9  3840x2160 (4K UHD)",  3840, 2160},
    {"9:16  1080x1920 (Vertical)", 1080, 1920},
    {"1:1   1080x1080 (Square)",  1080, 1080},
    {"9:19.5  1080x2340 (Mobile Portrait)", 1080, 2340},
    {"19.5:9  2340x1080 (Mobile Landscape)", 2340, 1080},
    {"16:9  1280x720 (HD)",       1280, 720},
    {"Custom", 0, 0}
};

QString FpsLabel(int fps) {
    if (fps == 0) return QStringLiteral("Uncapped");
    return QString::number(fps) + QStringLiteral(" FPS");
}

} // namespace

ProjectHubWidget::ProjectHubWidget(SEEngineHandle* engine, QWidget* parent)
    : QWidget(parent), m_Engine(engine) {
    setObjectName("HubRoot");
    BuildUi();
    RefreshAll();
    SelectTemplate(SE_TEMPLATE_3D_PC);
}

void ProjectHubWidget::BuildUi() {
    auto* rootLayout = new QHBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    rootLayout->addWidget(BuildSidebar());

    m_MainSplitter = new QSplitter(Qt::Horizontal, this);
    m_MainSplitter->setChildrenCollapsible(false);
    m_MainSplitter->setHandleWidth(1);

    m_CenterStack = new QStackedWidget(m_MainSplitter);
    m_CenterStack->addWidget(BuildProjectsPage());
    m_CenterStack->addWidget(BuildTemplatesPage());
    m_CenterStack->addWidget(BuildSettingsPage());

    m_CreatePanelContainer = BuildCreatePanel();

    m_MainSplitter->addWidget(m_CenterStack);
    m_MainSplitter->addWidget(m_CreatePanelContainer);
    m_MainSplitter->setStretchFactor(0, 3);
    m_MainSplitter->setStretchFactor(1, 1);
    m_MainSplitter->setSizes({820, 360});

    rootLayout->addWidget(m_MainSplitter, 1);
}

QWidget* ProjectHubWidget::BuildSidebar() {
    auto* side = new QFrame(this);
    side->setObjectName("HubSidebar");
    side->setFixedWidth(212);

    auto* layout = new QVBoxLayout(side);
    layout->setContentsMargins(14, 18, 14, 16);
    layout->setSpacing(6);

    // Brand block
    auto* brandTitle = new QLabel(QStringLiteral("Space Engine Studio"), side);
    brandTitle->setFont(DeepBlackTheme::UiFont(12, QFont::DemiBold));
    auto* brandSub = new QLabel(QStringLiteral("PROJECT HUB"), side);
    brandSub->setProperty("role", "mono-secondary");
    brandSub->setFont(DeepBlackTheme::MonoFont(8, QFont::Medium));
    layout->addWidget(brandTitle);
    layout->addWidget(brandSub);
    layout->addSpacing(14);

    auto* div1 = new QFrame(side);
    div1->setObjectName("DividerH");
    layout->addWidget(div1);
    layout->addSpacing(8);

    auto* navGroup = new QButtonGroup(this);
    navGroup->setExclusive(true);

    auto makeNav = [&](const QString& text, IconKind icon, int pageIdx) -> QPushButton* {
        auto* btn = new QPushButton(StudioIcons::Get(icon, QColor("#C8C8C8"), 15), text, side);
        btn->setProperty("variant", "nav");
        btn->setCheckable(true);
        btn->setIconSize(QSize(15, 15));
        navGroup->addButton(btn, pageIdx);
        connect(btn, &QPushButton::clicked, this, [this, pageIdx]() { SelectSection(pageIdx); });
        layout->addWidget(btn);
        return btn;
    };

    m_NavProjectsBtn  = makeNav(QStringLiteral("  Проекты"),   IconKind::Projects,  0);
    m_NavTemplatesBtn = makeNav(QStringLiteral("  Шаблоны"),   IconKind::Templates, 1);
    m_NavSettingsBtn  = makeNav(QStringLiteral("  Настройки"), IconKind::Settings,  2);
    m_NavProjectsBtn->setChecked(true);

    layout->addStretch(1);

    auto* div2 = new QFrame(side);
    div2->setObjectName("DividerH");
    layout->addWidget(div2);
    layout->addSpacing(8);

    auto* openDiskBtn = new QPushButton(StudioIcons::Get(IconKind::Folder, QColor("#E6E6E6"), 14),
                                        QStringLiteral("  Открыть с диска..."), side);
    openDiskBtn->setIconSize(QSize(14, 14));
    connect(openDiskBtn, &QPushButton::clicked, this, &ProjectHubWidget::OnOpenExistingClicked);
    layout->addWidget(openDiskBtn);

    return side;
}

QWidget* ProjectHubWidget::BuildProjectsPage() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(14);

    auto* headerRow = new QHBoxLayout();
    headerRow->setSpacing(10);
    auto* title = new QLabel(QStringLiteral("Проекты"), page);
    title->setFont(DeepBlackTheme::UiFont(16, QFont::DemiBold));
    headerRow->addWidget(title);
    headerRow->addStretch(1);

    m_SearchEdit = new QLineEdit(page);
    m_SearchEdit->setPlaceholderText(QStringLiteral("Поиск по имени или пути..."));
    m_SearchEdit->setMinimumWidth(200);
    m_SearchEdit->setMaximumWidth(280);
    connect(m_SearchEdit, &QLineEdit::textChanged, this, [this]() { RefreshRecentProjects(); });
    headerRow->addWidget(m_SearchEdit);

    m_FilterTemplateCombo = new QComboBox(page);
    m_FilterTemplateCombo->addItem(QStringLiteral("Все шаблоны"), -1);
    for (int i = 0; i <= 5; ++i) {
        m_FilterTemplateCombo->addItem(StudioIcons::TemplateDisplayName(static_cast<SEProjectTemplate>(i)), i);
    }
    connect(m_FilterTemplateCombo, &QComboBox::currentIndexChanged, this, [this]() { RefreshRecentProjects(); });
    headerRow->addWidget(m_FilterTemplateCombo);

    layout->addLayout(headerRow);

    auto* scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);

    m_RecentListContainer = new QWidget(scroll);
    m_RecentListLayout = new QVBoxLayout(m_RecentListContainer);
    m_RecentListLayout->setContentsMargins(0, 0, 4, 0);
    m_RecentListLayout->setSpacing(8);

    m_RecentEmptyLabel = new QLabel(
        QStringLiteral("Нет недавних проектов.\nВыберите шаблон справа или перейдите в раздел «Шаблоны», чтобы создать первый проект."),
        m_RecentListContainer);
    m_RecentEmptyLabel->setProperty("role", "secondary");
    m_RecentEmptyLabel->setAlignment(Qt::AlignCenter);
    m_RecentEmptyLabel->setMinimumHeight(180);
    m_RecentListLayout->addWidget(m_RecentEmptyLabel);
    m_RecentListLayout->addStretch(1);

    scroll->setWidget(m_RecentListContainer);
    layout->addWidget(scroll, 1);

    return page;
}

QWidget* ProjectHubWidget::BuildTemplatesPage() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(12);

    auto* title = new QLabel(QStringLiteral("Шаблоны проектов"), page);
    title->setFont(DeepBlackTheme::UiFont(16, QFont::DemiBold));
    auto* sub = new QLabel(QStringLiteral("Каждый шаблон настраивает камеру, сетку, оверлеи, тени и активные панели редактора."), page);
    sub->setProperty("role", "secondary");
    layout->addWidget(title);
    layout->addWidget(sub);

    auto* scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);

    m_TemplateGridHost = new QWidget(scroll);
    m_TemplateGridLayout = new QGridLayout(m_TemplateGridHost);
    m_TemplateGridLayout->setContentsMargins(0, 4, 4, 4);
    m_TemplateGridLayout->setSpacing(10);

    for (int i = 0; i <= 5; ++i) {
        auto tpl = static_cast<SEProjectTemplate>(i);
        auto* card = new TemplateCardWidget(tpl, m_TemplateGridHost);
        connect(card, &TemplateCardWidget::clicked, this, [this](SEProjectTemplate t) {
            SelectTemplate(t);
        });
        connect(card, &TemplateCardWidget::doubleClicked, this, [this](SEProjectTemplate t) {
            SelectTemplate(t);
            if (m_NameEdit) {
                m_NameEdit->setFocus();
                m_NameEdit->selectAll();
            }
        });
        m_TemplateCards.push_back(card);
    }

    scroll->setWidget(m_TemplateGridHost);
    layout->addWidget(scroll, 1);
    RelayoutTemplateGrid();
    return page;
}

QWidget* ProjectHubWidget::BuildSettingsPage() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(14);

    auto* title = new QLabel(QStringLiteral("Настройки студии"), page);
    title->setFont(DeepBlackTheme::UiFont(16, QFont::DemiBold));
    layout->addWidget(title);

    auto* card = new QFrame(page);
    card->setObjectName("SectionCard");
    auto* form = new QFormLayout(card);
    form->setContentsMargins(16, 16, 16, 16);
    form->setSpacing(12);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    // Default projects dir
    auto* dirRow = new QHBoxLayout();
    dirRow->setSpacing(6);
    m_DefaultDirEdit = new QLineEdit(card);
    m_DefaultDirEdit->setProperty("mono", true);
    auto* browseDirBtn = new QPushButton(QStringLiteral("Обзор..."), card);
    connect(browseDirBtn, &QPushButton::clicked, this, [this]() {
        const QString picked = QFileDialog::getExistingDirectory(this, QStringLiteral("Каталог проектов по умолчанию"), m_DefaultDirEdit->text());
        if (!picked.isEmpty()) {
            m_DefaultDirEdit->setText(QDir::cleanPath(picked));
        }
    });
    dirRow->addWidget(m_DefaultDirEdit, 1);
    dirRow->addWidget(browseDirBtn);
    form->addRow(QStringLiteral("Каталог проектов"), dirRow);

    // Default FPS
    m_DefaultFpsCombo = new QComboBox(card);
    m_DefaultFpsCombo->addItem(QStringLiteral("30 FPS"), 30);
    m_DefaultFpsCombo->addItem(QStringLiteral("60 FPS"), 60);
    m_DefaultFpsCombo->addItem(QStringLiteral("Без ограничения"), 0);
    form->addRow(QStringLiteral("FPS по умолчанию"), m_DefaultFpsCombo);

    // FFmpeg path
    auto* ffRow = new QHBoxLayout();
    ffRow->setSpacing(6);
    m_FFmpegPathEdit = new QLineEdit(card);
    m_FFmpegPathEdit->setProperty("mono", true);
    m_FFmpegPathEdit->setPlaceholderText(QStringLiteral("ffmpeg (из PATH) или путь к ffmpeg.exe"));
    auto* ffBrowseBtn = new QPushButton(QStringLiteral("Обзор..."), card);
    connect(ffBrowseBtn, &QPushButton::clicked, this, [this]() {
        const QString picked = QFileDialog::getOpenFileName(this, QStringLiteral("Укажите исполняемый файл FFmpeg"), m_FFmpegPathEdit->text());
        if (!picked.isEmpty()) {
            m_FFmpegPathEdit->setText(QDir::cleanPath(picked));
        }
    });
    auto* ffTestBtn = new QPushButton(QStringLiteral("Проверить"), card);
    connect(ffTestBtn, &QPushButton::clicked, this, &ProjectHubWidget::OnProbeFFmpegClicked);
    ffRow->addWidget(m_FFmpegPathEdit, 1);
    ffRow->addWidget(ffBrowseBtn);
    ffRow->addWidget(ffTestBtn);
    form->addRow(QStringLiteral("Путь к FFmpeg"), ffRow);

    m_FFmpegStatusLabel = new QLabel(card);
    m_FFmpegStatusLabel->setWordWrap(true);
    m_FFmpegStatusLabel->setProperty("role", "mono-secondary");
    form->addRow(QStringLiteral("Статус FFmpeg"), m_FFmpegStatusLabel);

    // Voice & TTS Settings
    m_TtsProviderCombo = new QComboBox(card);
    m_TtsProviderCombo->addItem(QStringLiteral("auto (Локальный TTS -> edge-tts)"), QStringLiteral("auto"));
    m_TtsProviderCombo->addItem(QStringLiteral("edge-tts (>= 7.3.1)"), QStringLiteral("edge-tts"));
    m_TtsProviderCombo->addItem(QStringLiteral("local (Silero / Piper / F5-TTS / XTTS-v2)"), QStringLiteral("local"));
    m_TtsProviderCombo->addItem(QStringLiteral("elevenlabs (API-ключ)"), QStringLiteral("elevenlabs"));
    form->addRow(QStringLiteral("Провайдер озвучки"), m_TtsProviderCombo);

    m_LocalTtsEndpointEdit = new QLineEdit(card);
    m_LocalTtsEndpointEdit->setProperty("mono", true);
    m_LocalTtsEndpointEdit->setPlaceholderText(QStringLiteral("http://127.0.0.1:8000/tts (опционально для Silero/Piper/XTTS)"));
    form->addRow(QStringLiteral("Локальный TTS URL"), m_LocalTtsEndpointEdit);

    m_ElevenLabsKeyEdit = new QLineEdit(card);
    m_ElevenLabsKeyEdit->setProperty("mono", true);
    m_ElevenLabsKeyEdit->setEchoMode(QLineEdit::Password);
    m_ElevenLabsKeyEdit->setPlaceholderText(QStringLiteral("sk_... (опционально, хранится локально в studio_config.json)"));
    form->addRow(QStringLiteral("ElevenLabs API Key"), m_ElevenLabsKeyEdit);

    auto* saveRow = new QHBoxLayout();
    auto* saveSettingsBtn = new QPushButton(QStringLiteral("Сохранить настройки"), card);
    saveSettingsBtn->setProperty("variant", "primary");
    connect(saveSettingsBtn, &QPushButton::clicked, this, [this]() {
        if (!m_Engine) return;
        SEStatus st1 = se_set_default_projects_dir(m_Engine, m_DefaultDirEdit->text().toUtf8().constData());
        SEStatus st2 = se_set_ffmpeg_path(m_Engine, m_FFmpegPathEdit->text().trimmed().toUtf8().constData());
        SEStatus st3 = se_set_default_target_fps(m_Engine, m_DefaultFpsCombo->currentData().toInt());
        SEStatus st4 = se_set_tts_provider(m_Engine, m_TtsProviderCombo->currentData().toString().toUtf8().constData());
        SEStatus st5 = se_set_local_tts_endpoint(m_Engine, m_LocalTtsEndpointEdit->text().trimmed().toUtf8().constData());
        SEStatus st6 = se_set_elevenlabs_api_key(m_Engine, m_ElevenLabsKeyEdit->text().trimmed().toUtf8().constData());
        if (st1 != SE_OK || st2 != SE_OK || st3 != SE_OK || st4 != SE_OK || st5 != SE_OK || st6 != SE_OK) {
            m_SettingsStatusLabel->setProperty("role", "error");
            m_SettingsStatusLabel->setText(QString::fromUtf8(se_get_last_error(m_Engine)));
        } else {
            m_SettingsStatusLabel->setProperty("role", "ok");
            m_SettingsStatusLabel->setText(QStringLiteral("Настройки сохранены в studio_config.json"));
            if (m_DirEdit) m_DirEdit->setText(m_DefaultDirEdit->text());
            ValidateCreateForm();
        }
        m_SettingsStatusLabel->style()->unpolish(m_SettingsStatusLabel);
        m_SettingsStatusLabel->style()->polish(m_SettingsStatusLabel);
        OnProbeFFmpegClicked();
    });
    m_SettingsStatusLabel = new QLabel(card);
    m_SettingsStatusLabel->setProperty("role", "secondary");
    saveRow->addWidget(saveSettingsBtn);
    saveRow->addWidget(m_SettingsStatusLabel, 1);
    form->addRow(QString(), saveRow);

    layout->addWidget(card);

    // Diagnostics card (transparent info about debug overlay & fonts)
    auto* infoCard = new QFrame(page);
    infoCard->setObjectName("SectionCard");
    auto* infoLayout = new QVBoxLayout(infoCard);
    infoLayout->setContentsMargins(16, 14, 16, 14);
    infoLayout->setSpacing(6);
    auto* infoHead = new QLabel(QStringLiteral("КОНФИГУРАЦИЯ СБОРКИ"), infoCard);
    infoHead->setProperty("role", "section-title");
    const QString debugState = se_imgui_debug_is_compiled()
        ? QStringLiteral("Dear ImGui Debug Overlay: доступен (меню Debug в редакторе)")
        : QStringLiteral("Dear ImGui Debug Overlay: отключён флагом сборки");
    auto* debugLbl = new QLabel(debugState, infoCard);
    debugLbl->setProperty("role", "mono-secondary");
    infoLayout->addWidget(infoHead);
    infoLayout->addWidget(debugLbl);
    layout->addWidget(infoCard);

    layout->addStretch(1);
    return page;
}

QWidget* ProjectHubWidget::BuildCreatePanel() {
    auto* outer = new QFrame(this);
    outer->setObjectName("HubCreatePanel");
    outer->setMinimumWidth(290);
    outer->setMaximumWidth(460);

    auto* outerLayout = new QVBoxLayout(outer);
    outerLayout->setContentsMargins(0, 0, 0, 0);

    auto* scroll = new QScrollArea(outer);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* content = new QWidget(scroll);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(10);

    auto* heading = new QLabel(QStringLiteral("НОВЫЙ ПРОЕКТ"), content);
    heading->setProperty("role", "section-title");
    layout->addWidget(heading);

    // Name
    layout->addWidget(new QLabel(QStringLiteral("Имя проекта"), content));
    m_NameEdit = new QLineEdit(QStringLiteral("NewScene"), content);
    m_NameEdit->setPlaceholderText(QStringLiteral("Например: OrbitalStation"));
    connect(m_NameEdit, &QLineEdit::textChanged, this, [this]() { ValidateCreateForm(); });
    layout->addWidget(m_NameEdit);

    // Directory
    layout->addWidget(new QLabel(QStringLiteral("Путь на диске"), content));
    auto* pathRow = new QHBoxLayout();
    pathRow->setSpacing(6);
    m_DirEdit = new QLineEdit(content);
    m_DirEdit->setProperty("mono", true);
    connect(m_DirEdit, &QLineEdit::textChanged, this, [this]() { ValidateCreateForm(); });
    auto* browseBtn = new QPushButton(StudioIcons::Get(IconKind::Folder, QColor("#E6E6E6"), 14), QString(), content);
    browseBtn->setToolTip(QStringLiteral("Выбрать каталог"));
    browseBtn->setFixedWidth(34);
    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        const QString picked = QFileDialog::getExistingDirectory(this, QStringLiteral("Папка для нового проекта"), m_DirEdit->text());
        if (!picked.isEmpty()) {
            m_DirEdit->setText(QDir::cleanPath(picked));
        }
    });
    pathRow->addWidget(m_DirEdit, 1);
    pathRow->addWidget(browseBtn);
    layout->addLayout(pathRow);

    m_FullPathPreviewLabel = new QLabel(content);
    m_FullPathPreviewLabel->setProperty("role", "mono-secondary");
    m_FullPathPreviewLabel->setWordWrap(true);
    m_FullPathPreviewLabel->setFont(DeepBlackTheme::MonoFont(8));
    layout->addWidget(m_FullPathPreviewLabel);

    auto* div1 = new QFrame(content);
    div1->setObjectName("DividerH");
    layout->addWidget(div1);

    // Template
    layout->addWidget(new QLabel(QStringLiteral("Шаблон"), content));
    m_TemplateCombo = new QComboBox(content);
    for (int i = 0; i <= 5; ++i) {
        m_TemplateCombo->addItem(StudioIcons::TemplateDisplayName(static_cast<SEProjectTemplate>(i)), i);
    }
    connect(m_TemplateCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_SyncingForm || idx < 0) return;
        SelectTemplate(static_cast<SEProjectTemplate>(m_TemplateCombo->itemData(idx).toInt()));
    });
    layout->addWidget(m_TemplateCombo);

    // Platform
    layout->addWidget(new QLabel(QStringLiteral("Целевая платформа"), content));
    m_PlatformCombo = new QComboBox(content);
    m_PlatformCombo->addItem(QStringLiteral("PC (Windows / Linux)"), static_cast<int>(SE_PLATFORM_PC));
    m_PlatformCombo->addItem(QStringLiteral("Mobile (Android / iOS)"), static_cast<int>(SE_PLATFORM_MOBILE));
    m_PlatformCombo->addItem(QStringLiteral("Video Render"), static_cast<int>(SE_PLATFORM_VIDEO));
    connect(m_PlatformCombo, &QComboBox::currentIndexChanged, this, [this]() { ValidateCreateForm(); });
    layout->addWidget(m_PlatformCombo);

    // Resolution preset
    layout->addWidget(new QLabel(QStringLiteral("Соотношение сторон и разрешение"), content));
    m_ResolutionPresetCombo = new QComboBox(content);
    for (const auto& preset : kResPresets) {
        m_ResolutionPresetCombo->addItem(QString::fromUtf8(preset.label));
    }
    connect(m_ResolutionPresetCombo, &QComboBox::currentIndexChanged, this, &ProjectHubWidget::ApplyResolutionPreset);
    layout->addWidget(m_ResolutionPresetCombo);

    auto* resSpinRow = new QHBoxLayout();
    resSpinRow->setSpacing(6);
    m_WidthSpin = new QSpinBox(content);
    m_WidthSpin->setRange(320, 7680);
    m_WidthSpin->setValue(1920);
    m_WidthSpin->setPrefix(QStringLiteral("W "));
    m_HeightSpin = new QSpinBox(content);
    m_HeightSpin->setRange(240, 4320);
    m_HeightSpin->setValue(1080);
    m_HeightSpin->setPrefix(QStringLiteral("H "));
    auto onManualRes = [this]() {
        if (m_SyncingForm) return;
        m_SyncingForm = true;
        m_ResolutionPresetCombo->setCurrentIndex(static_cast<int>(std::size(kResPresets)) - 1);
        m_SyncingForm = false;
        ValidateCreateForm();
    };
    connect(m_WidthSpin, qOverload<int>(&QSpinBox::valueChanged), this, onManualRes);
    connect(m_HeightSpin, qOverload<int>(&QSpinBox::valueChanged), this, onManualRes);
    resSpinRow->addWidget(m_WidthSpin, 1);
    resSpinRow->addWidget(m_HeightSpin, 1);
    layout->addLayout(resSpinRow);

    // FPS
    layout->addWidget(new QLabel(QStringLiteral("Целевой FPS"), content));
    m_FpsCombo = new QComboBox(content);
    m_FpsCombo->addItem(QStringLiteral("30 FPS"), 30);
    m_FpsCombo->addItem(QStringLiteral("60 FPS"), 60);
    m_FpsCombo->addItem(QStringLiteral("Без ограничения"), 0);
    m_FpsCombo->setCurrentIndex(1);
    layout->addWidget(m_FpsCombo);

    layout->addStretch(1);

    m_ValidationLabel = new QLabel(content);
    m_ValidationLabel->setWordWrap(true);
    m_ValidationLabel->setFont(DeepBlackTheme::UiFont(8));
    layout->addWidget(m_ValidationLabel);

    m_CreateBtn = new QPushButton(StudioIcons::Get(IconKind::Plus, QColor("#050505"), 14),
                                  QStringLiteral("  Создать проект"), content);
    m_CreateBtn->setProperty("variant", "primary");
    m_CreateBtn->setMinimumHeight(34);
    connect(m_CreateBtn, &QPushButton::clicked, this, &ProjectHubWidget::OnCreateProjectClicked);
    layout->addWidget(m_CreateBtn);

    scroll->setWidget(content);
    outerLayout->addWidget(scroll);
    return outer;
}

void ProjectHubWidget::SelectSection(int index) {
    if (!m_CenterStack) return;
    m_CenterStack->setCurrentIndex(index);
    if (m_NavProjectsBtn)  m_NavProjectsBtn->setChecked(index == 0);
    if (m_NavTemplatesBtn) m_NavTemplatesBtn->setChecked(index == 1);
    if (m_NavSettingsBtn)  m_NavSettingsBtn->setChecked(index == 2);
    if (m_CreatePanelContainer) {
        m_CreatePanelContainer->setVisible(index != 2);
    }
    if (index == 1) RelayoutTemplateGrid();
    if (index == 2) RefreshSettingsUi();
}

void ProjectHubWidget::SelectTemplate(SEProjectTemplate tpl) {
    for (auto* card : m_TemplateCards) {
        if (card) card->setSelected(card->templateType() == tpl);
    }
    ApplyTemplateDefaultsToForm(tpl);
}

void ProjectHubWidget::ApplyTemplateDefaultsToForm(SEProjectTemplate tpl) {
    m_SyncingForm = true;
    if (m_TemplateCombo) {
        int idx = m_TemplateCombo->findData(static_cast<int>(tpl));
        if (idx >= 0) m_TemplateCombo->setCurrentIndex(idx);
    }

    int presetIdx = 0;
    SEPlatformTarget plat = SE_PLATFORM_PC;
    int fpsIdx = 1; // 60 FPS

    switch (tpl) {
        case SE_TEMPLATE_3D_PC:
            plat = SE_PLATFORM_PC; presetIdx = 0; fpsIdx = 1; break;
        case SE_TEMPLATE_3D_MOBILE:
            plat = SE_PLATFORM_MOBILE; presetIdx = 4; fpsIdx = 1; break;
        case SE_TEMPLATE_2D_GAME:
            plat = SE_PLATFORM_PC; presetIdx = 0; fpsIdx = 1; break;
        case SE_TEMPLATE_VIDEO_SIM:
            plat = SE_PLATFORM_VIDEO; presetIdx = 0; fpsIdx = 0; break; // 30 FPS default for video
        case SE_TEMPLATE_SHOWCASE:
            plat = SE_PLATFORM_PC; presetIdx = 0; fpsIdx = 1; break;
        case SE_TEMPLATE_WEB_ANIM:
            plat = SE_PLATFORM_VIDEO; presetIdx = 0; fpsIdx = 0; break;
    }

    if (m_PlatformCombo) {
        int pIdx = m_PlatformCombo->findData(static_cast<int>(plat));
        if (pIdx >= 0) m_PlatformCombo->setCurrentIndex(pIdx);
    }
    if (m_ResolutionPresetCombo) {
        m_ResolutionPresetCombo->setCurrentIndex(presetIdx);
    }
    if (m_WidthSpin && m_HeightSpin) {
        m_WidthSpin->setValue(kResPresets[presetIdx].w);
        m_HeightSpin->setValue(kResPresets[presetIdx].h);
    }
    if (m_FpsCombo) {
        m_FpsCombo->setCurrentIndex(fpsIdx);
    }
    m_SyncingForm = false;
    ValidateCreateForm();
}

void ProjectHubWidget::ApplyResolutionPreset(int presetIndex) {
    if (m_SyncingForm || presetIndex < 0 || presetIndex >= static_cast<int>(std::size(kResPresets))) return;
    const auto& p = kResPresets[presetIndex];
    if (p.w > 0 && p.h > 0) {
        m_SyncingForm = true;
        m_WidthSpin->setValue(p.w);
        m_HeightSpin->setValue(p.h);
        m_SyncingForm = false;
    }
    ValidateCreateForm();
}

void ProjectHubWidget::ValidateCreateForm() {
    if (!m_Engine || !m_NameEdit || !m_DirEdit) return;

    const QString name = m_NameEdit->text().trimmed();
    const QString baseDir = QDir::cleanPath(m_DirEdit->text().trimmed());
    const QString targetPath = baseDir.isEmpty() ? name : (baseDir + "/" + name);
    m_FullPathPreviewLabel->setText(targetPath);

    SEProjectCreateParams params{};
    const QByteArray nameUtf8 = name.toUtf8();
    const QByteArray dirUtf8 = baseDir.toUtf8();
    params.name = nameUtf8.constData();
    params.directoryPath = dirUtf8.constData();
    params.templateType = static_cast<SEProjectTemplate>(m_TemplateCombo->currentData().toInt());
    params.platform = static_cast<SEPlatformTarget>(m_PlatformCombo->currentData().toInt());
    params.targetWidth = m_WidthSpin->value();
    params.targetHeight = m_HeightSpin->value();
    params.targetFps = m_FpsCombo->currentData().toInt();

    SEStatus st = se_validate_project_create(m_Engine, &params);
    if (st == SE_OK) {
        m_ValidationLabel->setProperty("role", "ok");
        m_ValidationLabel->setText(QStringLiteral("Конфигурация валидна — проект готов к созданию."));
        m_CreateBtn->setEnabled(true);
    } else {
        m_ValidationLabel->setProperty("role", "error");
        m_ValidationLabel->setText(QString::fromUtf8(se_get_last_error(m_Engine)));
        m_CreateBtn->setEnabled(false);
    }
    m_ValidationLabel->style()->unpolish(m_ValidationLabel);
    m_ValidationLabel->style()->polish(m_ValidationLabel);
}

void ProjectHubWidget::OnCreateProjectClicked() {
    if (!m_Engine) return;
    SEProjectCreateParams params{};
    const QByteArray nameUtf8 = m_NameEdit->text().trimmed().toUtf8();
    const QByteArray dirUtf8 = QDir::cleanPath(m_DirEdit->text().trimmed()).toUtf8();
    params.name = nameUtf8.constData();
    params.directoryPath = dirUtf8.constData();
    params.templateType = static_cast<SEProjectTemplate>(m_TemplateCombo->currentData().toInt());
    params.platform = static_cast<SEPlatformTarget>(m_PlatformCombo->currentData().toInt());
    params.targetWidth = m_WidthSpin->value();
    params.targetHeight = m_HeightSpin->value();
    params.targetFps = m_FpsCombo->currentData().toInt();

    SEProjectInfo created{};
    SEStatus st = se_project_create(m_Engine, &params, &created);
    if (st != SE_OK) {
        QMessageBox::critical(this, QStringLiteral("Ошибка создания проекта"),
                              QString::fromUtf8(se_get_last_error(m_Engine)));
        ValidateCreateForm();
        return;
    }

    RefreshRecentProjects();
    emit projectReadyToOpen(QString::fromUtf8(created.rootPath));
}

void ProjectHubWidget::OnOpenExistingClicked() {
    if (!m_Engine) return;
    char defDir[512]{};
    se_get_default_projects_dir(m_Engine, defDir, sizeof(defDir));
    const QString picked = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Открыть проект Space Engine Studio"),
        QString::fromUtf8(defDir),
        QStringLiteral("Space Engine Project (project.sesproj.json *.sesproj.json);;All Files (*)"));
    if (picked.isEmpty()) return;

    SEProjectInfo info{};
    SEStatus st = se_project_open(m_Engine, picked.toUtf8().constData(), &info);
    if (st != SE_OK) {
        QMessageBox::critical(this, QStringLiteral("Не удалось открыть проект"),
                              QString::fromUtf8(se_get_last_error(m_Engine)));
        return;
    }
    RefreshRecentProjects();
    emit projectReadyToOpen(QString::fromUtf8(info.rootPath));
}

void ProjectHubWidget::OnProbeFFmpegClicked() {
    if (!m_Engine || !m_FFmpegStatusLabel) return;
    SEFFmpegStatusInfo info{};
    const QByteArray overrideUtf8 = m_FFmpegPathEdit ? m_FFmpegPathEdit->text().trimmed().toUtf8() : QByteArray{};
    SEStatus st = se_probe_ffmpeg(m_Engine, overrideUtf8.constData(), &info);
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

void ProjectHubWidget::RefreshAll() {
    if (!m_Engine) return;
    char defDir[512]{};
    if (se_get_default_projects_dir(m_Engine, defDir, sizeof(defDir)) == SE_OK && m_DirEdit) {
        if (m_DirEdit->text().trimmed().isEmpty()) {
            m_DirEdit->setText(QString::fromUtf8(defDir));
        }
    }
    RefreshRecentProjects();
    RefreshSettingsUi();
    ValidateCreateForm();
}

void ProjectHubWidget::RefreshSettingsUi() {
    if (!m_Engine) return;
    char buf[512]{};
    if (se_get_default_projects_dir(m_Engine, buf, sizeof(buf)) == SE_OK && m_DefaultDirEdit) {
        m_DefaultDirEdit->setText(QString::fromUtf8(buf));
    }
    buf[0] = '\0';
    if (se_get_ffmpeg_path(m_Engine, buf, sizeof(buf)) == SE_OK && m_FFmpegPathEdit) {
        m_FFmpegPathEdit->setText(QString::fromUtf8(buf));
    }
    if (m_DefaultFpsCombo) {
        int idx = m_DefaultFpsCombo->findData(se_get_default_target_fps(m_Engine));
        if (idx >= 0) m_DefaultFpsCombo->setCurrentIndex(idx);
    }
    buf[0] = '\0';
    if (se_get_tts_provider(m_Engine, buf, sizeof(buf)) == SE_OK && m_TtsProviderCombo) {
        int idx = m_TtsProviderCombo->findData(QString::fromUtf8(buf));
        if (idx >= 0) m_TtsProviderCombo->setCurrentIndex(idx);
    }
    buf[0] = '\0';
    if (se_get_local_tts_endpoint(m_Engine, buf, sizeof(buf)) == SE_OK && m_LocalTtsEndpointEdit) {
        m_LocalTtsEndpointEdit->setText(QString::fromUtf8(buf));
    }
    buf[0] = '\0';
    if (se_get_elevenlabs_api_key(m_Engine, buf, sizeof(buf)) == SE_OK && m_ElevenLabsKeyEdit) {
        m_ElevenLabsKeyEdit->setText(QString::fromUtf8(buf));
    }
    OnProbeFFmpegClicked();
}

void ProjectHubWidget::RefreshRecentProjects() {
    if (!m_Engine || !m_RecentListLayout) return;

    // Clear old cards while preserving empty label & stretch
    while (m_RecentListLayout->count() > 0) {
        QLayoutItem* item = m_RecentListLayout->takeAt(0);
        if (item->widget() && item->widget() != m_RecentEmptyLabel) {
            item->widget()->deleteLater();
        }
        delete item;
    }

    const QString query = m_SearchEdit ? m_SearchEdit->text().trimmed().toLower() : QString{};
    const int filterTpl = m_FilterTemplateCombo ? m_FilterTemplateCombo->currentData().toInt() : -1;

    const std::size_t count = se_recent_project_count(m_Engine);
    int shown = 0;

    for (std::size_t i = 0; i < count; ++i) {
        SEProjectInfo info{};
        if (se_recent_project_get(m_Engine, i, &info) != SE_OK) continue;

        const QString name = QString::fromUtf8(info.name);
        const QString rootPath = QString::fromUtf8(info.rootPath);
        const QString previewPath = QString::fromUtf8(info.previewImagePath);

        if (filterTpl >= 0 && static_cast<int>(info.templateType) != filterTpl) continue;
        if (!query.isEmpty() &&
            !name.toLower().contains(query) &&
            !rootPath.toLower().contains(query)) {
            continue;
        }

        auto* card = new QFrame(m_RecentListContainer);
        card->setObjectName("ProjectCard");
        auto* row = new QHBoxLayout(card);
        row->setContentsMargins(10, 10, 12, 10);
        row->setSpacing(12);

        // Real viewport thumbnail or minimalist SVG template sketch
        auto* thumb = new QLabel(card);
        thumb->setFixedSize(128, 72);
        thumb->setStyleSheet("background-color: #070707; border: 1px solid #1E1E1E; border-radius: 2px;");
        thumb->setAlignment(Qt::AlignCenter);

        QPixmap pm;
        if (QFileInfo::exists(previewPath) && pm.load(previewPath)) {
            thumb->setPixmap(pm.scaled(thumb->size() * devicePixelRatioF(),
                                       Qt::KeepAspectRatioByExpanding,
                                       Qt::SmoothTransformation));
            thumb->setScaledContents(true);
        } else {
            thumb->setPixmap(StudioIcons::RenderTemplateSketch(info.templateType, thumb->size(), devicePixelRatioF()));
        }
        row->addWidget(thumb);

        // Info column (constrained horizontally so action buttons never overflow on compact windows)
        auto* infoWidget = new QWidget(card);
        infoWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        auto* infoCol = new QVBoxLayout(infoWidget);
        infoCol->setContentsMargins(0, 0, 0, 0);
        infoCol->setSpacing(3);

        auto* topLine = new QHBoxLayout();
        topLine->setSpacing(6);
        auto* nameLbl = new QLabel(name, infoWidget);
        nameLbl->setFont(DeepBlackTheme::UiFont(11, QFont::DemiBold));
        auto* badge = new QLabel(StudioIcons::TemplateShortBadge(info.templateType), infoWidget);
        badge->setProperty("role", "badge");
        topLine->addWidget(nameLbl);
        topLine->addWidget(badge);
        if (!QFileInfo::exists(QString::fromUtf8(info.projectFilePath))) {
            auto* missingLbl = new QLabel(QStringLiteral("ФАЙЛ НЕ НАЙДЕН"), infoWidget);
            missingLbl->setProperty("role", "error");
            missingLbl->setFont(DeepBlackTheme::MonoFont(8));
            topLine->addWidget(missingLbl);
        }
        topLine->addStretch(1);
        infoCol->addLayout(topLine);

        const QString metaStr = QStringLiteral("%1x%2 (%3) · %4 · %5")
            .arg(info.targetWidth)
            .arg(info.targetHeight)
            .arg(QString::fromUtf8(info.aspectLabel))
            .arg(FpsLabel(info.targetFps))
            .arg(QString::fromUtf8(info.lastOpenedUtc));
        auto* metaLbl = new QLabel(metaStr, infoWidget);
        metaLbl->setProperty("role", "mono-secondary");
        metaLbl->setFont(DeepBlackTheme::MonoFont(8));
        metaLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        infoCol->addWidget(metaLbl);

        auto* pathLbl = new QLabel(rootPath, infoWidget);
        pathLbl->setProperty("role", "mono-secondary");
        pathLbl->setFont(DeepBlackTheme::MonoFont(8));
        pathLbl->setToolTip(rootPath);
        pathLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        pathLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        infoCol->addWidget(pathLbl);

        row->addWidget(infoWidget, 1);

        // Actions
        auto* actionsCol = new QVBoxLayout();
        actionsCol->setSpacing(5);
        auto* openBtn = new QPushButton(QStringLiteral("Открыть"), card);
        openBtn->setProperty("variant", "primary");
        openBtn->setFixedWidth(96);
        connect(openBtn, &QPushButton::clicked, this, [this, rootPath]() {
            SEProjectInfo opened{};
            SEStatus st = se_project_open(m_Engine, rootPath.toUtf8().constData(), &opened);
            if (st != SE_OK) {
                QMessageBox::critical(this, QStringLiteral("Ошибка открытия проекта"),
                                      QString::fromUtf8(se_get_last_error(m_Engine)));
                return;
            }
            emit projectReadyToOpen(QString::fromUtf8(opened.rootPath));
        });

        auto* subRow = new QHBoxLayout();
        subRow->setSpacing(4);
        auto* removeListBtn = new QPushButton(QStringLiteral("Убрать"), card);
        removeListBtn->setToolTip(QStringLiteral("Удалить только из списка недавних (файлы на диске сохранятся)"));
        connect(removeListBtn, &QPushButton::clicked, this, [this, rootPath]() {
            if (se_recent_project_remove(m_Engine, rootPath.toUtf8().constData(), 0) != SE_OK) {
                QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromUtf8(se_get_last_error(m_Engine)));
            }
            RefreshRecentProjects();
        });

        auto* deleteDiskBtn = new QPushButton(StudioIcons::Get(IconKind::Trash, QColor("#C94A4A"), 13), QString(), card);
        deleteDiskBtn->setProperty("variant", "danger");
        deleteDiskBtn->setFixedWidth(30);
        deleteDiskBtn->setToolTip(QStringLiteral("Удалить файлы проекта с диска (потребует подтверждения)"));
        connect(deleteDiskBtn, &QPushButton::clicked, this, [this, name, rootPath]() {
            const auto ans = QMessageBox::warning(
                this,
                QStringLiteral("Подтвердите удаление с диска"),
                QStringLiteral("Удалить каталог проекта «%1» и все его файлы с диска?\n\n%2\n\nЭто действие необратимо.")
                    .arg(name, rootPath),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
            if (se_recent_project_remove(m_Engine, rootPath.toUtf8().constData(), 1) != SE_OK) {
                QMessageBox::critical(this, QStringLiteral("Ошибка удаления"),
                                      QString::fromUtf8(se_get_last_error(m_Engine)));
            }
            RefreshRecentProjects();
        });

        subRow->addWidget(removeListBtn, 1);
        subRow->addWidget(deleteDiskBtn);

        actionsCol->addWidget(openBtn);
        actionsCol->addLayout(subRow);
        actionsCol->addStretch(1);
        row->addLayout(actionsCol);

        m_RecentListLayout->addWidget(card);
        ++shown;
    }

    m_RecentEmptyLabel->setVisible(shown == 0);
    if (shown == 0) {
        m_RecentListLayout->addWidget(m_RecentEmptyLabel);
    }
    m_RecentListLayout->addStretch(1);
}

void ProjectHubWidget::RelayoutTemplateGrid() {
    if (!m_TemplateGridLayout || !m_TemplateGridHost || m_TemplateCards.isEmpty()) return;
    const int availW = qMax(m_TemplateGridHost->width(), 480);
    const int cols = (availW >= 820) ? 3 : ((availW >= 480) ? 2 : 1);
    if (cols == m_LastTemplateCols) return;
    m_LastTemplateCols = cols;

    while (m_TemplateGridLayout->count() > 0) {
        m_TemplateGridLayout->takeAt(0);
    }
    for (int i = 0; i < m_TemplateCards.size(); ++i) {
        m_TemplateGridLayout->addWidget(m_TemplateCards[i], i / cols, i % cols);
    }
    m_TemplateGridLayout->setRowStretch((m_TemplateCards.size() + cols - 1) / cols, 1);
}

void ProjectHubWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    RelayoutTemplateGrid();
}

} // namespace SpaceEngine::UI
