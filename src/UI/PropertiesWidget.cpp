// File: src/UI/PropertiesWidget.cpp
#include "PropertiesWidget.hpp"
#include "DeepBlackTheme.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace SpaceEngine::UI {

namespace {

QLabel* MakeAxisTag(const QString& axis, const QString& colorHex, QWidget* parent) {
    auto* lbl = new QLabel(axis, parent);
    lbl->setAlignment(Qt::AlignCenter);
    lbl->setFixedSize(15, 24);
    lbl->setFont(DeepBlackTheme::MonoFont(8, QFont::DemiBold));
    lbl->setStyleSheet(QStringLiteral(
        "background-color: #121212; color: %1; border: 1px solid #1E1E1E; "
        "border-right: none; border-top-left-radius: 2px; border-bottom-left-radius: 2px;"
    ).arg(colorHex));
    return lbl;
}

QDoubleSpinBox* MakeCoordSpin(double minVal, double maxVal, double step, QWidget* parent) {
    auto* sp = new QDoubleSpinBox(parent);
    sp->setRange(minVal, maxVal);
    sp->setSingleStep(step);
    sp->setDecimals(2);
    sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
    sp->setMinimumWidth(42);
    sp->setFixedHeight(24);
    sp->setFont(DeepBlackTheme::MonoFont(8));
    return sp;
}

} // namespace

PropertiesWidget::PropertiesWidget(SEEngineHandle* engine, QWidget* parent)
    : QWidget(parent), m_Engine(engine) {
    setObjectName("PanelSurface");

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Header
    auto* header = new QWidget(this);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(10, 7, 10, 7);
    headerLayout->setSpacing(8);

    auto* title = new QLabel(QStringLiteral("PROPERTIES"), header);
    title->setProperty("role", "section-title");
    m_HeaderBadge = new QLabel(QString(), header);
    m_HeaderBadge->setProperty("role", "badge");
    m_HeaderBadge->hide();
    m_HeaderUuid = new QLabel(QString(), header);
    m_HeaderUuid->setProperty("role", "mono-secondary");
    m_HeaderUuid->setFont(DeepBlackTheme::MonoFont(8));

    headerLayout->addWidget(title);
    headerLayout->addStretch(1);
    headerLayout->addWidget(m_HeaderBadge);
    headerLayout->addWidget(m_HeaderUuid);
    root->addWidget(header);

    auto* div = new QFrame(this);
    div->setObjectName("DividerH");
    root->addWidget(div);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    m_Stack = new QStackedWidget(scroll);

    // Page 0: Empty
    m_EmptyLabel = new QLabel(QStringLiteral("Выберите объект в Explorer или Viewport."), m_Stack);
    m_EmptyLabel->setProperty("role", "secondary");
    m_EmptyLabel->setAlignment(Qt::AlignCenter);
    m_EmptyLabel->setWordWrap(true);
    m_EmptyLabel->setContentsMargins(16, 24, 16, 24);
    m_Stack->addWidget(m_EmptyLabel);

    // Page 1: Part
    m_Stack->addWidget(BuildPartEditor());

    // Page 2: Lighting
    m_Stack->addWidget(BuildLightingEditor());

    // Page 3: Service summary
    auto* svcPage = new QWidget(m_Stack);
    auto* svcLayout = new QVBoxLayout(svcPage);
    svcLayout->setContentsMargins(12, 12, 12, 12);
    m_ServiceInfoLabel = new QLabel(svcPage);
    m_ServiceInfoLabel->setProperty("role", "mono-secondary");
    m_ServiceInfoLabel->setWordWrap(true);
    svcLayout->addWidget(m_ServiceInfoLabel);
    svcLayout->addStretch(1);
    m_Stack->addWidget(svcPage);

    scroll->setWidget(m_Stack);
    root->addWidget(scroll, 1);
}

