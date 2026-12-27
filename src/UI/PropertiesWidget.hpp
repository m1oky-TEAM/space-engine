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

private:
    QWidget* BuildPartEditor();
    QWidget* BuildLightingEditor();
    QWidget* BuildVec3Row(QWidget* parent, Vec3ControlWidgets& outWidgets, double minVal, double maxVal, double step);
    void ApplyPartEdits();
    void ApplyLightingEdits();
    void UpdateColorSwatchButton(const QColor& col);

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
    QWidget* m_LayerRowWidget = nullptr;
    QLabel* m_LayerRowLabel = nullptr;
    QSpinBox* m_LayerSpin = nullptr;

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
