// File: src/UI/DeepBlackTheme.cpp
#include "DeepBlackTheme.hpp"

#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QPalette>
#include <QWidget>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace SpaceEngine::UI {

namespace {

ThemeFonts g_Fonts;

QString FindFontsDirectory() {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        appDir + "/assets/fonts",
        appDir + "/../assets/fonts",
        appDir + "/../../assets/fonts",
        appDir + "/../../../assets/fonts",
        QDir::currentPath() + "/assets/fonts"
    };
    for (const QString& dir : candidates) {
        if (QFileInfo::exists(dir + "/Inter-Regular.ttf")) {
            return QDir::cleanPath(dir);
        }
    }
    return {};
}

} // namespace

const ThemeFonts& DeepBlackTheme::LoadEmbeddedFonts(QApplication& app) {
    const QString fontsDir = FindFontsDirectory();
    if (!fontsDir.isEmpty()) {
        const QStringList uiFiles = {
            "Inter-Regular.ttf",
            "Inter-Medium.ttf",
            "Inter-SemiBold.ttf"
        };
        for (const QString& file : uiFiles) {
            int id = QFontDatabase::addApplicationFont(fontsDir + "/" + file);
            if (id >= 0) {
                const auto fams = QFontDatabase::applicationFontFamilies(id);
                if (!fams.isEmpty()) {
                    g_Fonts.uiFamily = fams.first();
                    g_Fonts.embeddedUiLoaded = true;
                }
            }
        }

        const QStringList monoFiles = {
            "JetBrainsMono-Regular.ttf",
            "JetBrainsMono-Medium.ttf"
        };
        for (const QString& file : monoFiles) {
            int id = QFontDatabase::addApplicationFont(fontsDir + "/" + file);
            if (id >= 0) {
                const auto fams = QFontDatabase::applicationFontFamilies(id);
                if (!fams.isEmpty()) {
                    g_Fonts.monoFamily = fams.first();
                    g_Fonts.embeddedMonoLoaded = true;
                }
            }
        }
    }

    QFont base = UiFont(10, QFont::Normal);
    base.setStyleStrategy(QFont::PreferAntialias);
    app.setFont(base);
    return g_Fonts;
}

QFont DeepBlackTheme::UiFont(int pointSize, QFont::Weight weight) {
    QFont f(g_Fonts.uiFamily, pointSize);
    f.setWeight(weight);
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

QFont DeepBlackTheme::MonoFont(int pointSize, QFont::Weight weight) {
    QFont f(g_Fonts.monoFamily, pointSize);
    f.setWeight(weight);
    f.setStyleHint(QFont::Monospace);
    f.setFixedPitch(true);
    return f;
}

QString DeepBlackTheme::BuildStyleSheet() {
    const QString ui = g_Fonts.uiFamily;
    const QString mono = g_Fonts.monoFamily;
    return QStringLiteral(R"QSS(
* {
    font-family: "%1";
    color: #F0F0F0;
    outline: none;
}

QMainWindow, QDialog, QWidget#RootWindow, QWidget#HubRoot, QWidget#EditorRoot {
    background-color: #050505;
}

QWidget#PanelSurface, QFrame#PanelSurface, QFrame#ToolbarFrame, QFrame#HubSidebar,
QFrame#HubCreatePanel, QFrame#ProjectCard, QFrame#SectionCard, QWidget#InspectorSurface {
    background-color: #0B0B0B;
    border: 1px solid #1E1E1E;
    border-radius: 2px;
}

QFrame#ToolbarFrame {
    border-left: none;
    border-right: none;
    border-top: none;
    border-bottom: 1px solid #1E1E1E;
    border-radius: 0px;
}

QFrame#StatusBarFrame {
    background-color: #080808;
    border-top: 1px solid #1E1E1E;
    border-left: none;
    border-right: none;
    border-bottom: none;
    border-radius: 0px;
}

QFrame#DividerV {
    background-color: #1E1E1E;
    max-width: 1px;
    min-width: 1px;
    border: none;
}

QFrame#DividerH {
    background-color: #1E1E1E;
    max-height: 1px;
    min-height: 1px;
    border: none;
}