QWidget* PropertiesWidget::BuildVec3Row(QWidget* parent, Vec3ControlWidgets& outWidgets, double minVal, double maxVal, double step) {
    auto* w = new QWidget(parent);
    auto* row = new QHBoxLayout(w);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);

    auto addAxis = [&](const QString& label, const QString& colorHex, QDoubleSpinBox*& spin) {
        auto* pair = new QHBoxLayout();
        pair->setContentsMargins(0, 0, 0, 0);
        pair->setSpacing(0);
        pair->addWidget(MakeAxisTag(label, colorHex, w));
        spin = MakeCoordSpin(minVal, maxVal, step, w);
        connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() { ApplyPartEdits(); });
        pair->addWidget(spin, 1);
        row->addLayout(pair, 1);
    };

    addAxis("X", "#C94A4A", outWidgets.x);
    addAxis("Y", "#4FA368", outWidgets.y);
    addAxis("Z", "#4A82C9", outWidgets.z);
    return w;
}

QWidget* PropertiesWidget::BuildPartEditor() {
    auto* page = new QWidget(this);
    auto* grid = new QGridLayout(page);
    grid->setContentsMargins(10, 10, 10, 12);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(0, 0);
    grid->setColumnStretch(1, 1);

    int row = 0;
    auto addLabel = [&](const QString& text) -> QLabel* {
        auto* lbl = new QLabel(text, page);
        lbl->setProperty("role", "secondary");
        lbl->setMinimumWidth(58);
        return lbl;
    };

    // Name
    grid->addWidget(addLabel(QStringLiteral("Name")), row, 0);
    m_NameEdit = new QLineEdit(page);
    connect(m_NameEdit, &QLineEdit::editingFinished, this, [this]() {
        if (m_Syncing) return;
        ApplyPartEdits();
        emit nodeRenamed();
    });
    grid->addWidget(m_NameEdit, row++, 1);

    // Shape
    grid->addWidget(addLabel(QStringLiteral("Shape")), row, 0);
    m_ShapeCombo = new QComboBox(page);
    m_ShapeCombo->addItems({"Cube", "Sphere", "Cylinder", "Wedge"});
    connect(m_ShapeCombo, &QComboBox::currentIndexChanged, this, [this]() { ApplyPartEdits(); });
    grid->addWidget(m_ShapeCombo, row++, 1);

    // Position
    grid->addWidget(addLabel(QStringLiteral("Position")), row, 0);
    grid->addWidget(BuildVec3Row(page, m_PosVec, -10000.0, 10000.0, 0.25), row++, 1);

    // Rotation
    grid->addWidget(addLabel(QStringLiteral("Rotation")), row, 0);
    grid->addWidget(BuildVec3Row(page, m_RotVec, -3600.0, 3600.0, 5.0), row++, 1);

    // Size
    grid->addWidget(addLabel(QStringLiteral("Size")), row, 0);
    grid->addWidget(BuildVec3Row(page, m_SizeVec, 0.2, 2048.0, 0.25), row++, 1);

    // Color (Swatch + Hex + RGB)
    grid->addWidget(addLabel(QStringLiteral("Color")), row, 0, Qt::AlignTop);
    auto* colorWrap = new QWidget(page);
    auto* colorVBox = new QVBoxLayout(colorWrap);
    colorVBox->setContentsMargins(0, 0, 0, 0);
    colorVBox->setSpacing(4);

    auto* topColRow = new QHBoxLayout();
    topColRow->setSpacing(6);
    m_ColorSwatchBtn = new QPushButton(colorWrap);
    m_ColorSwatchBtn->setFixedSize(36, 24);
    m_ColorSwatchBtn->setCursor(Qt::PointingHandCursor);
    m_ColorSwatchBtn->setToolTip(QStringLiteral("Выбрать цвет"));
    connect(m_ColorSwatchBtn, &QPushButton::clicked, this, [this]() {
        QColor cur(m_ColorR->value(), m_ColorG->value(), m_ColorB->value());
        QColor picked = QColorDialog::getColor(cur, this, QStringLiteral("Цвет детали"));
        if (!picked.isValid()) return;
        m_Syncing = true;
        m_ColorR->setValue(picked.red());
        m_ColorG->setValue(picked.green());
        m_ColorB->setValue(picked.blue());
        m_ColorHexEdit->setText(picked.name(QColor::HexRgb).toUpper());
        UpdateColorSwatchButton(picked);
        m_Syncing = false;
        ApplyPartEdits();
    });

    m_ColorHexEdit = new QLineEdit(colorWrap);
    m_ColorHexEdit->setProperty("mono", true);
    m_ColorHexEdit->setMaxLength(7);
    m_ColorHexEdit->setFixedHeight(24);
    m_ColorHexEdit->setPlaceholderText("#FFFFFF");
    connect(m_ColorHexEdit, &QLineEdit::editingFinished, this, [this]() {
        if (m_Syncing) return;
        QColor parsed(m_ColorHexEdit->text().trimmed());
        if (!parsed.isValid()) return;
        m_Syncing = true;
        m_ColorR->setValue(parsed.red());
        m_ColorG->setValue(parsed.green());
        m_ColorB->setValue(parsed.blue());
        UpdateColorSwatchButton(parsed);
        m_Syncing = false;
        ApplyPartEdits();
    });

    topColRow->addWidget(m_ColorSwatchBtn);
    topColRow->addWidget(m_ColorHexEdit, 1);
    colorVBox->addLayout(topColRow);

    auto* rgbRow = new QHBoxLayout();
    rgbRow->setSpacing(4);
    auto makeRgbSpin = [&](const QString& prefix) -> QSpinBox* {
        auto* sp = new QSpinBox(colorWrap);
        sp->setRange(0, 255);
        sp->setPrefix(prefix);
        sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
        sp->setFixedHeight(22);
        sp->setFont(DeepBlackTheme::MonoFont(8));
        connect(sp, qOverload<int>(&QSpinBox::valueChanged), this, [this]() {
            if (m_Syncing) return;
            QColor c(m_ColorR->value(), m_ColorG->value(), m_ColorB->value());
            m_Syncing = true;
            m_ColorHexEdit->setText(c.name(QColor::HexRgb).toUpper());
            UpdateColorSwatchButton(c);
            m_Syncing = false;
            ApplyPartEdits();
        });
        return sp;
    };
    m_ColorR = makeRgbSpin("R ");
    m_ColorG = makeRgbSpin("G ");
    m_ColorB = makeRgbSpin("B ");
    rgbRow->addWidget(m_ColorR, 1);
    rgbRow->addWidget(m_ColorG, 1);
    rgbRow->addWidget(m_ColorB, 1);
    colorVBox->addLayout(rgbRow);

    grid->addWidget(colorWrap, row++, 1);

    // Anchored
    grid->addWidget(addLabel(QStringLiteral("Anchored")), row, 0);
    m_AnchoredCheck = new QCheckBox(QStringLiteral("Закрепить (статика)"), page);
    connect(m_AnchoredCheck, &QCheckBox::toggled, this, [this]() { ApplyPartEdits(); });
    grid->addWidget(m_AnchoredCheck, row++, 1);

    // Roughness (Slider + exact numeric input)
    grid->addWidget(addLabel(QStringLiteral("Roughness")), row, 0);
    auto* roughWrap = new QWidget(page);
    auto* roughRow = new QHBoxLayout(roughWrap);
    roughRow->setContentsMargins(0, 0, 0, 0);
    roughRow->setSpacing(8);
    m_RoughnessSlider = new QSlider(Qt::Horizontal, roughWrap);
    m_RoughnessSlider->setRange(4, 100);
    m_RoughnessSpin = new QDoubleSpinBox(roughWrap);
    m_RoughnessSpin->setRange(0.04, 1.00);
    m_RoughnessSpin->setSingleStep(0.02);
    m_RoughnessSpin->setDecimals(2);
    m_RoughnessSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_RoughnessSpin->setFixedWidth(52);
    m_RoughnessSpin->setFixedHeight(24);
    m_RoughnessSpin->setFont(DeepBlackTheme::MonoFont(8));

    connect(m_RoughnessSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_RoughnessSpin->setValue(static_cast<double>(v) / 100.0);
        m_Syncing = false;
        ApplyPartEdits();
    });
    connect(m_RoughnessSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_RoughnessSlider->setValue(qRound(v * 100.0));
        m_Syncing = false;
        ApplyPartEdits();
    });
    roughRow->addWidget(m_RoughnessSlider, 1);
    roughRow->addWidget(m_RoughnessSpin);
    grid->addWidget(roughWrap, row++, 1);

    // LayerOrder (2D mode)
    m_LayerRowLabel = addLabel(QStringLiteral("Layer"));
    m_LayerRowWidget = new QWidget(page);
    auto* layerLayout = new QHBoxLayout(m_LayerRowWidget);
    layerLayout->setContentsMargins(0, 0, 0, 0);
    m_LayerSpin = new QSpinBox(m_LayerRowWidget);
    m_LayerSpin->setRange(-100, 100);
    m_LayerSpin->setFont(DeepBlackTheme::MonoFont(9));
    connect(m_LayerSpin, qOverload<int>(&QSpinBox::valueChanged), this, [this]() { ApplyPartEdits(); });
    layerLayout->addWidget(m_LayerSpin);
    grid->addWidget(m_LayerRowLabel, row, 0);
    grid->addWidget(m_LayerRowWidget, row++, 1);

    grid->setRowStretch(row, 1);
    return page;
}

