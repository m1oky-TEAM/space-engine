// File: src/Project/CppProjectBuilder.cpp
#include "CppProjectBuilder.hpp"
#include "ProjectManager.hpp"
#include "../../include/space_script_api.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace SpaceEngine::Project {

namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

void EmitLog(SEBuildLogCallback cb, void* ud, const std::string& line) {
    if (cb) {
        cb(line.c_str(), ud);
    }
}

std::string PathToUtf8(const fs::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

fs::path Utf8ToPath(const std::string& s) {
    return fs::path(reinterpret_cast<const char8_t*>(s.data()),
                    reinterpret_cast<const char8_t*>(s.data() + s.size()));
}

std::string SanitizeTargetName(const std::string& raw) {
    std::string out;
    for (unsigned char c : raw) {
        if (std::isalnum(c) || c == '_') out.push_back(static_cast<char>(c));
        else if (c == ' ' || c == '-') out.push_back('_');
    }
    if (out.empty() || std::isdigit(static_cast<unsigned char>(out[0]))) {
        out = "SpaceApp_" + out;
    }
    return out;
}

std::string EscapeCMakePath(const fs::path& p) {
    std::string s = PathToUtf8(p);
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

fs::path GetCurrentModuleDirectory() {
#ifdef _WIN32
    HMODULE hm = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&GetCurrentModuleDirectory), &hm)) {
        wchar_t buf[MAX_PATH * 2]{};
        DWORD n = GetModuleFileNameW(hm, buf, static_cast<DWORD>(std::size(buf)));
        if (n > 0) return fs::path(buf).parent_path();
    }
    wchar_t exeBuf[MAX_PATH * 2]{};
    GetModuleFileNameW(nullptr, exeBuf, static_cast<DWORD>(std::size(exeBuf)));
    return fs::path(exeBuf).parent_path();
#else
    std::error_code ec;
    auto exe = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::current_path() : exe.parent_path();
#endif
}

struct RuntimeSdkPaths {
    fs::path engineIncludeDir; // contains API/SpaceRuntimeCAPI.h
    fs::path runtimeLibPath;   // space_runtime.lib (Win) or libspace_runtime.so (Linux)
    fs::path runtimeDllPath;   // space_runtime.dll (Win) or libspace_runtime.so (Linux)
    fs::path studioAssetsDir;  // contains shaders/
};

bool LocateRuntimeSdk(RuntimeSdkPaths& out, std::string& outError) {
    std::error_code ec;
    fs::path modDir = GetCurrentModuleDirectory();
    fs::path cwd = fs::current_path(ec);

    std::vector<fs::path> binCandidates = {
        modDir,
        cwd / "build-qt",
        cwd / "build-qt" / "Release",
        modDir.parent_path(),
        modDir / "Release"
    };

#ifdef _WIN32
    const char* libName = "space_runtime.lib";
    const char* dllName = "space_runtime.dll";
#else
    const char* libName = "libspace_runtime.so";
    const char* dllName = "libspace_runtime.so";
#endif

    for (const auto& dir : binCandidates) {
        if (dir.empty()) continue;
        fs::path libP = dir / libName;
        fs::path dllP = dir / dllName;
        if (fs::exists(libP, ec) && fs::exists(dllP, ec)) {
            out.runtimeLibPath = fs::weakly_canonical(libP, ec);
            out.runtimeDllPath = fs::weakly_canonical(dllP, ec);
            break;
        }
    }
    if (out.runtimeLibPath.empty() || out.runtimeDllPath.empty()) {
        outError = std::string("Cannot locate ") + libName + " / " + dllName +
                   " near studio binaries. Build target 'space_runtime' first.";
        return false;
    }

    std::vector<fs::path> rootCandidates = {
        cwd,
        modDir,
        modDir.parent_path(),
        modDir.parent_path().parent_path()
    };
    for (const auto& r : rootCandidates) {
        if (r.empty()) continue;
        if (fs::exists(r / "Engine" / "API" / "SpaceRuntimeCAPI.h", ec)) {
            out.engineIncludeDir = fs::weakly_canonical(r / "Engine", ec);
            if (fs::exists(r / "assets", ec)) {
                out.studioAssetsDir = fs::weakly_canonical(r / "assets", ec);
            }
            break;
        }
    }
    if (out.engineIncludeDir.empty()) {
        outError = "Cannot locate Engine/API/SpaceRuntimeCAPI.h header directory.";
        return false;
    }
    return true;
}

int RunCommandStreaming(const std::string& commandLine, SEBuildLogCallback logCb, void* userData, std::string& outTail) {
    outTail.clear();
#ifdef _WIN32
    std::string fullCmd = "cmd /c \"" + commandLine + " 2>&1\"";
    FILE* pipe = _popen(fullCmd.c_str(), "r");
#else
    std::string fullCmd = commandLine + " 2>&1";
    FILE* pipe = popen(fullCmd.c_str(), "r");
#endif
    if (!pipe) {
        outTail = "Failed to spawn build process: " + commandLine;
        return -1;
    }

    char buf[512];
    std::vector<std::string> lastLines;
    while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
            line.pop_back();
        }
        EmitLog(logCb, userData, line);
        if (!line.empty()) {
            lastLines.push_back(line);
            if (lastLines.size() > 12) lastLines.erase(lastLines.begin());
        }
    }
