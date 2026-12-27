// File: src/UI/MainWindow.cpp
#include "MainWindow.hpp"
#include "DeepBlackTheme.hpp"
#include "EditorWidget.hpp"
#include "ProjectHubWidget.hpp"
#include "StudioIcons.hpp"
#include "ViewportWidget.hpp"
#include "WebStudioWidget.hpp"

#include <QAction>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShowEvent>
#include <QStackedWidget>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>

namespace SpaceEngine::UI {

MainWindow::MainWindow(SEEngineHandle* engine, QWidget* parent)
    : QMainWindow(parent), m_Engine(engine) {
    setObjectName("RootWindow");
    setWindowTitle(QStringLiteral("Space Engine Studio"));
    setMinimumSize(960, 620);
    resize(1440, 860);

    BuildMenus();

    m_Stack = new QStackedWidget(this);
    m_Hub = new ProjectHubWidget(m_Engine, m_Stack);
    m_Editor = new EditorWidget(m_Engine, m_Stack);
    m_WebStudio = new WebStudioWidget(m_Engine, m_Stack);

    m_Stack->addWidget(m_Hub);
    m_Stack->addWidget(m_Editor);
    m_Stack->addWidget(m_WebStudio);
    setCentralWidget(m_Stack);

    connect(m_Hub, &ProjectHubWidget::projectReadyToOpen, this, [this](const QString&) {
        OpenProjectInEditor();
    });
    connect(m_Editor, &EditorWidget::switchProjectRequested, this, &MainWindow::ReturnToProjectHub);
    connect(m_Editor, &EditorWidget::sourceControlRequested, this, &MainWindow::OpenSourceControlDialog);
    connect(m_WebStudio, &WebStudioWidget::switchProjectRequested, this, &MainWindow::ReturnToProjectHub);
    connect(m_WebStudio, &WebStudioWidget::sourceControlRequested, this, &MainWindow::OpenSourceControlDialog);

    // Start cleanly in Project Hub
    m_Stack->setCurrentWidget(m_Hub);
    menuBar()->setVisible(false);
}

MainWindow::~MainWindow() {
    CloseActiveWorkspace();
}

void MainWindow::BuildMenus() {
    QMenu* fileMenu = menuBar()->addMenu(QStringLiteral("File"));
    m_ActionSwitchProject = fileMenu->addAction(QStringLiteral("Projects / Switch Project..."), this, &MainWindow::ReturnToProjectHub);
    fileMenu->addSeparator();
    m_ActionSave = fileMenu->addAction(QStringLiteral("Save Project"), QKeySequence::Save, this, [this]() {
        QString err;
        const bool ok = m_ActiveIsWebStudio
            ? (m_WebStudio && m_WebStudio->SaveProject(&err))
            : (m_Editor && m_Editor->SaveProjectAndPreview(&err));
        if (!ok) {
            QMessageBox::critical(this, QStringLiteral("Ошибка сохранения"), err);
        }
    });
    m_ActionCapturePreview = fileMenu->addAction(QStringLiteral("Capture Viewport Preview"), this, [this]() {
        if (m_ActiveIsWebStudio) return;
        if (!m_Editor->CapturePreviewOnly()) {
            QMessageBox::warning(this, QStringLiteral("Превью"), QStringLiteral("Не удалось снять кадр вьюпорта."));
        }
    });
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Exit"), QKeySequence::Quit, this, &QWidget::close);

    m_EditMenu = menuBar()->addMenu(QStringLiteral("Edit"));
    m_EditMenu->addAction(QStringLiteral("Duplicate Selected"), QKeySequence(Qt::CTRL | Qt::Key_D), this, [this]() {
        if (!m_ActiveIsWebStudio) m_Editor->DuplicateSelected();
    });
    m_EditMenu->addAction(QStringLiteral("Delete Selected"), QKeySequence::Delete, this, [this]() {
        if (!m_ActiveIsWebStudio) m_Editor->DeleteSelected();
    });
    m_EditMenu->addSeparator();
    m_EditMenu->addAction(QStringLiteral("Reset Camera"), this, [this]() {
        if (!m_ActiveIsWebStudio) m_Editor->ResetCamera();
    });

    m_InsertMenu = menuBar()->addMenu(QStringLiteral("Insert"));
    m_InsertMenu->addAction(StudioIcons::Get(IconKind::Cube, QColor("#E6E6E6"), 14),     QStringLiteral("Cube"),     this, [this]() { if (!m_ActiveIsWebStudio) m_Editor->SpawnPrimitive("Cube"); });
    m_InsertMenu->addAction(StudioIcons::Get(IconKind::Sphere, QColor("#E6E6E6"), 14),   QStringLiteral("Sphere"),   this, [this]() { if (!m_ActiveIsWebStudio) m_Editor->SpawnPrimitive("Sphere"); });
    m_InsertMenu->addAction(StudioIcons::Get(IconKind::Cylinder, QColor("#E6E6E6"), 14), QStringLiteral("Cylinder"), this, [this]() { if (!m_ActiveIsWebStudio) m_Editor->SpawnPrimitive("Cylinder"); });
    m_InsertMenu->addAction(StudioIcons::Get(IconKind::Wedge, QColor("#E6E6E6"), 14),    QStringLiteral("Wedge"),    this, [this]() { if (!m_ActiveIsWebStudio) m_Editor->SpawnPrimitive("Wedge"); });
    m_InsertMenu->addSeparator();
    m_InsertMenu->addAction(StudioIcons::Get(IconKind::Lighting, QColor("#E6E6E6"), 14), QStringLiteral("Point Light"), this, [this]() { if (!m_ActiveIsWebStudio) m_Editor->SpawnLight(SE_LIGHT_POINT); });
    m_InsertMenu->addAction(StudioIcons::Get(IconKind::Lighting, QColor("#E6E6E6"), 14), QStringLiteral("Spot Light"),  this, [this]() { if (!m_ActiveIsWebStudio) m_Editor->SpawnLight(SE_LIGHT_SPOT); });

    m_BuildMenu = menuBar()->addMenu(QStringLiteral("Build"));
    m_BuildMenu->addAction(StudioIcons::Get(IconKind::Code, QColor("#E6E6E6"), 14),
                           QStringLiteral("Compile to C++ Executable..."),
                           QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B),
                           this, &MainWindow::OpenCompileCppDialog);

