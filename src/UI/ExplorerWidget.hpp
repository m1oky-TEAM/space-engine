// File: src/UI/ExplorerWidget.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <QWidget>

class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

namespace SpaceEngine::UI {

class ExplorerWidget : public QWidget {
    Q_OBJECT
public:
    explicit ExplorerWidget(SEEngineHandle* engine, QWidget* parent = nullptr);

    void RefreshTree();
    void SyncSelectionFromEngine();

signals:
    void selectionChanged(quint64 uuid);
    void sceneStructureChanged();

private:
    void OnContextMenu(const QPoint& pos);
    void SpawnPart(const QString& shape);

    SEEngineHandle* m_Engine = nullptr;
    QLineEdit* m_FilterEdit = nullptr;
    QTreeWidget* m_Tree = nullptr;
    bool m_SyncingSelection = false;
};

} // namespace SpaceEngine::UI