#ifdef _WIN32
    int exitCode = _pclose(pipe);
#else
    int exitCode = pclose(pipe);
#endif
    for (const auto& l : lastLines) {
        if (!outTail.empty()) outTail += "\n";
        outTail += l;
    }
    return exitCode;
}

#ifdef _WIN32
std::string FindExecutableOnPathOrKnown(const std::string& exeName, const std::vector<fs::path>& extraCandidates) {
    std::error_code ec;
    // Check PATH via SearchPathA
    char found[MAX_PATH * 2]{};
    if (SearchPathA(nullptr, exeName.c_str(), nullptr, static_cast<DWORD>(sizeof(found)), found, nullptr) > 0) {
        return std::string(found);
    }
    for (const auto& c : extraCandidates) {
        if (fs::exists(c, ec)) return PathToUtf8(c);
    }
    return {};
}

std::string FindVcvars64Bat() {
    std::error_code ec;
    // 1. Try vswhere.exe
    fs::path vswhere = "C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe";
    if (fs::exists(vswhere, ec)) {
        std::string cmd = "\"" + PathToUtf8(vswhere) + "\" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath";
        FILE* p = _popen(cmd.c_str(), "r");
        if (p) {
            char line[512]{};
            if (std::fgets(line, sizeof(line), p)) {
                std::string inst(line);
                while (!inst.empty() && (inst.back() == '\r' || inst.back() == '\n')) inst.pop_back();
                fs::path bat = fs::path(inst) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat";
                if (fs::exists(bat, ec)) {
                    _pclose(p);
                    return PathToUtf8(bat);
                }
            }
            _pclose(p);
        }
    }
    // 2. Known Visual Studio installation roots (VS 18 / 2022 / BuildTools)
    const std::vector<fs::path> roots = {
        "C:/Program Files/Microsoft Visual Studio/18/Professional/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files/Microsoft Visual Studio/18/Community/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files/Microsoft Visual Studio/18/Enterprise/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files/Microsoft Visual Studio/2022/Professional/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files/Microsoft Visual Studio/2022/BuildTools/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
    };
    for (const auto& b : roots) {
        if (fs::exists(b, ec)) return PathToUtf8(b);
    }
    return {};
}
#endif