QLabel {
    background: transparent;
    border: none;
    color: #F0F0F0;
}

QLabel[role="secondary"] {
    color: #888888;
}

QLabel[role="muted"] {
    color: #4A4A4A;
}

QLabel[role="mono"] {
    font-family: "%2";
    color: #F0F0F0;
}

QLabel[role="mono-secondary"] {
    font-family: "%2";
    color: #888888;
}

QLabel[role="section-title"] {
    font-size: 11px;
    font-weight: 600;
    letter-spacing: 0.6px;
    color: #888888;
}

QLabel[role="badge"] {
    font-family: "%2";
    font-size: 11px;
    color: #F0F0F0;
    background-color: #121212;
    border: 1px solid #1E1E1E;
    border-radius: 2px;
    padding: 2px 7px;
}

QLabel[role="error"] {
    color: #C94A4A;
}

QLabel[role="ok"] {
    color: #4FA368;
}

QMenuBar {
    background-color: #050505;
    border-bottom: 1px solid #1E1E1E;
    spacing: 2px;
    padding: 2px 6px;
}

QMenuBar::item {
    background-color: transparent;
    color: #C8C8C8;
    padding: 4px 9px;
    border-radius: 2px;
}

QMenuBar::item:selected, QMenuBar::item:pressed {
    background-color: #121212;
    color: #F0F0F0;
}

QMenu {
    background-color: #0B0B0B;
    border: 1px solid #262626;
    border-radius: 2px;
    padding: 4px;
}

QMenu::item {
    padding: 5px 22px 5px 10px;
    border-radius: 2px;
    color: #F0F0F0;
}

QMenu::item:selected {
    background-color: #161616;
}

QMenu::item:disabled {
    color: #4A4A4A;
}

QMenu::separator {
    height: 1px;
    background-color: #1E1E1E;
    margin: 4px 6px;
}

QPushButton, QToolButton {
    background-color: #0B0B0B;
    color: #F0F0F0;
    border: 1px solid #1E1E1E;
    border-radius: 2px;
    padding: 4px 9px;
    min-height: 22px;
}

QToolButton[iconOnly="true"] {
    padding: 2px;
    min-width: 24px;
    min-height: 24px;
}

QToolButton#ExplorerAddBtn {
    padding: 2px;
}

QToolButton#ExplorerAddBtn::menu-indicator {
    image: none;
    width: 0px;
}

QFrame#ToolbarFrame QToolButton {
    padding: 3px 8px;
}

QFrame#ToolbarFrame QToolButton[iconOnly="true"] {
    padding: 2px;
}

QPushButton:hover, QToolButton:hover {
    background-color: #121212;
    border-color: #343434;
}

QPushButton:pressed, QToolButton:pressed {
    background-color: #181818;
    border-color: #444444;
}

QPushButton:checked, QToolButton:checked {
    background-color: #181818;
    border-color: #E6E6E6;
    color: #F0F0F0;
}

QPushButton:disabled, QToolButton:disabled {
    background-color: #080808;
    color: #4A4A4A;
    border-color: #161616;
}

QPushButton[variant="primary"] {
    background-color: #E6E6E6;
    color: #050505;
    border: 1px solid #E6E6E6;
    font-weight: 600;
    padding: 6px 14px;
}

QPushButton[variant="primary"]:hover {
    background-color: #FFFFFF;
    border-color: #FFFFFF;
}

QPushButton[variant="primary"]:pressed {
    background-color: #CCCCCC;
    border-color: #CCCCCC;
}

QPushButton[variant="primary"]:disabled {
    background-color: #1A1A1A;
    color: #4A4A4A;
    border-color: #1E1E1E;
}

QPushButton[variant="nav"] {
    background-color: transparent;
    border: 1px solid transparent;
    text-align: left;
    padding: 8px 12px;
    color: #888888;
    font-weight: 500;
}

QPushButton[variant="nav"]:hover {
    background-color: #121212;
    color: #F0F0F0;
}

QPushButton[variant="nav"]:checked {
    background-color: #121212;
    border: 1px solid #343434;
    color: #F0F0F0;
}