QWidget* PropertiesWidget::BuildLightingEditor() {
    auto* page = new QWidget(this);
    auto* grid = new QGridLayout(page);
    grid->setContentsMargins(10, 10, 10, 12);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(10);
    grid->setColumnStretch(1, 1);

    auto addLbl = [&](const QString& t) {
        auto* l = new QLabel(t, page);
        l->setProperty("role", "secondary");
        l->setMinimumWidth(84);
        return l;
    };

    // ClockTime
    grid->addWidget(addLbl(QStringLiteral("ClockTime")), 0, 0);
    auto* ctRow = new QHBoxLayout();
    m_ClockSlider = new QSlider(Qt::Horizontal, page);
    m_ClockSlider->setRange(0, 240);
    m_ClockSpin = new QDoubleSpinBox(page);
    m_ClockSpin->setRange(0.0, 24.0);
    m_ClockSpin->setSingleStep(0.25);
    m_ClockSpin->setDecimals(2);
    m_ClockSpin->setFixedWidth(64);
    m_ClockSpin->setFont(DeepBlackTheme::MonoFont(9));
    connect(m_ClockSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_ClockSpin->setValue(v / 10.0);
        m_Syncing = false;
        ApplyLightingEdits();
    });
    connect(m_ClockSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_ClockSlider->setValue(qRound(v * 10.0));
        m_Syncing = false;
        ApplyLightingEdits();
    });
    ctRow->addWidget(m_ClockSlider, 1);
    ctRow->addWidget(m_ClockSpin);
    grid->addLayout(ctRow, 0, 1);

    // Brightness
    grid->addWidget(addLbl(QStringLiteral("Brightness")), 1, 0);
    auto* brRow = new QHBoxLayout();
    m_BrightnessSlider = new QSlider(Qt::Horizontal, page);
    m_BrightnessSlider->setRange(0, 800);
    m_BrightnessSpin = new QDoubleSpinBox(page);
    m_BrightnessSpin->setRange(0.0, 8.0);
    m_BrightnessSpin->setSingleStep(0.1);
    m_BrightnessSpin->setDecimals(2);
    m_BrightnessSpin->setFixedWidth(64);
    m_BrightnessSpin->setFont(DeepBlackTheme::MonoFont(9));
    connect(m_BrightnessSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_BrightnessSpin->setValue(v / 100.0);
        m_Syncing = false;
        ApplyLightingEdits();
    });
    connect(m_BrightnessSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_BrightnessSlider->setValue(qRound(v * 100.0));
        m_Syncing = false;
        ApplyLightingEdits();
    });
    brRow->addWidget(m_BrightnessSlider, 1);
    brRow->addWidget(m_BrightnessSpin);
    grid->addLayout(brRow, 1, 1);

    // SDF GI flag
    grid->addWidget(addLbl(QStringLiteral("SDF GI")), 2, 0);
    m_SdfGiCheck = new QCheckBox(QStringLiteral("Включено"), page);
    connect(m_SdfGiCheck, &QCheckBox::toggled, this, [this]() { ApplyLightingEdits(); });
    grid->addWidget(m_SdfGiCheck, 2, 1);

    grid->setRowStretch(3, 1);
    return page;
}

