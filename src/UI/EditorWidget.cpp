// File: src/UI/EditorWidget.cpp
#include "EditorWidget.hpp"
#include "DeepBlackTheme.hpp"
#include "ExplorerWidget.hpp"
#include "PropertiesWidget.hpp"
#include "StudioIcons.hpp"
#include "ViewportWidget.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace SpaceEngine::UI {

namespace {

QFrame* MakeVDivider(QWidget* parent) {
    auto* d = new QFrame(parent);
    d->setObjectName("DividerV");
    d->setFixedHeight(20);
    return d;
}

QToolButton* MakeToolIconBtn(IconKind icon, const QString& text, const QString& tooltip,
                             bool checkable, QWidget* parent, const QColor& iconCol = QColor("#E6E6E6")) {
    auto* btn = new QToolButton(parent);
    btn->setIcon(StudioIcons::Get(icon, iconCol, 16));
    btn->setIconSize(QSize(15, 15));
    if (!text.isEmpty()) {
        btn->setText(text);
        btn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    } else {
        btn->setProperty("iconOnly", true);
        btn->setToolButtonStyle(Qt::ToolButtonIconOnly);
        btn->setFixedSize(28, 26);
    }
    btn->setToolTip(tooltip);
    btn->setCheckable(checkable);
    return btn;
}

} // namespace

EditorWidget::EditorWidget(SEEngineHandle* engine, QWidget* parent)
    : QWidget(parent), m_Engine(engine) {
    setObjectName("EditorRoot");

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    root->addWidget(BuildToolbar());

    // Central horizontal splitter: Viewport (left) | Explorer + Properties (+ optional template panel) (right)
    m_MainSplitter = new QSplitter(Qt::Horizontal, this);
    m_MainSplitter->setChildrenCollapsible(false);
    m_MainSplitter->setHandleWidth(1);

    m_LeftSplitter = new QSplitter(Qt::Vertical, m_MainSplitter);
    m_LeftSplitter->setChildrenCollapsible(false);
    m_LeftSplitter->setHandleWidth(1);
    m_Viewport = new ViewportWidget(m_Engine, m_LeftSplitter);
    m_LeftSplitter->addWidget(m_Viewport);
    m_LeftSplitter->addWidget(BuildScriptConsole());
    m_LeftSplitter->setStretchFactor(0, 5);
    m_LeftSplitter->setStretchFactor(1, 1);

    m_RightSplitter = new QSplitter(Qt::Vertical, m_MainSplitter);
    m_RightSplitter->setChildrenCollapsible(false);
    m_RightSplitter->setHandleWidth(1);
    m_RightSplitter->setMinimumWidth(316);

    m_Explorer = new ExplorerWidget(m_Engine, m_RightSplitter);
    m_Properties = new PropertiesWidget(m_Engine, m_RightSplitter);
    auto* tplPanel = BuildTemplateInspector();

    m_RightSplitter->addWidget(m_Explorer);
    m_RightSplitter->addWidget(m_Properties);
    m_RightSplitter->addWidget(tplPanel);
    m_RightSplitter->setStretchFactor(0, 4);
    m_RightSplitter->setStretchFactor(1, 5);
    m_RightSplitter->setStretchFactor(2, 3);

    m_MainSplitter->addWidget(m_LeftSplitter);
    m_MainSplitter->addWidget(m_RightSplitter);
    m_MainSplitter->setStretchFactor(0, 4);
    m_MainSplitter->setStretchFactor(1, 1);

    root->addWidget(m_MainSplitter, 1);
    root->addWidget(BuildStatusBar());

    // Wire signals cleanly
    connect(m_Properties, &PropertiesWidget::scriptsReloaded, this, [this]() {
        RefreshScriptConsole();
        RefreshNetworkDiagnostics();
    });
    connect(m_Explorer, &ExplorerWidget::selectionChanged, this, [this](quint64) {
        m_Properties->RefreshFromSelection();
        m_Viewport->TriggerRepaint();
    });
    connect(m_Explorer, &ExplorerWidget::sceneStructureChanged, this, [this]() {
        m_Properties->RefreshFromSelection();
        m_Viewport->TriggerRepaint();
    });
    connect(m_Properties, &PropertiesWidget::propertyEdited, this, [this]() {
        m_Viewport->TriggerRepaint();
    });
    connect(m_Properties, &PropertiesWidget::nodeRenamed, this, [this]() {
        m_Explorer->RefreshTree();
    });
    connect(m_Viewport, &ViewportWidget::selectionChanged, this, [this](quint64) {
        m_Explorer->SyncSelectionFromEngine();
        m_Properties->RefreshFromSelection();
    });
    connect(m_Viewport, &ViewportWidget::sceneMutated, this, [this]() {
        m_Explorer->RefreshTree();
        m_Properties->RefreshFromSelection();
    });
    connect(m_Viewport, &ViewportWidget::gizmoOpChanged, this, [this](SEGizmoOp op) {
        SyncGizmoButtons(op);
    });
    connect(m_Viewport, &ViewportWidget::statsUpdated, this, [this](double fps, const SERenderStats& stats) {
        if (m_StatusFpsLabel) {
            m_StatusFpsLabel->setText(QString::asprintf("%.1f FPS", fps));
        }
        if (m_StatusRenderLabel) {
            m_StatusRenderLabel->setText(QString::fromUtf8(stats.renderSummary));
        }
        if (m_StatusResLabel) {
            SEProjectInfo info{};
            if (m_Engine && se_project_get_info(m_Engine, &info) == SE_OK) {
                m_StatusResLabel->setText(
                    QStringLiteral("VP %1x%2 · Target %3x%4 (%5)")
                        .arg(stats.viewportWidth)
                        .arg(stats.viewportHeight)
                        .arg(info.targetWidth)
                        .arg(info.targetHeight)
                        .arg(QString::fromUtf8(info.aspectLabel)));
            } else {
                m_StatusResLabel->setText(QStringLiteral("VP %1x%2").arg(stats.viewportWidth).arg(stats.viewportHeight));
            }
        }
        RefreshScriptConsole();
        RefreshNetworkDiagnostics();
    });

    ResetLayout();
}

