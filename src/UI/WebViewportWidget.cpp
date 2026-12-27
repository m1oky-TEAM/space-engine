// File: src/UI/WebViewportWidget.cpp
#include "WebViewportWidget.hpp"
#include "DeepBlackTheme.hpp"

#include <QDesktopServices>
#include <QDir>
#include <QHideEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMetaObject>
#include <QPushButton>
#include <QResizeEvent>
#include <QShowEvent>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <atomic>
#include <functional>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <WebView2.h>
#endif

namespace SpaceEngine::UI {

#ifdef _WIN32
namespace {

template <typename InterfaceT, typename Arg1, typename Arg2, typename CallbackT>
class ComCallback final : public InterfaceT {
public:
    explicit ComCallback(CallbackT cb) : m_Cb(std::move(cb)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == __uuidof(InterfaceT)) {
            *ppv = static_cast<InterfaceT*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++m_RefCount;
    }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG next = --m_RefCount;
        if (next == 0) {
            delete this;
        }
        return next;
    }

    HRESULT STDMETHODCALLTYPE Invoke(Arg1 a, Arg2 b) override {
        return m_Cb(a, b);
    }

private:
    std::atomic<ULONG> m_RefCount{1};
    CallbackT m_Cb;
};

template <typename InterfaceT, typename Arg1, typename Arg2, typename CallbackT>
InterfaceT* MakeComCallback(CallbackT&& cb) {
    return new ComCallback<InterfaceT, Arg1, Arg2, std::decay_t<CallbackT>>(std::forward<CallbackT>(cb));
}

} // namespace
#endif

struct WebViewportWidget::Impl {
    bool initializing = false;
    bool ready = false;
    bool destroyed = false;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);

#ifdef _WIN32
    ICoreWebView2Environment* environment = nullptr;
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2* webview = nullptr;
    EventRegistrationToken webMessageToken{};
    bool hasMessageToken = false;

    void ReleaseCom() {
        if (webview && hasMessageToken) {
            webview->remove_WebMessageReceived(webMessageToken);
            hasMessageToken = false;
        }
        if (controller) {
            controller->Close();
            controller->Release();
            controller = nullptr;
        }
        if (webview) {
            webview->Release();
            webview = nullptr;
        }
        if (environment) {
            environment->Release();
            environment = nullptr;
        }
        ready = false;
        initializing = false;
    }
#endif
};

WebViewportWidget::WebViewportWidget(QWidget* parent)
    : QWidget(parent), m_Impl(std::make_unique<Impl>()) {
    setAttribute(Qt::WA_NativeWindow, true);
    setStyleSheet(QStringLiteral("background-color: #050505;"));

    m_FallbackOverlay = new QWidget(this);
    m_FallbackOverlay->setStyleSheet(QStringLiteral("background-color: #080808; border: 1px solid #1E1E1E;"));
    auto* lay = new QVBoxLayout(m_FallbackOverlay);
    lay->setContentsMargins(24, 24, 24, 24);
    lay->setSpacing(10);
    lay->setAlignment(Qt::AlignCenter);

    m_FallbackLabel = new QLabel(QStringLiteral("Инициализация WebView2 вьюпорта..."), m_FallbackOverlay);
    m_FallbackLabel->setWordWrap(true);
    m_FallbackLabel->setAlignment(Qt::AlignCenter);
    m_FallbackLabel->setProperty("role", "mono-secondary");
    m_FallbackLabel->setFont(DeepBlackTheme::MonoFont(9));
    lay->addWidget(m_FallbackLabel);

    m_OpenBrowserBtn = new QPushButton(QStringLiteral("Открыть сцену в системном браузере"), m_FallbackOverlay);
    m_OpenBrowserBtn->hide();
    connect(m_OpenBrowserBtn, &QPushButton::clicked, this, [this]() {
        if (m_CurrentUrl.isValid()) {
            QDesktopServices::openUrl(m_CurrentUrl);
        }
    });
    lay->addWidget(m_OpenBrowserBtn, 0, Qt::AlignCenter);
}

WebViewportWidget::~WebViewportWidget() {
    if (m_Impl) {
        m_Impl->destroyed = true;
        m_Impl->alive->store(false);
#ifdef _WIN32
        m_Impl->ReleaseCom();
#endif
    }
}

void WebViewportWidget::LoadUrl(const QUrl& url) {
    m_CurrentUrl = url;
    if (!url.isValid()) return;

#ifdef _WIN32
    if (m_Impl->ready && m_Impl->webview) {
        const std::wstring wurl = url.toString().toStdWString();
        m_Impl->webview->Navigate(wurl.c_str());
        HideFallbackBanner();
        return;
    }
    EnsureBackendInitialized();
#else
    ShowFallbackBanner(QStringLiteral("Нативный WebView2 доступен на Windows. Откройте URL локального сервера в браузере:\n%1")
                           .arg(url.toString()));
    if (m_OpenBrowserBtn) m_OpenBrowserBtn->show();
#endif
}

void WebViewportWidget::Unload() {
    m_CurrentUrl.clear();
#ifdef _WIN32
    if (m_Impl->ready && m_Impl->webview) {
        m_Impl->webview->Navigate(L"about:blank");
    }
#endif
}