std::string GenerateMainCppSource(const std::string& appTitle, int defaultW, int defaultH) {
    std::ostringstream oss;
    oss << R"(// Auto-generated by Space Engine Studio C++ Project Builder
// Standalone native C++20 executable (links space_runtime — zero Qt/editor dependency)
#include "API/SpaceRuntimeCAPI.h"
#include "generated_scripts_registry.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <GL/gl.h>

#define WGL_CONTEXT_MAJOR_VERSION_ARB    0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB    0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB     0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001
typedef HGLRC (WINAPI *PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
#endif

namespace {

bool SaveRgbaToBmp(const std::string& path, const std::vector<std::uint8_t>& rgbaTopDown, std::uint32_t w, std::uint32_t h) {
    const std::uint32_t rowStride = (w * 3u + 3u) & ~3u;
    const std::uint32_t imgBytes = rowStride * h;
    const std::uint32_t fileSize = 54u + imgBytes;

    std::uint8_t hdr[54]{};
    hdr[0] = 'B'; hdr[1] = 'M';
    std::memcpy(hdr + 2, &fileSize, 4);
    std::uint32_t off = 54u;
    std::memcpy(hdr + 10, &off, 4);
    std::uint32_t dib = 40u;
    std::memcpy(hdr + 14, &dib, 4);
    std::int32_t iw = static_cast<std::int32_t>(w);
    std::int32_t ih = static_cast<std::int32_t>(h);
    std::memcpy(hdr + 18, &iw, 4);
    std::memcpy(hdr + 22, &ih, 4);
    std::uint16_t planes = 1, bpp = 24;
    std::memcpy(hdr + 26, &planes, 2);
    std::memcpy(hdr + 28, &bpp, 2);
    std::memcpy(hdr + 34, &imgBytes, 4);

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs.is_open()) return false;
    ofs.write(reinterpret_cast<const char*>(hdr), 54);
    std::vector<std::uint8_t> row(rowStride, 0);
    for (int y = static_cast<int>(h) - 1; y >= 0; --y) {
        const std::uint8_t* src = rgbaTopDown.data() + static_cast<std::size_t>(y) * w * 4;
        for (std::uint32_t x = 0; x < w; ++x) {
            row[x * 3 + 0] = src[x * 4 + 2];
            row[x * 3 + 1] = src[x * 4 + 1];
            row[x * 3 + 2] = src[x * 4 + 0];
        }
        ofs.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(rowStride));
    }
    return ofs.good();
}

#ifdef _WIN32
struct AppWindowState {
    int width = )" << defaultW << R"(;
    int height = )" << defaultH << R"(;
    bool running = true;
    bool rmbDown = false;
    bool mmbDown = false;
    bool simPlaying = true;
    float lastMouseX = 0.0f;
    float lastMouseY = 0.0f;
    float deltaMouseX = 0.0f;
    float deltaMouseY = 0.0f;
    float wheelDelta = 0.0f;
    SERenderQuality quality = SE_QUALITY_HIGH;
};

static void* WglProcLoader(const char* name, void*) {
    void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
    if (!p || p == reinterpret_cast<void*>(0x1) || p == reinterpret_cast<void*>(0x2) ||
        p == reinterpret_cast<void*>(0x3) || p == reinterpret_cast<void*>(-1)) {
        HMODULE mod = GetModuleHandleA("opengl32.dll");
        if (mod) p = reinterpret_cast<void*>(GetProcAddress(mod, name));
    }
    return p;
}

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<AppWindowState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CLOSE:
        case WM_DESTROY:
            if (st) st->running = false;
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            if (st) {
                st->width = std::max(64, static_cast<int>(LOWORD(lp)));
                st->height = std::max(64, static_cast<int>(HIWORD(lp)));
            }
            return 0;
        case WM_RBUTTONDOWN:
            if (st) {
                st->rmbDown = true;
                st->lastMouseX = static_cast<float>(GET_X_LPARAM(lp));
                st->lastMouseY = static_cast<float>(GET_Y_LPARAM(lp));
                SetCapture(hwnd);
            }
            return 0;
        case WM_RBUTTONUP:
            if (st) { st->rmbDown = false; ReleaseCapture(); }
            return 0;
        case WM_MBUTTONDOWN:
            if (st) {
                st->mmbDown = true;
                st->lastMouseX = static_cast<float>(GET_X_LPARAM(lp));
                st->lastMouseY = static_cast<float>(GET_Y_LPARAM(lp));
                SetCapture(hwnd);
            }
            return 0;
        case WM_MBUTTONUP:
            if (st) { st->mmbDown = false; ReleaseCapture(); }
            return 0;
        case WM_MOUSEMOVE:
            if (st && (st->rmbDown || st->mmbDown)) {
                float mx = static_cast<float>(GET_X_LPARAM(lp));
                float my = static_cast<float>(GET_Y_LPARAM(lp));
                st->deltaMouseX += (mx - st->lastMouseX);
                st->deltaMouseY += (my - st->lastMouseY);
                st->lastMouseX = mx;
                st->lastMouseY = my;
            }
            return 0;
        case WM_MOUSEWHEEL:
            if (st) {
                st->wheelDelta += static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / 120.0f;
            }
            return 0;
        case WM_KEYDOWN:
            if (st) {
                if (wp == VK_ESCAPE) { st->running = false; PostQuitMessage(0); }
                else if (wp == VK_SPACE) { st->simPlaying = !st->simPlaying; }
                else if (wp == '1') { st->quality = SE_QUALITY_LOW; }
                else if (wp == '2') { st->quality = SE_QUALITY_MEDIUM; }
                else if (wp == '3') { st->quality = SE_QUALITY_HIGH; }
            }
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}
#endif

} // namespace

int main(int argc, char** argv) {
    int maxFrames = 0; // 0 = run interactively until closed
    std::string screenshotPath;
    bool headlessServer = false;
    uint16_t serverPort = 27015;
    int serverTickRate = 60;
    std::string connectIp;
    uint16_t connectPort = 27015;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--frames" && i + 1 < argc) maxFrames = std::atoi(argv[++i]);
        else if (arg == "--screenshot" && i + 1 < argc) screenshotPath = argv[++i];
        else if (arg == "--server") headlessServer = true;
        else if (arg == "--port" && i + 1 < argc) serverPort = static_cast<uint16_t>(std::atoi(argv[++i]));
        else if (arg == "--tickrate" && i + 1 < argc) serverTickRate = std::clamp(std::atoi(argv[++i]), 10, 120);
        else if (arg == "--connect" && i + 2 < argc) {
            connectIp = argv[++i];
            connectPort = static_cast<uint16_t>(std::atoi(argv[++i]));
        }
    }