    m_ViewMenu = menuBar()->addMenu(QStringLiteral("View"));
    m_ActionShowGrid = m_ViewMenu->addAction(QStringLiteral("Show Grid"));
    m_ActionShowGrid->setCheckable(true);
    m_ActionShowGrid->setChecked(true);
    connect(m_ActionShowGrid, &QAction::toggled, this, [this](bool on) { if (!m_ActiveIsWebStudio) m_Editor->ToggleGrid(on); });

    m_ActionShowSafeZones = m_ViewMenu->addAction(QStringLiteral("Show Safe Zones"));
    m_ActionShowSafeZones->setCheckable(true);
    connect(m_ActionShowSafeZones, &QAction::toggled, this, [this](bool on) { if (!m_ActiveIsWebStudio) m_Editor->ToggleSafeZones(on); });

    m_ActionShowHotkeys = m_ViewMenu->addAction(QStringLiteral("Show Hotkeys Pill"));
    m_ActionShowHotkeys->setCheckable(true);
    m_ActionShowHotkeys->setChecked(false);
    connect(m_ActionShowHotkeys, &QAction::toggled, this, [this](bool on) { if (!m_ActiveIsWebStudio) m_Editor->ToggleHotkeysOverlay(on); });

    m_ViewMenu->addSeparator();
    m_ViewMenu->addAction(QStringLiteral("Reset Layout"), this, [this]() { if (!m_ActiveIsWebStudio) m_Editor->ResetLayout(); });

    QMenu* scMenu = menuBar()->addMenu(QStringLiteral("Source Control"));
    scMenu->addAction(StudioIcons::Get(IconKind::Git, QColor("#E6E6E6"), 14),
                      QStringLiteral("Git Status & Commit..."), this, &MainWindow::OpenSourceControlDialog);
    scMenu->addAction(StudioIcons::Get(IconKind::Refresh, QColor("#E6E6E6"), 14),
                      QStringLiteral("Refresh Git Status"), this, [this]() {
        if (m_ActiveIsWebStudio) {
            if (m_WebStudio) m_WebStudio->RefreshGitStatus();
        } else if (m_Editor) {
            m_Editor->RefreshGitStatus();
        }
    });

