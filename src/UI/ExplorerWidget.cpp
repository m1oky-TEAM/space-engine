// File: src/UI/ExplorerWidget.cpp
#include "ExplorerWidget.hpp"
#include "DeepBlackTheme.hpp"
#include "StudioIcons.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <unordered_map>

namespace SpaceEngine::UI {

namespace {

IconKind IconForClass(const QString& className) {
    if (className == QStringLiteral("Workspace"))         return IconKind::Workspace;
    if (className == QStringLiteral("Part"))              return IconKind::Part;
    if (className == QStringLiteral("Lighting"))          return IconKind::Lighting;
    if (className == QStringLiteral("ReplicatedStorage")) return IconKind::Storage;
    if (className == QStringLiteral("Players"))           return IconKind::Players;
    return IconKind::Cube;
}

constexpr int kRoleUuid      = Qt::UserRole + 1;
constexpr int kRoleProtected = Qt::UserRole + 2;
constexpr int kRoleIsPart    = Qt::UserRole + 3;

} // namespace

ExplorerWidget::ExplorerWidget(SEEngineHandle* engine, QWidget* parent)
    : QWidget(parent), m_Engine(engine) {
    setObjectName("PanelSurface");

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Panel header
    auto* header = new QWidget(this);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(10, 7, 8, 7);
    headerLayout->setSpacing(6);

    auto* title = new QLabel(QStringLiteral("EXPLORER"), header);
    title->setProperty("role", "section-title");
    headerLayout->addWidget(title);
    headerLayout->addStretch(1);

    auto* addBtn = new QToolButton(header);
    addBtn->setObjectName("ExplorerAddBtn");
    addBtn->setProperty("iconOnly", true);
    addBtn->setIcon(StudioIcons::Get(IconKind::Plus, QColor("#E6E6E6"), 15));
    addBtn->setIconSize(QSize(15, 15));
    addBtn->setToolTip(QStringLiteral("Добавить объект в Workspace"));
    addBtn->setPopupMode(QToolButton::InstantPopup);
    addBtn->setFixedSize(26, 24);
    auto* addMenu = new QMenu(addBtn);
    addMenu->addAction(StudioIcons::Get(IconKind::Cube, QColor("#E6E6E6"), 14), QStringLiteral("Cube"), this, [this]() { SpawnPart("Cube"); });
    addMenu->addAction(StudioIcons::Get(IconKind::Sphere, QColor("#E6E6E6"), 14), QStringLiteral("Sphere"), this, [this]() { SpawnPart("Sphere"); });
    addMenu->addAction(StudioIcons::Get(IconKind::Cylinder, QColor("#E6E6E6"), 14), QStringLiteral("Cylinder"), this, [this]() { SpawnPart("Cylinder"); });
    addMenu->addAction(StudioIcons::Get(IconKind::Wedge, QColor("#E6E6E6"), 14), QStringLiteral("Wedge"), this, [this]() { SpawnPart("Wedge"); });
    addBtn->setMenu(addMenu);
    headerLayout->addWidget(addBtn);

    root->addWidget(header);

    auto* div1 = new QFrame(this);
    div1->setObjectName("DividerH");
    root->addWidget(div1);

    // Filter row
    auto* filterRow = new QWidget(this);
    auto* filterLayout = new QHBoxLayout(filterRow);
    filterLayout->setContentsMargins(8, 6, 8, 6);
    filterLayout->setSpacing(6);

    m_FilterEdit = new QLineEdit(filterRow);
    m_FilterEdit->setPlaceholderText(QStringLiteral("Фильтр объектов..."));
    m_FilterEdit->setClearButtonEnabled(true);
    connect(m_FilterEdit, &QLineEdit::textChanged, this, [this]() { RefreshTree(); });
    filterLayout->addWidget(m_FilterEdit);
    root->addWidget(filterRow);

    // Tree
    m_Tree = new QTreeWidget(this);
    m_Tree->setHeaderHidden(true);
    m_Tree->setIndentation(16);
    m_Tree->setIconSize(QSize(14, 14));
    m_Tree->setUniformRowHeights(true);
    m_Tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_Tree, &QTreeWidget::customContextMenuRequested, this, &ExplorerWidget::OnContextMenu);
    connect(m_Tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
        if (m_SyncingSelection || !m_Engine) return;
        const quint64 uuid = current ? current->data(0, kRoleUuid).toULongLong() : 0;
        se_scene_set_selected(m_Engine, uuid);
        emit selectionChanged(uuid);
    });

    root->addWidget(m_Tree, 1);
}

void ExplorerWidget::SpawnPart(const QString& shape) {
    if (!m_Engine) return;
    const uint64_t uuid = se_scene_spawn_part(m_Engine, shape.toUtf8().constData());
    if (uuid != 0) {
        RefreshTree();
        emit selectionChanged(uuid);
        emit sceneStructureChanged();
    }
}

