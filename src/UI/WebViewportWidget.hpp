// File: src/UI/WebViewportWidget.hpp
#pragma once

#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QWidget>
#include <memory>

class QLabel;
class QPushButton;

namespace SpaceEngine::UI {

class WebViewportWidget : public QWidget {
    Q_OBJECT
public:
    explicit WebViewportWidget(QWidget* parent = nullptr);
    ~WebViewportWidget() override;

    void LoadUrl(const QUrl& url);
    void Unload();
    void ReloadScene();

    void Play();
    void Pause();
    void SeekTo(double seconds);
    void SetVolume(double volume01);
    void SetMuted(bool muted);
    void ExecuteScript(const QString& jsCode);

    bool IsBackendReady() const;

signals:
    void backendReadyChanged(bool ready, const QString& statusMessage);
    void playbackStateChanged(double timeSec, double durationSec, bool playing,
                              const QVariantList& chapters, const QString& activeChapter,
                              const QString& activeEmotion);
    void sceneConsoleError(const QString& message);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void EnsureBackendInitialized();
    void UpdateNativeBounds();
    void ShowFallbackBanner(const QString& message);
    void HideFallbackBanner();
    void HandleWebMessageJson(const QString& jsonText);

    struct Impl;
    std::unique_ptr<Impl> m_Impl;

    QUrl m_CurrentUrl;
    QWidget* m_FallbackOverlay = nullptr;
    QLabel* m_FallbackLabel = nullptr;
    QPushButton* m_OpenBrowserBtn = nullptr;
};

} // namespace SpaceEngine::UI
