// File: src/Editor/Theme/StudioTheme.cpp
#include "StudioTheme.hpp"
#include <filesystem>

namespace SpaceEngine::Editor {

void StudioTheme::LoadSmoothFontAndApplyTheme() {
    ImGuiIO& io = ImGui::GetIO();

    // Полностью очищаем встроенный пиксельный шрифт ProggyClean
    io.Fonts->Clear();

    ImFontConfig config;
    config.OversampleH = 3;
    config.OversampleV = 3;
    config.PixelSnapH  = true;

    const ImWchar* glyphRanges = io.Fonts->GetGlyphRangesCyrillic();
    const char* primaryFontPath = "assets/fonts/Inter-Medium.ttf";
    const char* winFallbackFont = "C:/Windows/Fonts/segoeui.ttf";
    const char* winArialFont    = "C:/Windows/Fonts/arial.ttf";

    if (std::filesystem::exists(primaryFontPath)) {
        io.FontDefault = io.Fonts->AddFontFromFileTTF(primaryFontPath, 16.0f, &config, glyphRanges);
    } else if (std::filesystem::exists(winFallbackFont)) {
        io.FontDefault = io.Fonts->AddFontFromFileTTF(winFallbackFont, 16.0f, &config, glyphRanges);
    } else if (std::filesystem::exists(winArialFont)) {
        io.FontDefault = io.Fonts->AddFontFromFileTTF(winArialFont, 16.0f, &config, glyphRanges);
    } else {
        io.FontDefault = io.Fonts->AddFontDefault();
    }

    ApplyDarkStudioTheme();
}

void StudioTheme::ApplyDarkStudioTheme() {
    ImGuiStyle& style = ImGui::GetStyle();

    // Современные округлые пропорции
    style.WindowPadding     = ImVec2(10.0f, 10.0f);
    style.FramePadding      = ImVec2(8.0f, 5.0f);
    style.CellPadding       = ImVec2(7.0f, 5.0f);
    style.ItemSpacing       = ImVec2(8.0f, 6.0f);
    style.ItemInnerSpacing  = ImVec2(6.0f, 4.0f);
    style.IndentSpacing     = 18.0f;
    style.ScrollbarSize     = 13.0f;
    style.GrabMinSize       = 10.0f;

    style.WindowBorderSize  = 1.0f;
    style.ChildBorderSize   = 1.0f;
    style.PopupBorderSize   = 1.0f;
    style.FrameBorderSize   = 1.0f;
    style.TabBorderSize     = 0.0f;

    // Заданные скругления по ТЗ
    style.WindowRounding    = 6.0f;
    style.ChildRounding     = 6.0f;
    style.FrameRounding     = 6.0f;
    style.PopupRounding     = 6.0f;
    style.ScrollbarRounding = 9.0f;
    style.GrabRounding      = 6.0f;
    style.TabRounding       = 5.0f;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text]                  = ImVec4(0.92f, 0.93f, 0.95f, 1.00f);
    colors[ImGuiCol_TextDisabled]          = ImVec4(0.50f, 0.52f, 0.55f, 1.00f);
    colors[ImGuiCol_WindowBg]              = ImVec4(0.118f, 0.118f, 0.122f, 1.00f); // #1E1E1E
    colors[ImGuiCol_ChildBg]               = ImVec4(0.145f, 0.145f, 0.149f, 1.00f); // #252526
    colors[ImGuiCol_PopupBg]               = ImVec4(0.145f, 0.145f, 0.149f, 0.98f);
    colors[ImGuiCol_Border]                = ImVec4(0.24f, 0.24f, 0.26f, 1.00f);
    colors[ImGuiCol_BorderShadow]          = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);

    colors[ImGuiCol_FrameBg]               = ImVec4(0.176f, 0.176f, 0.188f, 1.00f); // #2D2D30
    colors[ImGuiCol_FrameBgHovered]        = ImVec4(0.22f, 0.23f, 0.25f, 1.00f);
    colors[ImGuiCol_FrameBgActive]         = ImVec4(0.00f, 0.478f, 0.80f, 1.00f);   // #007ACC

    colors[ImGuiCol_TitleBg]               = ImVec4(0.145f, 0.145f, 0.149f, 1.00f);
    colors[ImGuiCol_TitleBgActive]         = ImVec4(0.176f, 0.176f, 0.188f, 1.00f);
    colors[ImGuiCol_TitleBgCollapsed]      = ImVec4(0.118f, 0.118f, 0.122f, 1.00f);
    colors[ImGuiCol_MenuBarBg]             = ImVec4(0.145f, 0.145f, 0.149f, 1.00f);

    colors[ImGuiCol_ScrollbarBg]           = ImVec4(0.118f, 0.118f, 0.122f, 1.00f);
    colors[ImGuiCol_ScrollbarGrab]         = ImVec4(0.28f, 0.28f, 0.30f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabHovered]  = ImVec4(0.36f, 0.36f, 0.38f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabActive]   = ImVec4(0.00f, 0.478f, 0.80f, 1.00f);

    colors[ImGuiCol_CheckMark]             = ImVec4(0.00f, 0.478f, 0.80f, 1.00f);
    colors[ImGuiCol_SliderGrab]            = ImVec4(0.055f, 0.388f, 0.612f, 1.00f);
    colors[ImGuiCol_SliderGrabActive]      = ImVec4(0.00f, 0.478f, 0.80f, 1.00f);
    colors[ImGuiCol_Button]                = ImVec4(0.20f, 0.21f, 0.23f, 1.00f);
    colors[ImGuiCol_ButtonHovered]         = ImVec4(0.055f, 0.388f, 0.612f, 1.00f);
    colors[ImGuiCol_ButtonActive]          = ImVec4(0.00f, 0.478f, 0.80f, 1.00f);

    colors[ImGuiCol_Header]                = ImVec4(0.055f, 0.388f, 0.612f, 0.55f);
    colors[ImGuiCol_HeaderHovered]         = ImVec4(0.055f, 0.388f, 0.612f, 0.85f);
    colors[ImGuiCol_HeaderActive]          = ImVec4(0.00f, 0.478f, 0.80f, 1.00f);

    colors[ImGuiCol_Tab]                   = ImVec4(0.176f, 0.176f, 0.188f, 1.00f);
    colors[ImGuiCol_TabHovered]            = ImVec4(0.00f, 0.478f, 0.80f, 0.85f);
    colors[ImGuiCol_TabActive]             = ImVec4(0.055f, 0.388f, 0.612f, 1.00f);
    colors[ImGuiCol_TabUnfocused]          = ImVec4(0.145f, 0.145f, 0.149f, 1.00f);
    colors[ImGuiCol_TabUnfocusedActive]    = ImVec4(0.176f, 0.176f, 0.188f, 1.00f);
}

} // namespace SpaceEngine::Editor