#ifdef _WIN32
    wchar_t exePath[MAX_PATH * 2]{};
    GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(std::size(exePath)));
    std::filesystem::path exeDir = std::filesystem::path(exePath).parent_path();
    auto u8Dir = exeDir.u8string();
    std::string projectDir(reinterpret_cast<const char*>(u8Dir.data()), u8Dir.size());

    // Headless Authoritative Dedicated Server mode (zero window / zero GPU needed!)
    if (headlessServer) {
        SERuntimeHandle* rt = sr_create();
        SEProjectInfo info{};
        if (!rt || sr_load_project(rt, projectDir.c_str(), &info) != SE_OK) {
            std::fprintf(stderr, "[Server ERROR] %s\n", rt ? sr_get_last_error(rt) : "sr_create failed");
            if (rt) sr_destroy(rt);
            return 2;
        }
        if (sr_net_start_server(rt, serverPort, 32, static_cast<uint32_t>(serverTickRate)) != SE_OK) {
            std::fprintf(stderr, "[Server ERROR] %s\n", sr_get_last_error(rt));
            sr_destroy(rt);
            return 3;
        }
        std::vector<SpaceStaticScriptBinding> staticScripts;
        SpaceRegisterAllStaticScripts(staticScripts);
        const SEScriptHostAPI* sApi = sr_get_script_host_api(rt);
        SEScriptContext* sCtx = sr_get_script_context(rt);
        for (auto& sc : staticScripts) {
            if (sc.init) sc.init(sApi, sCtx);
            if (sc.onStart) sc.onStart(sc.entityId);
        }
        std::printf("[Standalone Server] Hosting '%s' on UDP :%u (%d Hz)\n", info.name, serverPort, serverTickRate);
        const float dt = 1.0f / static_cast<float>(serverTickRate);
        int ticks = 0;
        while (maxFrames == 0 || ticks < maxFrames) {
            sr_net_poll(rt, dt);
            for (auto& sc : staticScripts) {
                if (sc.onUpdate) sc.onUpdate(sc.entityId, dt);
                if (sc.onFixed) sc.onFixed(sc.entityId, dt);
            }
            ++ticks;
            std::this_thread::sleep_for(std::chrono::milliseconds(1000 / serverTickRate));
        }
        for (auto& sc : staticScripts) { if (sc.onDestroy) sc.onDestroy(sc.entityId); }
        sr_net_stop(rt);
        sr_destroy(rt);
        return 0;
    }

    AppWindowState state;
    WNDCLASSW wc{};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = L"SpaceEngineStandaloneWnd";
    RegisterClassW(&wc);

    RECT rc{0, 0, state.width, state.height};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L")" << appTitle << R"(",
                                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                rc.right - rc.left, rc.bottom - rc.top,
                                nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) {
        std::fprintf(stderr, "[ERROR] Failed to create Win32 window.\n");
        return 1;
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    if (maxFrames == 0) {
        ShowWindow(hwnd, SW_SHOW);
    }

    HDC hdc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    int pf = ChoosePixelFormat(hdc, &pfd);
    SetPixelFormat(hdc, pf, &pfd);

    HGLRC legacy = wglCreateContext(hdc);
    wglMakeCurrent(hdc, legacy);
    auto createAttribs = reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARBPROC>(wglGetProcAddress("wglCreateContextAttribsARB"));
    HGLRC glrc = legacy;
    if (createAttribs) {
        const int attribs[] = {
            WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
            WGL_CONTEXT_MINOR_VERSION_ARB, 3,
            WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
            0
        };
        HGLRC core = createAttribs(hdc, nullptr, attribs);
        if (core) {
            wglMakeCurrent(hdc, core);
            wglDeleteContext(legacy);
            glrc = core;
        }
    }

    SERuntimeHandle* rt = sr_create();
    if (!rt) {
        std::fprintf(stderr, "[ERROR] sr_create failed.\n");
        return 2;
    }

    SEProjectInfo info{};
    if (sr_load_project(rt, projectDir.c_str(), &info) != SE_OK) {
        std::fprintf(stderr, "[ERROR] sr_load_project failed: %s\n", sr_get_last_error(rt));
        sr_destroy(rt);
        return 3;
    }

    if (sr_gpu_init(rt, WglProcLoader, nullptr) != SE_OK) {
        std::fprintf(stderr, "[ERROR] sr_gpu_init failed: %s\n", sr_get_last_error(rt));
        sr_destroy(rt);
        return 4;
    }

    if (!connectIp.empty()) {
        if (sr_net_connect_client(rt, connectIp.c_str(), connectPort) != SE_OK) {
            std::fprintf(stderr, "[Client ERROR] Failed to connect to %s:%u: %s\n",
                         connectIp.c_str(), connectPort, sr_get_last_error(rt));
        } else {
            std::printf("[Standalone Client] Connecting to %s:%u...\n", connectIp.c_str(), connectPort);
        }
    }

    sr_resize(rt, static_cast<uint32_t>(state.width), static_cast<uint32_t>(state.height));

    // Initialize statically compiled C++ scripts directly inside the standalone binary
    std::vector<SpaceStaticScriptBinding> staticScripts;
    SpaceRegisterAllStaticScripts(staticScripts);
    const SEScriptHostAPI* scriptApi = sr_get_script_host_api(rt);
    SEScriptContext* scriptCtx = sr_get_script_context(rt);
    for (auto& sc : staticScripts) {
        if (sc.init) sc.init(scriptApi, scriptCtx);
        if (sc.onStart) sc.onStart(sc.entityId);
    }

    auto lastTime = std::chrono::steady_clock::now();
    int renderedFrames = 0;

    while (state.running) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!state.running) break;

        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - lastTime).count();
        lastTime = now;
        dt = std::clamp(dt, 1.0f / 240.0f, 0.05f);
        if (maxFrames > 0) dt = 1.0f / 60.0f;

        SECameraInput camIn{};
        camIn.dt = dt;
        camIn.mouseDeltaX = state.deltaMouseX;
        camIn.mouseDeltaY = state.deltaMouseY;
        camIn.wheelDelta = state.wheelDelta;
        camIn.rmbDown = state.rmbDown ? 1 : 0;
        camIn.mmbDown = state.mmbDown ? 1 : 0;
        camIn.keyW = (GetAsyncKeyState('W') & 0x8000) ? 1 : 0;
        camIn.keyA = (GetAsyncKeyState('A') & 0x8000) ? 1 : 0;
        camIn.keyS = (GetAsyncKeyState('S') & 0x8000) ? 1 : 0;
        camIn.keyD = (GetAsyncKeyState('D') & 0x8000) ? 1 : 0;
        camIn.keyQ = (GetAsyncKeyState('Q') & 0x8000) ? 1 : 0;
        camIn.keyE = (GetAsyncKeyState('E') & 0x8000) ? 1 : 0;
        camIn.keyShift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 1 : 0;
        camIn.viewportHovered = 1;
        camIn.viewportFocused = 1;
        state.deltaMouseX = 0.0f;
        state.deltaMouseY = 0.0f;
        state.wheelDelta = 0.0f;

        if (state.simPlaying) {
            for (auto& sc : staticScripts) {
                if (sc.onUpdate) sc.onUpdate(sc.entityId, dt);
                if (sc.onFixed) sc.onFixed(sc.entityId, 1.0f / 60.0f);
            }
        }

        sr_set_quality(rt, state.quality);
        sr_set_sim_playing(rt, state.simPlaying ? 1 : 0);
        sr_update_camera(rt, &camIn);
        sr_step_and_render(rt, 0, static_cast<uint32_t>(state.width), static_cast<uint32_t>(state.height), dt);
        SwapBuffers(hdc);
        ++renderedFrames;

        if (maxFrames > 0 && renderedFrames >= maxFrames) {
            break;
        }
    }

    for (auto& sc : staticScripts) {
        if (scriptApi && scriptCtx) {
            SEScriptVec3 pos{}, rot{};
            scriptApi->GetPosition(scriptCtx, sc.entityId, &pos);
            scriptApi->GetRotation(scriptCtx, sc.entityId, &rot);
            std::printf("[StandaloneScript] Entity=%llu Pos=(%.2f,%.2f,%.2f) Rot=(%.2f,%.2f,%.2f)\n",
                        static_cast<unsigned long long>(sc.entityId), pos.x, pos.y, pos.z, rot.x, rot.y, rot.z);
        }
        if (sc.onDestroy) sc.onDestroy(sc.entityId);
    }

    SERenderStats stats{};
    sr_get_render_stats(rt, &stats);
    std::printf("[Standalone] Project='%s' | GL='%s' | %ux%u | Parts=%u (Culled=%u) | Lights=%u | Draws=%u | %s | Frames=%d\n",
                info.name, stats.glRenderer, stats.viewportWidth, stats.viewportHeight,
                stats.partCount, stats.culledPartCount, stats.lightCount, stats.drawCalls,
                stats.renderSummary, renderedFrames);

    if (!screenshotPath.empty()) {
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(stats.viewportWidth) * stats.viewportHeight * 4);
        std::uint32_t cw = 0, ch = 0;
        if (sr_capture_rgba(rt, rgba.data(), rgba.size(), &cw, &ch) == SE_OK) {
            if (SaveRgbaToBmp(screenshotPath, rgba, cw, ch)) {
                std::printf("[Standalone] Saved screenshot: %s (%ux%u)\n", screenshotPath.c_str(), cw, ch);
            }
        }
    }

    sr_gpu_shutdown(rt);
    sr_destroy(rt);
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(glrc);
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
    return 0;
