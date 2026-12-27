// File: src/UI/StudioIcons.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QSize>
#include <QString>

namespace SpaceEngine::UI {

enum class IconKind {
    Select,
    Move,
    Scale,
    Rotate,
    Snap,
    Cube,
    Sphere,
    Cylinder,
    Wedge,
    Play,
    Pause,
    Stop,
    Hub,
    Save,
    Camera,
    Grid,
    SafeZone,
    Orientation,
    Hotkeys,
    Git,
    Search,
    Folder,
    Plus,
    Trash,
    Settings,
    Projects,
    Templates,
    Workspace,
    Part,
    Lighting,
    Storage,
    Players,
    Duplicate,
    Export,
    Check,
    Warning,
    Refresh,
    Volume,
    VolumeMute,
    Audio,
    Code
};

class StudioIcons {
public:
    static QIcon Get(IconKind kind, const QColor& color = QColor("#E6E6E6"), int logicalSize = 16);
    static QPixmap RenderTemplateSketch(SEProjectTemplate tpl, const QSize& logicalSize, qreal dpr = 1.0);
    static QString TemplateDisplayName(SEProjectTemplate tpl);
    static QString TemplateShortBadge(SEProjectTemplate tpl);
    static QString TemplateDescription(SEProjectTemplate tpl);
};

} // namespace SpaceEngine::UI