void WebViewportWidget::ReloadScene() {
#ifdef _WIN32
    if (m_Impl->ready && m_Impl->webview) {
        if (m_CurrentUrl.isValid()) {
            const std::wstring wurl = m_CurrentUrl.toString().toStdWString();
            m_Impl->webview->Navigate(wurl.c_str());
        } else {
            m_Impl->webview->Reload();
        }
    }
#endif
}

void WebViewportWidget::ExecuteScript(const QString& jsCode) {
#ifdef _WIN32
    if (!m_Impl->ready || !m_Impl->webview || jsCode.isEmpty()) return;
    const std::wstring wjs = jsCode.toStdWString();
    m_Impl->webview->ExecuteScript(wjs.c_str(), nullptr);
#else
    (void)jsCode;
#endif
}

void WebViewportWidget::Play() {
    ExecuteScript(QStringLiteral("window.__ANIM_DEBUG__ && window.__ANIM_DEBUG__.play();"));
}

void WebViewportWidget::Pause() {
    ExecuteScript(QStringLiteral("window.__ANIM_DEBUG__ && window.__ANIM_DEBUG__.pause();"));
}

void WebViewportWidget::SeekTo(double seconds) {
    ExecuteScript(QStringLiteral("window.__ANIM_DEBUG__ && window.__ANIM_DEBUG__.seekTo(%1);")
                      .arg(QString::number(seconds, 'f', 4)));
}

void WebViewportWidget::SetVolume(double volume01) {
    ExecuteScript(QStringLiteral("window.__ANIM_DEBUG__ && window.__ANIM_DEBUG__.setVolume(%1);")
                      .arg(QString::number(qBound(0.0, volume01, 1.0), 'f', 3)));
}

void WebViewportWidget::SetMuted(bool muted) {
    ExecuteScript(QStringLiteral("window.__ANIM_DEBUG__ && window.__ANIM_DEBUG__.setMuted(%1);")
                      .arg(muted ? QStringLiteral("true") : QStringLiteral("false")));
}

bool WebViewportWidget::IsBackendReady() const {
    return m_Impl && m_Impl->ready;
}

void WebViewportWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (m_FallbackOverlay) {
        m_FallbackOverlay->setGeometry(rect());
    }
#ifdef _WIN32
    EnsureBackendInitialized();
    if (m_Impl->controller) {
        m_Impl->controller->put_IsVisible(TRUE);
        UpdateNativeBounds();
    }
#endif
}

void WebViewportWidget::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
#ifdef _WIN32
    if (m_Impl && m_Impl->controller) {
        m_Impl->controller->put_IsVisible(FALSE);
    }
#endif
}

void WebViewportWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (m_FallbackOverlay) {
        m_FallbackOverlay->setGeometry(rect());
    }
    UpdateNativeBounds();
}