void PropertiesWidget::UpdateColorSwatchButton(const QColor& col) {
    if (!m_ColorSwatchBtn) return;
    m_ColorSwatchBtn->setStyleSheet(QStringLiteral(
        "background-color: %1; border: 1px solid #343434; border-radius: 2px;"
    ).arg(col.name(QColor::HexRgb)));
}

void PropertiesWidget::RefreshFromSelection() {
    if (!m_Engine) return;
    const uint64_t sel = se_scene_get_selected(m_Engine);
    m_CurrentUuid = sel;

    if (sel == 0) {
        m_HeaderBadge->hide();
        m_HeaderUuid->clear();
        m_Stack->setCurrentIndex(0);
        return;
    }

    SEProjectInfo projInfo{};
    se_project_get_info(m_Engine, &projInfo);
    const bool is2D = (projInfo.templateType == SE_TEMPLATE_2D_GAME);

    SEPartState ps{};
    if (se_part_get_state(m_Engine, sel, &ps) == SE_OK) {
        m_Syncing = true;
        m_HeaderBadge->setText(QStringLiteral("Part"));
        m_HeaderBadge->show();
        m_HeaderUuid->setText(QStringLiteral("UUID %1").arg(ps.uuid));

        const bool isBaseplate = (ps.isBaseplate != 0);
        m_NameEdit->setText(QString::fromUtf8(ps.name));
        m_NameEdit->setEnabled(!isBaseplate);

        int shapeIdx = m_ShapeCombo->findText(QString::fromUtf8(ps.shape));
        if (shapeIdx >= 0) m_ShapeCombo->setCurrentIndex(shapeIdx);
        m_ShapeCombo->setEnabled(!isBaseplate);

        m_PosVec.x->setValue(ps.position.x);
        m_PosVec.y->setValue(ps.position.y);
        m_PosVec.z->setValue(ps.position.z);
        m_PosVec.z->setEnabled(!is2D);
        m_PosVec.z->setToolTip(is2D ? QStringLiteral("Ось Z управляется через LayerOrder в 2D-режиме") : QString());

        m_RotVec.x->setValue(ps.rotation.x);
        m_RotVec.y->setValue(ps.rotation.y);
        m_RotVec.z->setValue(ps.rotation.z);
        m_RotVec.x->setEnabled(!is2D);
        m_RotVec.y->setEnabled(!is2D);

        m_SizeVec.x->setValue(ps.size.x);
        m_SizeVec.y->setValue(ps.size.y);
        m_SizeVec.z->setValue(ps.size.z);

        QColor col(
            std::clamp(qRound(ps.color.x * 255.0f), 0, 255),
            std::clamp(qRound(ps.color.y * 255.0f), 0, 255),
            std::clamp(qRound(ps.color.z * 255.0f), 0, 255));
        m_ColorR->setValue(col.red());
        m_ColorG->setValue(col.green());
        m_ColorB->setValue(col.blue());
        m_ColorHexEdit->setText(col.name(QColor::HexRgb).toUpper());
        UpdateColorSwatchButton(col);

        m_AnchoredCheck->setChecked(ps.anchored != 0);
        m_AnchoredCheck->setEnabled(!isBaseplate);

        m_RoughnessSpin->setValue(ps.roughness);
        m_RoughnessSlider->setValue(qRound(ps.roughness * 100.0f));

        m_LayerRowLabel->setVisible(is2D);
        m_LayerRowWidget->setVisible(is2D);
        m_LayerSpin->setValue(ps.layerOrder);

        m_Stack->setCurrentIndex(1);
        m_Syncing = false;
        return;
    }

    // Check if Lighting service selected (UUID 3)
    const std::size_t nCount = se_scene_node_count(m_Engine);
    for (std::size_t i = 0; i < nCount; ++i) {
        SENodeInfo node{};
        if (se_scene_node_get(m_Engine, i, &node) == SE_OK && node.uuid == sel) {
            m_HeaderBadge->setText(QString::fromUtf8(node.className));
            m_HeaderBadge->show();
            m_HeaderUuid->setText(QStringLiteral("UUID %1").arg(node.uuid));

            if (node.isLighting) {
                SELightingState ls{};
                if (se_lighting_get_state(m_Engine, &ls) == SE_OK) {
                    m_Syncing = true;
                    m_ClockSpin->setValue(ls.clockTime);
                    m_ClockSlider->setValue(qRound(ls.clockTime * 10.0f));
                    m_BrightnessSpin->setValue(ls.brightness);
                    m_BrightnessSlider->setValue(qRound(ls.brightness * 100.0f));
                    m_SdfGiCheck->setChecked(ls.sdfGiEnabled != 0);
                    m_Stack->setCurrentIndex(2);
                    m_Syncing = false;
                    return;
                }
            }

            m_ServiceInfoLabel->setText(
                QStringLiteral("Service: %1\nClass: %2\nUUID: %3\n\nСистемный контейнер сцены DataModel.")
                    .arg(QString::fromUtf8(node.name))
                    .arg(QString::fromUtf8(node.className))
                    .arg(node.uuid));
            m_Stack->setCurrentIndex(3);
            return;
        }
    }

    m_Stack->setCurrentIndex(0);
}

