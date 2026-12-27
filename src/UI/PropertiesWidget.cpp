// File: src/UI/PropertiesWidget.cpp
#include "PropertiesWidget.hpp"
#include "DeepBlackTheme.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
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

    // Page 4: Dynamic Light node
    m_Stack->addWidget(BuildLightNodeEditor());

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

    // Metallic (PBR)
    grid->addWidget(addLabel(QStringLiteral("Metallic")), row, 0);
    auto* metalWrap = new QWidget(page);
    auto* metalRow = new QHBoxLayout(metalWrap);
    metalRow->setContentsMargins(0, 0, 0, 0);
    metalRow->setSpacing(8);
    m_MetallicSlider = new QSlider(Qt::Horizontal, metalWrap);
    m_MetallicSlider->setRange(0, 100);
    m_MetallicSpin = new QDoubleSpinBox(metalWrap);
    m_MetallicSpin->setRange(0.0, 1.0);
    m_MetallicSpin->setSingleStep(0.05);
    m_MetallicSpin->setDecimals(2);
    m_MetallicSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_MetallicSpin->setFixedWidth(52);
    m_MetallicSpin->setFixedHeight(24);
    m_MetallicSpin->setFont(DeepBlackTheme::MonoFont(8));
    connect(m_MetallicSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_MetallicSpin->setValue(static_cast<double>(v) / 100.0);
        m_Syncing = false;
        ApplyPartEdits();
    });
    connect(m_MetallicSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_MetallicSlider->setValue(qRound(v * 100.0));
        m_Syncing = false;
        ApplyPartEdits();
    });
    metalRow->addWidget(m_MetallicSlider, 1);
    metalRow->addWidget(m_MetallicSpin);
    grid->addWidget(metalWrap, row++, 1);

    // AO (PBR Ambient Occlusion)
    grid->addWidget(addLabel(QStringLiteral("AO")), row, 0);
    auto* aoWrap = new QWidget(page);
    auto* aoRow = new QHBoxLayout(aoWrap);
    aoRow->setContentsMargins(0, 0, 0, 0);
    aoRow->setSpacing(8);
    m_AoSlider = new QSlider(Qt::Horizontal, aoWrap);
    m_AoSlider->setRange(0, 100);
    m_AoSlider->setValue(100);
    m_AoSpin = new QDoubleSpinBox(aoWrap);
    m_AoSpin->setRange(0.0, 1.0);
    m_AoSpin->setValue(1.0);
    m_AoSpin->setSingleStep(0.05);
    m_AoSpin->setDecimals(2);
    m_AoSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_AoSpin->setFixedWidth(52);
    m_AoSpin->setFixedHeight(24);
    m_AoSpin->setFont(DeepBlackTheme::MonoFont(8));
    connect(m_AoSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_AoSpin->setValue(static_cast<double>(v) / 100.0);
        m_Syncing = false;
        ApplyPartEdits();
    });
    connect(m_AoSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (m_Syncing) return;
        m_Syncing = true;
        m_AoSlider->setValue(qRound(v * 100.0));
        m_Syncing = false;
        ApplyPartEdits();
    });
    aoRow->addWidget(m_AoSlider, 1);
    aoRow->addWidget(m_AoSpin);
    grid->addWidget(aoWrap, row++, 1);

    // Emissive Color + Strength (HDR Bloom)
    grid->addWidget(addLabel(QStringLiteral("Emissive")), row, 0);
    auto* emWrap = new QWidget(page);
    auto* emRow = new QHBoxLayout(emWrap);
    emRow->setContentsMargins(0, 0, 0, 0);
    emRow->setSpacing(6);
    m_EmissiveSwatchBtn = new QPushButton(emWrap);
    m_EmissiveSwatchBtn->setFixedSize(36, 24);
    m_EmissiveSwatchBtn->setCursor(Qt::PointingHandCursor);
    m_EmissiveSwatchBtn->setToolTip(QStringLiteral("Цвет свечения (Emissive)"));
    connect(m_EmissiveSwatchBtn, &QPushButton::clicked, this, [this]() {
        QColor picked = QColorDialog::getColor(m_EmissiveColorVal, this, QStringLiteral("Цвет свечения (Emissive)"));
        if (!picked.isValid()) return;
        m_EmissiveColorVal = picked;
        UpdateSwatchStyle(m_EmissiveSwatchBtn, picked);
        ApplyPartEdits();
    });
    m_EmissiveStrengthSpin = new QDoubleSpinBox(emWrap);
    m_EmissiveStrengthSpin->setRange(0.0, 20.0);
    m_EmissiveStrengthSpin->setSingleStep(0.25);
    m_EmissiveStrengthSpin->setDecimals(2);
    m_EmissiveStrengthSpin->setPrefix(QStringLiteral("Int "));
    m_EmissiveStrengthSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_EmissiveStrengthSpin->setFixedHeight(24);
    m_EmissiveStrengthSpin->setFont(DeepBlackTheme::MonoFont(8));
    connect(m_EmissiveStrengthSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() { ApplyPartEdits(); });
    emRow->addWidget(m_EmissiveSwatchBtn);
    emRow->addWidget(m_EmissiveStrengthSpin, 1);
    grid->addWidget(emWrap, row++, 1);

    // Normal Map + Strength
    grid->addWidget(addLabel(QStringLiteral("Normal")), row, 0);
    auto* normWrap = new QWidget(page);
    auto* normRow = new QHBoxLayout(normWrap);
    normRow->setContentsMargins(0, 0, 0, 0);
    normRow->setSpacing(4);
    m_NormalMapEdit = new QLineEdit(normWrap);
    m_NormalMapEdit->setPlaceholderText(QStringLiteral("BMP/PPM или procedural:stone"));
    m_NormalMapEdit->setFixedHeight(24);
    connect(m_NormalMapEdit, &QLineEdit::editingFinished, this, [this]() { ApplyPartEdits(); });
    auto* browseNormBtn = new QPushButton(QStringLiteral("..."), normWrap);
    browseNormBtn->setFixedSize(26, 24);
    connect(browseNormBtn, &QPushButton::clicked, this, [this]() {
        QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Normal Map"), QString(),
                                                 QStringLiteral("Images (*.bmp *.ppm);;All Files (*)"));
        if (!f.isEmpty()) {
            m_NormalMapEdit->setText(f);
            ApplyPartEdits();
        }
    });
    m_NormalStrengthSpin = new QDoubleSpinBox(normWrap);
    m_NormalStrengthSpin->setRange(0.0, 2.0);
    m_NormalStrengthSpin->setValue(1.0);
    m_NormalStrengthSpin->setSingleStep(0.1);
    m_NormalStrengthSpin->setDecimals(2);
    m_NormalStrengthSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_NormalStrengthSpin->setFixedWidth(44);
    m_NormalStrengthSpin->setFixedHeight(24);
    m_NormalStrengthSpin->setFont(DeepBlackTheme::MonoFont(8));
    connect(m_NormalStrengthSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() { ApplyPartEdits(); });
    normRow->addWidget(m_NormalMapEdit, 1);
    normRow->addWidget(browseNormBtn);
    normRow->addWidget(m_NormalStrengthSpin);
    grid->addWidget(normWrap, row++, 1);

    // ScriptComponent (C++, Python, C#)
    grid->addWidget(addLabel(QStringLiteral("Script")), row, 0, Qt::AlignTop);
    auto* scriptWrap = new QWidget(page);
    auto* scriptVBox = new QVBoxLayout(scriptWrap);
    scriptVBox->setContentsMargins(0, 0, 0, 0);
    scriptVBox->setSpacing(4);

    auto* langRow = new QHBoxLayout();
    langRow->setSpacing(4);
    m_ScriptLangCombo = new QComboBox(scriptWrap);
    m_ScriptLangCombo->addItems({QStringLiteral("None"), QStringLiteral("C++"), QStringLiteral("Python"), QStringLiteral("C#")});
    m_ScriptLangCombo->setFixedHeight(24);
    connect(m_ScriptLangCombo, &QComboBox::currentIndexChanged, this, [this]() { ApplyPartEdits(); });

    auto* newScriptBtn = new QPushButton(QStringLiteral("New"), scriptWrap);
    newScriptBtn->setFixedHeight(24);
    newScriptBtn->setToolTip(QStringLiteral("Создать новый скрипт по шаблону"));
    connect(newScriptBtn, &QPushButton::clicked, this, [this]() {
        if (!m_Engine || m_CurrentUuid == 0) return;
        int lang = m_ScriptLangCombo->currentIndex();
        if (lang == 0) {
            lang = 1;
            m_Syncing = true;
            m_ScriptLangCombo->setCurrentIndex(1);
            m_Syncing = false;
        }
        QString baseName = m_NameEdit->text().trimmed();
        if (baseName.isEmpty()) baseName = QStringLiteral("EntityScript");
        char outRel[260]{};
        if (se_script_create_template(m_Engine, lang, baseName.toUtf8().constData(), outRel, sizeof(outRel)) == SE_OK) {
            m_Syncing = true;
            m_ScriptPathEdit->setText(QString::fromUtf8(outRel));
            m_ScriptEnabledCheck->setChecked(true);
            m_Syncing = false;
            ApplyPartEdits();
            se_script_reload_all(m_Engine);
            emit scriptsReloaded();
        }
    });
    langRow->addWidget(m_ScriptLangCombo, 1);
    langRow->addWidget(newScriptBtn);
    scriptVBox->addLayout(langRow);

    auto* pathRow = new QHBoxLayout();
    pathRow->setSpacing(4);
    m_ScriptPathEdit = new QLineEdit(scriptWrap);
    m_ScriptPathEdit->setPlaceholderText(QStringLiteral("scripts/my_script.cpp|.py|.cs"));
    m_ScriptPathEdit->setFont(DeepBlackTheme::MonoFont(8));
    m_ScriptPathEdit->setFixedHeight(24);
    connect(m_ScriptPathEdit, &QLineEdit::editingFinished, this, [this]() { ApplyPartEdits(); });

    auto* browseScriptBtn = new QPushButton(QStringLiteral("..."), scriptWrap);
    browseScriptBtn->setFixedSize(26, 24);
    connect(browseScriptBtn, &QPushButton::clicked, this, [this]() {
        QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Выбрать скрипт"), QString(),
                                                 QStringLiteral("Scripts (*.cpp *.py *.cs);;All Files (*)"));
        if (!f.isEmpty()) {
            m_ScriptPathEdit->setText(f);
            if (f.endsWith(".cpp", Qt::CaseInsensitive)) m_ScriptLangCombo->setCurrentIndex(1);
            else if (f.endsWith(".py", Qt::CaseInsensitive)) m_ScriptLangCombo->setCurrentIndex(2);
            else if (f.endsWith(".cs", Qt::CaseInsensitive)) m_ScriptLangCombo->setCurrentIndex(3);
            ApplyPartEdits();
        }
    });
    pathRow->addWidget(m_ScriptPathEdit, 1);
    pathRow->addWidget(browseScriptBtn);
    scriptVBox->addLayout(pathRow);

    auto* ctrlRow = new QHBoxLayout();
    ctrlRow->setSpacing(6);
    m_ScriptEnabledCheck = new QCheckBox(QStringLiteral("Enabled"), scriptWrap);
    m_ScriptEnabledCheck->setChecked(true);
    connect(m_ScriptEnabledCheck, &QCheckBox::toggled, this, [this]() { ApplyPartEdits(); });
    auto* reloadBtn = new QPushButton(QStringLiteral("Reload Scripts"), scriptWrap);
    reloadBtn->setFixedHeight(24);
    connect(reloadBtn, &QPushButton::clicked, this, [this]() {
        if (!m_Engine) return;
        ApplyPartEdits();
        se_script_reload_all(m_Engine);
        emit scriptsReloaded();
    });
    ctrlRow->addWidget(m_ScriptEnabledCheck);
    ctrlRow->addStretch(1);
    ctrlRow->addWidget(reloadBtn);
    scriptVBox->addLayout(ctrlRow);

    grid->addWidget(scriptWrap, row++, 1);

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

