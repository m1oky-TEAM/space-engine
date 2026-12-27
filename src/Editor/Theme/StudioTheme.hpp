// File: src/Editor/Theme/StudioTheme.hpp
#pragma once

#include <imgui.h>

namespace SpaceEngine::Editor {

class StudioTheme {
public:
    static void LoadSmoothFontAndApplyTheme();
    static void ApplyDarkStudioTheme();
};

} // namespace SpaceEngine::Editor