void PropertiesWidget::ApplyPartEdits() {
    if (m_Syncing || !m_Engine || m_CurrentUuid == 0) return;

    SEPartState ps{};
    if (se_part_get_state(m_Engine, m_CurrentUuid, &ps) != SE_OK) return;

    const QByteArray nameUtf8 = m_NameEdit->text().trimmed().toUtf8();
    if (!nameUtf8.isEmpty()) {
        std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(nameUtf8.size()), sizeof(ps.name) - 1);
        std::memcpy(ps.name, nameUtf8.constData(), n);
        ps.name[n] = '\0';
    }
    const QByteArray shapeUtf8 = m_ShapeCombo->currentText().toUtf8();
    {
        std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(shapeUtf8.size()), sizeof(ps.shape) - 1);
        std::memcpy(ps.shape, shapeUtf8.constData(), n);
        ps.shape[n] = '\0';
    }

    ps.position = {
        static_cast<float>(m_PosVec.x->value()),
        static_cast<float>(m_PosVec.y->value()),
        static_cast<float>(m_PosVec.z->value())
    };
    ps.rotation = {
        static_cast<float>(m_RotVec.x->value()),
        static_cast<float>(m_RotVec.y->value()),
        static_cast<float>(m_RotVec.z->value())
    };
    ps.size = {
        static_cast<float>(m_SizeVec.x->value()),
        static_cast<float>(m_SizeVec.y->value()),
        static_cast<float>(m_SizeVec.z->value())
    };
    ps.color = {
        static_cast<float>(m_ColorR->value()) / 255.0f,
        static_cast<float>(m_ColorG->value()) / 255.0f,
        static_cast<float>(m_ColorB->value()) / 255.0f
    };
    ps.anchored = m_AnchoredCheck->isChecked() ? 1 : 0;
    ps.roughness = static_cast<float>(m_RoughnessSpin->value());
    ps.layerOrder = m_LayerSpin->value();

    se_part_set_state(m_Engine, &ps);
    emit propertyEdited();
}

void PropertiesWidget::ApplyLightingEdits() {
    if (m_Syncing || !m_Engine) return;
    SELightingState ls{};
    ls.clockTime = static_cast<float>(m_ClockSpin->value());
    ls.brightness = static_cast<float>(m_BrightnessSpin->value());
    ls.sdfGiEnabled = m_SdfGiCheck->isChecked() ? 1 : 0;
    se_lighting_set_state(m_Engine, &ls);
    emit propertyEdited();
}

} // namespace SpaceEngine::UI
