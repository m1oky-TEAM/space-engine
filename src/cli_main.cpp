// File: src/cli_main.cpp
#include "../Engine/API/SpaceEngineCAPI.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

struct EngineGuard {
    SEEngineHandle* handle = nullptr;
    explicit EngineGuard(const char* cfgDir = nullptr) : handle(se_engine_create(cfgDir)) {}
    ~EngineGuard() { if (handle) se_engine_destroy(handle); }
    EngineGuard(const EngineGuard&) = delete;
    EngineGuard& operator=(const EngineGuard&) = delete;
};

void PrintUsage() {
    std::cout
        << "Space Engine Studio CLI\n"
        << "Usage:\n"
        << "  space_engine_cli --dump-ai-context\n"
        << "  space_engine_cli create-web <name> <parentDir> [--width 1920] [--height 1080] [--fps 60]\n"
        << "  space_engine_cli build-audio <projectDir> [--fps 60] [--provider auto|local|f5-tts|fish-speech|silero|piper|edge-tts|elevenlabs]\n"
        << "  space_engine_cli mix-audio <projectDir> [--fps 60]\n"
        << "  space_engine_cli qa-capture <projectDir> [--step 5] [--no-contact-sheet] [--cleanup]\n"
        << "  space_engine_cli export-mp4 <projectDir> <output.mp4> [--width 1920] [--height 1080] [--fps 60] [--bitrate 12000] [--workers 0]\n";
}