QWidget* EditorWidget::BuildToolbar() {
    auto* bar = new QFrame(this);
    bar->setObjectName("ToolbarFrame");
    bar->setFixedHeight(40);

    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(10, 4, 10, 4);
    row->setSpacing(6);

    // Group 1: Transforms (Select / Move / Scale / Rotate / Snap)
    m_SelectToolBtn = MakeToolIconBtn(IconKind::Select, QString(), QStringLiteral("Select [1]"), true, bar);
    m_MoveToolBtn   = MakeToolIconBtn(IconKind::Move,   QString(), QStringLiteral("Move [W]"),   true, bar);
    m_ScaleToolBtn  = MakeToolIconBtn(IconKind::Scale,  QString(), QStringLiteral("Scale [E]"),  true, bar);
    m_RotateToolBtn = MakeToolIconBtn(IconKind::Rotate, QString(), QStringLiteral("Rotate [R]"), true, bar);
    m_SnapToggleBtn = MakeToolIconBtn(IconKind::Snap,   QStringLiteral("Snap"), QStringLiteral("Привязка к сетке"), true, bar);

    connect(m_SelectToolBtn, &QToolButton::clicked, this, [this]() { se_gizmo_set_op(m_Engine, SE_GIZMO_SELECT); SyncGizmoButtons(SE_GIZMO_SELECT); m_Viewport->TriggerRepaint(); });
    connect(m_MoveToolBtn,   &QToolButton::clicked, this, [this]() { se_gizmo_set_op(m_Engine, SE_GIZMO_TRANSLATE); SyncGizmoButtons(SE_GIZMO_TRANSLATE); m_Viewport->TriggerRepaint(); });
    connect(m_ScaleToolBtn,  &QToolButton::clicked, this, [this]() { se_gizmo_set_op(m_Engine, SE_GIZMO_SCALE); SyncGizmoButtons(SE_GIZMO_SCALE); m_Viewport->TriggerRepaint(); });
    connect(m_RotateToolBtn, &QToolButton::clicked, this, [this]() { se_gizmo_set_op(m_Engine, SE_GIZMO_ROTATE); SyncGizmoButtons(SE_GIZMO_ROTATE); m_Viewport->TriggerRepaint(); });
    connect(m_SnapToggleBtn, &QToolButton::toggled, this, [this](bool on) {
        if (m_SyncingControls || !m_Engine) return;
        se_gizmo_set_snap(m_Engine, on ? 1 : 0, se_gizmo_get_move_snap(m_Engine), se_gizmo_get_rotate_snap(m_Engine));
    });

    m_SnapStepCombo = new QComboBox(bar);
    m_SnapStepCombo->setFont(DeepBlackTheme::MonoFont(8));
    m_SnapStepCombo->setFixedWidth(68);
    m_SnapStepCombo->setToolTip(QStringLiteral("Шаг сетки / тайла"));
    m_SnapStepCombo->addItem("0.25", 0.25);
    m_SnapStepCombo->addItem("0.50", 0.50);
    m_SnapStepCombo->addItem("1.00", 1.00);
    m_SnapStepCombo->addItem("2.00", 2.00);
    connect(m_SnapStepCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (m_SyncingControls || !m_Engine) return;
        const float step = static_cast<float>(m_SnapStepCombo->currentData().toDouble());
        se_gizmo_set_snap(m_Engine, se_gizmo_is_snap_enabled(m_Engine), step, se_gizmo_get_rotate_snap(m_Engine));
        m_Viewport->TriggerRepaint();
    });

    row->addWidget(m_SelectToolBtn);
    row->addWidget(m_MoveToolBtn);
    row->addWidget(m_ScaleToolBtn);
    row->addWidget(m_RotateToolBtn);
    row->addWidget(m_SnapToggleBtn);
    row->addWidget(m_SnapStepCombo);
    row->addWidget(MakeVDivider(bar));

    // Group 2: Add primitives (monochrome SVG icons, no bare "+ Cube")
    auto* addCubeBtn = MakeToolIconBtn(IconKind::Cube,     QString(), QStringLiteral("Добавить Cube"),     false, bar);
    auto* addSphBtn  = MakeToolIconBtn(IconKind::Sphere,   QString(), QStringLiteral("Добавить Sphere"),   false, bar);
    auto* addCylBtn  = MakeToolIconBtn(IconKind::Cylinder, QString(), QStringLiteral("Добавить Cylinder"), false, bar);
    auto* addWdgBtn  = MakeToolIconBtn(IconKind::Wedge,    QString(), QStringLiteral("Добавить Wedge"),    false, bar);
    connect(addCubeBtn, &QToolButton::clicked, this, [this]() { SpawnPrimitive("Cube"); });
    connect(addSphBtn,  &QToolButton::clicked, this, [this]() { SpawnPrimitive("Sphere"); });
    connect(addCylBtn,  &QToolButton::clicked, this, [this]() { SpawnPrimitive("Cylinder"); });
    connect(addWdgBtn,  &QToolButton::clicked, this, [this]() { SpawnPrimitive("Wedge"); });
    row->addWidget(addCubeBtn);
    row->addWidget(addSphBtn);
    row->addWidget(addCylBtn);
    row->addWidget(addWdgBtn);
    row->addWidget(MakeVDivider(bar));

    // Group 3: Simulation (Play #4FA368, Pause, Stop #C94A4A)
    m_PlayBtn  = MakeToolIconBtn(IconKind::Play,  QStringLiteral("Play"),  QStringLiteral("Запустить симуляцию"), true,  bar, QColor("#4FA368"));
    m_PauseBtn = MakeToolIconBtn(IconKind::Pause, QString(),               QStringLiteral("Пауза симуляции"),    true,  bar, QColor("#E6E6E6"));
    m_StopBtn  = MakeToolIconBtn(IconKind::Stop,  QStringLiteral("Stop"),  QStringLiteral("Остановить и вернуть сцену"), false, bar, QColor("#C94A4A"));
    m_PlayBtn->setProperty("sim", "play");
    m_StopBtn->setProperty("sim", "stop");

    connect(m_PlayBtn, &QToolButton::clicked, this, [this]() {
        if (!m_Engine) return;
        const int mode = m_PlayModeCombo ? m_PlayModeCombo->currentData().toInt() : 0;
        if (mode >= 1 && mode <= 4) {
            SaveProjectAndPreview();
            SEProjectInfo info{};
            if (se_project_get_info(m_Engine, &info) == SE_OK) {
                if (se_net_start_server(m_Engine, 27015, 16, 60) != SE_OK) {
                    QMessageBox::warning(this, QStringLiteral("Multiplayer Server"),
                                         QString::fromUtf8(se_get_last_error(m_Engine)));
                    return;
                }
                StopMultiplayerTestClients();
                const QString exe = QCoreApplication::applicationFilePath();
                const QString proj = QString::fromUtf8(info.rootPath);
                for (int i = 0; i < mode; ++i) {
                    auto* proc = new QProcess(this);
                    proc->start(exe, {QStringLiteral("--client"), proj, QStringLiteral("127.0.0.1"), QStringLiteral("27015")});
                    m_TestClientProcs.push_back(proc);
                }
            }
        } else if (mode == 99) {
            OpenHostJoinDialog();
            return;
        }
        se_sim_set_state(m_Engine, SE_SIM_PLAY);
        SyncSimButtons(SE_SIM_PLAY);
        RefreshNetworkDiagnostics();
    });
    connect(m_PauseBtn, &QToolButton::clicked, this, [this]() {
        if (!m_Engine) return;
        if (se_sim_get_state(m_Engine) == SE_SIM_PLAY) {
            se_sim_set_state(m_Engine, SE_SIM_PAUSE);
            SyncSimButtons(SE_SIM_PAUSE);
        }
    });
    connect(m_StopBtn, &QToolButton::clicked, this, [this]() {
        if (!m_Engine) return;
        StopMultiplayerTestClients();
        se_net_stop(m_Engine);
        se_sim_set_state(m_Engine, SE_SIM_EDIT);
        SyncSimButtons(SE_SIM_EDIT);
        m_Explorer->RefreshTree();
        m_Properties->RefreshFromSelection();
        m_Viewport->TriggerRepaint();
        RefreshNetworkDiagnostics();
    });

    m_PlayModeCombo = new QComboBox(bar);
    m_PlayModeCombo->setFont(DeepBlackTheme::MonoFont(8));
    m_PlayModeCombo->setFixedWidth(134);
    m_PlayModeCombo->setToolTip(QStringLiteral("Режим запуска (Play Solo / Local Server + Clients / Host & Join)"));
    m_PlayModeCombo->addItem(QStringLiteral("Play Solo"), 0);
    m_PlayModeCombo->addItem(QStringLiteral("Server + 1 Client"), 1);
    m_PlayModeCombo->addItem(QStringLiteral("Server + 2 Clients"), 2);
    m_PlayModeCombo->addItem(QStringLiteral("Server + 3 Clients"), 3);
    m_PlayModeCombo->addItem(QStringLiteral("Server + 4 Clients"), 4);
    m_PlayModeCombo->addItem(QStringLiteral("Host / Join IP..."), 99);

    row->addWidget(m_PlayBtn);
    row->addWidget(m_PauseBtn);
    row->addWidget(m_StopBtn);
    row->addWidget(m_PlayModeCombo);
    row->addWidget(MakeVDivider(bar));

    // Quality preset selector (Low / Medium / High)
    m_QualityCombo = new QComboBox(bar);
    m_QualityCombo->setFont(DeepBlackTheme::MonoFont(8));
    m_QualityCombo->setFixedWidth(92);
    m_QualityCombo->setToolTip(QStringLiteral("Качество 3D-рендера (PBR / CSM / Bloom / SSAO)"));
    m_QualityCombo->addItem(QStringLiteral("Low"), static_cast<int>(SE_QUALITY_LOW));
    m_QualityCombo->addItem(QStringLiteral("Medium"), static_cast<int>(SE_QUALITY_MEDIUM));
    m_QualityCombo->addItem(QStringLiteral("High"), static_cast<int>(SE_QUALITY_HIGH));
    m_QualityCombo->setCurrentIndex(2);
    connect(m_QualityCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (m_SyncingControls || !m_Engine) return;
        const auto q = static_cast<SERenderQuality>(m_QualityCombo->currentData().toInt());
        se_renderer_set_quality(m_Engine, q);
        m_Viewport->TriggerRepaint();
    });
    row->addWidget(m_QualityCombo);
    row->addWidget(MakeVDivider(bar));

    // Group 4: Mode indicator, frame format, and template-specific actions
    m_ModeBadge = new QLabel(QStringLiteral("3D PC"), bar);
    m_ModeBadge->setProperty("role", "badge");
    m_FormatBadge = new QLabel(QStringLiteral("1920x1080 · 16:9"), bar);
    m_FormatBadge->setProperty("role", "mono-secondary");
    m_FormatBadge->setFont(DeepBlackTheme::MonoFont(8));

    m_MobileOrientBtn = MakeToolIconBtn(IconKind::Orientation, QStringLiteral("Портрет"),
                                        QStringLiteral("Переключить ориентацию (Портрет / Альбом)"), false, bar);
    connect(m_MobileOrientBtn, &QToolButton::clicked, this, [this]() {
        if (!m_Engine) return;
        SEProjectInfo info{};
        if (se_project_get_info(m_Engine, &info) != SE_OK) return;
        info.mobilePortrait = info.mobilePortrait ? 0 : 1;
        std::swap(info.targetWidth, info.targetHeight);
        se_project_update_settings(m_Engine, &info);
        SyncToolbarFromEngine();
        m_Viewport->TriggerRepaint();
    });

    m_SafeZoneBtn = MakeToolIconBtn(IconKind::SafeZone, QStringLiteral("Зоны"),
                                    QStringLiteral("Показать/скрыть безопасные зоны"), true, bar);
    connect(m_SafeZoneBtn, &QToolButton::toggled, this, [this](bool checked) {
        if (m_SyncingControls) return;
        ToggleSafeZones(checked);
    });

    m_VideoAspectCombo = new QComboBox(bar);
    m_VideoAspectCombo->setFont(DeepBlackTheme::MonoFont(8));
    m_VideoAspectCombo->addItem("16:9 · 1080p", QSize(1920, 1080));
    m_VideoAspectCombo->addItem("16:9 · 4K",    QSize(3840, 2160));
    m_VideoAspectCombo->addItem("9:16 · Vert",  QSize(1080, 1920));
    m_VideoAspectCombo->addItem("1:1 · Square", QSize(1080, 1080));
    connect(m_VideoAspectCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (m_SyncingControls || !m_Engine) return;
        const QSize sz = m_VideoAspectCombo->currentData().toSize();
        if (!sz.isValid()) return;
        SEProjectInfo info{};
        if (se_project_get_info(m_Engine, &info) != SE_OK) return;
        info.targetWidth = sz.width();
        info.targetHeight = sz.height();
        se_project_update_settings(m_Engine, &info);
        SyncToolbarFromEngine();
        m_Viewport->TriggerRepaint();
    });

    m_VideoOrthoBtn = MakeToolIconBtn(IconKind::Camera, QStringLiteral("Орто"),
                                      QStringLiteral("Переключить камеру диорамы (Узкий угол 2.5D / Орто)"), true, bar);
    connect(m_VideoOrthoBtn, &QToolButton::toggled, this, [this](bool on) {
        if (m_SyncingControls || !m_Engine) return;
        SEProjectInfo info{};
        if (se_project_get_info(m_Engine, &info) != SE_OK) return;
        info.videoUseOrtho = on ? 1 : 0;
        se_project_update_settings(m_Engine, &info);
        m_Viewport->TriggerRepaint();
    });

    m_ShowcaseTurntableBtn = MakeToolIconBtn(IconKind::Rotate, QStringLiteral("Орбита"),
                                             QStringLiteral("Плавное авто-вращение камеры Showcase"), true, bar);
    connect(m_ShowcaseTurntableBtn, &QToolButton::toggled, this, [this](bool on) {
        if (m_SyncingControls || !m_Engine) return;
        SEProjectInfo info{};
        if (se_project_get_info(m_Engine, &info) != SE_OK) return;
        info.showcaseTurntable = on ? 1 : 0;
        se_project_update_settings(m_Engine, &info);
        if (m_ShowcaseTurntableCheck) {
            m_SyncingControls = true;
            m_ShowcaseTurntableCheck->setChecked(on);
            m_SyncingControls = false;
        }
    });

    row->addWidget(m_ModeBadge);
    row->addWidget(m_FormatBadge);
    row->addWidget(m_MobileOrientBtn);
    row->addWidget(m_VideoAspectCombo);
    row->addWidget(m_VideoOrthoBtn);
    row->addWidget(m_SafeZoneBtn);
    row->addWidget(m_ShowcaseTurntableBtn);

    row->addStretch(1);

    // Save & Hub buttons
    m_SaveBtn = MakeToolIconBtn(IconKind::Save, QStringLiteral("Сохранить"), QStringLiteral("Сохранить проект и снять превью [Ctrl+S]"), false, bar);
    connect(m_SaveBtn, &QToolButton::clicked, this, [this]() {
        QString err;
        if (SaveProjectAndPreview(&err)) {
            emit statusMessageRequested(QStringLiteral("Проект и превью сохранены."));
        } else {
            QMessageBox::critical(this, QStringLiteral("Ошибка сохранения"), err);
        }
    });

    m_HubBtn = MakeToolIconBtn(IconKind::Hub, QStringLiteral("Проекты"), QStringLiteral("Вернуться в Project Hub"), false, bar);
    connect(m_HubBtn, &QToolButton::clicked, this, &EditorWidget::switchProjectRequested);

    row->addWidget(m_SaveBtn);
    row->addWidget(m_HubBtn);

    return bar;
}