QPushButton[variant="ghost"], QToolButton[variant="ghost"] {
    background-color: transparent;
    border: 1px solid transparent;
    padding: 4px 8px;
}

QPushButton[variant="ghost"]:hover, QToolButton[variant="ghost"]:hover {
    background-color: #121212;
    border-color: #1E1E1E;
}

QPushButton[variant="ghost"]:checked, QToolButton[variant="ghost"]:checked {
    background-color: #161616;
    border-color: #343434;
}

QPushButton[variant="danger"] {
    background-color: #0B0B0B;
    color: #C94A4A;
    border: 1px solid #3A1D1D;
}

QPushButton[variant="danger"]:hover {
    background-color: #1B0E0E;
    border-color: #C94A4A;
}

QToolButton[sim="play"] {
    border-color: #1E1E1E;
    color: #4FA368;
}
QToolButton[sim="play"]:hover, QToolButton[sim="play"]:checked {
    background-color: #0E1A12;
    border-color: #4FA368;
    color: #4FA368;
}

QToolButton[sim="stop"] {
    border-color: #1E1E1E;
    color: #C94A4A;
}
QToolButton[sim="stop"]:hover {
    background-color: #1B0E0E;
    border-color: #C94A4A;
    color: #C94A4A;
}

QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit {
    background-color: #121212;
    color: #F0F0F0;
    border: 1px solid #1E1E1E;
    border-radius: 2px;
    padding: 4px 7px;
    selection-background-color: #2E2E2E;
    selection-color: #F0F0F0;
}

QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus {
    border-color: #343434;
    background-color: #151515;
}

QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {
    background-color: #090909;
    color: #4A4A4A;
    border-color: #161616;
}

QSpinBox, QDoubleSpinBox, QLineEdit[mono="true"] {
    font-family: "%2";
}

QWidget#PanelSurface QSpinBox, QWidget#PanelSurface QDoubleSpinBox {
    padding: 2px 4px;
}

QSpinBox::up-button, QSpinBox::down-button, QDoubleSpinBox::up-button, QDoubleSpinBox::down-button {
    width: 14px;
    border-left: 1px solid #1E1E1E;
    background-color: #0E0E0E;
}

QSpinBox::up-button:hover, QSpinBox::down-button:hover,
QDoubleSpinBox::up-button:hover, QDoubleSpinBox::down-button:hover {
    background-color: #1A1A1A;
}

QComboBox::drop-down {
    border-left: 1px solid #1E1E1E;
    width: 20px;
}

QComboBox QAbstractItemView {
    background-color: #0B0B0B;
    border: 1px solid #343434;
    selection-background-color: #1A1A1A;
    selection-color: #F0F0F0;
    outline: none;
}

QCheckBox {
    spacing: 7px;
    color: #F0F0F0;
    background: transparent;
}

QCheckBox::indicator {
    width: 14px;
    height: 14px;
    border: 1px solid #343434;
    border-radius: 2px;
    background-color: #121212;
}

QCheckBox::indicator:checked {
    background-color: #E6E6E6;
    border-color: #E6E6E6;
}

QCheckBox::indicator:disabled {
    background-color: #080808;
    border-color: #1E1E1E;
}

QSlider::groove:horizontal {
    height: 3px;
    background-color: #1E1E1E;
    border-radius: 1px;
}

QSlider::sub-page:horizontal {
    background-color: #888888;
    border-radius: 1px;
}

QSlider::handle:horizontal {
    background-color: #E6E6E6;
    border: 1px solid #050505;
    width: 10px;
    height: 14px;
    margin: -6px 0;
    border-radius: 1px;
}

QSlider::handle:horizontal:hover {
    background-color: #FFFFFF;
}

QTreeWidget {
    background-color: #0B0B0B;
    alternate-background-color: #0E0E0E;
    border: none;
    outline: none;
    show-decoration-selected: 1;
}

QTreeWidget::item {
    height: 24px;
    padding: 1px 4px;
    border-radius: 2px;
    color: #D8D8D8;
}

QTreeWidget::item:hover {
    background-color: #121212;
}

