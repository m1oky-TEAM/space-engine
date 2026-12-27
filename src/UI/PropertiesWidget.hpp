// File: src/UI/PropertiesWidget.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;

namespace SpaceEngine::UI {

struct Vec3ControlWidgets {
    QDoubleSpinBox* x = nullptr;
    QDoubleSpinBox* y = nullptr;
    QDoubleSpinBox* z = nullptr;
};

class PropertiesWidget : public QWidget {
    Q_OBJECT
public:
    explicit PropertiesWidget(SEEngineHandle* engine, QWidget* parent = nullptr);

    void RefreshFromSelection();

signals:
    void propertyEdited();
    void nodeRenamed();
    void scriptsReloaded();

private:
    QWidget* BuildPartEditor();
    QWidget* BuildLightingEditor();
    QWidget* BuildLightNodeEditor();
    QWidget* BuildVec3Row(QWidget* parent, Vec3ControlWidgets& outWidgets, double minVal, double maxVal, double step);
    void ApplyPartEdits();
    void ApplyLightingEdits();
    void ApplyLightNodeEdits();
    void UpdateColorSwatchButton(const QColor& col);
    void UpdateSwatchStyle(QPushButton* btn, const QColor& col);

    SEEngineHandle* m_Engine = nullptr;
    bool m_Syncing = false;
    uint64_t m_CurrentUuid = 0;

    QLabel* m_HeaderBadge = nullptr;
    QLabel* m_HeaderUuid = nullptr;
    QStackedWidget* m_Stack = nullptr;
    QLabel* m_EmptyLabel = nullptr;

    // Part controls
    QLineEdit* m_NameEdit = nullptr;
    QComboBox* m_ShapeCombo = nullptr;
    Vec3ControlWidgets m_PosVec;
    Vec3ControlWidgets m_RotVec;
    Vec3ControlWidgets m_SizeVec;
    QPushButton* m_ColorSwatchBtn = nullptr;
    QLineEdit* m_ColorHexEdit = nullptr;
    QSpinBox* m_ColorR = nullptr;
    QSpinBox* m_ColorG = nullptr;
    QSpinBox* m_ColorB = nullptr;
    QCheckBox* m_AnchoredCheck = nullptr;
    QSlider* m_RoughnessSlider = nullptr;
    QDoubleSpinBox* m_RoughnessSpin = nullptr;
    QSlider* m_MetallicSlider = nullptr;
    QDoubleSpinBox* m_MetallicSpin = nullptr;
    QSlider* m_AoSlider = nullptr;
    QDoubleSpinBox* m_AoSpin = nullptr;
    QPushButton* m_EmissiveSwatchBtn = nullptr;
    QColor m_EmissiveColorVal{0, 0, 0};
    QDoubleSpinBox* m_EmissiveStrengthSpin = nullptr;
    QLineEdit* m_NormalMapEdit = nullptr;
    QDoubleSpinBox* m_NormalStrengthSpin = nullptr;
    QComboBox* m_ScriptLangCombo = nullptr;
    QLineEdit* m_ScriptPathEdit = nullptr;
    QCheckBox* m_ScriptEnabledCheck = nullptr;
    QWidget* m_LayerRowWidget = nullptr;
    QLabel* m_LayerRowLabel = nullptr;
    QSpinBox* m_LayerSpin = nullptr;

    // Dynamic Light node controls
    QLineEdit* m_LightNameEdit = nullptr;
    QComboBox* m_LightTypeCombo = nullptr;
    Vec3ControlWidgets m_LightPosVec;
    Vec3ControlWidgets m_LightDirVec;
    QPushButton* m_LightColorBtn = nullptr;
    QColor m_LightColorVal{255, 240, 214};
    QDoubleSpinBox* m_LightIntensitySpin = nullptr;
    QDoubleSpinBox* m_LightRangeSpin = nullptr;
    QDoubleSpinBox* m_LightInnerConeSpin = nullptr;
    QDoubleSpinBox* m_LightOuterConeSpin = nullptr;
    QCheckBox* m_LightEnabledCheck = nullptr;

    // Lighting controls
    QSlider* m_ClockSlider = nullptr;
    QDoubleSpinBox* m_ClockSpin = nullptr;
    QSlider* m_BrightnessSlider = nullptr;
    QDoubleSpinBox* m_BrightnessSpin = nullptr;
    QCheckBox* m_SdfGiCheck = nullptr;

    // Info page for generic service nodes
    QLabel* m_ServiceInfoLabel = nullptr;
};

} // namespace SpaceEngine::UI