QWidget* EditorWidget::BuildTemplateInspector() {
    m_TemplatePanelFrame = new QFrame(this);
    m_TemplatePanelFrame->setObjectName("PanelSurface");
    auto* lay = new QVBoxLayout(m_TemplatePanelFrame);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    m_TemplatePanelStack = new QStackedWidget(m_TemplatePanelFrame);
    m_TemplatePanelStack->addWidget(BuildVideoSimPanel());
    m_TemplatePanelStack->addWidget(BuildShowcasePanel());
    lay->addWidget(m_TemplatePanelStack);

    m_TemplatePanelFrame->hide();
    return m_TemplatePanelFrame;
}

QWidget* EditorWidget::BuildVideoSimPanel() {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* host = new QWidget(scroll);
    auto* layout = new QVBoxLayout(host);
    layout->setContentsMargins(10, 8, 10, 10);
    layout->setSpacing(6);

    auto* head = new QLabel(QStringLiteral("VIDEO & SIMULATION"), host);
    head->setProperty("role", "section-title");
    layout->addWidget(head);

    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(5);

    m_SimGravitySpin = new QDoubleSpinBox(host);
    m_SimGravitySpin->setRange(-50.0, 50.0);
    m_SimGravitySpin->setSingleStep(0.5);
    m_SimGravitySpin->setValue(-9.81);
    m_SimGravitySpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_SimGravitySpin->setPrefix(QStringLiteral("G "));
    m_SimGravitySpin->setFont(DeepBlackTheme::MonoFont(8));

    m_SimTimeScaleSpin = new QDoubleSpinBox(host);
    m_SimTimeScaleSpin->setRange(0.1, 4.0);
    m_SimTimeScaleSpin->setSingleStep(0.1);
    m_SimTimeScaleSpin->setValue(1.0);
    m_SimTimeScaleSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_SimTimeScaleSpin->setSuffix(QStringLiteral("x"));
    m_SimTimeScaleSpin->setFont(DeepBlackTheme::MonoFont(8));

    m_VideoDurationSpin = new QSpinBox(host);
    m_VideoDurationSpin->setRange(1, 86400);
    m_VideoDurationSpin->setValue(18);
    m_VideoDurationSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_VideoDurationSpin->setSuffix(QStringLiteral(" s"));
    m_VideoDurationSpin->setFont(DeepBlackTheme::MonoFont(8));

    m_VideoBitrateSpin = new QSpinBox(host);
    m_VideoBitrateSpin->setRange(1000, 100000);
    m_VideoBitrateSpin->setSingleStep(1000);
    m_VideoBitrateSpin->setValue(12000);
    m_VideoBitrateSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_VideoBitrateSpin->setSuffix(QStringLiteral("k"));
    m_VideoBitrateSpin->setFont(DeepBlackTheme::MonoFont(8));

    m_VideoFpsCombo = new QComboBox(host);
    m_VideoFpsCombo->setFont(DeepBlackTheme::MonoFont(8));
    m_VideoFpsCombo->addItem("30 FPS", 30);
    m_VideoFpsCombo->addItem("60 FPS", 60);

    auto applySim = [this]() {
        if (m_SyncingControls || !m_Engine) return;
        SEProjectInfo info{};
        if (se_project_get_info(m_Engine, &info) != SE_OK) return;
        info.simGravity = static_cast<float>(m_SimGravitySpin->value());
        info.simTimeScale = static_cast<float>(m_SimTimeScaleSpin->value());
        info.videoDurationSec = m_VideoDurationSpin->value();
        info.videoBitrateKbps = m_VideoBitrateSpin->value();
        info.targetFps = m_VideoFpsCombo->currentData().toInt();
        se_project_update_settings(m_Engine, &info);
        m_Viewport->ApplyTargetFps(info.targetFps);
        SyncToolbarFromEngine();
    };
    connect(m_SimGravitySpin,   qOverload<double>(&QDoubleSpinBox::valueChanged), this, applySim);
    connect(m_SimTimeScaleSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, applySim);
    connect(m_VideoDurationSpin, qOverload<int>(&QSpinBox::valueChanged), this, applySim);
    connect(m_VideoBitrateSpin,  qOverload<int>(&QSpinBox::valueChanged), this, applySim);
    connect(m_VideoFpsCombo,     &QComboBox::currentIndexChanged, this, applySim);

    auto makeSmallLbl = [&](const QString& t) {
        auto* l = new QLabel(t, host);
        l->setProperty("role", "secondary");
        return l;
    };

    grid->addWidget(makeSmallLbl(QStringLiteral("Симуляция")), 0, 0);
    auto* simPair = new QHBoxLayout();
    simPair->setSpacing(4);
    simPair->addWidget(m_SimGravitySpin, 1);
    simPair->addWidget(m_SimTimeScaleSpin, 1);
    grid->addLayout(simPair, 0, 1);

    grid->addWidget(makeSmallLbl(QStringLiteral("Экспорт")), 1, 0);
    auto* expTriple = new QHBoxLayout();
    expTriple->setSpacing(4);
    expTriple->addWidget(m_VideoDurationSpin, 1);
    expTriple->addWidget(m_VideoBitrateSpin, 1);
    expTriple->addWidget(m_VideoFpsCombo, 1);
    grid->addLayout(expTriple, 1, 1);

    grid->addWidget(makeSmallLbl(QStringLiteral("FFmpeg")), 2, 0);
    auto* ffRow = new QHBoxLayout();
    ffRow->setSpacing(4);
    m_VideoFFmpegEdit = new QLineEdit(host);
    m_VideoFFmpegEdit->setProperty("mono", true);
    m_VideoFFmpegEdit->setPlaceholderText(QStringLiteral("ffmpeg"));
    auto* ffBrowse = new QPushButton(QStringLiteral("..."), host);
    ffBrowse->setFixedWidth(28);
    connect(ffBrowse, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Путь к FFmpeg"), m_VideoFFmpegEdit->text());
        if (!p.isEmpty()) {
            m_VideoFFmpegEdit->setText(QDir::cleanPath(p));
            se_set_ffmpeg_path(m_Engine, m_VideoFFmpegEdit->text().toUtf8().constData());
            UpdateFFmpegPanelStatus();
        }
    });
    connect(m_VideoFFmpegEdit, &QLineEdit::editingFinished, this, [this]() {
        if (!m_Engine) return;
        se_set_ffmpeg_path(m_Engine, m_VideoFFmpegEdit->text().trimmed().toUtf8().constData());
        UpdateFFmpegPanelStatus();
    });
    ffRow->addWidget(m_VideoFFmpegEdit, 1);
    ffRow->addWidget(ffBrowse);
    grid->addLayout(ffRow, 2, 1);
    grid->setColumnStretch(1, 1);

    layout->addLayout(grid);

    m_VideoFFmpegStatus = new QLabel(host);
    m_VideoFFmpegStatus->setWordWrap(true);
    m_VideoFFmpegStatus->setFont(DeepBlackTheme::MonoFont(8));
    layout->addWidget(m_VideoFFmpegStatus);

    m_ExportMp4Btn = new QPushButton(StudioIcons::Get(IconKind::Export, QColor("#050505"), 13),
                                     QStringLiteral("  Экспорт MP4 (FFmpeg)"), host);
    m_ExportMp4Btn->setProperty("variant", "primary");
    connect(m_ExportMp4Btn, &QPushButton::clicked, this, &EditorWidget::OnExportVideoClicked);
    layout->addWidget(m_ExportMp4Btn);

    layout->addStretch(1);
    scroll->setWidget(host);
    return scroll;
}

