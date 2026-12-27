// File: src/UI/TemplateCardWidget.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

namespace SpaceEngine::UI {

// Stationary outer hitbox + smooth dt-clamped 2.5D visual surface that settles cleanly at rest
class TemplateCardWidget : public QWidget {
    Q_OBJECT
public:
    explicit TemplateCardWidget(SEProjectTemplate tpl, QWidget* parent = nullptr);

    SEProjectTemplate templateType() const { return m_Template; }
    void setSelected(bool selected);
    bool isSelected() const { return m_Selected; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void clicked(SEProjectTemplate tpl);
    void doubleClicked(SEProjectTemplate tpl);

protected:
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void StartAnimation();
    void StepAnimation();

    SEProjectTemplate m_Template;
    bool m_Selected = false;
    bool m_Hovered = false;

    // Animated visual state (separated from stationary widget geometry/hitbox)
    double m_HoverProgress = 0.0;
    double m_TargetHover = 0.0;
    double m_TiltX = 0.0;
    double m_TiltY = 0.0;
    double m_TargetTiltX = 0.0;
    double m_TargetTiltY = 0.0;

    QTimer m_AnimTimer;
    QElapsedTimer m_Clock;
};

} // namespace SpaceEngine::UI