#else
    std::fprintf(stderr, "[ERROR] Linux X11/GLX standalone window host requires X11/GLX.\n");
    return 1;
#endif
}
)";
    return oss.str();
}

} // namespace

SEStatus CppProjectBuilder::BuildStandaloneExecutable(const std::string& projectDirUtf8,
                                                      const std::string& outputDirOverrideUtf8,
                                                      SEBuildLogCallback logCb,
                                                      void* userData,
                                                      std::string& outExePathUtf8,
                                                      std::string& outError) {
    outExePathUtf8.clear();
    outError.clear();

    if (projectDirUtf8.empty()) {
        outError = "Project directory path is empty.";
        return SE_ERR_INVALID_ARG;
    }

    EmitLog(logCb, userData, "[SpaceEngine C++ Builder] Validating project...");
    ProjectManager pm;
    ProjectConfig cfg;
    std::shared_ptr<Scene::DataModelRoot> scene;
    SEStatus st = pm.OpenProject(projectDirUtf8, cfg, scene, outError);
    if (st != SE_OK) {
        EmitLog(logCb, userData, "[ERROR] " + outError);
        return st;
    }

    RuntimeSdkPaths sdk;
    if (!LocateRuntimeSdk(sdk, outError)) {
        EmitLog(logCb, userData, "[ERROR] " + outError);
        return SE_ERR_NOT_FOUND;
    }
    EmitLog(logCb, userData, "[SpaceEngine C++ Builder] Runtime SDK: " + PathToUtf8(sdk.runtimeDllPath));

    std::error_code ec;
    fs::path projectRoot = cfg.rootPath;
    fs::path exportRoot = outputDirOverrideUtf8.empty() ? (projectRoot / "build_export") : Utf8ToPath(outputDirOverrideUtf8);
    fs::path buildDir = exportRoot / "cmake_build";
    fs::path distDir = exportRoot / "dist";

    fs::create_directories(exportRoot, ec);
    fs::create_directories(buildDir, ec);
    fs::create_directories(distDir / "scenes", ec);
    if (ec) {
        outError = "Failed to create build_export directories: " + ec.message();
        EmitLog(logCb, userData, "[ERROR] " + outError);
        return SE_ERR_IO;
    }

    const std::string targetName = SanitizeTargetName(cfg.name);
    const int winW = std::clamp(cfg.targetWidth, 640, 3840);
    const int winH = std::clamp(cfg.targetHeight, 480, 2160);

    // 1. Write generated_game_main.cpp
    {
        fs::path mainPath = exportRoot / "generated_game_main.cpp";
        std::ofstream ofs(mainPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            outError = "Failed to write " + PathToUtf8(mainPath);
            return SE_ERR_IO;
        }
        ofs << GenerateMainCppSource(cfg.name, winW, winH);
    }

    // 1b. Collect attached C++ scripts and emit static script wrapper units
    std::vector<std::string> extraCppSources;
    {
        fs::path regHdr = exportRoot / "generated_scripts_registry.hpp";
        std::ofstream hfs(regHdr, std::ios::binary | std::ios::trunc);
        hfs << "#pragma once\n"
            << "#include <space_script_api.h>\n"
            << "#include <vector>\n\n"
            << "struct SpaceStaticScriptBinding {\n"
            << "    uint64_t entityId = 0;\n"
            << "    SEScriptInitFn init = nullptr;\n"
            << "    SEScriptOnStartFn onStart = nullptr;\n"
            << "    SEScriptOnUpdateFn onUpdate = nullptr;\n"
            << "    SEScriptOnFixedUpdateFn onFixed = nullptr;\n"
            << "    SEScriptOnDestroyFn onDestroy = nullptr;\n"
            << "};\n\n"
            << "void SpaceRegisterAllStaticScripts(std::vector<SpaceStaticScriptBinding>& out);\n";

        std::ostringstream regDecls;
        std::ostringstream regCalls;
        int scriptIdx = 0;

        if (scene && scene->workspace()) {
            for (const auto& ch : scene->workspace()->children()) {
                auto part = std::dynamic_pointer_cast<Scene::PartInstance>(ch);
                if (!part || !part->scriptEnabled() || part->scriptLanguage() != SE_SCRIPT_CPP || part->scriptPath().empty()) {
                    continue;
                }
                fs::path rel = Utf8ToPath(part->scriptPath());
                fs::path abs = rel.is_absolute() ? rel : (projectRoot / rel);
                if (!fs::exists(abs, ec)) {
                    EmitLog(logCb, userData, "[WARN] Skipping missing C++ script: " + PathToUtf8(abs));
                    continue;
                }
                ++scriptIdx;
                std::string unitFile = "script_unit_" + std::to_string(scriptIdx) + ".cpp";
                fs::path unitPath = exportRoot / unitFile;
                std::ofstream ufs(unitPath, std::ios::binary | std::ios::trunc);
                ufs << "#define SPACE_SCRIPT_STATIC_UNIT 1\n"
                    << "#include \"generated_scripts_registry.hpp\"\n"
                    << "#include \"" << EscapeCMakePath(fs::weakly_canonical(abs, ec)) << "\"\n\n"
                    << "SpaceStaticScriptBinding SpaceMakeStaticScript_" << scriptIdx << "(uint64_t entityId) {\n"
                    << "    return SpaceStaticScriptBinding{ entityId, &SpaceScript_Init, &OnStart, &OnUpdate, &OnFixedUpdate, &OnDestroy };\n"
                    << "}\n";

                extraCppSources.push_back(unitFile);
                regDecls << "SpaceStaticScriptBinding SpaceMakeStaticScript_" << scriptIdx << "(uint64_t entityId);\n";
                regCalls << "    out.push_back(SpaceMakeStaticScript_" << scriptIdx << "(" << part->uuid() << "ULL));\n";
                EmitLog(logCb, userData, "[Scripts] Embedding native C++ script into binary: " + part->scriptPath());
            }
        }

        fs::path regCpp = exportRoot / "generated_scripts_registry.cpp";
        std::ofstream rfs(regCpp, std::ios::binary | std::ios::trunc);
        rfs << "#include \"generated_scripts_registry.hpp\"\n\n"
            << regDecls.str() << "\n"
            << "void SpaceRegisterAllStaticScripts(std::vector<SpaceStaticScriptBinding>& out) {\n"
            << "    (void)out;\n"
            << regCalls.str()
            << "}\n";
        extraCppSources.push_back("generated_scripts_registry.cpp");
    }

    // 2. Write standalone CMakeLists.txt
    {
        fs::path repoIncludeDir = sdk.engineIncludeDir.parent_path() / "include";
        fs::path cmakePath = exportRoot / "CMakeLists.txt";
        std::ofstream ofs(cmakePath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            outError = "Failed to write " + PathToUtf8(cmakePath);
            return SE_ERR_IO;
        }
        ofs << "cmake_minimum_required(VERSION 3.20)\n"
            << "project(" << targetName << " LANGUAGES CXX)\n"
            << "set(CMAKE_CXX_STANDARD 20)\n"
            << "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n"
            << "find_package(OpenGL REQUIRED)\n"
            << "add_executable(" << targetName << " generated_game_main.cpp";
        for (const auto& s : extraCppSources) {
            ofs << " " << s;
        }
        ofs << ")\n"
            << "target_include_directories(" << targetName << " PRIVATE \"" << EscapeCMakePath(sdk.engineIncludeDir) << "\" \"" << EscapeCMakePath(repoIncludeDir) << "\")\n"
            << "target_link_libraries(" << targetName << " PRIVATE \"" << EscapeCMakePath(sdk.runtimeLibPath) << "\" OpenGL::GL)\n"
            << "if(WIN32)\n"
            << "    target_link_libraries(" << targetName << " PRIVATE user32 gdi32)\n"
            << "endif()\n"
            << "if(MSVC)\n"
            << "    target_compile_options(" << targetName << " PRIVATE /O2 /W3 /utf-8 /EHsc)\n"
            << "else()\n"
            << "    target_compile_options(" << targetName << " PRIVATE -O2 -Wall)\n"
            << "endif()\n";
    }

    // 3. Detect local toolchain (CMake + MSVC/MinGW + Ninja)
#ifdef _WIN32
    std::string cmakeExe = FindExecutableOnPathOrKnown("cmake.exe", {
        "C:/Program Files/CMake/bin/cmake.exe",
        "C:/Program Files (x86)/CMake/bin/cmake.exe"
    });
    if (cmakeExe.empty()) {
        outError = "CMake (cmake.exe) was not found in PATH or standard installation folders. Install CMake 3.20+ to compile native C++ executables.";
        EmitLog(logCb, userData, "[ERROR] " + outError);
        return SE_ERR_EXTERNAL_TOOL;
    }

    std::string vcvarsBat = FindVcvars64Bat();
    std::string ninjaExe = FindExecutableOnPathOrKnown("ninja.exe", {});
    std::string gppExe = FindExecutableOnPathOrKnown("g++.exe", {});

    std::string configureCmd;
    std::string buildCmd;

    if (!vcvarsBat.empty()) {
        EmitLog(logCb, userData, "[Toolchain] Detected MSVC via: " + vcvarsBat);
        std::string genFlag = !ninjaExe.empty() ? "-G Ninja -DCMAKE_MAKE_PROGRAM=\"" + ninjaExe + "\"" : "";
        configureCmd = "call \"" + vcvarsBat + "\" >nul && \"" + cmakeExe + "\" -S \"" + PathToUtf8(exportRoot) +
                       "\" -B \"" + PathToUtf8(buildDir) + "\" " + genFlag + " -DCMAKE_BUILD_TYPE=Release";
        buildCmd = "call \"" + vcvarsBat + "\" >nul && \"" + cmakeExe + "\" --build \"" + PathToUtf8(buildDir) +
                   "\" --config Release --parallel";
    } else if (!gppExe.empty()) {
        EmitLog(logCb, userData, "[Toolchain] Detected MinGW g++ via: " + gppExe);
        std::string genFlag = !ninjaExe.empty() ? "-G Ninja" : "-G \"MinGW Makefiles\"";
        configureCmd = "\"" + cmakeExe + "\" -S \"" + PathToUtf8(exportRoot) + "\" -B \"" + PathToUtf8(buildDir) +
                       "\" " + genFlag + " -DCMAKE_BUILD_TYPE=Release";
        buildCmd = "\"" + cmakeExe + "\" --build \"" + PathToUtf8(buildDir) + "\" --config Release --parallel";
    } else {
        outError = "No C++ compiler toolchain detected (neither Visual Studio MSVC nor MinGW g++ found). Install Visual Studio C++ Build Tools or MinGW-w64.";
        EmitLog(logCb, userData, "[ERROR] " + outError);
        return SE_ERR_EXTERNAL_TOOL;
    }
#else
    std::string configureCmd = "cmake -S \"" + PathToUtf8(exportRoot) + "\" -B \"" + PathToUtf8(buildDir) + "\" -DCMAKE_BUILD_TYPE=Release";
    std::string buildCmd = "cmake --build \"" + PathToUtf8(buildDir) + "\" --config Release --parallel";
#endif

    EmitLog(logCb, userData, "[CMake] Configuring Release project...");
    std::string cmdTail;
    int rc = RunCommandStreaming(configureCmd, logCb, userData, cmdTail);
    if (rc != 0) {
        outError = "CMake configure failed (exit code " + std::to_string(rc) + "):\n" + cmdTail;
        EmitLog(logCb, userData, "[ERROR] " + outError);
        return SE_ERR_EXTERNAL_TOOL;
    }

    EmitLog(logCb, userData, "[Compiler] Building native C++ Release executable...");
    rc = RunCommandStreaming(buildCmd, logCb, userData, cmdTail);
    if (rc != 0) {
        outError = "C++ compilation failed (exit code " + std::to_string(rc) + "):\n" + cmdTail;
        EmitLog(logCb, userData, "[ERROR] " + outError);
        return SE_ERR_EXTERNAL_TOOL;
    }

    // 4. Locate compiled binary and package dist/
#ifdef _WIN32
    const std::string binFile = targetName + ".exe";
#else
    const std::string binFile = targetName;
#endif
    fs::path builtBin = buildDir / binFile;
    if (!fs::exists(builtBin, ec)) {
        builtBin = buildDir / "Release" / binFile;
    }
    if (!fs::exists(builtBin, ec)) {
        outError = "Build succeeded but output executable was not found at " + PathToUtf8(builtBin);
        EmitLog(logCb, userData, "[ERROR] " + outError);
        return SE_ERR_NOT_FOUND;
    }

    EmitLog(logCb, userData, "[Package] Copying executable, runtime DLL, scene, and assets to dist/...");
    fs::path distExe = distDir / binFile;
    fs::copy_file(builtBin, distExe, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        outError = "Failed to copy executable to dist/: " + ec.message();
        return SE_ERR_IO;
    }

    fs::copy_file(sdk.runtimeDllPath, distDir / sdk.runtimeDllPath.filename(), fs::copy_options::overwrite_existing, ec);
    fs::copy_file(cfg.projectFilePath, distDir / "project.sesproj.json", fs::copy_options::overwrite_existing, ec);
    fs::copy_file(cfg.sceneFilePath, distDir / "scenes" / "main.sesscene.json", fs::copy_options::overwrite_existing, ec);

    std::vector<std::string> packagedAssets;
    // Copy studio shaders
    if (!sdk.studioAssetsDir.empty() && fs::exists(sdk.studioAssetsDir / "shaders", ec)) {
        fs::create_directories(distDir / "assets" / "shaders", ec);
        fs::copy(sdk.studioAssetsDir / "shaders", distDir / "assets" / "shaders",
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        packagedAssets.push_back("assets/shaders/");
    }
    // Copy project-local assets (textures, normal maps, models)
    if (fs::exists(projectRoot / "assets", ec)) {
        fs::create_directories(distDir / "assets", ec);
        fs::copy(projectRoot / "assets", distDir / "assets",
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        packagedAssets.push_back("assets/");
    }

    // 5. Write asset_manifest.json
    json manifest = {
        {"projectName", cfg.name},
        {"executable", binFile},
        {"runtimeLibrary", PathToUtf8(sdk.runtimeDllPath.filename())},
        {"projectConfig", "project.sesproj.json"},
        {"startScene", "scenes/main.sesscene.json"},
        {"targetResolution", {winW, winH}},
        {"packagedAssets", packagedAssets}
    };
    {
        std::ofstream mfs(distDir / "asset_manifest.json", std::ios::binary | std::ios::trunc);
        mfs << manifest.dump(2) << "\n";
        std::ofstream mfs2(exportRoot / "asset_manifest.json", std::ios::binary | std::ios::trunc);
        mfs2 << manifest.dump(2) << "\n";
    }

    outExePathUtf8 = PathToUtf8(fs::weakly_canonical(distExe, ec));
    EmitLog(logCb, userData, "[SUCCESS] Standalone native executable packaged at: " + outExePathUtf8);
    return SE_OK;
}

} // namespace SpaceEngine::Project
