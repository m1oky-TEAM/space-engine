// File: src/UI/ViewportWidget.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <QElapsedTimer>
#include <QOpenGLWidget>
#include <QPointF>
#include <QSet>
#include <QTimer>

namespace SpaceEngine::UI {

class ViewportOverlayWidget;

class ViewportWidget : public QOpenGLWidget {
    Q_OBJECT
public:
    explicit ViewportWidget(SEEngineHandle* engine, QWidget* parent = nullptr);
    ~ViewportWidget() override;

    void SetActive(bool active);
    void ApplyTargetFps(int targetFps);
    void SetShowHotkeysOverlay(bool show);
    bool IsShowHotkeysOverlay() const { return m_ShowHotkeysOverlay; }

    bool SaveViewportPreviewPng(const QString& outputPngPath);
    void TriggerRepaint();

    // Invoked by transparent Raster overlay widget (OpenGL 3.3 Core safe)
    void PaintOverlays(QPainter& p);

signals:
    void selectionChanged(quint64 uuid);
    void sceneMutated();
    void gizmoOpChanged(SEGizmoOp op);
    void statsUpdated(double fps, const SERenderStats& stats);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void resizeEvent(QResizeEvent* event) override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    void CleanupGL();
    void PaintGizmoOverlay(QPainter& p);
    void PaintSafeZoneOverlay(QPainter& p, const SEProjectInfo& info);
    void PaintHotkeysPill(QPainter& p, const SEProjectInfo& info);

    SEEngineHandle* m_Engine = nullptr;
    ViewportOverlayWidget* m_Overlay = nullptr;

    QTimer m_FrameTimer;
    QElapsedTimer m_FrameClock;
    QElapsedTimer m_StatsClock;
    bool m_Active = false;
    bool m_GpuReady = false;
    bool m_ShowHotkeysOverlay = false;

    bool m_Hovered = false;
    bool m_RmbDown = false;
    bool m_MmbDown = false;
    bool m_LmbDown = false;
    bool m_GizmoCapturedPress = false;
    QPointF m_LastMousePos;
    float m_PendingMouseDX = 0.0f;
    float m_PendingMouseDY = 0.0f;
    float m_PendingWheel = 0.0f;
    QSet<int> m_PressedKeys;

    double m_SmoothedFps = 60.0;
};

} // namespace SpaceEngine::UI
