// File: src/UI/ViewportWidget.cpp
#include "ViewportWidget.hpp"
#include "DeepBlackTheme.hpp"

#include <QDir>
#include <QEnterEvent>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QResizeEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <vector>

namespace SpaceEngine::UI {

class ViewportOverlayWidget : public QWidget {
public:
    explicit ViewportOverlayWidget(ViewportWidget* owner)
        : QWidget(owner), m_Owner(owner) {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (!m_Owner) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        m_Owner->PaintOverlays(painter);
    }

private:
    ViewportWidget* m_Owner = nullptr;
};

namespace {

void* QtGLProcLoader(const char* procName, void* userData) {
    auto* ctx = static_cast<QOpenGLContext*>(userData);
    if (!ctx) ctx = QOpenGLContext::currentContext();
    if (!ctx) return nullptr;
    return reinterpret_cast<void*>(ctx->getProcAddress(procName));
}

QRectF FitAspectRect(const QRectF& outer, double targetAspect, double marginPx) {
    QRectF avail = outer.adjusted(marginPx, marginPx, -marginPx, -marginPx);
    if (avail.width() <= 10.0 || avail.height() <= 10.0 || targetAspect <= 0.01) {
        return avail;
    }
    const double availAspect = avail.width() / avail.height();
    double w = avail.width();
    double h = avail.height();
    if (availAspect > targetAspect) {
        w = h * targetAspect;
    } else {
        h = w / targetAspect;
    }
    return QRectF(avail.center().x() - w * 0.5, avail.center().y() - h * 0.5, w, h);
}

} // namespace

ViewportWidget::ViewportWidget(SEEngineHandle* engine, QWidget* parent)
    : QOpenGLWidget(parent), m_Engine(engine) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setUpdateBehavior(QOpenGLWidget::NoPartialUpdate);
    setMinimumSize(320, 220);

    m_Overlay = new ViewportOverlayWidget(this);
    m_Overlay->setGeometry(rect());
    m_Overlay->raise();

    m_FrameTimer.setInterval(16);
    connect(&m_FrameTimer, &QTimer::timeout, this, [this]() {
        if (m_Active && isVisible()) {
            update();
        }
    });
}

ViewportWidget::~ViewportWidget() {
    CleanupGL();
}

void ViewportWidget::CleanupGL() {
    if (!m_GpuReady || !m_Engine) return;
    if (context() && context()->isValid()) {
        makeCurrent();
        se_gpu_shutdown(m_Engine);
        doneCurrent();
    }
    m_GpuReady = false;
}

void ViewportWidget::SetActive(bool active) {
    m_Active = active;
    if (active) {
        m_FrameClock.restart();
        m_StatsClock.restart();
        m_FrameTimer.start();
        TriggerRepaint();
    } else {
        m_FrameTimer.stop();
        m_PressedKeys.clear();
        m_RmbDown = false;
        m_MmbDown = false;
        m_LmbDown = false;
    }
}

void ViewportWidget::ApplyTargetFps(int targetFps) {
    if (targetFps == 30) {
        m_FrameTimer.setInterval(33);
    } else if (targetFps == 60) {
        m_FrameTimer.setInterval(16);
    } else {
        m_FrameTimer.setInterval(4);
    }
}

void ViewportWidget::SetShowHotkeysOverlay(bool show) {
    m_ShowHotkeysOverlay = show;
    TriggerRepaint();
}

void ViewportWidget::TriggerRepaint() {
    update();
    if (m_Overlay) m_Overlay->update();
}

void ViewportWidget::resizeEvent(QResizeEvent* event) {
    QOpenGLWidget::resizeEvent(event);
    if (m_Overlay) {
        m_Overlay->setGeometry(rect());
        m_Overlay->raise();
    }
}

void ViewportWidget::initializeGL() {
    if (!m_Engine) return;
    QOpenGLContext* ctx = context();
    if (!ctx) return;

    connect(ctx, &QOpenGLContext::aboutToBeDestroyed, this, &ViewportWidget::CleanupGL, Qt::DirectConnection);

    if (se_gpu_initialize(m_Engine, &QtGLProcLoader, ctx) == SE_OK) {
        m_GpuReady = true;
        const qreal dpr = devicePixelRatioF();
        se_viewport_resize(m_Engine,
                           static_cast<uint32_t>(std::max(64, qRound(width() * dpr))),
                           static_cast<uint32_t>(std::max(64, qRound(height() * dpr))));
    }
    m_FrameClock.start();
    m_StatsClock.start();
}