void PropertiesWidget::UpdateSwatchStyle(QPushButton* btn, const QColor& col) {
    if (!btn) return;
    btn->setStyleSheet(QStringLiteral(
        "background-color: %1; border: 1px solid #343434; border-radius: 2px;"
    ).arg(col.name(QColor::HexRgb)));
}

void PropertiesWidget::UpdateColorSwatchButton(const QColor& col) {
    UpdateSwatchStyle(m_ColorSwatchBtn, col);
}

QWidget* PropertiesWidget::BuildLightNodeEditor() {
    auto* page = new QWidget(this);
    auto* grid = new QGridLayout(page);
    grid->setContentsMargins(10, 10, 10, 10);
    grid->setHorizontalSpacing(8);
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

    grid->addWidget(addLabel(QStringLiteral("Name")), row, 0);
    m_LightNameEdit = new QLineEdit(page);
    connect(m_LightNameEdit, &QLineEdit::editingFinished, this, [this]() {
        if (m_Syncing) return;
        ApplyLightNodeEdits();
        emit nodeRenamed();
    });
    grid->addWidget(m_LightNameEdit, row++, 1);

    grid->addWidget(addLabel(QStringLiteral("Type")), row, 0);
    m_LightTypeCombo = new QComboBox(page);
    m_LightTypeCombo->addItems({QStringLiteral("Directional"), QStringLiteral("Point"), QStringLiteral("Spot")});
    connect(m_LightTypeCombo, &QComboBox::currentIndexChanged, this, [this]() { ApplyLightNodeEdits(); });
    grid->addWidget(m_LightTypeCombo, row++, 1);

    grid->addWidget(addLabel(QStringLiteral("Position")), row, 0);
    grid->addWidget(BuildVec3Row(page, m_LightPosVec, -10000.0, 10000.0, 0.25), row++, 1);

    grid->addWidget(addLabel(QStringLiteral("Direction")), row, 0);
    grid->addWidget(BuildVec3Row(page, m_LightDirVec, -1.0, 1.0, 0.05), row++, 1);

    grid->addWidget(addLabel(QStringLiteral("Color")), row, 0);
    m_LightColorBtn = new QPushButton(page);
    m_LightColorBtn->setFixedHeight(24);
    m_LightColorBtn->setCursor(Qt::PointingHandCursor);
    connect(m_LightColorBtn, &QPushButton::clicked, this, [this]() {
        QColor picked = QColorDialog::getColor(m_LightColorVal, this, QStringLiteral("Цвет источника света"));
        if (!picked.isValid()) return;
        m_LightColorVal = picked;
        UpdateSwatchStyle(m_LightColorBtn, picked);
        ApplyLightNodeEdits();
    });
    grid->addWidget(m_LightColorBtn, row++, 1);

    grid->addWidget(addLabel(QStringLiteral("Intensity")), row, 0);
    m_LightIntensitySpin = new QDoubleSpinBox(page);
    m_LightIntensitySpin->setRange(0.0, 50.0);
    m_LightIntensitySpin->setSingleStep(0.5);
    m_LightIntensitySpin->setDecimals(2);
    m_LightIntensitySpin->setFont(DeepBlackTheme::MonoFont(9));
    connect(m_LightIntensitySpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() { ApplyLightNodeEdits(); });
    grid->addWidget(m_LightIntensitySpin, row++, 1);

    grid->addWidget(addLabel(QStringLiteral("Range")), row, 0);
    m_LightRangeSpin = new QDoubleSpinBox(page);
    m_LightRangeSpin->setRange(0.5, 200.0);
    m_LightRangeSpin->setSingleStep(1.0);
    m_LightRangeSpin->setDecimals(1);
    m_LightRangeSpin->setFont(DeepBlackTheme::MonoFont(9));
    connect(m_LightRangeSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() { ApplyLightNodeEdits(); });
    grid->addWidget(m_LightRangeSpin, row++, 1);

    grid->addWidget(addLabel(QStringLiteral("Cone °")), row, 0);
    auto* coneWrap = new QWidget(page);
    auto* coneRow = new QHBoxLayout(coneWrap);
    coneRow->setContentsMargins(0, 0, 0, 0);
    coneRow->setSpacing(6);
    m_LightInnerConeSpin = new QDoubleSpinBox(coneWrap);
    m_LightInnerConeSpin->setRange(1.0, 85.0);
    m_LightInnerConeSpin->setPrefix(QStringLiteral("In "));
    m_LightInnerConeSpin->setFont(DeepBlackTheme::MonoFont(8));
    m_LightOuterConeSpin = new QDoubleSpinBox(coneWrap);
    m_LightOuterConeSpin->setRange(2.0, 89.0);
    m_LightOuterConeSpin->setPrefix(QStringLiteral("Out "));
    m_LightOuterConeSpin->setFont(DeepBlackTheme::MonoFont(8));
    connect(m_LightInnerConeSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() { ApplyLightNodeEdits(); });
    connect(m_LightOuterConeSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() { ApplyLightNodeEdits(); });
    coneRow->addWidget(m_LightInnerConeSpin, 1);
    coneRow->addWidget(m_LightOuterConeSpin, 1);
    grid->addWidget(coneWrap, row++, 1);

    grid->addWidget(addLabel(QStringLiteral("Enabled")), row, 0);
    m_LightEnabledCheck = new QCheckBox(QStringLiteral("Активен"), page);
    connect(m_LightEnabledCheck, &QCheckBox::toggled, this, [this]() { ApplyLightNodeEdits(); });
    grid->addWidget(m_LightEnabledCheck, row++, 1);

    grid->setRowStretch(row, 1);
    return page;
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

        m_MetallicSpin->setValue(ps.metallic);
        m_MetallicSlider->setValue(qRound(ps.metallic * 100.0f));

        m_AoSpin->setValue(ps.ao);
        m_AoSlider->setValue(qRound(ps.ao * 100.0f));

        m_EmissiveColorVal = QColor(
            std::clamp(qRound(ps.emissiveColor.x * 255.0f), 0, 255),
            std::clamp(qRound(ps.emissiveColor.y * 255.0f), 0, 255),
            std::clamp(qRound(ps.emissiveColor.z * 255.0f), 0, 255));
        UpdateSwatchStyle(m_EmissiveSwatchBtn, m_EmissiveColorVal);
        m_EmissiveStrengthSpin->setValue(ps.emissiveStrength);

        m_NormalMapEdit->setText(QString::fromUtf8(ps.normalMapPath));
        m_NormalStrengthSpin->setValue(ps.normalStrength);

        m_ScriptLangCombo->setCurrentIndex(std::clamp(ps.scriptLanguage, 0, 3));
        m_ScriptPathEdit->setText(QString::fromUtf8(ps.scriptPath));
        m_ScriptEnabledCheck->setChecked(ps.scriptEnabled != 0);

        m_LayerRowLabel->setVisible(is2D);
        m_LayerRowWidget->setVisible(is2D);
        m_LayerSpin->setValue(ps.layerOrder);

        m_Stack->setCurrentIndex(1);
        m_Syncing = false;
        return;
    }

    SELightState lsNode{};
    if (se_light_get_state(m_Engine, sel, &lsNode) == SE_OK) {
        m_Syncing = true;
        m_HeaderBadge->setText(QStringLiteral("Light"));
        m_HeaderBadge->show();
        m_HeaderUuid->setText(QStringLiteral("UUID %1").arg(lsNode.uuid));

        m_LightNameEdit->setText(QString::fromUtf8(lsNode.name));
        m_LightTypeCombo->setCurrentIndex(static_cast<int>(lsNode.lightType));
        m_LightPosVec.x->setValue(lsNode.position.x);
        m_LightPosVec.y->setValue(lsNode.position.y);
        m_LightPosVec.z->setValue(lsNode.position.z);
        m_LightDirVec.x->setValue(lsNode.direction.x);
        m_LightDirVec.y->setValue(lsNode.direction.y);
        m_LightDirVec.z->setValue(lsNode.direction.z);
        m_LightColorVal = QColor(
            std::clamp(qRound(lsNode.color.x * 255.0f), 0, 255),
            std::clamp(qRound(lsNode.color.y * 255.0f), 0, 255),
            std::clamp(qRound(lsNode.color.z * 255.0f), 0, 255));
        UpdateSwatchStyle(m_LightColorBtn, m_LightColorVal);
        m_LightIntensitySpin->setValue(lsNode.intensity);
        m_LightRangeSpin->setValue(lsNode.range);
        m_LightInnerConeSpin->setValue(lsNode.innerConeDeg);
        m_LightOuterConeSpin->setValue(lsNode.outerConeDeg);
        m_LightEnabledCheck->setChecked(lsNode.enabled != 0);

        m_Stack->setCurrentIndex(4);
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
    ps.metallic = static_cast<float>(m_MetallicSpin->value());
    ps.ao = static_cast<float>(m_AoSpin->value());
    ps.emissiveColor = {
        static_cast<float>(m_EmissiveColorVal.red()) / 255.0f,
        static_cast<float>(m_EmissiveColorVal.green()) / 255.0f,
        static_cast<float>(m_EmissiveColorVal.blue()) / 255.0f
    };
    ps.emissiveStrength = static_cast<float>(m_EmissiveStrengthSpin->value());
    ps.normalStrength = static_cast<float>(m_NormalStrengthSpin->value());
    const QByteArray normUtf8 = m_NormalMapEdit->text().trimmed().toUtf8();
    {
        std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(normUtf8.size()), sizeof(ps.normalMapPath) - 1);
        std::memcpy(ps.normalMapPath, normUtf8.constData(), n);
        ps.normalMapPath[n] = '\0';
    }
    ps.scriptLanguage = m_ScriptLangCombo->currentIndex();
    ps.scriptEnabled = m_ScriptEnabledCheck->isChecked() ? 1 : 0;
    const QByteArray scriptUtf8 = m_ScriptPathEdit->text().trimmed().toUtf8();
    {
        std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(scriptUtf8.size()), sizeof(ps.scriptPath) - 1);
        std::memcpy(ps.scriptPath, scriptUtf8.constData(), n);
        ps.scriptPath[n] = '\0';
    }
    ps.layerOrder = m_LayerSpin->value();

    se_part_set_state(m_Engine, &ps);
    emit propertyEdited();
}

