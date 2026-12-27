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

    return app.exec();
}