QWidget* EditorWidget::BuildShowcasePanel() {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* host = new QWidget(scroll);
    auto* layout = new QVBoxLayout(host);
    layout->setContentsMargins(10, 8, 10, 10);
    layout->setSpacing(8);

    auto* head = new QLabel(QStringLiteral("SHOWCASE CAMERA & LIGHTING"), host);
    head->setProperty("role", "section-title");
    layout->addWidget(head);

    auto* camLbl = new QLabel(QStringLiteral("Пресеты камеры"), host);
    camLbl->setProperty("role", "secondary");
    layout->addWidget(camLbl);

    auto* camGrid = new QGridLayout();
    camGrid->setSpacing(4);
    auto addCamBtn = [&](const QString& label, SEShowcaseCameraPreset preset, int r, int c) {
        auto* btn = new QPushButton(label, host);
        connect(btn, &QPushButton::clicked, this, [this, preset]() {
            se_camera_set_showcase_preset(m_Engine, preset);
            m_Viewport->TriggerRepaint();
        });
        camGrid->addWidget(btn, r, c);
    };
    addCamBtn(QStringLiteral("Hero 3/4"), SE_SHOWCASE_CAM_HERO,  0, 0);
    addCamBtn(QStringLiteral("Front"),    SE_SHOWCASE_CAM_FRONT, 0, 1);
    addCamBtn(QStringLiteral("Side"),     SE_SHOWCASE_CAM_SIDE,  0, 2);
    addCamBtn(QStringLiteral("Top"),      SE_SHOWCASE_CAM_TOP,   1, 0);
    addCamBtn(QStringLiteral("Low"),      SE_SHOWCASE_CAM_LOW,   1, 1);
    layout->addLayout(camGrid);

    m_ShowcaseTurntableCheck = new QCheckBox(QStringLiteral("Авто-орбита (Turntable)"), host);
    connect(m_ShowcaseTurntableCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_SyncingControls || !m_Engine) return;
        SEProjectInfo info{};
        if (se_project_get_info(m_Engine, &info) != SE_OK) return;
        info.showcaseTurntable = on ? 1 : 0;
        se_project_update_settings(m_Engine, &info);
        if (m_ShowcaseTurntableBtn) {
            m_SyncingControls = true;
            m_ShowcaseTurntableBtn->setChecked(on);
            m_SyncingControls = false;
        }
    });
    layout->addWidget(m_ShowcaseTurntableCheck);

    auto* lightLbl = new QLabel(QStringLiteral("Пресеты студийного света"), host);
    lightLbl->setProperty("role", "secondary");
    layout->addWidget(lightLbl);

    auto* lightGrid = new QGridLayout();
    lightGrid->setSpacing(4);
    auto addLightBtn = [&](const QString& label, SEShowcaseLightPreset preset, int r, int c) {
        auto* btn = new QPushButton(label, host);
        connect(btn, &QPushButton::clicked, this, [this, preset]() {
            se_lighting_set_showcase_preset(m_Engine, preset);
            m_Properties->RefreshFromSelection();
            m_Viewport->TriggerRepaint();
        });
        lightGrid->addWidget(btn, r, c);
    };
    addLightBtn(QStringLiteral("Neutral"),  SE_SHOWCASE_LIGHT_NEUTRAL,  0, 0);
    addLightBtn(QStringLiteral("Warm Key"), SE_SHOWCASE_LIGHT_WARM,     0, 1);
    addLightBtn(QStringLiteral("Cool Rim"), SE_SHOWCASE_LIGHT_COOL,     1, 0);
    addLightBtn(QStringLiteral("Dramatic"), SE_SHOWCASE_LIGHT_DRAMATIC, 1, 1);
    layout->addLayout(lightGrid);

    layout->addStretch(1);
    scroll->setWidget(host);
    return scroll;
}

