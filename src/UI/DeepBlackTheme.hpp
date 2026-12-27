// File: src/UI/DeepBlackTheme.hpp
#pragma once

#include <QFont>
#include <QString>

class QApplication;
class QWidget;

namespace SpaceEngine::UI {

struct ThemeFonts {
    QString uiFamily = "Inter";
    QString monoFamily = "JetBrains Mono";
    bool embeddedUiLoaded = false;
    bool embeddedMonoLoaded = false;
};

class DeepBlackTheme {
public:
    static const ThemeFonts& LoadEmbeddedFonts(QApplication& app);
    static QFont UiFont(int pointSize = 10, QFont::Weight weight = QFont::Normal);
    static QFont MonoFont(int pointSize = 9, QFont::Weight weight = QFont::Normal);
    static QString BuildStyleSheet();
    static void ApplyToApplication(QApplication& app);
    static void ApplyNativeDarkTitleBar(QWidget* window);
};

} // namespace SpaceEngine::UI