void ViewportWidget::resizeGL(int w, int h) {
    if (!m_Engine || !m_GpuReady) return;
    const qreal dpr = devicePixelRatioF();
    const uint32_t pw = static_cast<uint32_t>(std::max(64, qRound(w * dpr)));
    const uint32_t ph = static_cast<uint32_t>(std::max(64, qRound(h * dpr)));
    se_viewport_resize(m_Engine, pw, ph);
}

void ViewportWidget::paintGL() {
    if (!m_Engine || !m_GpuReady) return;

    const float rawDt = m_FrameClock.isValid() ? (static_cast<float>(m_FrameClock.restart()) * 0.001f) : (1.0f / 60.0f);
    const float dt = std::clamp(rawDt, 0.0005f, 0.1f);
    if (dt > 0.0005f) {
        const double instFps = 1.0 / static_cast<double>(dt);
        m_SmoothedFps = m_SmoothedFps * 0.88 + std::clamp(instFps, 1.0, 999.0) * 0.12;
    }

    SECameraInput camIn{};
    camIn.dt = dt;
    camIn.mouseDeltaX = m_PendingMouseDX;
    camIn.mouseDeltaY = m_PendingMouseDY;
    camIn.wheelDelta  = m_PendingWheel;
    camIn.rmbDown     = m_RmbDown ? 1 : 0;
    camIn.mmbDown     = m_MmbDown ? 1 : 0;
    camIn.keyW        = m_PressedKeys.contains(Qt::Key_W) ? 1 : 0;
    camIn.keyA        = m_PressedKeys.contains(Qt::Key_A) ? 1 : 0;
    camIn.keyS        = m_PressedKeys.contains(Qt::Key_S) ? 1 : 0;
    camIn.keyD        = m_PressedKeys.contains(Qt::Key_D) ? 1 : 0;
    camIn.keyQ        = m_PressedKeys.contains(Qt::Key_Q) ? 1 : 0;
    camIn.keyE        = (m_PressedKeys.contains(Qt::Key_E) || m_PressedKeys.contains(Qt::Key_Space)) ? 1 : 0;
    camIn.keyShift    = m_PressedKeys.contains(Qt::Key_Shift) ? 1 : 0;
    camIn.viewportHovered = m_Hovered ? 1 : 0;
    camIn.viewportFocused = hasFocus() ? 1 : 0;

    m_PendingMouseDX = 0.0f;
    m_PendingMouseDY = 0.0f;
    m_PendingWheel   = 0.0f;

    se_camera_update(m_Engine, &camIn);

    const qreal dpr = devicePixelRatioF();
    const uint32_t pw = static_cast<uint32_t>(std::max(64, qRound(width() * dpr)));
    const uint32_t ph = static_cast<uint32_t>(std::max(64, qRound(height() * dpr)));

    se_viewport_render(m_Engine, defaultFramebufferObject(), pw, ph, dt);

    if (m_Overlay) {
        m_Overlay->update();
    }

    if (m_StatsClock.elapsed() >= 180) {
        m_StatsClock.restart();
        SERenderStats stats{};
        if (se_get_render_stats(m_Engine, &stats) == SE_OK) {
            emit statsUpdated(m_SmoothedFps, stats);
        }
    }
}

void ViewportWidget::PaintOverlays(QPainter& p) {
    if (!m_Engine || !se_project_is_open(m_Engine)) return;

    SEProjectInfo info{};
    if (se_project_get_info(m_Engine, &info) != SE_OK) return;

    PaintGizmoOverlay(p);
    if (info.showSafeZones) {
        PaintSafeZoneOverlay(p, info);
    }
    if (m_ShowHotkeysOverlay) {
        PaintHotkeysPill(p, info);
    }
}