QWidget* EditorWidget::BuildStatusBar() {
    auto* bar = new QFrame(this);
    bar->setObjectName("StatusBarFrame");
    bar->setFixedHeight(26);

    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(10, 0, 10, 0);
    row->setSpacing(12);

    m_StatusFpsLabel = new QLabel(QStringLiteral("0.0 FPS"), bar);
    m_StatusFpsLabel->setProperty("role", "mono");
    m_StatusFpsLabel->setFont(DeepBlackTheme::MonoFont(8, QFont::Medium));
    m_StatusFpsLabel->setMinimumWidth(68);

    m_StatusRenderLabel = new QLabel(QStringLiteral("OpenGL 3.3 | PCF 5x5 + ACES"), bar);
    m_StatusRenderLabel->setProperty("role", "mono-secondary");
    m_StatusRenderLabel->setFont(DeepBlackTheme::MonoFont(8));

    m_StatusResLabel = new QLabel(QStringLiteral("VP 1280x720"), bar);
    m_StatusResLabel->setProperty("role", "mono-secondary");
    m_StatusResLabel->setFont(DeepBlackTheme::MonoFont(8));

    m_StatusTemplateLabel = new QLabel(QStringLiteral("3D PC"), bar);
    m_StatusTemplateLabel->setProperty("role", "mono-secondary");
    m_StatusTemplateLabel->setFont(DeepBlackTheme::MonoFont(8));

    m_StatusNetLabel = new QLabel(QStringLiteral("NET: Solo"), bar);
    m_StatusNetLabel->setProperty("role", "mono-secondary");
    m_StatusNetLabel->setFont(DeepBlackTheme::MonoFont(8));
    m_StatusNetLabel->setToolTip(QStringLiteral("Сетевая диагностика (Роль / Игроки / Пинг / Пакеты в сек)"));

    m_StatusGitBtn = new QPushButton(StudioIcons::Get(IconKind::Git, QColor("#888888"), 12),
                                     QStringLiteral(" Git"), bar);
    m_StatusGitBtn->setProperty("variant", "ghost");
    m_StatusGitBtn->setFont(DeepBlackTheme::MonoFont(8));
    m_StatusGitBtn->setFixedHeight(20);
    m_StatusGitBtn->setToolTip(QStringLiteral("Открыть Source Control"));
    connect(m_StatusGitBtn, &QPushButton::clicked, this, &EditorWidget::sourceControlRequested);

    m_StatusHotkeysBtn = MakeToolIconBtn(IconKind::Hotkeys, QStringLiteral("Хоткеи"),
                                         QStringLiteral("Показать/скрыть подсказки клавиш во вьюпорте"), true, bar, QColor("#888888"));
    m_StatusHotkeysBtn->setProperty("variant", "ghost");
    m_StatusHotkeysBtn->setFixedHeight(20);
    connect(m_StatusHotkeysBtn, &QToolButton::toggled, this, [this](bool on) {
        ToggleHotkeysOverlay(on);
    });

    row->addWidget(m_StatusFpsLabel);
    row->addWidget(MakeVDivider(bar));
    row->addWidget(m_StatusNetLabel);
    row->addWidget(MakeVDivider(bar));
    row->addWidget(m_StatusRenderLabel);
    row->addWidget(MakeVDivider(bar));
    row->addWidget(m_StatusResLabel);
    row->addStretch(1);
    row->addWidget(m_StatusTemplateLabel);
    row->addWidget(MakeVDivider(bar));
    row->addWidget(m_StatusGitBtn);
    row->addWidget(m_StatusHotkeysBtn);

    return bar;
}

