// File: src/UI/MainWindow.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <QMainWindow>

class QAction;
class QStackedWidget;

namespace SpaceEngine::UI {

class EditorWidget;
class ProjectHubWidget;
class WebStudioWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(SEEngineHandle* engine, QWidget* parent = nullptr);
    ~MainWindow() override;

    ProjectHubWidget* hubWidget() const { return m_Hub; }
    EditorWidget* editorWidget() const { return m_Editor; }
    WebStudioWidget* webStudioWidget() const { return m_WebStudio; }

    void OpenProjectInEditor();
    void ReturnToProjectHub();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildMenus();
    void UpdateWindowTitle();
    void OpenSourceControlDialog();
    void OpenCompileCppDialog();
    void CloseActiveWorkspace();

    SEEngineHandle* m_Engine = nullptr;
    QStackedWidget* m_Stack = nullptr;
    ProjectHubWidget* m_Hub = nullptr;
    EditorWidget* m_Editor = nullptr;
    WebStudioWidget* m_WebStudio = nullptr;
    bool m_ActiveIsWebStudio = false;

    QMenu* m_EditMenu = nullptr;
    QMenu* m_InsertMenu = nullptr;
    QMenu* m_BuildMenu = nullptr;
    QMenu* m_ViewMenu = nullptr;
    QAction* m_ActionSave = nullptr;
    QAction* m_ActionCapturePreview = nullptr;
    QAction* m_ActionSwitchProject = nullptr;
    QAction* m_ActionShowGrid = nullptr;
    QAction* m_ActionShowSafeZones = nullptr;
    QAction* m_ActionShowHotkeys = nullptr;
    QAction* m_ActionImGuiDebug = nullptr;
    bool m_DarkChromeApplied = false;
};

} // namespace SpaceEngine::UI