    QMenu* aiMenu = menuBar()->addMenu(QStringLiteral("AI Studio"));
    aiMenu->addAction(StudioIcons::Get(IconKind::Code, QColor("#E6E6E6"), 14),
                      QStringLiteral("Copy AI Animation Standard (AI_ANIMATION_STANDARD.md)"), this, [this]() {
        if (m_WebStudio) m_WebStudio->CopyAiContextToClipboard();
    });

    QMenu* debugMenu = menuBar()->addMenu(QStringLiteral("Debug"));
    m_ActionImGuiDebug = debugMenu->addAction(QStringLiteral("Dear ImGui Debug Overlay"));
    m_ActionImGuiDebug->setCheckable(true);
    if (se_imgui_debug_is_compiled()) {
        m_ActionImGuiDebug->setEnabled(true);
        connect(m_ActionImGuiDebug, &QAction::toggled, this, [this](bool on) {
            se_imgui_debug_set_visible(m_Engine, on ? 1 : 0);
            if (m_Editor && m_Editor->viewport()) {
                m_Editor->viewport()->TriggerRepaint();
            }
        });
    } else {
        m_ActionImGuiDebug->setEnabled(false);
        m_ActionImGuiDebug->setText(QStringLiteral("Dear ImGui Debug Overlay (отключён при сборке)"));
    }
}

void MainWindow::UpdateWindowTitle() {
    if (m_Engine && se_project_is_open(m_Engine)) {
        SEProjectInfo info{};
        if (se_project_get_info(m_Engine, &info) == SE_OK) {
            setWindowTitle(QStringLiteral("Space Engine Studio — %1").arg(QString::fromUtf8(info.name)));
            return;
        }
    }
    setWindowTitle(QStringLiteral("Space Engine Studio"));
}

void MainWindow::OpenProjectInEditor() {
    if (!m_Engine || !se_project_is_open(m_Engine)) return;

    SEProjectInfo info{};
    const bool hasInfo = (se_project_get_info(m_Engine, &info) == SE_OK);
    m_ActiveIsWebStudio = hasInfo && (info.templateType == SE_TEMPLATE_WEB_ANIM);

    if (m_EditMenu) m_EditMenu->menuAction()->setVisible(!m_ActiveIsWebStudio);
    if (m_InsertMenu) m_InsertMenu->menuAction()->setVisible(!m_ActiveIsWebStudio);
    if (m_BuildMenu) m_BuildMenu->menuAction()->setVisible(!m_ActiveIsWebStudio);
    if (m_ViewMenu) m_ViewMenu->menuAction()->setVisible(!m_ActiveIsWebStudio);
    if (m_ActionCapturePreview) m_ActionCapturePreview->setVisible(!m_ActiveIsWebStudio);

    menuBar()->setVisible(true);
    if (m_ActiveIsWebStudio) {
        m_Stack->setCurrentWidget(m_WebStudio);
        m_WebStudio->OnProjectOpened();
    } else {
        if (hasInfo) {
            m_ActionShowGrid->blockSignals(true);
            m_ActionShowGrid->setChecked(info.showGrid != 0);
            m_ActionShowGrid->blockSignals(false);

            m_ActionShowSafeZones->blockSignals(true);
            m_ActionShowSafeZones->setChecked(info.showSafeZones != 0);
            m_ActionShowSafeZones->blockSignals(false);
        }
        m_Stack->setCurrentWidget(m_Editor);
        m_Editor->OnProjectOpened();
    }
    UpdateWindowTitle();
}

void MainWindow::CloseActiveWorkspace() {
    if (m_Engine && se_project_is_open(m_Engine)) {
        if (m_ActiveIsWebStudio) {
            if (m_WebStudio) {
                m_WebStudio->SaveProject();
                m_WebStudio->OnProjectClosed();
            }
        } else {
            if (m_Editor) {
                m_Editor->SaveProjectAndPreview();
                m_Editor->OnProjectClosed();
            }
        }
        se_project_close(m_Engine);
    }
    m_ActiveIsWebStudio = false;
}

void MainWindow::ReturnToProjectHub() {
    CloseActiveWorkspace();
    menuBar()->setVisible(false);
    m_Hub->RefreshAll();
    m_Stack->setCurrentWidget(m_Hub);
    UpdateWindowTitle();
}