void EditorWidget::ResetLayout() {
    if (m_MainSplitter) {
        m_MainSplitter->setSizes({1060, 350});
    }
    if (m_RightSplitter) {
        m_RightSplitter->setSizes({215, 315, 250});
    }
}

void EditorWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    UpdateToolbarDensity();
}

void EditorWidget::UpdateToolbarDensity() {
    const bool compact = (width() < 1180);
    if (m_FormatBadge) m_FormatBadge->setVisible(!compact);

    auto setCompact = [&](QToolButton* btn, bool iconOnly) {
        if (!btn) return;
        btn->setToolButtonStyle(iconOnly ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    };
    setCompact(m_SnapToggleBtn, compact);
    setCompact(m_PlayBtn, compact);
    setCompact(m_StopBtn, compact);
    setCompact(m_VideoOrthoBtn, compact);
    setCompact(m_SafeZoneBtn, compact);
    setCompact(m_SaveBtn, compact);
    setCompact(m_HubBtn, compact);
}

void EditorWidget::OnProjectOpened() {
    if (!m_Engine) return;
    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) == SE_OK) {
        m_Viewport->ApplyTargetFps(info.targetFps);
    }
    SyncToolbarFromEngine();
    UpdateToolbarDensity();
    SyncTemplateInspectorFromEngine();
    m_Explorer->RefreshTree();
    m_Properties->RefreshFromSelection();
    RefreshGitStatus();
    m_Viewport->SetActive(true);
}

void EditorWidget::OnProjectClosed() {
    m_Viewport->SetActive(false);
}

void EditorWidget::SyncGizmoButtons(SEGizmoOp op) {
    m_SelectToolBtn->setChecked(op == SE_GIZMO_SELECT);
    m_MoveToolBtn->setChecked(op == SE_GIZMO_TRANSLATE);
    m_ScaleToolBtn->setChecked(op == SE_GIZMO_SCALE);
    m_RotateToolBtn->setChecked(op == SE_GIZMO_ROTATE);
}

void EditorWidget::SyncSimButtons(SESimulationState st) {
    m_PlayBtn->setChecked(st == SE_SIM_PLAY);
    m_PauseBtn->setChecked(st == SE_SIM_PAUSE);
    m_PauseBtn->setEnabled(st == SE_SIM_PLAY);
    m_StopBtn->setEnabled(st != SE_SIM_EDIT);
}

void EditorWidget::SyncToolbarFromEngine() {
    if (!m_Engine) return;
    m_SyncingControls = true;

    SyncGizmoButtons(se_gizmo_get_op(m_Engine));
    SyncSimButtons(se_sim_get_state(m_Engine));
    m_SnapToggleBtn->setChecked(se_gizmo_is_snap_enabled(m_Engine) != 0);

    const float snapStep = se_gizmo_get_move_snap(m_Engine);
    int bestIdx = 1;
    double bestDiff = 999.0;
    for (int i = 0; i < m_SnapStepCombo->count(); ++i) {
        double d = std::fabs(m_SnapStepCombo->itemData(i).toDouble() - snapStep);
        if (d < bestDiff) { bestDiff = d; bestIdx = i; }
    }
    m_SnapStepCombo->setCurrentIndex(bestIdx);

    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) == SE_OK) {
        m_ModeBadge->setText(StudioIcons::TemplateShortBadge(info.templateType));
        m_StatusTemplateLabel->setText(StudioIcons::TemplateDisplayName(info.templateType));
        m_FormatBadge->setText(QStringLiteral("%1x%2 · %3")
            .arg(info.targetWidth)
            .arg(info.targetHeight)
            .arg(QString::fromUtf8(info.aspectLabel)));

        const bool isMobile   = (info.templateType == SE_TEMPLATE_3D_MOBILE);
        const bool is2D       = (info.templateType == SE_TEMPLATE_2D_GAME);
        const bool isVideo    = (info.templateType == SE_TEMPLATE_VIDEO_SIM);
        const bool isShowcase = (info.templateType == SE_TEMPLATE_SHOWCASE);

        m_SnapStepCombo->setVisible(is2D);
        m_MobileOrientBtn->setVisible(isMobile);
        m_MobileOrientBtn->setText(info.mobilePortrait ? QStringLiteral("Портрет") : QStringLiteral("Альбом"));
        m_SafeZoneBtn->setVisible(isMobile || isVideo);
        m_SafeZoneBtn->setChecked(info.showSafeZones != 0);
        m_VideoAspectCombo->setVisible(isVideo);
        m_VideoOrthoBtn->setVisible(isVideo);
        m_VideoOrthoBtn->setChecked(info.videoUseOrtho != 0);
        m_ShowcaseTurntableBtn->setVisible(isShowcase);
        m_ShowcaseTurntableBtn->setChecked(info.showcaseTurntable != 0);

        if (isVideo) {
            for (int i = 0; i < m_VideoAspectCombo->count(); ++i) {
                QSize s = m_VideoAspectCombo->itemData(i).toSize();
                if (s.width() == info.targetWidth && s.height() == info.targetHeight) {
                    m_VideoAspectCombo->setCurrentIndex(i);
                    break;
                }
            }
        }
    }

    m_SyncingControls = false;
}

void EditorWidget::SyncTemplateInspectorFromEngine() {
    if (!m_Engine || !m_TemplatePanelFrame) return;
    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) != SE_OK) {
        m_TemplatePanelFrame->hide();
        return;
    }

    m_SyncingControls = true;
    if (info.templateType == SE_TEMPLATE_VIDEO_SIM) {
        m_SimGravitySpin->setValue(info.simGravity);
        m_SimTimeScaleSpin->setValue(info.simTimeScale);
        m_VideoDurationSpin->setValue(info.videoDurationSec);
        m_VideoBitrateSpin->setValue(info.videoBitrateKbps);
        int fpsIdx = m_VideoFpsCombo->findData(info.targetFps == 30 ? 30 : 60);
        if (fpsIdx >= 0) m_VideoFpsCombo->setCurrentIndex(fpsIdx);
        char ffBuf[512]{};
        if (se_get_ffmpeg_path(m_Engine, ffBuf, sizeof(ffBuf)) == SE_OK) {
            m_VideoFFmpegEdit->setText(QString::fromUtf8(ffBuf));
        }
        m_TemplatePanelStack->setCurrentIndex(0);
        m_TemplatePanelFrame->show();
        UpdateFFmpegPanelStatus();
    } else if (info.templateType == SE_TEMPLATE_SHOWCASE) {
        m_ShowcaseTurntableCheck->setChecked(info.showcaseTurntable != 0);
        m_TemplatePanelStack->setCurrentIndex(1);
        m_TemplatePanelFrame->show();
    } else {
        m_TemplatePanelFrame->hide();
    }
    m_SyncingControls = false;
}

void EditorWidget::UpdateFFmpegPanelStatus() {
    if (!m_Engine || !m_VideoFFmpegStatus || !m_ExportMp4Btn) return;
    SEFFmpegStatusInfo ff{};
    SEStatus st = se_probe_ffmpeg(m_Engine, m_VideoFFmpegEdit ? m_VideoFFmpegEdit->text().trimmed().toUtf8().constData() : "", &ff);
    if (st == SE_OK && ff.available) {
        m_VideoFFmpegStatus->setProperty("role", "ok");
        m_VideoFFmpegStatus->setText(QStringLiteral("FFmpeg найден: %1").arg(QString::fromUtf8(ff.versionLine)));
        m_ExportMp4Btn->setEnabled(true);
    } else {
        m_VideoFFmpegStatus->setProperty("role", "error");
        m_VideoFFmpegStatus->setText(QString::fromUtf8(ff.errorMessage));
        m_ExportMp4Btn->setEnabled(false);
    }
    m_VideoFFmpegStatus->style()->unpolish(m_VideoFFmpegStatus);
    m_VideoFFmpegStatus->style()->polish(m_VideoFFmpegStatus);
}