QTreeWidget::item:selected {
    background-color: #1A1A1A;
    color: #F0F0F0;
    border: 1px solid #343434;
}

QSplitter::handle {
    background-color: #1E1E1E;
}

QSplitter::handle:hover {
    background-color: #343434;
}

QScrollArea {
    background-color: transparent;
    border: none;
}

QScrollBar:vertical {
    background-color: #080808;
    width: 8px;
    margin: 0;
}

QScrollBar::handle:vertical {
    background-color: #222222;
    min-height: 28px;
    border-radius: 1px;
}

QScrollBar::handle:vertical:hover {
    background-color: #383838;
}

QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: none;
    height: 0px;
}

QScrollBar:horizontal {
    background-color: #080808;
    height: 8px;
    margin: 0;
}

QScrollBar::handle:horizontal {
    background-color: #222222;
    min-width: 28px;
    border-radius: 1px;
}

QScrollBar::handle:horizontal:hover {
    background-color: #383838;
}

QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: none;
    width: 0px;
}

QToolTip {
    background-color: #0B0B0B;
    color: #F0F0F0;
    border: 1px solid #343434;
    border-radius: 2px;
    padding: 4px 8px;
}

QMessageBox {
    background-color: #0B0B0B;
}

QTabWidget::pane {
    border: none;
    background-color: #0B0B0B;
}

QTabBar {
    background-color: #080808;
    border-bottom: 1px solid #1E1E1E;
}

QTabBar::tab {
    background-color: #080808;
    color: #888888;
    border: none;
    border-bottom: 2px solid transparent;
    padding: 7px 14px;
    font-weight: 500;
}

QTabBar::tab:hover {
    background-color: #101010;
    color: #D8D8D8;
}

QTabBar::tab:selected {
    background-color: #0B0B0B;
    color: #F0F0F0;
    border-bottom: 2px solid #E6E6E6;
}
)QSS").arg(ui, mono);
}

void DeepBlackTheme::ApplyToApplication(QApplication& app) {
    LoadEmbeddedFonts(app);

    QPalette pal;
    pal.setColor(QPalette::Window, QColor("#050505"));
    pal.setColor(QPalette::WindowText, QColor("#F0F0F0"));
    pal.setColor(QPalette::Base, QColor("#121212"));
    pal.setColor(QPalette::AlternateBase, QColor("#0B0B0B"));
    pal.setColor(QPalette::Text, QColor("#F0F0F0"));
    pal.setColor(QPalette::Button, QColor("#0B0B0B"));
    pal.setColor(QPalette::ButtonText, QColor("#F0F0F0"));
    pal.setColor(QPalette::Highlight, QColor("#2A2A2A"));
    pal.setColor(QPalette::HighlightedText, QColor("#F0F0F0"));
    pal.setColor(QPalette::PlaceholderText, QColor("#4A4A4A"));
    pal.setColor(QPalette::Disabled, QPalette::Text, QColor("#4A4A4A"));
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#4A4A4A"));
    app.setPalette(pal);

    app.setStyleSheet(BuildStyleSheet());
}

void DeepBlackTheme::ApplyNativeDarkTitleBar(QWidget* window) {
#ifdef _WIN32
    if (!window) return;
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) return;

    const BOOL darkMode = TRUE;
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    constexpr DWORD kDwmwaBorderColor = 34;
    constexpr DWORD kDwmwaCaptionColor = 35;
    constexpr DWORD kDwmwaTextColor = 36;

    DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &darkMode, sizeof(darkMode));
    COLORREF captionColor = RGB(5, 5, 5);
    COLORREF textColor = RGB(240, 240, 240);
    COLORREF borderColor = RGB(30, 30, 30);
    DwmSetWindowAttribute(hwnd, kDwmwaCaptionColor, &captionColor, sizeof(captionColor));
    DwmSetWindowAttribute(hwnd, kDwmwaTextColor, &textColor, sizeof(textColor));
    DwmSetWindowAttribute(hwnd, kDwmwaBorderColor, &borderColor, sizeof(borderColor));
#else
    (void)window;
#endif
}

} // namespace SpaceEngine::UI