void MainWindow::OpenSourceControlDialog() {
    if (!m_Engine) return;
    SEProjectInfo proj{};
    QString repoDir;
    if (se_project_get_info(m_Engine, &proj) == SE_OK) {
        repoDir = QString::fromUtf8(proj.rootPath);
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Source Control"));
    dlg.resize(560, 420);
    DeepBlackTheme::ApplyNativeDarkTitleBar(&dlg);

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(16, 16, 16, 16);
    lay->setSpacing(10);

    auto* dirLbl = new QLabel(QStringLiteral("Каталог: %1").arg(repoDir), &dlg);
    dirLbl->setProperty("role", "mono-secondary");
    dirLbl->setWordWrap(true);
    lay->addWidget(dirLbl);

    auto* summaryLbl = new QLabel(&dlg);
    summaryLbl->setFont(DeepBlackTheme::MonoFont(10, QFont::Medium));
    lay->addWidget(summaryLbl);

    auto* outputBox = new QPlainTextEdit(&dlg);
    outputBox->setReadOnly(true);
    outputBox->setFont(DeepBlackTheme::MonoFont(9));
    lay->addWidget(outputBox, 1);

    auto* commitRow = new QHBoxLayout();
    auto* msgEdit = new QLineEdit(&dlg);
    msgEdit->setPlaceholderText(QStringLiteral("Сообщение коммита..."));
    auto* commitBtn = new QPushButton(QStringLiteral("Commit All"), &dlg);
    commitBtn->setProperty("variant", "primary");
    commitRow->addWidget(msgEdit, 1);
    commitRow->addWidget(commitBtn);
    lay->addLayout(commitRow);

    auto* btnRow = new QHBoxLayout();
    auto* initBtn = new QPushButton(QStringLiteral("git init"), &dlg);
    auto* refreshBtn = new QPushButton(QStringLiteral("Обновить"), &dlg);
    auto* closeBtn = new QPushButton(QStringLiteral("Закрыть"), &dlg);
    btnRow->addWidget(initBtn);
    btnRow->addWidget(refreshBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(closeBtn);
    lay->addLayout(btnRow);

    auto refresh = [&]() {
        SEGitStatusInfo st{};
        SEStatus res = se_git_query_status(m_Engine, repoDir.toUtf8().constData(), &st);
        summaryLbl->setText(QString::fromUtf8(st.summary));
        outputBox->setPlainText(res == SE_OK ? QString::fromUtf8(st.details) : QString::fromUtf8(se_get_last_error(m_Engine)));
        initBtn->setEnabled(st.gitAvailable && !st.isRepository);
        commitBtn->setEnabled(st.gitAvailable && st.isRepository && (st.modifiedCount > 0 || st.untrackedCount > 0));
        if (m_ActiveIsWebStudio) {
            if (m_WebStudio) m_WebStudio->RefreshGitStatus();
        } else if (m_Editor) {
            m_Editor->RefreshGitStatus();
        }
    };

    connect(refreshBtn, &QPushButton::clicked, &dlg, refresh);
    connect(initBtn, &QPushButton::clicked, &dlg, [&]() {
        if (se_git_init_repo(m_Engine, repoDir.toUtf8().constData()) != SE_OK) {
            QMessageBox::critical(&dlg, QStringLiteral("Git Init Error"), QString::fromUtf8(se_get_last_error(m_Engine)));
        }
        refresh();
    });
    connect(commitBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString msg = msgEdit->text().trimmed();
        if (msg.isEmpty()) {
            QMessageBox::warning(&dlg, QStringLiteral("Git Commit"), QStringLiteral("Введите сообщение коммита."));
            return;
        }
        char hashBuf[64]{};
        if (se_git_commit_all(m_Engine, repoDir.toUtf8().constData(), msg.toUtf8().constData(), hashBuf, sizeof(hashBuf)) != SE_OK) {
            QMessageBox::critical(&dlg, QStringLiteral("Git Commit Error"), QString::fromUtf8(se_get_last_error(m_Engine)));
        } else {
            msgEdit->clear();
            QMessageBox::information(&dlg, QStringLiteral("Git Commit"), QStringLiteral("Коммит создан: %1").arg(QString::fromUtf8(hashBuf)));
        }
        refresh();
    });
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    refresh();
    dlg.exec();
}

void MainWindow::OpenCompileCppDialog() {
    if (!m_Engine || !se_project_is_open(m_Engine)) return;
    if (m_Editor) {
        m_Editor->SaveProjectAndPreview();
    }

    SEProjectInfo proj{};
    if (se_project_get_info(m_Engine, &proj) != SE_OK) return;
    const QString projectRoot = QString::fromUtf8(proj.rootPath);

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Compile to Native C++ Executable"));
    dlg.resize(680, 440);
    DeepBlackTheme::ApplyNativeDarkTitleBar(&dlg);

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(16, 16, 16, 16);
    lay->setSpacing(10);

    auto* headerLbl = new QLabel(QStringLiteral("Проект: %1  (%2)").arg(QString::fromUtf8(proj.name), projectRoot), &dlg);
    headerLbl->setProperty("role", "mono-secondary");
    headerLbl->setWordWrap(true);
    lay->addWidget(headerLbl);

    auto* statusLbl = new QLabel(QStringLiteral("Сборка Release C++20 бинарника..."), &dlg);
    statusLbl->setFont(DeepBlackTheme::MonoFont(10, QFont::Medium));
    lay->addWidget(statusLbl);

    auto* logView = new QPlainTextEdit(&dlg);
    logView->setReadOnly(true);
    logView->setFont(DeepBlackTheme::MonoFont(9));
    lay->addWidget(logView, 1);

    auto* btnRow = new QHBoxLayout();
    auto* openFolderBtn = new QPushButton(QStringLiteral("Открыть папку dist/"), &dlg);
    openFolderBtn->setEnabled(false);
    auto* closeBtn = new QPushButton(QStringLiteral("Закрыть"), &dlg);
    closeBtn->setEnabled(false);
    closeBtn->setProperty("variant", "primary");
    btnRow->addWidget(openFolderBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(closeBtn);
    lay->addLayout(btnRow);

    QString builtExePath;
    connect(openFolderBtn, &QPushButton::clicked, &dlg, [&builtExePath]() {
        if (!builtExePath.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(builtExePath).absolutePath()));
        }
    });
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    auto* worker = QThread::create([this, projectRoot, logView, statusLbl, openFolderBtn, closeBtn, &builtExePath]() {
        auto cb = [](const char* line, void* ud) {
            auto* view = static_cast<QPlainTextEdit*>(ud);
            const QString qline = QString::fromUtf8(line ? line : "");
            QMetaObject::invokeMethod(view, [view, qline]() {
                view->appendPlainText(qline);
            }, Qt::QueuedConnection);
        };
        char outExe[512]{};
        const QByteArray rootUtf8 = projectRoot.toUtf8();
        SEStatus st = se_project_build_cpp(m_Engine, rootUtf8.constData(), "", cb, logView, outExe, sizeof(outExe));
        const QString exeStr = QString::fromUtf8(outExe);
        const QString errStr = QString::fromUtf8(se_get_last_error(m_Engine));

        QMetaObject::invokeMethod(statusLbl, [statusLbl, openFolderBtn, closeBtn, &builtExePath, st, exeStr, errStr]() {
            closeBtn->setEnabled(true);
            if (st == SE_OK) {
                builtExePath = exeStr;
                openFolderBtn->setEnabled(true);
                statusLbl->setText(QStringLiteral("Готово: %1").arg(exeStr));
                statusLbl->setStyleSheet(QStringLiteral("color: #4FA368;"));
            } else {
                statusLbl->setText(QStringLiteral("Ошибка сборки: %1").arg(errStr));
                statusLbl->setStyleSheet(QStringLiteral("color: #C94A4A;"));
            }
        }, Qt::QueuedConnection);
    });

    connect(&dlg, &QDialog::finished, worker, [worker]() {
        if (worker->isRunning()) worker->wait();
        worker->deleteLater();
    });
    worker->start();
    dlg.exec();
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (!m_DarkChromeApplied) {
        m_DarkChromeApplied = true;
        DeepBlackTheme::ApplyNativeDarkTitleBar(this);
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    CloseActiveWorkspace();
    QMainWindow::closeEvent(event);
}

} // namespace SpaceEngine::UI