void EditorWidget::OnExportVideoClicked() {
    if (!m_Engine) return;
    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) != SE_OK) return;

    const QString defaultOut = QString::fromUtf8(info.rootPath) + "/" + QString::fromUtf8(info.name) + "_render.mp4";
    const QString outFile = QFileDialog::getSaveFileName(this, QStringLiteral("Экспорт видео (MP4)"), defaultOut, QStringLiteral("MP4 Video (*.mp4)"));
    if (outFile.isEmpty()) return;

    m_Viewport->makeCurrent();
    const int fps = m_VideoFpsCombo->currentData().toInt();
    SEStatus st = se_video_export_mp4(m_Engine,
                                      outFile.toUtf8().constData(),
                                      info.targetWidth,
                                      info.targetHeight,
                                      fps,
                                      m_VideoDurationSpin->value(),
                                      m_VideoBitrateSpin->value());
    m_Viewport->doneCurrent();

    if (st != SE_OK) {
        QMessageBox::critical(this, QStringLiteral("Ошибка экспорта видео"),
                              QString::fromUtf8(se_get_last_error(m_Engine)));
    } else {
        QMessageBox::information(this, QStringLiteral("Экспорт завершён"),
                                 QStringLiteral("Видео успешно экспортировано:\n%1").arg(outFile));
    }
    m_Viewport->TriggerRepaint();
}

bool EditorWidget::SaveProjectAndPreview(QString* outError) {
    if (!m_Engine) return false;
    if (se_project_save(m_Engine) != SE_OK) {
        if (outError) *outError = QString::fromUtf8(se_get_last_error(m_Engine));
        return false;
    }
    CapturePreviewOnly();
    return true;
}

bool EditorWidget::CapturePreviewOnly() {
    if (!m_Engine || !m_Viewport) return false;
    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) != SE_OK) return false;
    return m_Viewport->SaveViewportPreviewPng(QString::fromUtf8(info.previewImagePath));
}

void EditorWidget::SpawnPrimitive(const QString& shape) {
    if (!m_Engine) return;
    const uint64_t uuid = se_scene_spawn_part(m_Engine, shape.toUtf8().constData());
    if (uuid != 0) {
        m_Explorer->RefreshTree();
        m_Properties->RefreshFromSelection();
        m_Viewport->TriggerRepaint();
    }
}

void EditorWidget::DuplicateSelected() {
    if (!m_Engine) return;
    const uint64_t sel = se_scene_get_selected(m_Engine);
    if (sel != 0 && se_scene_duplicate_node(m_Engine, sel) != 0) {
        m_Explorer->RefreshTree();
        m_Properties->RefreshFromSelection();
        m_Viewport->TriggerRepaint();
    }
}

void EditorWidget::SpawnLight(SELightType lightType) {
    if (!m_Engine) return;
    se_scene_spawn_light(m_Engine, lightType);
    m_Explorer->RefreshTree();
    m_Properties->RefreshFromSelection();
    m_Viewport->TriggerRepaint();
}

QWidget* EditorWidget::BuildScriptConsole() {
    auto* panel = new QFrame(this);
    panel->setObjectName("PanelSurface");
    panel->setMinimumHeight(110);

    auto* lay = new QVBoxLayout(panel);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    auto* hdr = new QWidget(panel);
    auto* hrow = new QHBoxLayout(hdr);
    hrow->setContentsMargins(10, 4, 10, 4);
    hrow->setSpacing(8);

    auto* title = new QLabel(QStringLiteral("SCRIPT CONSOLE"), hdr);
    title->setProperty("role", "section-title");

    m_ScriptRuntimeLabel = new QLabel(hdr);
    m_ScriptRuntimeLabel->setProperty("role", "mono-secondary");
    m_ScriptRuntimeLabel->setFont(DeepBlackTheme::MonoFont(8));

    auto* reloadBtn = new QPushButton(QStringLiteral("Reload Scripts"), hdr);
    reloadBtn->setFixedHeight(22);
    connect(reloadBtn, &QPushButton::clicked, this, [this]() {
        if (!m_Engine) return;
        se_script_reload_all(m_Engine);
        RefreshScriptConsole();
        RefreshNetworkDiagnostics();
    });

    auto* clearBtn = new QPushButton(QStringLiteral("Clear"), hdr);
    clearBtn->setFixedHeight(22);
    connect(clearBtn, &QPushButton::clicked, this, [this]() {
        if (!m_Engine) return;
        se_script_clear_logs(m_Engine);
        m_LastConsoleLogCount = 0;
        if (m_ScriptConsoleView) m_ScriptConsoleView->clear();
    });

    hrow->addWidget(title);
    hrow->addWidget(m_ScriptRuntimeLabel, 1);
    hrow->addWidget(reloadBtn);
    hrow->addWidget(clearBtn);
    lay->addWidget(hdr);

    auto* div = new QFrame(panel);
    div->setObjectName("DividerH");
    lay->addWidget(div);

    m_ScriptConsoleView = new QPlainTextEdit(panel);
    m_ScriptConsoleView->setReadOnly(true);
    m_ScriptConsoleView->setFont(DeepBlackTheme::MonoFont(9));
    m_ScriptConsoleView->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background-color: #050505; color: #F0F0F0; border: none; padding: 6px; }"
    ));
    lay->addWidget(m_ScriptConsoleView, 1);

    RefreshScriptConsole();
    return panel;
}

void EditorWidget::RefreshScriptConsole() {
    if (!m_Engine || !m_ScriptConsoleView) return;

    if (m_ScriptRuntimeLabel && m_ScriptRuntimeLabel->text().isEmpty()) {
        SEScriptRuntimeStatus st{};
        if (se_script_get_runtime_status(m_Engine, &st) == SE_OK) {
            m_ScriptRuntimeLabel->setText(
                QStringLiteral("C++: %1  |  Py: %2  |  C#: %3")
                    .arg(st.cppAvailable ? QStringLiteral("OK") : QStringLiteral("N/A"))
                    .arg(st.pythonAvailable ? QStringLiteral("OK") : QStringLiteral("N/A"))
                    .arg(st.csharpAvailable ? QStringLiteral("OK") : QStringLiteral("No .NET SDK")));
            m_ScriptRuntimeLabel->setToolTip(
                QStringLiteral("C++: %1\nPython: %2\nC#: %3")
                    .arg(QString::fromUtf8(st.cppSummary),
                         QString::fromUtf8(st.pythonSummary),
                         QString::fromUtf8(st.csharpSummary)));
        }
    }

    const std::size_t count = se_script_get_log_count(m_Engine);
    if (count == m_LastConsoleLogCount) return;
    if (count < m_LastConsoleLogCount) {
        m_ScriptConsoleView->clear();
        m_LastConsoleLogCount = 0;
    }
    for (std::size_t i = m_LastConsoleLogCount; i < count; ++i) {
        SEScriptLogEntry e{};
        if (se_script_get_log_entry(m_Engine, i, &e) == SE_OK) {
            const char* tag = (e.level == 2) ? "[ERROR] " : (e.level == 1) ? "[WARN]  " : "[INFO]  ";
            m_ScriptConsoleView->appendPlainText(QString::fromUtf8(tag) + QString::fromUtf8(e.message));
        }
    }
    m_LastConsoleLogCount = count;
}