void ViewportWidget::PaintGizmoOverlay(QPainter& p) {
    SEGizmoRenderState gs{};
    if (se_gizmo_get_render_state(m_Engine, static_cast<float>(width()), static_cast<float>(height()), &gs) != SE_OK) {
        return;
    }
    if (!gs.visible) return;

    const QPointF origin(gs.originScreen.x, gs.originScreen.y);
    const QColor axisColors[3] = {
        QColor("#C94A4A"), // X
        QColor("#4FA368"), // Y
        QColor("#4A82C9")  // Z
    };
    const char* axisLabels[3] = {"X", "Y", "Z"};
    const QColor activeCol("#F0F0F0");

    p.setFont(DeepBlackTheme::MonoFont(8, QFont::DemiBold));

    for (int a = 0; a < 3; ++a) {
        if (!gs.axisVisible[a]) continue;
        const QPointF endPt(gs.axisEndScreen[a].x, gs.axisEndScreen[a].y);
        const bool highlighted = (gs.activeAxis == a) || (gs.activeAxis == -1 && gs.hoveredAxis == a);
        const QColor col = highlighted ? activeCol : axisColors[a];

        // Subtle dark casing for contrast against both light sky and dark studio backdrops
        p.setPen(QPen(QColor(5, 5, 5, 190), highlighted ? 5.2 : 4.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(origin, endPt);

        p.setPen(QPen(col, highlighted ? 3.2 : 2.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(origin, endPt);

        QPointF dir = endPt - origin;
        double len = std::hypot(dir.x(), dir.y());
        QPointF unitDir = (len > 2.0) ? (dir / len) : QPointF(1.0, 0.0);

        if (gs.op == SE_GIZMO_TRANSLATE && len > 2.0) {
            QPointF perp(-unitDir.y(), unitDir.x());
            QPolygonF arrow;
            arrow << endPt
                  << (endPt - unitDir * 12.0 + perp * 5.0)
                  << (endPt - unitDir * 12.0 - perp * 5.0);
            p.setPen(QPen(QColor(5, 5, 5, 180), 1.0));
            p.setBrush(col);
            p.drawPolygon(arrow);
        } else if (gs.op == SE_GIZMO_SCALE) {
            p.setPen(QPen(QColor(5, 5, 5, 180), 1.0));
            p.setBrush(col);
            p.drawRect(QRectF(endPt.x() - 4.5, endPt.y() - 4.5, 9.0, 9.0));
        } else if (gs.op == SE_GIZMO_ROTATE) {
            p.setPen(QPen(QColor(5, 5, 5, 180), 4.0));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(endPt, 6.5, 6.5);
            p.setPen(QPen(col, 2.2));
            p.drawEllipse(endPt, 6.5, 6.5);
        }

        // Tiny crisp axis tag beyond tip
        if (len > 14.0) {
            const QPointF tagCenter = endPt + unitDir * 13.0;
            const QRectF tagRect(tagCenter.x() - 8.0, tagCenter.y() - 8.0, 16.0, 16.0);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(8, 8, 8, 200));
            p.drawRoundedRect(tagRect, 2.0, 2.0);
            p.setPen(col);
            p.drawText(tagRect, Qt::AlignCenter, QString::fromLatin1(axisLabels[a]));
        }
    }

    p.setPen(QPen(QColor("#050505"), 1.6));
    p.setBrush(QColor("#E6E6E6"));
    p.drawEllipse(origin, 4.5, 4.5);
}

void ViewportWidget::PaintSafeZoneOverlay(QPainter& p, const SEProjectInfo& info) {
    const QRectF fullRect(0.0, 0.0, static_cast<double>(width()), static_cast<double>(height()));

    if (info.templateType == SE_TEMPLATE_3D_MOBILE) {
        const double aspect = info.mobilePortrait ? (9.0 / 19.5) : (19.5 / 9.0);
        const QRectF frame = FitAspectRect(fullRect, aspect, 18.0);

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(5, 5, 5, 185));
        p.drawRect(QRectF(0, 0, fullRect.width(), frame.top()));
        p.drawRect(QRectF(0, frame.bottom(), fullRect.width(), fullRect.height() - frame.bottom()));
        p.drawRect(QRectF(0, frame.top(), frame.left(), frame.height()));
        p.drawRect(QRectF(frame.right(), frame.top(), fullRect.width() - frame.right(), frame.height()));

        p.setPen(QPen(QColor("#484848"), 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(frame, 8.0, 8.0);

        const double topSafe    = info.mobilePortrait ? frame.height() * 0.065 : frame.height() * 0.05;
        const double bottomSafe = info.mobilePortrait ? frame.height() * 0.045 : frame.height() * 0.065;
        const double sideSafe   = info.mobilePortrait ? frame.width()  * 0.04  : frame.width()  * 0.065;
        const QRectF safeRect   = frame.adjusted(sideSafe, topSafe, -sideSafe, -bottomSafe);

        p.setPen(QPen(QColor(235, 235, 235, 145), 1.0, Qt::DashLine));
        p.drawRect(safeRect);

        p.setPen(QPen(QColor("#3A3A3A"), 1.0));
        p.setBrush(QColor("#050505"));
        if (info.mobilePortrait) {
            const double nw = frame.width() * 0.28;
            const double nh = std::max(10.0, frame.height() * 0.028);
            p.drawRoundedRect(QRectF(frame.center().x() - nw * 0.5, frame.top() + 8.0, nw, nh), nh * 0.5, nh * 0.5);
            const double hw = frame.width() * 0.34;
            p.setPen(QPen(QColor(230, 230, 230, 175), 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(frame.center().x() - hw * 0.5, frame.bottom() - 8.0),
                       QPointF(frame.center().x() + hw * 0.5, frame.bottom() - 8.0));
        } else {
            const double nw = std::max(10.0, frame.width() * 0.025);
            const double nh = frame.height() * 0.28;
            p.drawRoundedRect(QRectF(frame.left() + 8.0, frame.center().y() - nh * 0.5, nw, nh), nw * 0.5, nw * 0.5);
            const double hw = frame.width() * 0.24;
            p.setPen(QPen(QColor(230, 230, 230, 175), 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(frame.center().x() - hw * 0.5, frame.bottom() - 7.0),
                       QPointF(frame.center().x() + hw * 0.5, frame.bottom() - 7.0));
        }

        p.setFont(DeepBlackTheme::MonoFont(8));
        const QString lbl = QStringLiteral("%1 · SAFE ZONES")
            .arg(info.mobilePortrait ? QStringLiteral("PORTRAIT 9:19.5") : QStringLiteral("LANDSCAPE 19.5:9"));
        const QRectF tagRect(12.0, 12.0, 184.0, 22.0);
        p.setPen(QPen(QColor("#2A2A2A"), 1.0));
        p.setBrush(QColor(8, 8, 8, 230));
        p.drawRoundedRect(tagRect, 2.0, 2.0);
        p.setPen(QColor("#E6E6E6"));
        p.drawText(tagRect, Qt::AlignCenter, lbl);
    } else if (info.templateType == SE_TEMPLATE_VIDEO_SIM) {
        const double aspect = static_cast<double>(std::max(info.targetWidth, 1)) /
                              static_cast<double>(std::max(info.targetHeight, 1));
        const QRectF frame = FitAspectRect(fullRect, aspect, 18.0);

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(5, 5, 5, 198));
        p.drawRect(QRectF(0, 0, fullRect.width(), frame.top()));
        p.drawRect(QRectF(0, frame.bottom(), fullRect.width(), fullRect.height() - frame.bottom()));
        p.drawRect(QRectF(0, frame.top(), frame.left(), frame.height()));
        p.drawRect(QRectF(frame.right(), frame.top(), fullRect.width() - frame.right(), frame.height()));

        p.setPen(QPen(QColor("#525252"), 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(frame);

        const QRectF actionSafe = frame.adjusted(frame.width() * 0.035, frame.height() * 0.035,
                                                 -frame.width() * 0.035, -frame.height() * 0.035);
        const QRectF titleSafe = frame.adjusted(frame.width() * 0.05, frame.height() * 0.05,
                                                -frame.width() * 0.05, -frame.height() * 0.05);
        p.setPen(QPen(QColor(230, 230, 230, 72), 1.0, Qt::DashLine));
        p.drawRect(actionSafe);
        p.setPen(QPen(QColor(230, 230, 230, 118), 1.0, Qt::DotLine));
        p.drawRect(titleSafe);

        const double subH = frame.height() * (aspect < 0.8 ? 0.14 : 0.11);
        const QRectF subRect(titleSafe.left() + titleSafe.width() * 0.06,
                             titleSafe.bottom() - subH - 6.0,
                             titleSafe.width() * 0.88,
                             subH);
        p.setPen(QPen(QColor(230, 230, 230, 130), 1.0, Qt::DashLine));
        p.setBrush(QColor(5, 5, 5, 92));
        p.drawRect(subRect);

        p.setFont(DeepBlackTheme::MonoFont(8));
        p.setPen(QColor(225, 225, 225, 185));
        p.drawText(subRect, Qt::AlignCenter, QStringLiteral("SUBTITLE / HUD SAFE ZONE"));

        const QString fmt = QStringLiteral("%1x%2 · %3 · %4")
            .arg(info.targetWidth)
            .arg(info.targetHeight)
            .arg(QString::fromUtf8(info.aspectLabel))
            .arg(info.targetFps == 0 ? QStringLiteral("MAX FPS") : (QString::number(info.targetFps) + QStringLiteral(" FPS")));
        const QRectF badgeRect(frame.left() + 8.0, frame.top() + 8.0, 214.0, 22.0);
        p.setPen(QPen(QColor("#2E2E2E"), 1.0));
        p.setBrush(QColor(8, 8, 8, 232));
        p.drawRoundedRect(badgeRect, 2.0, 2.0);
        p.setPen(QColor("#E6E6E6"));
        p.drawText(badgeRect, Qt::AlignCenter, fmt);
    }
}

void ViewportWidget::PaintHotkeysPill(QPainter& p, const SEProjectInfo& info) {
    QString lines;
    if (info.templateType == SE_TEMPLATE_2D_GAME) {
        lines = QStringLiteral("RMB/MMB: Pan  |  Wheel: Zoom  |  WASD: Move  |  1 Select  W Move  E Scale  R Rotate (Z)");
    } else if (info.templateType == SE_TEMPLATE_SHOWCASE || info.templateType == SE_TEMPLATE_VIDEO_SIM) {
        lines = QStringLiteral("RMB: Orbit  |  MMB: Pan  |  Wheel: Zoom  |  1 Select  W Move  E Scale  R Rotate");
    } else {
        lines = QStringLiteral("RMB+WASD/QE: Fly  |  Wheel: Dolly  |  1 Select  W Move  E Scale  R Rotate");
    }

    p.setFont(DeepBlackTheme::MonoFont(8));
    const QFontMetrics fm(p.font());
    const int textW = fm.horizontalAdvance(lines);
    const QRectF pill(12.0, static_cast<double>(height()) - 34.0,
                      std::min<double>(textW + 20.0, width() - 24.0), 24.0);
    p.setPen(QPen(QColor("#282828"), 1.0));
    p.setBrush(QColor(8, 8, 8, 232));
    p.drawRoundedRect(pill, 2.0, 2.0);
    p.setPen(QColor("#DCDCDC"));
    p.drawText(pill.adjusted(10, 0, -10, 0), Qt::AlignVCenter | Qt::AlignLeft, lines);
}

bool ViewportWidget::SaveViewportPreviewPng(const QString& outputPngPath) {
    if (!m_Engine || !m_GpuReady || outputPngPath.isEmpty()) return false;
    makeCurrent();
    uint32_t w = 0, h = 0;
    if (se_viewport_capture_rgba(m_Engine, nullptr, 0, &w, &h) != SE_OK || w == 0 || h == 0) {
        doneCurrent();
        return false;
    }
    std::vector<uint8_t> rgba(static_cast<std::size_t>(w) * h * 4u);
    SEStatus st = se_viewport_capture_rgba(m_Engine, rgba.data(), rgba.size(), &w, &h);
    doneCurrent();
    if (st != SE_OK) return false;

    QImage img(rgba.data(), static_cast<int>(w), static_cast<int>(h), static_cast<int>(w * 4u), QImage::Format_RGBA8888);
    QImage preview = img.scaled(480, 270, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    if (preview.width() > 480 || preview.height() > 270) {
        preview = preview.copy((preview.width() - 480) / 2, (preview.height() - 270) / 2, 480, 270);
    }
    QDir().mkpath(QFileInfo(outputPngPath).absolutePath());
    return preview.save(outputPngPath, "PNG");
}

void ViewportWidget::mousePressEvent(QMouseEvent* event) {
    setFocus();
    m_LastMousePos = event->position();
    if (event->button() == Qt::RightButton) {
        m_RmbDown = true;
    } else if (event->button() == Qt::MiddleButton) {
        m_MmbDown = true;
    } else if (event->button() == Qt::LeftButton && m_Engine) {
        m_LmbDown = true;
        const float lx = static_cast<float>(event->position().x());
        const float ly = static_cast<float>(event->position().y());
        const float vw = static_cast<float>(width());
        const float vh = static_cast<float>(height());
        if (se_gizmo_on_pointer_press(m_Engine, lx, ly, vw, vh)) {
            m_GizmoCapturedPress = true;
        } else {
            m_GizmoCapturedPress = false;
            const uint64_t picked = se_viewport_pick(m_Engine, lx, ly, vw, vh);
            if (picked != 0) {
                emit selectionChanged(picked);
            }
        }
        TriggerRepaint();
    }
    QOpenGLWidget::mousePressEvent(event);
}

void ViewportWidget::mouseMoveEvent(QMouseEvent* event) {
    const QPointF pos = event->position();
    const QPointF delta = pos - m_LastMousePos;
    m_LastMousePos = pos;

    if (m_RmbDown || m_MmbDown) {
        m_PendingMouseDX += static_cast<float>(delta.x());
        m_PendingMouseDY += static_cast<float>(delta.y());
    }

    if (m_Engine) {
        const bool gizmoHit = se_gizmo_on_pointer_move(
            m_Engine,
            static_cast<float>(pos.x()),
            static_cast<float>(pos.y()),
            static_cast<float>(width()),
            static_cast<float>(height()),
            (m_LmbDown && m_GizmoCapturedPress) ? 1 : 0) != 0;
        if (m_LmbDown && m_GizmoCapturedPress) {
            emit sceneMutated();
        }
        setCursor((gizmoHit && !m_RmbDown) ? Qt::SizeAllCursor : Qt::ArrowCursor);
    }
    TriggerRepaint();
    QOpenGLWidget::mouseMoveEvent(event);
}

void ViewportWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::RightButton)  m_RmbDown = false;
    if (event->button() == Qt::MiddleButton) m_MmbDown = false;
    if (event->button() == Qt::LeftButton) {
        m_LmbDown = false;
        m_GizmoCapturedPress = false;
        if (m_Engine) se_gizmo_on_pointer_release(m_Engine);
    }
    TriggerRepaint();
    QOpenGLWidget::mouseReleaseEvent(event);
}

void ViewportWidget::wheelEvent(QWheelEvent* event) {
    m_PendingWheel += static_cast<float>(event->angleDelta().y()) / 120.0f;
    TriggerRepaint();
    event->accept();
}

void ViewportWidget::keyPressEvent(QKeyEvent* event) {
    m_PressedKeys.insert(event->key());

    if (!m_RmbDown && m_Engine && !event->isAutoRepeat()) {
        if (event->key() == Qt::Key_1) {
            se_gizmo_set_op(m_Engine, SE_GIZMO_SELECT);
            emit gizmoOpChanged(SE_GIZMO_SELECT);
        } else if (event->key() == Qt::Key_W) {
            se_gizmo_set_op(m_Engine, SE_GIZMO_TRANSLATE);
            emit gizmoOpChanged(SE_GIZMO_TRANSLATE);
        } else if (event->key() == Qt::Key_E) {
            se_gizmo_set_op(m_Engine, SE_GIZMO_SCALE);
            emit gizmoOpChanged(SE_GIZMO_SCALE);
        } else if (event->key() == Qt::Key_R) {
            se_gizmo_set_op(m_Engine, SE_GIZMO_ROTATE);
            emit gizmoOpChanged(SE_GIZMO_ROTATE);
        } else if (event->key() == Qt::Key_Delete) {
            const uint64_t sel = se_scene_get_selected(m_Engine);
            if (sel != 0 && se_scene_delete_node(m_Engine, sel) == SE_OK) {
                emit selectionChanged(0);
                emit sceneMutated();
            }
        }
        TriggerRepaint();
    }
    QOpenGLWidget::keyPressEvent(event);
}

void ViewportWidget::keyReleaseEvent(QKeyEvent* event) {
    m_PressedKeys.remove(event->key());
    QOpenGLWidget::keyReleaseEvent(event);
}

void ViewportWidget::enterEvent(QEnterEvent* event) {
    m_Hovered = true;
    QOpenGLWidget::enterEvent(event);
}

void ViewportWidget::leaveEvent(QEvent* event) {
    m_Hovered = false;
    QOpenGLWidget::leaveEvent(event);
}

void ViewportWidget::focusOutEvent(QFocusEvent* event) {
    m_PressedKeys.clear();
    m_RmbDown = false;
    m_MmbDown = false;
    QOpenGLWidget::focusOutEvent(event);
}

} // namespace SpaceEngine::UI