void WebViewportWidget::EnsureBackendInitialized() {
#ifdef _WIN32
    if (!m_Impl || m_Impl->ready || m_Impl->initializing || m_Impl->destroyed) return;
    HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd) return;

    m_Impl->initializing = true;
    const QString cacheDir = QDir::toNativeSeparators(
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/WebView2Cache"));
    QDir().mkpath(cacheDir);
    const std::wstring wCacheDir = cacheDir.toStdWString();
    auto alive = m_Impl->alive;

    auto* envHandler = MakeComCallback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(
        [this, hwnd, alive](HRESULT envHr, ICoreWebView2Environment* env) -> HRESULT {
            if (!alive->load()) return S_OK;
            if (FAILED(envHr) || !env) {
                m_Impl->initializing = false;
                const QString msg = QStringLiteral("WebView2 Runtime недоступен (HRESULT 0x%1). Установите Microsoft Edge WebView2 Runtime.")
                                        .arg(static_cast<quint32>(envHr), 8, 16, QChar('0'));
                ShowFallbackBanner(msg);
                if (m_OpenBrowserBtn) m_OpenBrowserBtn->show();
                emit backendReadyChanged(false, msg);
                return S_OK;
            }

            m_Impl->environment = env;
            m_Impl->environment->AddRef();

            auto* ctrlHandler = MakeComCallback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
                [this, alive](HRESULT ctrlHr, ICoreWebView2Controller* controller) -> HRESULT {
                    if (!alive->load()) return S_OK;
                    if (FAILED(ctrlHr) || !controller) {
                        m_Impl->initializing = false;
                        const QString msg = QStringLiteral("Не удалось создать контроллер WebView2 (HRESULT 0x%1).")
                                                .arg(static_cast<quint32>(ctrlHr), 8, 16, QChar('0'));
                        ShowFallbackBanner(msg);
                        if (m_OpenBrowserBtn) m_OpenBrowserBtn->show();
                        emit backendReadyChanged(false, msg);
                        return S_OK;
                    }

                    m_Impl->controller = controller;
                    m_Impl->controller->AddRef();
                    m_Impl->controller->get_CoreWebView2(&m_Impl->webview);
                    m_Impl->initializing = false;

                    if (!m_Impl->webview) {
                        ShowFallbackBanner(QStringLiteral("Не удалось получить интерфейс CoreWebView2."));
                        emit backendReadyChanged(false, QStringLiteral("CoreWebView2 null"));
                        return S_OK;
                    }

                    ICoreWebView2Settings* settings = nullptr;
                    if (SUCCEEDED(m_Impl->webview->get_Settings(&settings)) && settings) {
                        settings->put_IsScriptEnabled(TRUE);
                        settings->put_IsWebMessageEnabled(TRUE);
                        settings->put_AreDefaultContextMenusEnabled(TRUE);
                        settings->put_AreDevToolsEnabled(TRUE);
                        settings->put_IsStatusBarEnabled(FALSE);
                        settings->put_IsZoomControlEnabled(FALSE);
                        settings->Release();
                    }

                    auto* msgHandler = MakeComCallback<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
                        [this, alive](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                            if (!alive->load() || !args) return S_OK;
                            LPWSTR rawMsg = nullptr;
                            if (SUCCEEDED(args->TryGetWebMessageAsString(&rawMsg)) && rawMsg) {
                                const QString text = QString::fromWCharArray(rawMsg);
                                CoTaskMemFree(rawMsg);
                                QMetaObject::invokeMethod(this, [this, text]() {
                                    HandleWebMessageJson(text);
                                }, Qt::QueuedConnection);
                            } else if (SUCCEEDED(args->get_WebMessageAsJson(&rawMsg)) && rawMsg) {
                                const QString text = QString::fromWCharArray(rawMsg);
                                CoTaskMemFree(rawMsg);
                                QMetaObject::invokeMethod(this, [this, text]() {
                                    HandleWebMessageJson(text);
                                }, Qt::QueuedConnection);
                            }
                            return S_OK;
                        });
                    if (SUCCEEDED(m_Impl->webview->add_WebMessageReceived(msgHandler, &m_Impl->webMessageToken))) {
                        m_Impl->hasMessageToken = true;
                    }
                    msgHandler->Release();

                    m_Impl->ready = true;
                    HideFallbackBanner();
                    m_Impl->controller->put_IsVisible(isVisible() ? TRUE : FALSE);
                    UpdateNativeBounds();

                    if (m_CurrentUrl.isValid()) {
                        const std::wstring wurl = m_CurrentUrl.toString().toStdWString();
                        m_Impl->webview->Navigate(wurl.c_str());
                    }

                    emit backendReadyChanged(true, QStringLiteral("WebView2 активен"));
                    return S_OK;
                });

            m_Impl->environment->CreateCoreWebView2Controller(hwnd, ctrlHandler);
            ctrlHandler->Release();
            return S_OK;
        });

    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, wCacheDir.c_str(), nullptr, envHandler);
    envHandler->Release();
    if (FAILED(hr)) {
        m_Impl->initializing = false;
        const QString msg = QStringLiteral("Ошибка запуска WebView2 (HRESULT 0x%1).").arg(static_cast<quint32>(hr), 8, 16, QChar('0'));
        ShowFallbackBanner(msg);
        if (m_OpenBrowserBtn) m_OpenBrowserBtn->show();
        emit backendReadyChanged(false, msg);
    }
#endif
}

void WebViewportWidget::UpdateNativeBounds() {
#ifdef _WIN32
    if (!m_Impl || !m_Impl->controller) return;
    HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd) return;
    RECT rc{};
    if (GetClientRect(hwnd, &rc)) {
        m_Impl->controller->put_Bounds(rc);
    }
#endif
}

void WebViewportWidget::ShowFallbackBanner(const QString& message) {
    if (m_FallbackLabel) m_FallbackLabel->setText(message);
    if (m_FallbackOverlay) {
        m_FallbackOverlay->setGeometry(rect());
        m_FallbackOverlay->show();
        m_FallbackOverlay->raise();
    }
}

void WebViewportWidget::HideFallbackBanner() {
    if (m_FallbackOverlay) {
        m_FallbackOverlay->hide();
    }
}

void WebViewportWidget::HandleWebMessageJson(const QString& jsonText) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonText.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return;

    const QJsonObject obj = doc.object();
    const QString type = obj.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("studio_state")) {
        const double timeSec = obj.contains(QStringLiteral("t"))
            ? obj.value(QStringLiteral("t")).toDouble(0.0)
            : obj.value(QStringLiteral("time")).toDouble(0.0);
        const double durationSec = obj.value(QStringLiteral("duration")).toDouble(1.0);
        const bool playing = obj.value(QStringLiteral("playing")).toBool(false);
        const QString activeChapter = obj.value(QStringLiteral("chapter")).toString();
        const QString activeEmotion = obj.value(QStringLiteral("emotion")).toString();
        const QVariantList chapters = obj.value(QStringLiteral("chapters")).toArray().toVariantList();
        emit playbackStateChanged(timeSec, durationSec, playing, chapters, activeChapter, activeEmotion);
    } else if (type == QStringLiteral("console_error")) {
        emit sceneConsoleError(obj.value(QStringLiteral("message")).toString());
    }
}

} // namespace SpaceEngine::UI