int DumpAiContext() {
    char stdPath[512]{};
    if (se_locate_studio_asset("AI_ANIMATION_STANDARD.md", stdPath, sizeof(stdPath)) != SE_OK) {
        std::cerr << "[ERROR] AI_ANIMATION_STANDARD.md not found in studio assets.\n";
        return 1;
    }
    std::ifstream ifs(stdPath, std::ios::binary);
    if (!ifs.is_open()) {
        std::cerr << "[ERROR] Cannot open " << stdPath << "\n";
        return 1;
    }
    std::cout << ifs.rdbuf() << "\n";

    char sdkPath[512]{};
    if (se_locate_studio_asset("assets/web_studio/sdk/space_anim.js", sdkPath, sizeof(sdkPath)) == SE_OK) {
        std::cout << "\n---\nResolved SDK Path: " << sdkPath << "\n";
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    if (argc < 2) {
        PrintUsage();
        return 1;
    }

    const std::string cmd = argv[1];
    if (cmd == "--help" || cmd == "-h") {
        PrintUsage();
        return 0;
    }
    if (cmd == "--dump-ai-context") {
        return DumpAiContext();
    }

    EngineGuard eng;
    if (!eng.handle) {
        std::cerr << "[ERROR] Failed to initialize space_engine_core.\n";
        return 1;
    }

    if (cmd == "create-web") {
        if (argc < 4) {
            std::cerr << "[ERROR] create-web requires <name> <parentDir>\n";
            return 1;
        }
        std::string name = argv[2];
        std::string dir = argv[3];
        int width = 1920, height = 1080, fps = 60;
        for (int i = 4; i + 1 < argc; i += 2) {
            std::string flag = argv[i];
            if (flag == "--width") width = std::atoi(argv[i + 1]);
            else if (flag == "--height") height = std::atoi(argv[i + 1]);
            else if (flag == "--fps") fps = std::atoi(argv[i + 1]);
        }
        SEProjectCreateParams p{};
        p.name = name.c_str();
        p.directoryPath = dir.c_str();
        p.templateType = SE_TEMPLATE_WEB_ANIM;
        p.platform = SE_PLATFORM_VIDEO;
        p.targetWidth = width;
        p.targetHeight = height;
        p.targetFps = fps;
        SEProjectInfo info{};
        if (se_project_create(eng.handle, &p, &info) != SE_OK) {
            std::cerr << "[ERROR] " << se_get_last_error(eng.handle) << "\n";
            return 2;
        }
        std::cout << "[OK] Created Web Animation Studio project at: " << info.rootPath << "\n";
        std::cout << "     Entry: " << info.webEntryFilePath << "\n";
        return 0;
    }

    if (cmd == "mix-audio" || cmd == "build-audio") {
        if (argc < 3) {
            std::cerr << "[ERROR] " << cmd << " requires <projectDir>\n";
            return 1;
        }
        std::string dir = argv[2];
        int fps = 60;
        std::string provider;
        for (int i = 3; i + 1 < argc; i += 2) {
            std::string flag = argv[i];
            if (flag == "--fps") fps = std::atoi(argv[i + 1]);
            else if (flag == "--provider") provider = argv[i + 1];
        }
        SEAudioMixReport rep{};
        SEStatus st = (cmd == "mix-audio")
            ? se_audio_mix_project(eng.handle, dir.c_str(), fps, &rep)
            : se_web_build_audio(eng.handle, dir.c_str(), fps, provider.c_str(), &rep);
        if (st != SE_OK) {
            std::cerr << "[ERROR] " << se_get_last_error(eng.handle) << "\n";
            return 3;
        }
        std::cout << "[OK] Audio & Lip-Sync built: duration=" << rep.totalDurationSec
                  << "s, voices=" << rep.voiceLineCount
                  << ", lipSyncFrames=" << rep.lipSyncFrameCount
                  << ", masterRMS=" << rep.masterRms
                  << ", masterPeak=" << rep.masterPeak << "\n";
        return 0;
    }

    if (cmd == "qa-capture") {
        if (argc < 3) {
            std::cerr << "[ERROR] qa-capture requires <projectDir>\n";
            return 1;
        }
        std::string dir = argv[2];
        int step = 5;
        int contactSheet = 1;
        int cleanup = 0;
        for (int i = 3; i < argc; ++i) {
            std::string flag = argv[i];
            if (flag == "--step" && i + 1 < argc) {
                step = std::atoi(argv[++i]);
            } else if (flag == "--no-contact-sheet") {
                contactSheet = 0;
            } else if (flag == "--cleanup") {
                cleanup = 1;
            }
        }
        SEWebQAReport rep{};
        SEStatus st = se_web_qa_capture(eng.handle, dir.c_str(), step, contactSheet, cleanup, &rep);
        std::cout << "QA Summary: " << rep.summary << "\n";
        std::cout << "  Captured Frames: " << rep.capturedFrames
                  << " | Contact Sheets: " << rep.contactSheetCount
                  << " | JS Errors: " << rep.jsErrorCount
                  << " | NaN: " << rep.nanDetected
                  << " | Audio Valid: " << rep.audioValid
                  << " | Subtitle Overlaps: " << rep.subtitleOverlapCount << "\n";
        if (rep.outputDir[0] != '\0') {
            std::cout << "  Output Dir: " << rep.outputDir << "\n";
        }
        if (st != SE_OK || !rep.passed) {
            std::cerr << "[FAIL] " << se_get_last_error(eng.handle) << "\n";
            return 4;
        }
        std::cout << "[PASS] QA checks passed.\n";
        return 0;
    }

    if (cmd == "export-mp4") {
        if (argc < 4) {
            std::cerr << "[ERROR] export-mp4 requires <projectDir> <output.mp4>\n";
            return 1;
        }
        std::string dir = argv[2];
        std::string outMp4 = argv[3];
        int width = 1920, height = 1080, fps = 60, bitrate = 12000, workers = 0;
        for (int i = 4; i + 1 < argc; i += 2) {
            std::string flag = argv[i];
            if (flag == "--width") width = std::atoi(argv[i + 1]);
            else if (flag == "--height") height = std::atoi(argv[i + 1]);
            else if (flag == "--fps") fps = std::atoi(argv[i + 1]);
            else if (flag == "--bitrate") bitrate = std::atoi(argv[i + 1]);
            else if (flag == "--workers") workers = std::atoi(argv[i + 1]);
        }
        SEStatus st = se_web_export_mp4_ex(eng.handle, dir.c_str(), outMp4.c_str(), width, height, fps, bitrate, workers);
        if (st != SE_OK) {
            std::cerr << "[ERROR] " << se_get_last_error(eng.handle) << "\n";
            return 5;
        }
        std::cout << "[OK] Exported MP4: " << outMp4 << "\n";
        return 0;
    }

    std::cerr << "[ERROR] Unknown command: " << cmd << "\n";
    PrintUsage();
    return 1;
}
