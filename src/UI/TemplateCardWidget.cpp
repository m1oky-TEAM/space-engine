// File: src/UI/TemplateCardWidget.cpp
#include "TemplateCardWidget.hpp"
#include "DeepBlackTheme.hpp"
#include "StudioIcons.hpp"

#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTransform>
#include <algorithm>
#include <cmath>

namespace SpaceEngine::UI {

TemplateCardWidget::TemplateCardWidget(SEProjectTemplate tpl, QWidget* parent)
    : QWidget(parent), m_Template(tpl) {
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_AnimTimer.setInterval(16);
    connect(&m_AnimTimer, &QTimer::timeout, this, &TemplateCardWidget::StepAnimation);
}

QSize TemplateCardWidget::sizeHint() const {
    return QSize(260, 212);
}

QSize TemplateCardWidget::minimumSizeHint() const {
    return QSize(210, 198);
}

void TemplateCardWidget::setSelected(bool selected) {
    if (m_Selected == selected) return;
    m_Selected = selected;
    update();
}

void TemplateCardWidget::StartAnimation() {
    if (!m_AnimTimer.isActive()) {
        m_Clock.start();
        m_AnimTimer.start();
    }
}

void TemplateCardWidget::StepAnimation() {
    // Strict dt clamping prevents jumps on frame stalls and guarantees stable exponential decay
    const double rawDt = static_cast<double>(m_Clock.restart()) * 0.001;
    const double dt = std::clamp(rawDt, 0.001, 0.05);
    const double alpha = 1.0 - std::exp(-14.0 * dt);

    m_HoverProgress += (m_TargetHover - m_HoverProgress) * alpha;
    m_TiltX         += (m_TargetTiltX - m_TiltX) * alpha;
    m_TiltY         += (m_TargetTiltY - m_TiltY) * alpha;

    const bool settled =
        std::fabs(m_TargetHover - m_HoverProgress) < 1e-3 &&
        std::fabs(m_TargetTiltX - m_TiltX) < 1e-3 &&
        std::fabs(m_TargetTiltY - m_TiltY) < 1e-3;

    if (settled) {
        m_HoverProgress = m_TargetHover;
        m_TiltX = m_TargetTiltX;
        m_TiltY = m_TargetTiltY;
        m_AnimTimer.stop();
    }
    update();
}

void TemplateCardWidget::enterEvent(QEnterEvent* event) {
    m_Hovered = true;
    m_TargetHover = 1.0;
    StartAnimation();
    QWidget::enterEvent(event);
}

void TemplateCardWidget::leaveEvent(QEvent* event) {
    m_Hovered = false;
    m_TargetHover = 0.0;
    m_TargetTiltX = 0.0;
    m_TargetTiltY = 0.0;
    StartAnimation();
    QWidget::leaveEvent(event);
}

void TemplateCardWidget::mouseMoveEvent(QMouseEvent* event) {
    if (m_Hovered && width() > 0 && height() > 0) {
        const double nx = std::clamp((event->position().x() / width()) * 2.0 - 1.0, -1.0, 1.0);
        const double ny = std::clamp((event->position().y() / height()) * 2.0 - 1.0, -1.0, 1.0);
        m_TargetTiltX = nx;
        m_TargetTiltY = ny;
        StartAnimation();
    }
    QWidget::mouseMoveEvent(event);
}

void TemplateCardWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        emit clicked(m_Template);
    }
    QWidget::mousePressEvent(event);
}

void TemplateCardWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        emit doubleClicked(m_Template);
    }
    QWidget::mouseDoubleClickEvent(event);
}

void TemplateCardWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    // Outer 4px margin keeps transformed visual card strictly inside stationary hitbox
    const QRectF baseRect = QRectF(rect()).adjusted(4.0, 4.0, -4.0, -4.0);
    const QPointF center = baseRect.center();

    // Subtle restrained 2.5D response (fully 0 at rest -> zero subpixel shimmer)
    const double liftY = -2.0 * m_HoverProgress;
    const double shiftX = m_TiltX * 1.6 * m_HoverProgress;
    const double shiftY = m_TiltY * 1.2 * m_HoverProgress;

    if (m_HoverProgress > 0.0005) {
        QTransform xform;
        xform.translate(center.x() + shiftX, center.y() + liftY + shiftY);
        const double scale = 1.0 + 0.009 * m_HoverProgress;
        xform.scale(scale, scale);
        xform.rotate(m_TiltY * -1.4 * m_HoverProgress, Qt::XAxis);
        xform.rotate(m_TiltX *  1.8 * m_HoverProgress, Qt::YAxis);
        xform.translate(-center.x(), -center.y());
        p.setTransform(xform);
    }

    const QColor bgColor = m_Selected
        ? QColor("#121212")
        : (m_HoverProgress > 0.05 ? QColor("#101010") : QColor("#0B0B0B"));
    const QColor borderColor = m_Selected
        ? QColor("#E6E6E6")
        : (m_HoverProgress > 0.05 ? QColor("#343434") : QColor("#1E1E1E"));

    p.setPen(QPen(borderColor, 1.0));
    p.setBrush(bgColor);
    p.drawRoundedRect(baseRect, 2.0, 2.0);

    // Minimalist SVG template sketch preview
    const QRectF previewRect(baseRect.left() + 8.0, baseRect.top() + 8.0,
                             baseRect.width() - 16.0, 108.0);
    const QPixmap sketch = StudioIcons::RenderTemplateSketch(
        m_Template, previewRect.size().toSize(), devicePixelRatioF());
    p.drawPixmap(previewRect.toRect(), sketch);
    p.setPen(QPen(QColor("#1E1E1E"), 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(previewRect);

    // Subtle specular hairline on top edge when hovered
    if (m_HoverProgress > 0.02) {
        QColor topEdge(230, 230, 230, static_cast<int>(55 * m_HoverProgress));
        p.setPen(QPen(topEdge, 1.0));
        p.drawLine(QPointF(baseRect.left() + 1.0, baseRect.top() + 1.0),
                   QPointF(baseRect.right() - 1.0, baseRect.top() + 1.0));
    }

    // Badge
    const QString badge = StudioIcons::TemplateShortBadge(m_Template);
    p.setFont(DeepBlackTheme::MonoFont(8, QFont::Medium));
    const QFontMetrics fmBadge(p.font());
    const int bw = fmBadge.horizontalAdvance(badge) + 12;
    const QRectF badgeRect(previewRect.right() - bw - 6.0, previewRect.top() + 6.0, bw, 18.0);
    p.setPen(QPen(QColor("#2A2A2A"), 1.0));
    p.setBrush(QColor("#0B0B0B"));
    p.drawRoundedRect(badgeRect, 2.0, 2.0);
    p.setPen(QColor("#D0D0D0"));
    p.drawText(badgeRect, Qt::AlignCenter, badge);

    // Title
    const QRectF titleRect(baseRect.left() + 10.0, previewRect.bottom() + 8.0,
                           baseRect.width() - 20.0, 20.0);
    p.setFont(DeepBlackTheme::UiFont(10, QFont::DemiBold));
    p.setPen(QColor("#F0F0F0"));
    p.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, StudioIcons::TemplateDisplayName(m_Template));

    // Description
    const QRectF descRect(baseRect.left() + 10.0, titleRect.bottom() + 2.0,
                          baseRect.width() - 20.0, baseRect.bottom() - titleRect.bottom() - 8.0);
    p.setFont(DeepBlackTheme::UiFont(8, QFont::Normal));
    p.setPen(QColor("#888888"));
    p.drawText(descRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
               StudioIcons::TemplateDescription(m_Template));
}

} // namespace SpaceEngine::UI
