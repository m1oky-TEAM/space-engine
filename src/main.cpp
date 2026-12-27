// File: src/main.cpp
#include "../Engine/API/SpaceEngineCAPI.h"
#include "UI/DeepBlackTheme.hpp"
#include "UI/MainWindow.hpp"

#include <QApplication>
#include <QMessageBox>
#include <QSurfaceFormat>
#include <memory>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

struct EngineDeleter {
    void operator()(SEEngineHandle* h) const {
        if (h) se_engine_destroy(h);
    }
};

} // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    // Crisp fractional HiDPI scaling (125%, 150%, 200%)
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QSurfaceFormat glFormat;
    glFormat.setVersion(3, 3);
    glFormat.setProfile(QSurfaceFormat::CoreProfile);
    glFormat.setDepthBufferSize(24);
    glFormat.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    glFormat.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(glFormat);

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Space Engine Studio"));
    app.setOrganizationName(QStringLiteral("SpaceEngine"));
    app.setApplicationVersion(QStringLiteral("3.0.0"));

    SpaceEngine::UI::DeepBlackTheme::ApplyToApplication(app);

    std::unique_ptr<SEEngineHandle, EngineDeleter> engine(se_engine_create(nullptr));
    if (!engine) {
        QMessageBox::critical(nullptr, QStringLiteral("Space Engine Studio"),
                              QStringLiteral("Не удалось инициализировать ядро SpaceEngine."));
        return 1;
    }

    SpaceEngine::UI::MainWindow window(engine.get());
    window.show();

    // Optional Roblox-style multiplayer test client launch:
    // SpaceEngine.exe --client <projectDir> <ip> <port>
    for (int i = 1; i + 3 < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--client")) {
            const QByteArray projPath = QString::fromLocal8Bit(argv[i + 1]).toUtf8();
            const QByteArray ipUtf8   = QString::fromLocal8Bit(argv[i + 2]).toUtf8();
            const uint16_t port       = static_cast<uint16_t>(std::atoi(argv[i + 3]));
            SEProjectInfo info{};
            if (se_project_open(engine.get(), projPath.constData(), &info) == SE_OK) {
                window.OpenProjectInEditor();
                if (se_net_connect_client(engine.get(), ipUtf8.constData(), port) == SE_OK) {
                    se_sim_set_state(engine.get(), SE_SIM_PLAY);
                    window.setWindowTitle(QStringLiteral("Space Engine Client — %1:%2")
                                              .arg(QString::fromUtf8(ipUtf8))
                                              .arg(port));
                }
            }
            break;
        }
    }

    return app.exec();
}