void EditorWidget::StopMultiplayerTestClients() {
    for (QProcess* p : m_TestClientProcs) {
        if (!p) continue;
        if (p->state() != QProcess::NotRunning) {
            p->terminate();
            if (!p->waitForFinished(800)) p->kill();
        }
        p->deleteLater();
    }
    m_TestClientProcs.clear();
}

void EditorWidget::RefreshNetworkDiagnostics() {
    if (!m_Engine || !m_StatusNetLabel) return;
    SENetStats ns{};
    if (se_net_get_stats(m_Engine, &ns) != SE_OK) return;

    if (ns.role == SE_NET_SERVER) {
        m_StatusNetLabel->setText(
            QStringLiteral("NET: Server :%1 | %2P | %3/%4 pkt/s")
                .arg(ns.port).arg(ns.playerCount).arg(ns.packetsSentPerSec).arg(ns.packetsRecvPerSec));
        m_StatusNetLabel->setStyleSheet(QStringLiteral("color: #4FA368;"));
    } else if (ns.role == SE_NET_CLIENT) {
        if (ns.connected) {
            m_StatusNetLabel->setText(
                QStringLiteral("NET: Client #%1 | %2P | %3 ms | %4/%5 pkt/s")
                    .arg(ns.localPeerId).arg(ns.playerCount)
                    .arg(ns.pingMs, 0, 'f', 1)
                    .arg(ns.packetsSentPerSec).arg(ns.packetsRecvPerSec));
            m_StatusNetLabel->setStyleSheet(QStringLiteral("color: #4A82C9;"));
        } else {
            m_StatusNetLabel->setText(QStringLiteral("NET: Connecting %1...").arg(QString::fromUtf8(ns.endpointLabel)));
            m_StatusNetLabel->setStyleSheet(QStringLiteral("color: #D9A74A;"));
        }
    } else {
        m_StatusNetLabel->setText(QStringLiteral("NET: Solo"));
        m_StatusNetLabel->setStyleSheet(QString());
    }
}

void EditorWidget::OpenHostJoinDialog() {
    if (!m_Engine) return;
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Multiplayer — Host / Join"));
    dlg.resize(400, 200);
    DeepBlackTheme::ApplyNativeDarkTitleBar(&dlg);

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(16, 16, 16, 16);
    lay->setSpacing(10);

    auto* form = new QGridLayout();
    form->setSpacing(8);
    form->addWidget(new QLabel(QStringLiteral("IP-адрес:"), &dlg), 0, 0);
    auto* ipEdit = new QLineEdit(QStringLiteral("127.0.0.1"), &dlg);
    ipEdit->setFont(DeepBlackTheme::MonoFont(9));
    form->addWidget(ipEdit, 0, 1);

    form->addWidget(new QLabel(QStringLiteral("UDP Порт:"), &dlg), 1, 0);
    auto* portSpin = new QSpinBox(&dlg);
    portSpin->setRange(1024, 65535);
    portSpin->setValue(27015);
    portSpin->setFont(DeepBlackTheme::MonoFont(9));
    form->addWidget(portSpin, 1, 1);
    lay->addLayout(form);

    auto* btnRow = new QHBoxLayout();
    auto* hostBtn = new QPushButton(QStringLiteral("Host Server"), &dlg);
    hostBtn->setProperty("variant", "primary");
    auto* joinBtn = new QPushButton(QStringLiteral("Join Server"), &dlg);
    auto* cancelBtn = new QPushButton(QStringLiteral("Отмена"), &dlg);
    btnRow->addWidget(hostBtn);
    btnRow->addWidget(joinBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(cancelBtn);
    lay->addLayout(btnRow);

    connect(hostBtn, &QPushButton::clicked, &dlg, [&]() {
        if (se_net_start_server(m_Engine, static_cast<uint16_t>(portSpin->value()), 16, 60) != SE_OK) {
            QMessageBox::warning(&dlg, QStringLiteral("Host Server"), QString::fromUtf8(se_get_last_error(m_Engine)));
            return;
        }
        se_sim_set_state(m_Engine, SE_SIM_PLAY);
        SyncSimButtons(SE_SIM_PLAY);
        RefreshNetworkDiagnostics();
        dlg.accept();
    });
    connect(joinBtn, &QPushButton::clicked, &dlg, [&]() {
        if (se_net_connect_client(m_Engine, ipEdit->text().trimmed().toUtf8().constData(), static_cast<uint16_t>(portSpin->value())) != SE_OK) {
            QMessageBox::warning(&dlg, QStringLiteral("Join Server"), QString::fromUtf8(se_get_last_error(m_Engine)));
            return;
        }
        se_sim_set_state(m_Engine, SE_SIM_PLAY);
        SyncSimButtons(SE_SIM_PLAY);
        RefreshNetworkDiagnostics();
        dlg.accept();
    });
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    dlg.exec();
}

void EditorWidget::DeleteSelected() {
    if (!m_Engine) return;
    const uint64_t sel = se_scene_get_selected(m_Engine);
    if (sel != 0 && se_scene_delete_node(m_Engine, sel) == SE_OK) {
        m_Explorer->RefreshTree();
        m_Properties->RefreshFromSelection();
        m_Viewport->TriggerRepaint();
    }
}

void EditorWidget::ResetCamera() {
    if (!m_Engine) return;
    se_camera_reset(m_Engine);
    m_Viewport->TriggerRepaint();
}

void EditorWidget::ToggleGrid(bool enabled) {
    if (!m_Engine) return;
    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) != SE_OK) return;
    info.showGrid = enabled ? 1 : 0;
    se_project_update_settings(m_Engine, &info);
    m_Viewport->TriggerRepaint();
}

void EditorWidget::ToggleSafeZones(bool enabled) {
    if (!m_Engine) return;
    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) != SE_OK) return;
    info.showSafeZones = enabled ? 1 : 0;
    se_project_update_settings(m_Engine, &info);
    m_SyncingControls = true;
    if (m_SafeZoneBtn) m_SafeZoneBtn->setChecked(enabled);
    m_SyncingControls = false;
    m_Viewport->TriggerRepaint();
}

void EditorWidget::ToggleHotkeysOverlay(bool enabled) {
    if (m_Viewport) m_Viewport->SetShowHotkeysOverlay(enabled);
    if (m_StatusHotkeysBtn && m_StatusHotkeysBtn->isChecked() != enabled) {
        m_StatusHotkeysBtn->setChecked(enabled);
    }
}

void EditorWidget::RefreshGitStatus() {
    if (!m_Engine || !m_StatusGitBtn) return;
    SEProjectInfo proj{};
    const char* dir = "";
    if (se_project_get_info(m_Engine, &proj) == SE_OK) {
        dir = proj.rootPath;
    }
    SEGitStatusInfo git{};
    se_git_query_status(m_Engine, dir, &git);
    m_StatusGitBtn->setText(QStringLiteral(" ") + QString::fromUtf8(git.summary));
}

} // namespace SpaceEngine::UI