void PropertiesWidget::ApplyLightNodeEdits() {
    if (m_Syncing || !m_Engine || m_CurrentUuid == 0) return;
    SELightState ls{};
    if (se_light_get_state(m_Engine, m_CurrentUuid, &ls) != SE_OK) return;

    const QByteArray nameUtf8 = m_LightNameEdit->text().trimmed().toUtf8();
    if (!nameUtf8.isEmpty()) {
        std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(nameUtf8.size()), sizeof(ls.name) - 1);
        std::memcpy(ls.name, nameUtf8.constData(), n);
        ls.name[n] = '\0';
    }
    ls.lightType = static_cast<SELightType>(m_LightTypeCombo->currentIndex());
    ls.position = {
        static_cast<float>(m_LightPosVec.x->value()),
        static_cast<float>(m_LightPosVec.y->value()),
        static_cast<float>(m_LightPosVec.z->value())
    };
    ls.direction = {
        static_cast<float>(m_LightDirVec.x->value()),
        static_cast<float>(m_LightDirVec.y->value()),
        static_cast<float>(m_LightDirVec.z->value())
    };
    ls.color = {
        static_cast<float>(m_LightColorVal.red()) / 255.0f,
        static_cast<float>(m_LightColorVal.green()) / 255.0f,
        static_cast<float>(m_LightColorVal.blue()) / 255.0f
    };
    ls.intensity = static_cast<float>(m_LightIntensitySpin->value());
    ls.range = static_cast<float>(m_LightRangeSpin->value());
    ls.innerConeDeg = static_cast<float>(m_LightInnerConeSpin->value());
    ls.outerConeDeg = static_cast<float>(m_LightOuterConeSpin->value());
    ls.enabled = m_LightEnabledCheck->isChecked() ? 1 : 0;

    se_light_set_state(m_Engine, &ls);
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