void ExplorerWidget::RefreshTree() {
    if (!m_Engine || !m_Tree) return;
    m_SyncingSelection = true;
    m_Tree->clear();

    const QString filter = m_FilterEdit ? m_FilterEdit->text().trimmed().toLower() : QString{};
    const std::size_t count = se_scene_node_count(m_Engine);

    std::vector<SENodeInfo> nodes;
    nodes.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        SENodeInfo info{};
        if (se_scene_node_get(m_Engine, i, &info) == SE_OK) {
            nodes.push_back(info);
        }
    }

    std::unordered_map<uint64_t, QTreeWidgetItem*> itemMap;
    for (const auto& node : nodes) {
        const QString name = QString::fromUtf8(node.name);
        const QString cls  = QString::fromUtf8(node.className);

        const bool isService = (node.parentUuid == 0);
        if (!filter.isEmpty() && !isService && !name.toLower().contains(filter) && !cls.toLower().contains(filter)) {
            continue;
        }

        auto* item = new QTreeWidgetItem();
        item->setText(0, name);
        item->setIcon(0, StudioIcons::Get(IconForClass(cls), isService ? QColor("#B0B0B0") : QColor("#E6E6E6"), 14));
        item->setData(0, kRoleUuid, static_cast<qulonglong>(node.uuid));
        item->setData(0, kRoleProtected, node.isProtected != 0);
        item->setData(0, kRoleIsPart, node.isPart != 0);
        item->setToolTip(0, QStringLiteral("%1 · UUID %2").arg(cls).arg(node.uuid));

        if (node.parentUuid == 0) {
            m_Tree->addTopLevelItem(item);
        } else {
            auto it = itemMap.find(node.parentUuid);
            if (it != itemMap.end()) {
                it->second->addChild(item);
            } else {
                m_Tree->addTopLevelItem(item);
            }
        }
        itemMap[node.uuid] = item;
    }

    // Expand Workspace and Lighting cleanly
    for (int i = 0; i < m_Tree->topLevelItemCount(); ++i) {
        auto* top = m_Tree->topLevelItem(i);
        if (top && (top->text(0) == QStringLiteral("Workspace") || top->text(0) == QStringLiteral("Lighting") || !filter.isEmpty())) {
            top->setExpanded(true);
        }
    }

    m_SyncingSelection = false;
    SyncSelectionFromEngine();
}

void ExplorerWidget::SyncSelectionFromEngine() {
    if (!m_Engine || !m_Tree) return;
    const uint64_t sel = se_scene_get_selected(m_Engine);

    m_SyncingSelection = true;
    QTreeWidgetItem* found = nullptr;
    QTreeWidgetItemIterator it(m_Tree);
    while (*it) {
        if ((*it)->data(0, kRoleUuid).toULongLong() == sel) {
            found = *it;
            break;
        }
        ++it;
    }
    if (found) {
        m_Tree->setCurrentItem(found);
        m_Tree->scrollToItem(found);
    } else {
        m_Tree->clearSelection();
        m_Tree->setCurrentItem(nullptr);
    }
    m_SyncingSelection = false;
}

void ExplorerWidget::OnContextMenu(const QPoint& pos) {
    if (!m_Engine || !m_Tree) return;
    QTreeWidgetItem* item = m_Tree->itemAt(pos);

    QMenu menu(this);
    QMenu* insertMenu = menu.addMenu(StudioIcons::Get(IconKind::Plus, QColor("#E6E6E6"), 14), QStringLiteral("Добавить в Workspace"));
    insertMenu->addAction(StudioIcons::Get(IconKind::Cube, QColor("#E6E6E6"), 14), QStringLiteral("Cube"), this, [this]() { SpawnPart("Cube"); });
    insertMenu->addAction(StudioIcons::Get(IconKind::Sphere, QColor("#E6E6E6"), 14), QStringLiteral("Sphere"), this, [this]() { SpawnPart("Sphere"); });
    insertMenu->addAction(StudioIcons::Get(IconKind::Cylinder, QColor("#E6E6E6"), 14), QStringLiteral("Cylinder"), this, [this]() { SpawnPart("Cylinder"); });
    insertMenu->addAction(StudioIcons::Get(IconKind::Wedge, QColor("#E6E6E6"), 14), QStringLiteral("Wedge"), this, [this]() { SpawnPart("Wedge"); });

    if (item) {
        const quint64 uuid = item->data(0, kRoleUuid).toULongLong();
        const bool isProtected = item->data(0, kRoleProtected).toBool();
        const bool isPart = item->data(0, kRoleIsPart).toBool();

        menu.addSeparator();
        QAction* dupAct = menu.addAction(StudioIcons::Get(IconKind::Duplicate, QColor("#E6E6E6"), 14), QStringLiteral("Дублировать"));
        dupAct->setEnabled(isPart && !isProtected);
        connect(dupAct, &QAction::triggered, this, [this, uuid]() {
            const uint64_t newId = se_scene_duplicate_node(m_Engine, uuid);
            if (newId != 0) {
                RefreshTree();
                emit selectionChanged(newId);
                emit sceneStructureChanged();
            }
        });

        QAction* renAct = menu.addAction(QStringLiteral("Переименовать..."));
        renAct->setEnabled(!isProtected);
        connect(renAct, &QAction::triggered, this, [this, uuid, item]() {
            bool ok = false;
            const QString next = QInputDialog::getText(this, QStringLiteral("Переименовать объект"),
                                                       QStringLiteral("Новое имя:"), QLineEdit::Normal, item->text(0), &ok);
            if (ok && !next.trimmed().isEmpty()) {
                if (se_scene_rename_node(m_Engine, uuid, next.trimmed().toUtf8().constData()) == SE_OK) {
                    RefreshTree();
                    emit sceneStructureChanged();
                }
            }
        });

        QAction* delAct = menu.addAction(StudioIcons::Get(IconKind::Trash, QColor("#C94A4A"), 14), QStringLiteral("Удалить"));
        delAct->setEnabled(!isProtected);
        connect(delAct, &QAction::triggered, this, [this, uuid]() {
            if (se_scene_delete_node(m_Engine, uuid) == SE_OK) {
                RefreshTree();
                emit selectionChanged(0);
                emit sceneStructureChanged();
            }
        });
    }

    menu.exec(m_Tree->viewport()->mapToGlobal(pos));
}

} // namespace SpaceEngine::UI
