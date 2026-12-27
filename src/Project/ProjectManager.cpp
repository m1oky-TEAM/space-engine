// File: src/Project/ProjectManager.cpp
#include "ProjectManager.hpp"
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <numeric>
#include <set>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace SpaceEngine::Project {

using json = nlohmann::json;

namespace {

constexpr const char* kProjectFileName = "project.sesproj.json";
constexpr const char* kSceneRelPath    = "scenes/main.sesscene.json";
constexpr const char* kPreviewRelPath  = "preview.png";
constexpr const char* kWebEntryRelPath = "web/index.html";

void CopyStr(char* dst, std::size_t dstSize, const std::string& src) {
    if (!dst || dstSize == 0) return;
    std::size_t n = std::min(src.size(), dstSize - 1);
    std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

bool IsFiniteVec3(const Core::Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool ValidateProjectName(const std::string& name, std::string& outErr) {
    if (name.empty()) {
        outErr = "Project name must not be empty";
        return false;
    }
    if (name.size() > 96) {
        outErr = "Project name must be at most 96 characters";
        return false;
    }
    bool allSpace = true;
    for (unsigned char c : name) {
        if (c < 0x20) {
            outErr = "Project name contains control characters";
            return false;
        }
        if (c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            outErr = "Project name contains invalid filesystem characters (< > : \" / \\ | ? *)";
            return false;
        }
        if (c != ' ' && c != '\t') allSpace = false;
    }
    if (allSpace) {
        outErr = "Project name cannot consist only of whitespace";
        return false;
    }
    if (name == "." || name == ".." || name.back() == '.' || name.back() == ' ') {
        outErr = "Project name cannot end with a dot or space";
        return false;
    }
    return true;
}

bool IsValidShape(const std::string& shape) {
    return shape == "Cube" || shape == "Sphere" || shape == "Cylinder" || shape == "Wedge";
}

bool ReadJsonVec3(const json& obj, const char* key, Core::Vec3& out, std::string& outErr) {
    if (!obj.contains(key) || !obj[key].is_array() || obj[key].size() != 3) {
        outErr = std::string("Field '") + key + "' must be a 3-element number array";
        return false;
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (!obj[key][i].is_number()) {
            outErr = std::string("Field '") + key + "' element is not a number";
            return false;
        }
    }
    out = {obj[key][0].get<float>(), obj[key][1].get<float>(), obj[key][2].get<float>()};
    if (!IsFiniteVec3(out)) {
        outErr = std::string("Field '") + key + "' contains non-finite value";
        return false;
    }
    return true;
}

bool PathIsInsideRoot(const std::filesystem::path& candidate, const std::filesystem::path& root) {
    std::error_code ec;
    auto normCand = std::filesystem::weakly_canonical(candidate, ec);
    if (ec) return false;
    auto normRoot = std::filesystem::weakly_canonical(root, ec);
    if (ec) return false;

    auto candIt = normCand.begin();
    for (auto rootIt = normRoot.begin(); rootIt != normRoot.end(); ++rootIt, ++candIt) {
        if (candIt == normCand.end() || *candIt != *rootIt) {
            return false;
        }
    }
    return true;
}

bool AtomicWriteString(const std::filesystem::path& target, const std::string& content, std::string& outErr) {
    std::error_code ec;
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            outErr = "Failed to create directory: " + ec.message();
            return false;
        }
    }

    auto tmpPath = target;
    tmpPath += ".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            outErr = "Unable to open file for writing: " + ProjectManager::PathToUtf8(target);
            return false;
        }
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        ofs.flush();
        if (!ofs.good()) {
            outErr = "Write failed for file: " + ProjectManager::PathToUtf8(target);
            return false;
        }
    }

    std::filesystem::rename(tmpPath, target, ec);
    if (ec) {
        std::filesystem::remove(target, ec);
        ec.clear();
        std::filesystem::rename(tmpPath, target, ec);
        if (ec) {
            std::filesystem::remove(tmpPath, ec);
            outErr = "Failed to finalize file write: " + ec.message();
            return false;
        }
    }
    return true;
}

bool ReadFileToString(const std::filesystem::path& path, std::string& outContent, std::string& outErr) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        outErr = "Unable to open file: " + ProjectManager::PathToUtf8(path);
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    if (ifs.bad()) {
        outErr = "Failed while reading file: " + ProjectManager::PathToUtf8(path);
        return false;
    }
    outContent = ss.str();
    return true;
}

struct ProcessResult {
    bool launched = false;
    int exitCode = -1;
    std::string output;
};

#ifdef _WIN32
std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring wide(static_cast<std::size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), len);
    return wide;
}

std::wstring QuoteWinArg(const std::wstring& arg) {
    if (arg.empty()) return L"\"\"";
    if (arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    for (auto it = arg.begin(); ; ++it) {
        std::size_t backslashes = 0;
        while (it != arg.end() && *it == L'\\') { ++it; ++backslashes; }
        if (it == arg.end()) {
            out.append(backslashes * 2, L'\\');
            break;
        } else if (*it == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
        } else {
            out.append(backslashes, L'\\');
            out.push_back(*it);
        }
    }
    out.push_back(L'"');
    return out;
}

ProcessResult RunProcessCapture(const std::vector<std::string>& args, const std::string& workingDirUtf8 = {}) {
    ProcessResult res{};
    if (args.empty()) return res;

    std::wstring cmdLine;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0) cmdLine += L" ";
        cmdLine += QuoteWinArg(Utf8ToWide(args[i]));
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) {
        return res;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError  = writePipe;
    si.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi{};
    std::wstring workDirW = Utf8ToWide(workingDirUtf8);
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    BOOL ok = CreateProcessW(
        nullptr,
        mutableCmd.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        workDirW.empty() ? nullptr : workDirW.c_str(),
        &si,
        &pi);

    CloseHandle(writePipe);

    if (!ok) {
        CloseHandle(readPipe);
        return res;
    }

    res.launched = true;
    char buf[1024];
    DWORD bytesRead = 0;
    while (ReadFile(readPipe, buf, sizeof(buf), &bytesRead, nullptr) && bytesRead > 0) {
        res.output.append(buf, bytesRead);
    }
    CloseHandle(readPipe);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    res.exitCode = static_cast<int>(exitCode);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return res;
}
#else
std::string ShellQuotePosix(const std::string& arg) {
    std::string out = "'";
    for (char c : arg) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

ProcessResult RunProcessCapture(const std::vector<std::string>& args, const std::string& workingDirUtf8 = {}) {
    ProcessResult res{};
    if (args.empty()) return res;
    std::string cmd;
    if (!workingDirUtf8.empty()) {
        cmd += "cd " + ShellQuotePosix(workingDirUtf8) + " && ";
    }
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0) cmd += " ";
        cmd += ShellQuotePosix(args[i]);
    }
    cmd += " 2>&1";

    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return res;
    res.launched = true;
    char buf[1024];
    while (std::fgets(buf, sizeof(buf), pipe)) {
        res.output += buf;
    }
    int status = pclose(pipe);
    res.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return res;
}
#endif

#ifdef _WIN32
std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string utf8(static_cast<std::size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), len, nullptr, nullptr);
    return utf8;
}

std::string GetEnvUtf8(const char* name) {
    if (!name || !*name) return {};
    std::wstring wname = Utf8ToWide(name);
    wchar_t* val = nullptr;
    std::size_t len = 0;
    if (_wdupenv_s(&val, &len, wname.c_str()) != 0 || !val) {
        return {};
    }
    std::wstring result(val);
    std::free(val);
    return WideToUtf8(result);
}
#else
std::string GetEnvUtf8(const char* name) {
    if (!name || !*name) return {};
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string{};
}
#endif

std::filesystem::path DefaultConfigDirectory() {
    if (std::string envOverride = GetEnvUtf8("SPACE_ENGINE_CONFIG_DIR"); !envOverride.empty()) {
        return ProjectManager::Utf8ToPath(envOverride);
    }
#ifdef _WIN32
    if (std::string appData = GetEnvUtf8("LOCALAPPDATA"); !appData.empty()) {
        return ProjectManager::Utf8ToPath(appData) / "SpaceEngineStudio";
    }
    if (std::string profile = GetEnvUtf8("USERPROFILE"); !profile.empty()) {
        return ProjectManager::Utf8ToPath(profile) / ".space_engine_studio";
    }
#else
    if (std::string xdg = GetEnvUtf8("XDG_CONFIG_HOME"); !xdg.empty()) {
        return ProjectManager::Utf8ToPath(xdg) / "space_engine_studio";
    }
    if (std::string home = GetEnvUtf8("HOME"); !home.empty()) {
        return ProjectManager::Utf8ToPath(home) / ".config" / "space_engine_studio";
    }
#endif
    return std::filesystem::current_path() / ".space_engine_studio";
}

std::filesystem::path DefaultProjectsDirectory() {
#ifdef _WIN32
    if (std::string profile = GetEnvUtf8("USERPROFILE"); !profile.empty()) {
        return ProjectManager::Utf8ToPath(profile) / "Documents" / "SpaceEngineProjects";
    }
#else
    if (std::string home = GetEnvUtf8("HOME"); !home.empty()) {
        return ProjectManager::Utf8ToPath(home) / "SpaceEngineProjects";
    }
#endif
    return std::filesystem::current_path() / "Projects";
}

} // namespace

std::filesystem::path ProjectManager::Utf8ToPath(const std::string& utf8) {
    std::u8string u8(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
    return std::filesystem::path(u8);
}

std::string ProjectManager::PathToUtf8(const std::filesystem::path& p) {
    std::u8string u8 = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string ProjectManager::CurrentUtcIso8601() {
    std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char buf[32]{};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buf;
}

std::string ProjectManager::ComputeAspectLabel(int w, int h) {
    if (w <= 0 || h <= 0) return "Custom";
    int g = std::gcd(w, h);
    int aw = w / g;
    int ah = h / g;
    if (aw == 16 && ah == 9) return "16:9";
    if (aw == 9 && ah == 16) return "9:16";
    if (aw == 1 && ah == 1) return "1:1";
    if (aw == 4 && ah == 3) return "4:3";
    if (aw == 21 && ah == 9) return "21:9";
    double ratio = static_cast<double>(w) / static_cast<double>(h);
    if (std::fabs(ratio - 9.0 / 19.5) < 0.03) return "9:19.5";
    if (std::fabs(ratio - 19.5 / 9.0) < 0.03) return "19.5:9";
    if (aw <= 32 && ah <= 32) {
        return std::to_string(aw) + ":" + std::to_string(ah);
    }
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.2f:1", ratio);
    return buf;
}

const char* ProjectManager::TemplateToString(SEProjectTemplate t) {
    switch (t) {
        case SE_TEMPLATE_3D_PC:     return "3d_pc";
        case SE_TEMPLATE_3D_MOBILE: return "3d_mobile";
        case SE_TEMPLATE_2D_GAME:   return "2d_game";
        case SE_TEMPLATE_VIDEO_SIM: return "video_sim";
        case SE_TEMPLATE_SHOWCASE:  return "showcase";
        case SE_TEMPLATE_WEB_ANIM:  return "web_anim";
    }
    return "3d_pc";
}

bool ProjectManager::TemplateFromString(const std::string& s, SEProjectTemplate& out) {
    if (s == "3d_pc")     { out = SE_TEMPLATE_3D_PC;     return true; }
    if (s == "3d_mobile") { out = SE_TEMPLATE_3D_MOBILE; return true; }
    if (s == "2d_game")   { out = SE_TEMPLATE_2D_GAME;   return true; }
    if (s == "video_sim") { out = SE_TEMPLATE_VIDEO_SIM; return true; }
    if (s == "showcase")  { out = SE_TEMPLATE_SHOWCASE;  return true; }
    if (s == "web_anim")  { out = SE_TEMPLATE_WEB_ANIM;  return true; }
    return false;
}

const char* ProjectManager::PlatformToString(SEPlatformTarget p) {
    switch (p) {
        case SE_PLATFORM_PC:     return "pc";
        case SE_PLATFORM_MOBILE: return "mobile";
        case SE_PLATFORM_VIDEO:  return "video";
    }
    return "pc";
}

bool ProjectManager::PlatformFromString(const std::string& s, SEPlatformTarget& out) {
    if (s == "pc")     { out = SE_PLATFORM_PC;     return true; }
    if (s == "mobile") { out = SE_PLATFORM_MOBILE; return true; }
    if (s == "video")  { out = SE_PLATFORM_VIDEO;  return true; }
    return false;
}

ProjectManager::ProjectManager(const std::string& configDirOverrideUtf8) {
    m_ConfigDir = configDirOverrideUtf8.empty() ? DefaultConfigDirectory() : Utf8ToPath(configDirOverrideUtf8);
    m_ConfigFile = m_ConfigDir / "studio_config.json";
    m_Settings.defaultProjectsDirUtf8 = PathToUtf8(DefaultProjectsDirectory());
    m_Settings.defaultTargetFps = 60;

    std::string ignoredErr;
    LoadGlobalSettings(ignoredErr);
}

bool ProjectManager::LoadGlobalSettings(std::string& outError) {
    std::error_code ec;
    if (!std::filesystem::exists(m_ConfigFile, ec)) {
        return true;
    }

    std::string raw;
    if (!ReadFileToString(m_ConfigFile, raw, outError)) {
        return false;
    }

    json doc = json::parse(raw, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        outError = "Global studio_config.json is corrupted (invalid JSON object)";
        return false;
    }

    if (doc.contains("defaultProjectsDir") && doc["defaultProjectsDir"].is_string()) {
        std::string d = doc["defaultProjectsDir"].get<std::string>();
        if (!d.empty()) m_Settings.defaultProjectsDirUtf8 = d;
    }
    if (doc.contains("ffmpegPath") && doc["ffmpegPath"].is_string()) {
        m_Settings.ffmpegPathUtf8 = doc["ffmpegPath"].get<std::string>();
    }
    if (doc.contains("ttsProvider") && doc["ttsProvider"].is_string()) {
        m_Settings.ttsProviderUtf8 = doc["ttsProvider"].get<std::string>();
    }
    if (doc.contains("localTtsEndpoint") && doc["localTtsEndpoint"].is_string()) {
        m_Settings.localTtsEndpointUtf8 = doc["localTtsEndpoint"].get<std::string>();
    }
    if (doc.contains("elevenLabsApiKey") && doc["elevenLabsApiKey"].is_string()) {
        m_Settings.elevenLabsApiKeyUtf8 = doc["elevenLabsApiKey"].get<std::string>();
    }
    if (doc.contains("defaultTargetFps") && doc["defaultTargetFps"].is_number_integer()) {
        int fps = doc["defaultTargetFps"].get<int>();
        if (fps == 0 || fps == 30 || fps == 60) {
            m_Settings.defaultTargetFps = fps;
        }
    }

    m_Settings.recentProjects.clear();
    if (doc.contains("recentProjects") && doc["recentProjects"].is_array()) {
        for (const auto& item : doc["recentProjects"]) {
            if (!item.is_object()) continue;
            if (!item.contains("name") || !item["name"].is_string()) continue;
            if (!item.contains("rootPath") || !item["rootPath"].is_string()) continue;

            RecentProjectEntry entry;
            entry.name = item["name"].get<std::string>();
            entry.rootPathUtf8 = item["rootPath"].get<std::string>();
            std::filesystem::path rootP = Utf8ToPath(entry.rootPathUtf8);
            entry.projectFileUtf8 = PathToUtf8(rootP / kProjectFileName);
            entry.previewImageUtf8 = PathToUtf8(rootP / kPreviewRelPath);
            if (item.contains("lastOpenedUtc") && item["lastOpenedUtc"].is_string()) {
                entry.lastOpenedUtc = item["lastOpenedUtc"].get<std::string>();
            }
            if (item.contains("template") && item["template"].is_string()) {
                TemplateFromString(item["template"].get<std::string>(), entry.templateType);
            }
            if (item.contains("platform") && item["platform"].is_string()) {
                PlatformFromString(item["platform"].get<std::string>(), entry.platform);
            }
            if (item.contains("targetWidth") && item["targetWidth"].is_number_integer()) {
                entry.targetWidth = std::clamp(item["targetWidth"].get<int>(), 320, 7680);
            }
            if (item.contains("targetHeight") && item["targetHeight"].is_number_integer()) {
                entry.targetHeight = std::clamp(item["targetHeight"].get<int>(), 240, 4320);
            }
            if (item.contains("targetFps") && item["targetFps"].is_number_integer()) {
                int fps = item["targetFps"].get<int>();
                entry.targetFps = (fps == 0 || fps == 30 || fps == 60) ? fps : 60;
            }
            m_Settings.recentProjects.push_back(std::move(entry));
        }
    }
    return true;
}

bool ProjectManager::SaveGlobalSettings(std::string& outError) const {
    json doc = json::object();
    doc["schemaVersion"] = 1;
    doc["defaultProjectsDir"] = m_Settings.defaultProjectsDirUtf8;
    doc["ffmpegPath"] = m_Settings.ffmpegPathUtf8;
    doc["ttsProvider"] = m_Settings.ttsProviderUtf8;
    doc["localTtsEndpoint"] = m_Settings.localTtsEndpointUtf8;
    doc["elevenLabsApiKey"] = m_Settings.elevenLabsApiKeyUtf8;
    doc["defaultTargetFps"] = m_Settings.defaultTargetFps;

    json arr = json::array();
    for (const auto& entry : m_Settings.recentProjects) {
        arr.push_back({
            {"name", entry.name},
            {"rootPath", entry.rootPathUtf8},
            {"lastOpenedUtc", entry.lastOpenedUtc},
            {"template", TemplateToString(entry.templateType)},
            {"platform", PlatformToString(entry.platform)},
            {"targetWidth", entry.targetWidth},
            {"targetHeight", entry.targetHeight},
            {"targetFps", entry.targetFps}
        });
    }
    doc["recentProjects"] = std::move(arr);
    return AtomicWriteString(m_ConfigFile, doc.dump(2) + "\n", outError);
}

bool ProjectManager::SetDefaultProjectsDir(const std::string& dirUtf8, std::string& outError) {
    if (dirUtf8.empty()) {
        outError = "Default projects directory cannot be empty";
        return false;
    }
    std::error_code ec;
    auto normalized = std::filesystem::weakly_canonical(Utf8ToPath(dirUtf8), ec);
    if (ec) {
        outError = "Invalid projects directory path: " + ec.message();
        return false;
    }
    m_Settings.defaultProjectsDirUtf8 = PathToUtf8(normalized);
    return SaveGlobalSettings(outError);
}

bool ProjectManager::SetFFmpegPath(const std::string& pathUtf8, std::string& outError) {
    m_Settings.ffmpegPathUtf8 = pathUtf8;
    return SaveGlobalSettings(outError);
}

bool ProjectManager::SetTtsProvider(const std::string& providerUtf8, std::string& outError) {
    if (providerUtf8 != "auto" && providerUtf8 != "local" && providerUtf8 != "edge-tts" && providerUtf8 != "elevenlabs") {
        outError = "TTS provider must be one of: auto, local, edge-tts, elevenlabs";
        return false;
    }
    m_Settings.ttsProviderUtf8 = providerUtf8;
    return SaveGlobalSettings(outError);
}

bool ProjectManager::SetLocalTtsEndpoint(const std::string& endpointUtf8, std::string& outError) {
    m_Settings.localTtsEndpointUtf8 = endpointUtf8;
    return SaveGlobalSettings(outError);
}

bool ProjectManager::SetElevenLabsApiKey(const std::string& keyUtf8, std::string& outError) {
    m_Settings.elevenLabsApiKeyUtf8 = keyUtf8;
    return SaveGlobalSettings(outError);
}

bool ProjectManager::LocateStudioAsset(const std::string& relativePathUtf8, std::filesystem::path& outResolved) {
    if (relativePathUtf8.empty()) return false;
    const std::filesystem::path rel = Utf8ToPath(relativePathUtf8);

    std::vector<std::filesystem::path> searchRoots;
#ifdef _WIN32
    wchar_t exeBuf[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(nullptr, exeBuf, MAX_PATH);
    if (n > 0) {
        std::filesystem::path exeDir = std::filesystem::path(exeBuf).parent_path();
        searchRoots.push_back(exeDir);
        searchRoots.push_back(exeDir.parent_path());
        searchRoots.push_back(exeDir.parent_path().parent_path());
    }
#else
    std::error_code ecLink;
    auto exePath = std::filesystem::read_symlink("/proc/self/exe", ecLink);
    if (!ecLink) {
        auto exeDir = exePath.parent_path();
        searchRoots.push_back(exeDir);
        searchRoots.push_back(exeDir.parent_path());
    }
#endif
    searchRoots.push_back(std::filesystem::current_path());

    std::error_code ec;
    for (const auto& root : searchRoots) {
        auto candidate = root / rel;
        if (std::filesystem::exists(candidate, ec)) {
            outResolved = std::filesystem::weakly_canonical(candidate, ec);
            if (ec) outResolved = candidate;
            return true;
        }
    }
    return false;
}

SEStatus ProjectManager::RunProcessWithArgs(const std::vector<std::string>& args,
                                            const std::string& workingDirUtf8,
                                            int& outExitCode,
                                            std::string& outOutput) {
    auto res = RunProcessCapture(args, workingDirUtf8);
    outExitCode = res.exitCode;
    outOutput = std::move(res.output);
    if (!res.launched) return SE_ERR_EXTERNAL_TOOL;
    return (res.exitCode == 0) ? SE_OK : SE_ERR_EXTERNAL_TOOL;
}

bool ProjectManager::SetDefaultTargetFps(int fps, std::string& outError) {
    if (fps != 0 && fps != 30 && fps != 60) {
        outError = "Target FPS must be 30, 60, or 0 (unlimited)";
        return false;
    }
    m_Settings.defaultTargetFps = fps;
    return SaveGlobalSettings(outError);
}

void ProjectManager::TouchRecentProject(const ProjectConfig& config) {
    std::string normRoot = PathToUtf8(config.rootPath);
    auto& list = m_Settings.recentProjects;
    list.erase(std::remove_if(list.begin(), list.end(),
        [&](const RecentProjectEntry& e) { return e.rootPathUtf8 == normRoot; }), list.end());

    RecentProjectEntry entry;
    entry.name = config.name;
    entry.rootPathUtf8 = normRoot;
    entry.projectFileUtf8 = PathToUtf8(config.projectFilePath);
    entry.previewImageUtf8 = PathToUtf8(config.previewImagePath);
    entry.lastOpenedUtc = config.lastOpenedUtc;
    entry.templateType = config.templateType;
    entry.platform = config.platform;
    entry.targetWidth = config.targetWidth;
    entry.targetHeight = config.targetHeight;
    entry.targetFps = config.targetFps;

    list.insert(list.begin(), std::move(entry));
    if (list.size() > 32) {
        list.resize(32);
    }

    std::string ignoredErr;
    SaveGlobalSettings(ignoredErr);
}

bool ProjectManager::RemoveRecentProject(const std::string& rootPathUtf8, bool deleteFromDisk, std::string& outError) {
    if (rootPathUtf8.empty()) {
        outError = "Project path is empty";
        return false;
    }

    std::error_code ec;
    auto targetPath = std::filesystem::weakly_canonical(Utf8ToPath(rootPathUtf8), ec);
    std::string normTarget = ec ? rootPathUtf8 : PathToUtf8(targetPath);

    auto& list = m_Settings.recentProjects;
    auto oldSize = list.size();
    list.erase(std::remove_if(list.begin(), list.end(),
        [&](const RecentProjectEntry& e) {
            return e.rootPathUtf8 == normTarget || e.rootPathUtf8 == rootPathUtf8;
        }), list.end());

    if (deleteFromDisk) {
        // Safety guard: only allow deleting a folder that actually contains project.sesproj.json
        auto projFile = targetPath / kProjectFileName;
        if (!std::filesystem::exists(projFile, ec)) {
            outError = "Refusing disk deletion: directory does not contain " + std::string(kProjectFileName);
            return false;
        }
        std::filesystem::remove_all(targetPath, ec);
        if (ec) {
            outError = "Failed to delete project files from disk: " + ec.message();
            return false;
        }
    }

    if (list.size() != oldSize || deleteFromDisk) {
        return SaveGlobalSettings(outError);
    }
    return true;
}

SEStatus ProjectManager::ValidateCreateParams(const SEProjectCreateParams& params, std::string& outError) const {
    if (!params.name || !params.directoryPath) {
        outError = "Project name and directory path are required";
        return SE_ERR_INVALID_ARG;
    }
    std::string name(params.name);
    if (!ValidateProjectName(name, outError)) {
        return SE_ERR_INVALID_ARG;
    }
    std::string dirStr(params.directoryPath);
    if (dirStr.empty()) {
        outError = "Project directory path must not be empty";
        return SE_ERR_INVALID_ARG;
    }
    if (params.targetWidth < 320 || params.targetWidth > 7680 ||
        params.targetHeight < 240 || params.targetHeight > 4320) {
        outError = "Resolution must be within 320x240 .. 7680x4320";
        return SE_ERR_INVALID_ARG;
    }
    if (params.targetFps != 0 && params.targetFps != 30 && params.targetFps != 60) {
        outError = "Target FPS must be 30, 60, or 0 (unlimited)";
        return SE_ERR_INVALID_ARG;
    }

    std::error_code ec;
    auto baseDir = std::filesystem::weakly_canonical(Utf8ToPath(dirStr), ec);
    if (ec) {
        outError = "Invalid directory path: " + ec.message();
        return SE_ERR_INVALID_ARG;
    }
    auto projectRoot = baseDir / Utf8ToPath(name);
    if (std::filesystem::exists(projectRoot / kProjectFileName, ec)) {
        outError = "A project already exists at: " + PathToUtf8(projectRoot);
        return SE_ERR_IO;
    }
    return SE_OK;
}

void ProjectManager::PopulateTemplateScene(SEProjectTemplate tpl, const std::shared_ptr<Scene::DataModelRoot>& scene) {
    if (!scene) return;
    scene->initializeCoreServices();

    auto addPart = [&](const std::string& name,
                       std::uint64_t forcedUuid,
                       const std::string& shape,
                       const Core::Vec3& pos,
                       const Core::Vec3& rot,
                       const Core::Vec3& size,
                       const Core::Vec3& col,
                       bool anchored,
                       float roughness,
                       int layerOrder = 0) {
        std::uint64_t uuid = forcedUuid != 0 ? forcedUuid : scene->allocateUuid();
        scene->registerExistingUuid(uuid);
        auto p = std::make_shared<Scene::PartInstance>(name, uuid);
        p->setShape(shape);
        p->setPosition(pos);
        p->setRotation(rot);
        p->setSize(size);
        p->setColor(col);
        p->setAnchored(anchored);
        p->setRoughness(roughness);
        p->setLayerOrder(layerOrder);
        p->setParent(scene->workspace());
        return p;
    };

    switch (tpl) {
        case SE_TEMPLATE_3D_PC: {
            scene->lighting()->setClockTime(14.5f);
            scene->lighting()->setBrightness(2.0f);
            scene->lighting()->setSdfGiEnabled(true);
            addPart("Baseplate", 100, "Cube", {0.0f, -0.5f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {512.0f, 1.0f, 512.0f}, {0.63f, 0.64f, 0.66f}, true, 0.45f);
            addPart("Cube_1", 0, "Cube", {0.0f, 2.5f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {2.0f, 2.0f, 2.0f}, {0.24f, 0.58f, 0.92f}, false, 0.35f);
            break;
        }

        case SE_TEMPLATE_3D_MOBILE: {
            scene->lighting()->setClockTime(13.5f);
            scene->lighting()->setBrightness(1.9f);
            scene->lighting()->setSdfGiEnabled(false);
            addPart("Baseplate", 100, "Cube", {0.0f, -0.5f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {128.0f, 1.0f, 128.0f}, {0.56f, 0.58f, 0.61f}, true, 0.55f);
            addPart("MobileStage", 0, "Cube", {0.0f, 0.5f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {6.0f, 1.0f, 6.0f}, {0.22f, 0.23f, 0.26f}, true, 0.50f);
            addPart("PlayerAvatar", 0, "Cylinder", {0.0f, 2.4f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {1.4f, 2.2f, 1.4f}, {0.31f, 0.64f, 0.41f}, false, 0.38f);
            addPart("MarkerSphere", 0, "Sphere", {2.2f, 2.2f, -1.2f}, {0.0f, 0.0f, 0.0f},
                    {1.4f, 1.4f, 1.4f}, {0.79f, 0.29f, 0.29f}, false, 0.28f);
            break;
        }

        case SE_TEMPLATE_2D_GAME: {
            scene->lighting()->setClockTime(12.0f);
            scene->lighting()->setBrightness(2.1f);
            scene->lighting()->setSdfGiEnabled(false);
            addPart("Ground_2D", 0, "Cube", {0.0f, -3.5f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {18.0f, 1.0f, 1.0f}, {0.24f, 0.25f, 0.28f}, true, 0.80f, 0);
            addPart("Platform_Left", 0, "Cube", {-4.5f, -0.5f, 0.05f}, {0.0f, 0.0f, 0.0f},
                    {4.5f, 0.7f, 1.0f}, {0.34f, 0.36f, 0.40f}, true, 0.75f, 1);
            addPart("Platform_Right", 0, "Cube", {4.5f, 1.2f, 0.05f}, {0.0f, 0.0f, 0.0f},
                    {4.5f, 0.7f, 1.0f}, {0.34f, 0.36f, 0.40f}, true, 0.75f, 1);
            addPart("Player_2D", 0, "Cube", {0.0f, 0.8f, 0.10f}, {0.0f, 0.0f, 0.0f},
                    {1.2f, 1.8f, 1.0f}, {0.88f, 0.88f, 0.90f}, false, 0.45f, 2);
            addPart("Orb_2D", 0, "Sphere", {4.5f, 2.8f, 0.15f}, {0.0f, 0.0f, 0.0f},
                    {1.0f, 1.0f, 1.0f}, {0.31f, 0.64f, 0.41f}, true, 0.25f, 3);
            break;
        }

        case SE_TEMPLATE_VIDEO_SIM: {
            scene->lighting()->setClockTime(14.0f);
            scene->lighting()->setBrightness(2.15f);
            scene->lighting()->setSdfGiEnabled(true);
            addPart("Baseplate", 100, "Cube", {0.0f, -0.5f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {28.0f, 1.0f, 14.0f}, {0.16f, 0.17f, 0.19f}, true, 0.62f);
            addPart("CutawayBackdrop", 0, "Cube", {0.0f, 3.8f, -5.2f}, {0.0f, 0.0f, 0.0f},
                    {24.0f, 7.6f, 0.6f}, {0.10f, 0.10f, 0.12f}, true, 0.85f);
            addPart("SimRamp", 0, "Wedge", {-4.0f, 1.0f, 0.0f}, {0.0f, 90.0f, 0.0f},
                    {3.0f, 2.0f, 3.6f}, {0.28f, 0.29f, 0.32f}, true, 0.55f);
            addPart("SimBlock_A", 0, "Cube", {1.5f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {1.8f, 1.8f, 1.8f}, {0.79f, 0.29f, 0.29f}, false, 0.32f);
            addPart("SimBlock_B", 0, "Cube", {1.5f, 3.2f, 0.0f}, {0.0f, 15.0f, 0.0f},
                    {1.6f, 1.6f, 1.6f}, {0.29f, 0.51f, 0.79f}, false, 0.30f);
            addPart("SimSphere", 0, "Sphere", {4.2f, 4.8f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {1.5f, 1.5f, 1.5f}, {0.31f, 0.64f, 0.41f}, false, 0.22f);
            break;
        }

        case SE_TEMPLATE_SHOWCASE: {
            scene->lighting()->setClockTime(13.5f);
            scene->lighting()->setBrightness(2.2f);
            scene->lighting()->setSdfGiEnabled(true);
            addPart("Baseplate", 100, "Cube", {0.0f, -0.3f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {18.0f, 0.6f, 18.0f}, {0.14f, 0.14f, 0.15f}, true, 0.58f);
            addPart("ShowcasePlinth", 0, "Cylinder", {0.0f, 0.35f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {6.5f, 0.7f, 6.5f}, {0.19f, 0.19f, 0.21f}, true, 0.40f);
            addPart("CutawayCore", 0, "Cube", {0.0f, 2.2f, 0.0f}, {0.0f, 24.0f, 0.0f},
                    {2.6f, 3.0f, 2.6f}, {0.76f, 0.77f, 0.79f}, true, 0.22f);
            addPart("AccentCrown", 0, "Sphere", {0.0f, 4.4f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {1.5f, 1.5f, 1.5f}, {0.90f, 0.90f, 0.92f}, true, 0.12f);
            addPart("SectionWedge", 0, "Wedge", {2.4f, 1.4f, 1.2f}, {0.0f, -35.0f, 0.0f},
                    {1.8f, 1.4f, 2.4f}, {0.35f, 0.36f, 0.39f}, true, 0.36f);
            break;
        }

        case SE_TEMPLATE_WEB_ANIM: {
            scene->lighting()->setClockTime(14.0f);
            scene->lighting()->setBrightness(2.0f);
            scene->lighting()->setSdfGiEnabled(false);
            addPart("Baseplate", 100, "Cube", {0.0f, -0.5f, 0.0f}, {0.0f, 0.0f, 0.0f},
                    {32.0f, 1.0f, 32.0f}, {0.12f, 0.12f, 0.14f}, true, 0.65f);
            break;
        }
    }
}

SEStatus ProjectManager::WriteProjectJson(const ProjectConfig& config, std::string& outError) const {
    json doc = {
        {"schemaVersion", 1},
        {"name", config.name},
        {"template", TemplateToString(config.templateType)},
        {"platform", PlatformToString(config.platform)},
        {"resolution", {
            {"width", config.targetWidth},
            {"height", config.targetHeight}
        }},
        {"targetFps", config.targetFps},
        {"sceneFile", kSceneRelPath},
        {"previewFile", kPreviewRelPath},
        {"webEntryFile", config.templateType == SE_TEMPLATE_WEB_ANIM ? std::string(kWebEntryRelPath) : std::string{}},
        {"lastOpenedUtc", config.lastOpenedUtc},
        {"settings", {
            {"mobilePortrait", config.mobilePortrait},
            {"showSafeZones", config.showSafeZones},
            {"showGrid", config.showGrid},
            {"videoUseOrtho", config.videoUseOrtho},
            {"videoBitrateKbps", config.videoBitrateKbps},
            {"videoDurationSec", config.videoDurationSec},
            {"simGravity", config.simGravity},
            {"simTimeScale", config.simTimeScale},
            {"showcaseTurntable", config.showcaseTurntable}
        }}
    };
    return AtomicWriteString(config.projectFilePath, doc.dump(2) + "\n", outError) ? SE_OK : SE_ERR_IO;
}

SEStatus ProjectManager::ReadAndValidateProjectJson(const std::filesystem::path& projectFile,
                                                    ProjectConfig& outConfig,
                                                    std::string& outError) const {
    std::string raw;
    if (!ReadFileToString(projectFile, raw, outError)) {
        return SE_ERR_IO;
    }

    json doc = json::parse(raw, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        outError = "Project file is not valid JSON: " + PathToUtf8(projectFile);
        return SE_ERR_JSON_SCHEMA;
    }

    if (!doc.contains("schemaVersion") || !doc["schemaVersion"].is_number_integer() || doc["schemaVersion"].get<int>() != 1) {
        outError = "Unsupported or missing 'schemaVersion' (expected 1)";
        return SE_ERR_JSON_SCHEMA;
    }

    if (!doc.contains("name") || !doc["name"].is_string()) {
        outError = "Missing or invalid 'name' string";
        return SE_ERR_JSON_SCHEMA;
    }
    std::string name = doc["name"].get<std::string>();
    if (!ValidateProjectName(name, outError)) {
        return SE_ERR_JSON_SCHEMA;
    }

    SEProjectTemplate tpl = SE_TEMPLATE_3D_PC;
    if (!doc.contains("template") || !doc["template"].is_string() ||
        !TemplateFromString(doc["template"].get<std::string>(), tpl)) {
        outError = "Missing or unknown 'template' identifier";
        return SE_ERR_JSON_SCHEMA;
    }

    SEPlatformTarget plat = SE_PLATFORM_PC;
    if (!doc.contains("platform") || !doc["platform"].is_string() ||
        !PlatformFromString(doc["platform"].get<std::string>(), plat)) {
        outError = "Missing or unknown 'platform' identifier";
        return SE_ERR_JSON_SCHEMA;
    }

    if (!doc.contains("resolution") || !doc["resolution"].is_object() ||
        !doc["resolution"].contains("width") || !doc["resolution"]["width"].is_number_integer() ||
        !doc["resolution"].contains("height") || !doc["resolution"]["height"].is_number_integer()) {
        outError = "Missing or invalid 'resolution' object";
        return SE_ERR_JSON_SCHEMA;
    }
    int width = doc["resolution"]["width"].get<int>();
    int height = doc["resolution"]["height"].get<int>();
    if (width < 320 || width > 7680 || height < 240 || height > 4320) {
        outError = "Project resolution out of allowed bounds (320x240 .. 7680x4320)";
        return SE_ERR_JSON_SCHEMA;
    }

    if (!doc.contains("targetFps") || !doc["targetFps"].is_number_integer()) {
        outError = "Missing or invalid 'targetFps'";
        return SE_ERR_JSON_SCHEMA;
    }
    int fps = doc["targetFps"].get<int>();
    if (fps != 0 && fps != 30 && fps != 60) {
        outError = "'targetFps' must be 0, 30, or 60";
        return SE_ERR_JSON_SCHEMA;
    }

    if (!doc.contains("sceneFile") || !doc["sceneFile"].is_string()) {
        outError = "Missing or invalid 'sceneFile'";
        return SE_ERR_JSON_SCHEMA;
    }
    std::string sceneRel = doc["sceneFile"].get<std::string>();
    if (sceneRel.empty() || sceneRel.find("..") != std::string::npos) {
        outError = "Invalid 'sceneFile' relative path";
        return SE_ERR_JSON_SCHEMA;
    }

    std::error_code ec;
    auto root = std::filesystem::weakly_canonical(projectFile.parent_path(), ec);
    if (ec) {
        outError = "Failed to normalize project directory path";
        return SE_ERR_IO;
    }
    auto resolvedScene = std::filesystem::weakly_canonical(root / Utf8ToPath(sceneRel), ec);
    if (ec || !PathIsInsideRoot(resolvedScene, root)) {
        outError = "'sceneFile' escapes project root directory";
        return SE_ERR_JSON_SCHEMA;
    }

    ProjectConfig cfg;
    cfg.schemaVersion = 1;
    cfg.name = name;
    cfg.rootPath = root;
    cfg.projectFilePath = std::filesystem::weakly_canonical(projectFile, ec);
    cfg.sceneFilePath = resolvedScene;
    cfg.previewImagePath = root / kPreviewRelPath;
    if (doc.contains("webEntryFile") && doc["webEntryFile"].is_string()) {
        std::string relWeb = doc["webEntryFile"].get<std::string>();
        if (!relWeb.empty() && relWeb.find("..") == std::string::npos) {
            auto resolvedWeb = std::filesystem::weakly_canonical(root / Utf8ToPath(relWeb), ec);
            if (!ec && PathIsInsideRoot(resolvedWeb, root)) {
                cfg.webEntryFilePath = resolvedWeb;
            }
        }
    } else if (tpl == SE_TEMPLATE_WEB_ANIM) {
        cfg.webEntryFilePath = root / Utf8ToPath(kWebEntryRelPath);
    }
    cfg.templateType = tpl;
    cfg.platform = plat;
    cfg.targetWidth = width;
    cfg.targetHeight = height;
    cfg.targetFps = fps;
    cfg.lastOpenedUtc = (doc.contains("lastOpenedUtc") && doc["lastOpenedUtc"].is_string())
        ? doc["lastOpenedUtc"].get<std::string>()
        : CurrentUtcIso8601();

    if (doc.contains("settings")) {
        if (!doc["settings"].is_object()) {
            outError = "'settings' must be a JSON object";
            return SE_ERR_JSON_SCHEMA;
        }
        const auto& s = doc["settings"];
        auto readBool = [&](const char* k, bool& dst) -> bool {
            if (!s.contains(k)) return true;
            if (!s[k].is_boolean()) { outError = std::string("settings.") + k + " must be boolean"; return false; }
            dst = s[k].get<bool>();
            return true;
        };
        auto readIntRange = [&](const char* k, int lo, int hi, int& dst) -> bool {
            if (!s.contains(k)) return true;
            if (!s[k].is_number_integer()) { outError = std::string("settings.") + k + " must be integer"; return false; }
            int v = s[k].get<int>();
            if (v < lo || v > hi) { outError = std::string("settings.") + k + " out of range"; return false; }
            dst = v;
            return true;
        };
        auto readFloatRange = [&](const char* k, float lo, float hi, float& dst) -> bool {
            if (!s.contains(k)) return true;
            if (!s[k].is_number()) { outError = std::string("settings.") + k + " must be number"; return false; }
            float v = s[k].get<float>();
            if (!std::isfinite(v) || v < lo || v > hi) { outError = std::string("settings.") + k + " out of range"; return false; }
            dst = v;
            return true;
        };

        if (!readBool("mobilePortrait", cfg.mobilePortrait) ||
            !readBool("showSafeZones", cfg.showSafeZones) ||
            !readBool("showGrid", cfg.showGrid) ||
            !readBool("videoUseOrtho", cfg.videoUseOrtho) ||
            !readIntRange("videoBitrateKbps", 1000, 100000, cfg.videoBitrateKbps) ||
            !readIntRange("videoDurationSec", 1, 86400, cfg.videoDurationSec) ||
            !readFloatRange("simGravity", -100.0f, 100.0f, cfg.simGravity) ||
            !readFloatRange("simTimeScale", 0.05f, 4.0f, cfg.simTimeScale) ||
            !readBool("showcaseTurntable", cfg.showcaseTurntable)) {
            return SE_ERR_JSON_SCHEMA;
        }
    }

    outConfig = std::move(cfg);
    return SE_OK;
}

SEStatus ProjectManager::WriteSceneJson(const std::filesystem::path& sceneFile,
                                        const std::shared_ptr<Scene::DataModelRoot>& scene,
                                        std::string& outError) const {
    if (!scene || !scene->workspace() || !scene->lighting()) {
        outError = "Scene DataModel is incomplete";
        return SE_ERR_STATE;
    }

    json partsArr = json::array();
    json lightsArr = json::array();
    for (const auto& child : scene->workspace()->children()) {
        if (auto part = std::dynamic_pointer_cast<Scene::PartInstance>(child)) {
            Core::Vec3 p = part->position();
            Core::Vec3 r = part->rotation();
            Core::Vec3 s = part->size();
            Core::Vec3 c = part->color();
            Core::Vec3 em = part->emissiveColor();
            partsArr.push_back({
                {"uuid", part->uuid()},
                {"name", part->name()},
                {"shape", part->shape()},
                {"position", {p.x, p.y, p.z}},
                {"rotation", {r.x, r.y, r.z}},
                {"size",     {s.x, s.y, s.z}},
                {"color",    {c.x, c.y, c.z}},
                {"anchored", part->anchored()},
                {"roughness", part->roughness()},
                {"metallic", part->metallic()},
                {"ao", part->ao()},
                {"emissiveColor", {em.x, em.y, em.z}},
                {"emissiveStrength", part->emissiveStrength()},
                {"normalMapPath", part->normalMapPath()},
                {"normalStrength", part->normalStrength()},
                {"layerOrder", part->layerOrder()},
                {"script", {
                    {"language", part->scriptLanguage()},
                    {"path", part->scriptPath()},
                    {"enabled", part->scriptEnabled()}
                }}
            });
        } else if (auto light = std::dynamic_pointer_cast<Scene::LightInstance>(child)) {
            Core::Vec3 lp = light->position();
            Core::Vec3 ld = light->direction();
            Core::Vec3 lc = light->color();
            lightsArr.push_back({
                {"uuid", light->uuid()},
                {"name", light->name()},
                {"lightType", light->lightType()},
                {"position", {lp.x, lp.y, lp.z}},
                {"direction", {ld.x, ld.y, ld.z}},
                {"color", {lc.x, lc.y, lc.z}},
                {"intensity", light->intensity()},
                {"range", light->range()},
                {"innerConeDeg", light->innerConeDeg()},
                {"outerConeDeg", light->outerConeDeg()},
                {"enabled", light->enabled()}
            });
        }
    }

    json doc = {
        {"schemaVersion", 1},
        {"lighting", {
            {"clockTime", scene->lighting()->clockTime()},
            {"brightness", scene->lighting()->brightness()},
            {"sdfGiEnabled", scene->lighting()->sdfGiEnabled()}
        }},
        {"parts", std::move(partsArr)},
        {"lights", std::move(lightsArr)}
    };

    return AtomicWriteString(sceneFile, doc.dump(2) + "\n", outError) ? SE_OK : SE_ERR_IO;
}

SEStatus ProjectManager::ReadAndValidateSceneJson(const std::filesystem::path& sceneFile,
                                                  std::shared_ptr<Scene::DataModelRoot>& outScene,
                                                  std::string& outError) const {
    std::string raw;
    if (!ReadFileToString(sceneFile, raw, outError)) {
        return SE_ERR_IO;
    }

    json doc = json::parse(raw, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        outError = "Scene file is not valid JSON: " + PathToUtf8(sceneFile);
        return SE_ERR_JSON_SCHEMA;
    }
    if (!doc.contains("schemaVersion") || !doc["schemaVersion"].is_number_integer() || doc["schemaVersion"].get<int>() != 1) {
        outError = "Unsupported or missing scene 'schemaVersion'";
        return SE_ERR_JSON_SCHEMA;
    }
    if (!doc.contains("lighting") || !doc["lighting"].is_object()) {
        outError = "Scene missing 'lighting' object";
        return SE_ERR_JSON_SCHEMA;
    }
    if (!doc.contains("parts") || !doc["parts"].is_array()) {
        outError = "Scene missing 'parts' array";
        return SE_ERR_JSON_SCHEMA;
    }

    auto scene = std::make_shared<Scene::DataModelRoot>();
    scene->initializeCoreServices();

    const auto& l = doc["lighting"];
    if (!l.contains("clockTime") || !l["clockTime"].is_number() ||
        !l.contains("brightness") || !l["brightness"].is_number() ||
        !l.contains("sdfGiEnabled") || !l["sdfGiEnabled"].is_boolean()) {
        outError = "Invalid scene 'lighting' fields";
        return SE_ERR_JSON_SCHEMA;
    }
    float ct = l["clockTime"].get<float>();
    float br = l["brightness"].get<float>();
    if (!std::isfinite(ct) || ct < 0.0f || ct > 24.0f || !std::isfinite(br) || br < 0.0f || br > 8.0f) {
        outError = "Scene 'lighting' numeric fields out of range";
        return SE_ERR_JSON_SCHEMA;
    }
    scene->lighting()->setClockTime(ct);
    scene->lighting()->setBrightness(br);
    scene->lighting()->setSdfGiEnabled(l["sdfGiEnabled"].get<bool>());

    std::set<std::uint64_t> seenUuids{1, 2, 3, 4, 5};
    for (const auto& item : doc["parts"]) {
        if (!item.is_object()) {
            outError = "Part entry must be a JSON object";
            return SE_ERR_JSON_SCHEMA;
        }
        if (!item.contains("uuid") || !item["uuid"].is_number_unsigned()) {
            outError = "Part missing unsigned integer 'uuid'";
            return SE_ERR_JSON_SCHEMA;
        }
        std::uint64_t uuid = item["uuid"].get<std::uint64_t>();
        if (uuid <= 5 || !seenUuids.insert(uuid).second) {
            outError = "Duplicate or reserved part UUID: " + std::to_string(uuid);
            return SE_ERR_JSON_SCHEMA;
        }
        if (!item.contains("name") || !item["name"].is_string() || item["name"].get<std::string>().empty()) {
            outError = "Part missing valid 'name'";
            return SE_ERR_JSON_SCHEMA;
        }
        if (!item.contains("shape") || !item["shape"].is_string() || !IsValidShape(item["shape"].get<std::string>())) {
            outError = "Part has invalid 'shape'";
            return SE_ERR_JSON_SCHEMA;
        }

        Core::Vec3 pos{}, rot{}, size{}, col{};
        if (!ReadJsonVec3(item, "position", pos, outError) ||
            !ReadJsonVec3(item, "rotation", rot, outError) ||
            !ReadJsonVec3(item, "size", size, outError) ||
            !ReadJsonVec3(item, "color", col, outError)) {
            return SE_ERR_JSON_SCHEMA;
        }
        if (size.x < 0.19f || size.y < 0.19f || size.z < 0.19f) {
            outError = "Part 'size' components must be >= 0.2";
            return SE_ERR_JSON_SCHEMA;
        }
        if (col.x < 0.0f || col.x > 1.0f || col.y < 0.0f || col.y > 1.0f || col.z < 0.0f || col.z > 1.0f) {
            outError = "Part 'color' components must be in [0, 1]";
            return SE_ERR_JSON_SCHEMA;
        }
        if (!item.contains("anchored") || !item["anchored"].is_boolean()) {
            outError = "Part missing boolean 'anchored'";
            return SE_ERR_JSON_SCHEMA;
        }
        if (!item.contains("roughness") || !item["roughness"].is_number()) {
            outError = "Part missing numeric 'roughness'";
            return SE_ERR_JSON_SCHEMA;
        }
        float rough = item["roughness"].get<float>();
        if (!std::isfinite(rough) || rough < 0.04f || rough > 1.0f) {
            outError = "Part 'roughness' must be in [0.04, 1.0]";
            return SE_ERR_JSON_SCHEMA;
        }
        int layerOrder = 0;
        if (item.contains("layerOrder")) {
            if (!item["layerOrder"].is_number_integer()) {
                outError = "Part 'layerOrder' must be integer";
                return SE_ERR_JSON_SCHEMA;
            }
            layerOrder = item["layerOrder"].get<int>();
            if (layerOrder < -100 || layerOrder > 100) {
                outError = "Part 'layerOrder' out of bounds [-100, 100]";
                return SE_ERR_JSON_SCHEMA;
            }
        }

        float metallic = 0.0f;
        if (item.contains("metallic")) {
            if (!item["metallic"].is_number()) { outError = "Part 'metallic' must be number"; return SE_ERR_JSON_SCHEMA; }
            metallic = item["metallic"].get<float>();
            if (!std::isfinite(metallic) || metallic < 0.0f || metallic > 1.0f) { outError = "Part 'metallic' out of [0, 1]"; return SE_ERR_JSON_SCHEMA; }
        }
        float ao = 1.0f;
        if (item.contains("ao")) {
            if (!item["ao"].is_number()) { outError = "Part 'ao' must be number"; return SE_ERR_JSON_SCHEMA; }
            ao = item["ao"].get<float>();
            if (!std::isfinite(ao) || ao < 0.0f || ao > 1.0f) { outError = "Part 'ao' out of [0, 1]"; return SE_ERR_JSON_SCHEMA; }
        }
        Core::Vec3 emCol{0.0f, 0.0f, 0.0f};
        if (item.contains("emissiveColor")) {
            if (!ReadJsonVec3(item, "emissiveColor", emCol, outError)) return SE_ERR_JSON_SCHEMA;
        }
        float emStr = 0.0f;
        if (item.contains("emissiveStrength")) {
            if (!item["emissiveStrength"].is_number()) { outError = "Part 'emissiveStrength' must be number"; return SE_ERR_JSON_SCHEMA; }
            emStr = item["emissiveStrength"].get<float>();
            if (!std::isfinite(emStr) || emStr < 0.0f || emStr > 20.0f) { outError = "Part 'emissiveStrength' out of [0, 20]"; return SE_ERR_JSON_SCHEMA; }
        }
        std::string normalMapPath;
        if (item.contains("normalMapPath")) {
            if (!item["normalMapPath"].is_string()) { outError = "Part 'normalMapPath' must be string"; return SE_ERR_JSON_SCHEMA; }
            normalMapPath = item["normalMapPath"].get<std::string>();
        }
        float normalStr = 1.0f;
        if (item.contains("normalStrength")) {
            if (!item["normalStrength"].is_number()) { outError = "Part 'normalStrength' must be number"; return SE_ERR_JSON_SCHEMA; }
            normalStr = item["normalStrength"].get<float>();
            if (!std::isfinite(normalStr) || normalStr < 0.0f || normalStr > 2.0f) { outError = "Part 'normalStrength' out of [0, 2]"; return SE_ERR_JSON_SCHEMA; }
        }

        scene->registerExistingUuid(uuid);
        auto part = std::make_shared<Scene::PartInstance>(item["name"].get<std::string>(), uuid);
        part->setShape(item["shape"].get<std::string>());
        part->setPosition(pos);
        part->setRotation(rot);
        part->setSize(size);
        part->setColor(col);
        part->setAnchored(item["anchored"].get<bool>());
        part->setRoughness(rough);
        part->setMetallic(metallic);
        part->setAo(ao);
        part->setEmissiveColor(emCol);
        part->setEmissiveStrength(emStr);
        part->setNormalMapPath(normalMapPath);
        part->setNormalStrength(normalStr);
        part->setLayerOrder(layerOrder);
        if (item.contains("script") && item["script"].is_object()) {
            const auto& sc = item["script"];
            int lang = 0;
            if (sc.contains("language")) {
                if (sc["language"].is_number_integer()) {
                    lang = sc["language"].get<int>();
                } else if (sc["language"].is_string()) {
                    std::string ls = sc["language"].get<std::string>();
                    if (ls == "cpp" || ls == "c++") lang = 1;
                    else if (ls == "python" || ls == "py") lang = 2;
                    else if (ls == "csharp" || ls == "cs" || ls == "c#") lang = 3;
                }
            }
            part->setScriptLanguage(lang);
            if (sc.contains("path") && sc["path"].is_string()) {
                part->setScriptPath(sc["path"].get<std::string>());
            }
            if (sc.contains("enabled") && sc["enabled"].is_boolean()) {
                part->setScriptEnabled(sc["enabled"].get<bool>());
            }
        }
        part->setParent(scene->workspace());
    }

    if (doc.contains("lights")) {
        if (!doc["lights"].is_array()) {
            outError = "Scene 'lights' must be an array";
            return SE_ERR_JSON_SCHEMA;
        }
        for (const auto& lItem : doc["lights"]) {
            if (!lItem.is_object()) { outError = "Light entry must be object"; return SE_ERR_JSON_SCHEMA; }
            if (!lItem.contains("uuid") || !lItem["uuid"].is_number_unsigned()) { outError = "Light missing uuid"; return SE_ERR_JSON_SCHEMA; }
            std::uint64_t uuid = lItem["uuid"].get<std::uint64_t>();
            if (uuid <= 5 || !seenUuids.insert(uuid).second) { outError = "Duplicate or reserved light uuid"; return SE_ERR_JSON_SCHEMA; }
            std::string lname = lItem.value("name", "Light");
            int ltype = lItem.value("lightType", 1);
            Core::Vec3 lpos{0.0f, 6.0f, 0.0f}, ldir{0.0f, -1.0f, 0.0f}, lcol{1.0f, 0.95f, 0.85f};
            if (!ReadJsonVec3(lItem, "position", lpos, outError) ||
                !ReadJsonVec3(lItem, "direction", ldir, outError) ||
                !ReadJsonVec3(lItem, "color", lcol, outError)) {
                return SE_ERR_JSON_SCHEMA;
            }
            scene->registerExistingUuid(uuid);
            auto light = std::make_shared<Scene::LightInstance>(lname, uuid, ltype);
            light->setPosition(lpos);
            light->setDirection(ldir);
            light->setColor(lcol);
            light->setIntensity(lItem.value("intensity", 8.0f));
            light->setRange(lItem.value("range", 20.0f));
            light->setInnerConeDeg(lItem.value("innerConeDeg", 20.0f));
            light->setOuterConeDeg(lItem.value("outerConeDeg", 35.0f));
            light->setEnabled(lItem.value("enabled", true));
            light->setParent(scene->workspace());
        }
    }

    outScene = std::move(scene);
    return SE_OK;
}

SEStatus ProjectManager::CreateProject(const SEProjectCreateParams& params,
                                       ProjectConfig& outConfig,
                                       std::shared_ptr<Scene::DataModelRoot>& outScene,
                                       std::string& outError) {
    SEStatus st = ValidateCreateParams(params, outError);
    if (st != SE_OK) return st;

    std::error_code ec;
    auto baseDir = std::filesystem::weakly_canonical(Utf8ToPath(params.directoryPath), ec);
    auto root = baseDir / Utf8ToPath(params.name);
    std::filesystem::create_directories(root / "scenes", ec);
    if (ec) {
        outError = "Failed to create project directory: " + ec.message();
        return SE_ERR_IO;
    }

    ProjectConfig cfg;
    cfg.schemaVersion = 1;
    cfg.name = params.name;
    cfg.rootPath = std::filesystem::weakly_canonical(root, ec);
    cfg.projectFilePath = cfg.rootPath / kProjectFileName;
    cfg.sceneFilePath = cfg.rootPath / Utf8ToPath(kSceneRelPath);
    cfg.previewImagePath = cfg.rootPath / kPreviewRelPath;
    if (params.templateType == SE_TEMPLATE_WEB_ANIM) {
        cfg.webEntryFilePath = cfg.rootPath / Utf8ToPath(kWebEntryRelPath);
    }
    cfg.lastOpenedUtc = CurrentUtcIso8601();
    cfg.templateType = params.templateType;
    cfg.platform = params.platform;
    cfg.targetWidth = params.targetWidth;
    cfg.targetHeight = params.targetHeight;
    cfg.targetFps = params.targetFps;

    cfg.mobilePortrait = (params.targetHeight >= params.targetWidth);
    cfg.showSafeZones = (params.templateType == SE_TEMPLATE_3D_MOBILE || params.templateType == SE_TEMPLATE_VIDEO_SIM);
    cfg.showGrid = true;
    cfg.videoUseOrtho = false;
    cfg.videoBitrateKbps = 12000;
    cfg.videoDurationSec = (params.templateType == SE_TEMPLATE_WEB_ANIM) ? 16 : 5;
    cfg.simGravity = -9.81f;
    cfg.simTimeScale = 1.0f;
    cfg.showcaseTurntable = false;

    auto scene = std::make_shared<Scene::DataModelRoot>();
    PopulateTemplateScene(cfg.templateType, scene);

    if (cfg.templateType == SE_TEMPLATE_WEB_ANIM) {
        std::filesystem::create_directories(cfg.rootPath / "web", ec);
        std::filesystem::create_directories(cfg.rootPath / "audio" / "lines", ec);
        std::filesystem::create_directories(cfg.rootPath / "audio" / "sfx", ec);

        std::filesystem::path tplDir;
        bool copiedTemplate = false;
        if (LocateStudioAsset("assets/web_studio/starter_template", tplDir)) {
            std::error_code copyEc;
            if (std::filesystem::exists(tplDir / "index.html", copyEc)) {
                std::filesystem::copy_file(tplDir / "index.html", cfg.rootPath / "web" / "index.html",
                                           std::filesystem::copy_options::overwrite_existing, copyEc);
                std::filesystem::copy_file(tplDir / "scene.js", cfg.rootPath / "web" / "scene.js",
                                           std::filesystem::copy_options::overwrite_existing, copyEc);
                if (std::filesystem::exists(tplDir / "audio_script.json", copyEc)) {
                    std::filesystem::copy_file(tplDir / "audio_script.json", cfg.rootPath / "audio_script.json",
                                               std::filesystem::copy_options::overwrite_existing, copyEc);
                }
                copiedTemplate = !copyEc;
            }
        }
        if (!copiedTemplate) {
            const std::string fallbackHtml = R"HTML(<!DOCTYPE html>
<html lang="ru">
<head>
  <meta charset="utf-8" />
  <meta name="viewport" content="width=1920, height=1080, initial-scale=1.0" />
  <title>SpaceAnim Scene</title>
  <style>
    * { box-sizing: border-box; margin: 0; padding: 0; }
    html, body { width: 100%; height: 100%; overflow: hidden; background: #050505; }
    canvas#stage { width: 100%; height: 100%; display: block; object-fit: contain; background: #050505; }
  </style>
</head>
<body>
  <canvas id="stage" width="1920" height="1080"></canvas>
  <script src="/sdk/space_anim.js"></script>
  <script src="./scene.js"></script>
</body>
</html>
)HTML";
            const std::string fallbackJs = R"JS((function () {
  const studio = SpaceAnim.createStudio({
    canvasId: 'stage',
    width: 1920,
    height: 1080,
    fps: 60,
    duration: 12.0,
    seed: 1337,
    audioUrl: '/audio/master_mix.wav',
    lipSyncUrl: '/audio/lipsync.json',
    subtitlesUrl: '/audio/subtitles.json',
    chapters: [
      { time: 0.0, label: 'Intro' },
      { time: 6.0, label: 'Action' }
    ]
  });

  const stage = new SpaceAnim.StageMap('winter_base', { seed: 1337, weather: 'snow', weatherDensity: 1.0 });
  const commander = SpaceAnim.createPresetCharacter('commander', { id: 'commander', x: 640, y: 810, scale: 1.15, facing: 1 });
  const recruit = SpaceAnim.createPresetCharacter('recruit', { id: 'recruit', x: 1260, y: 815, scale: 1.08, facing: -1 });

  studio.setRenderFrame(function (ctx, t, state) {
    const cam = studio.camera;
    cam.reset();
    if (t < 6.0) {
      commander.setEmotion('calm', 0.6);
      commander.playAction('talk_gesture', { speed: 1.0 });
      recruit.setEmotion('calm', 0.4);
      recruit.playAction('idle', {});
    } else {
      commander.setEmotion('angry', 0.85);
      commander.playAction('command_gesture', { intensity: 1.0 });
      recruit.setEmotion('scared', 0.7);
      recruit.playAction('recoil', { startTime: 6.0 });
      if (t >= 6.0 && t < 6.45) cam.punch(10, t - 6.0);
    }

    stage.render(ctx, t, cam, studio.width, studio.height);
    commander.update(t, state.lipSyncFor('commander'), state.emotionBeatFor('commander'));
    recruit.update(t, state.lipSyncFor('recruit'), state.emotionBeatFor('recruit'));
    commander.render(ctx, cam, { coldWeather: true, t: t });
    recruit.render(ctx, cam, { coldWeather: true, t: t });
    stage.renderForeground(ctx, t, cam, studio.width, studio.height);
  });

  studio.start();
})();
)JS";
            if (!AtomicWriteString(cfg.rootPath / "web" / "index.html", fallbackHtml, outError) ||
                !AtomicWriteString(cfg.rootPath / "web" / "scene.js", fallbackJs, outError)) {
                return SE_ERR_IO;
            }
        }
    }

    st = WriteSceneJson(cfg.sceneFilePath, scene, outError);
    if (st != SE_OK) return st;
    st = WriteProjectJson(cfg, outError);
    if (st != SE_OK) return st;

    TouchRecentProject(cfg);
    outConfig = std::move(cfg);
    outScene = std::move(scene);
    return SE_OK;
}

SEStatus ProjectManager::OpenProject(const std::string& pathUtf8,
                                     ProjectConfig& outConfig,
                                     std::shared_ptr<Scene::DataModelRoot>& outScene,
                                     std::string& outError) {
    if (pathUtf8.empty()) {
        outError = "Project path is empty";
        return SE_ERR_INVALID_ARG;
    }

    std::error_code ec;
    auto inputPath = Utf8ToPath(pathUtf8);
    std::filesystem::path projFile = std::filesystem::is_directory(inputPath, ec)
        ? (inputPath / kProjectFileName)
        : inputPath;

    if (!std::filesystem::exists(projFile, ec)) {
        outError = "Project file not found: " + PathToUtf8(projFile);
        return SE_ERR_NOT_FOUND;
    }

    ProjectConfig cfg;
    SEStatus st = ReadAndValidateProjectJson(projFile, cfg, outError);
    if (st != SE_OK) return st;

    std::shared_ptr<Scene::DataModelRoot> scene;
    st = ReadAndValidateSceneJson(cfg.sceneFilePath, scene, outError);
    if (st != SE_OK) return st;

    cfg.lastOpenedUtc = CurrentUtcIso8601();
    WriteProjectJson(cfg, outError); // best-effort update timestamp
    TouchRecentProject(cfg);

    outConfig = std::move(cfg);
    outScene = std::move(scene);
    return SE_OK;
}

SEStatus ProjectManager::SaveProject(const ProjectConfig& config,
                                     const std::shared_ptr<Scene::DataModelRoot>& scene,
                                     std::string& outError) {
    ProjectConfig updated = config;
    updated.lastOpenedUtc = CurrentUtcIso8601();
    SEStatus st = WriteSceneJson(updated.sceneFilePath, scene, outError);
    if (st != SE_OK) return st;
    st = WriteProjectJson(updated, outError);
    if (st != SE_OK) return st;
    TouchRecentProject(updated);
    return SE_OK;
}

void ProjectManager::FillProjectInfo(const ProjectConfig& cfg, SEProjectInfo& outInfo) {
    std::memset(&outInfo, 0, sizeof(outInfo));
    CopyStr(outInfo.name, sizeof(outInfo.name), cfg.name);
    CopyStr(outInfo.rootPath, sizeof(outInfo.rootPath), PathToUtf8(cfg.rootPath));
    CopyStr(outInfo.projectFilePath, sizeof(outInfo.projectFilePath), PathToUtf8(cfg.projectFilePath));
    CopyStr(outInfo.sceneFilePath, sizeof(outInfo.sceneFilePath), PathToUtf8(cfg.sceneFilePath));
    CopyStr(outInfo.previewImagePath, sizeof(outInfo.previewImagePath), PathToUtf8(cfg.previewImagePath));
    CopyStr(outInfo.webEntryFilePath, sizeof(outInfo.webEntryFilePath),
            cfg.webEntryFilePath.empty() ? std::string{} : PathToUtf8(cfg.webEntryFilePath));
    CopyStr(outInfo.aspectLabel, sizeof(outInfo.aspectLabel), ComputeAspectLabel(cfg.targetWidth, cfg.targetHeight));
    CopyStr(outInfo.lastOpenedUtc, sizeof(outInfo.lastOpenedUtc), cfg.lastOpenedUtc);
    outInfo.templateType = cfg.templateType;
    outInfo.platform = cfg.platform;
    outInfo.targetWidth = cfg.targetWidth;
    outInfo.targetHeight = cfg.targetHeight;
    outInfo.targetFps = cfg.targetFps;
    outInfo.mobilePortrait = cfg.mobilePortrait ? 1 : 0;
    outInfo.showSafeZones = cfg.showSafeZones ? 1 : 0;
    outInfo.showGrid = cfg.showGrid ? 1 : 0;
    outInfo.videoUseOrtho = cfg.videoUseOrtho ? 1 : 0;
    outInfo.videoBitrateKbps = cfg.videoBitrateKbps;
    outInfo.videoDurationSec = cfg.videoDurationSec;
    outInfo.simGravity = cfg.simGravity;
    outInfo.simTimeScale = cfg.simTimeScale;
    outInfo.showcaseTurntable = cfg.showcaseTurntable ? 1 : 0;
}

void ProjectManager::FillRecentInfo(const RecentProjectEntry& entry, SEProjectInfo& outInfo) {
    std::memset(&outInfo, 0, sizeof(outInfo));
    CopyStr(outInfo.name, sizeof(outInfo.name), entry.name);
    CopyStr(outInfo.rootPath, sizeof(outInfo.rootPath), entry.rootPathUtf8);
    CopyStr(outInfo.projectFilePath, sizeof(outInfo.projectFilePath), entry.projectFileUtf8);
    CopyStr(outInfo.previewImagePath, sizeof(outInfo.previewImagePath), entry.previewImageUtf8);
    CopyStr(outInfo.aspectLabel, sizeof(outInfo.aspectLabel), ComputeAspectLabel(entry.targetWidth, entry.targetHeight));
    CopyStr(outInfo.lastOpenedUtc, sizeof(outInfo.lastOpenedUtc), entry.lastOpenedUtc);
    outInfo.templateType = entry.templateType;
    outInfo.platform = entry.platform;
    outInfo.targetWidth = entry.targetWidth;
    outInfo.targetHeight = entry.targetHeight;
    outInfo.targetFps = entry.targetFps;
}

SEStatus ProjectManager::ProbeFFmpeg(const std::string& configuredPathUtf8,
                                     SEFFmpegStatusInfo& outInfo,
                                     std::string& outError) {
    std::memset(&outInfo, 0, sizeof(outInfo));

    std::vector<std::string> candidates;
    if (!configuredPathUtf8.empty()) {
        candidates.push_back(configuredPathUtf8);
    } else {
        candidates.push_back("ffmpeg");
        // Check user-space imageio-ffmpeg binary cleanly if ffmpeg is not in PATH
        auto pyRes = RunProcessCapture({"python", "-c", "import imageio_ffmpeg; print(imageio_ffmpeg.get_ffmpeg_exe())"});
        if (pyRes.launched && pyRes.exitCode == 0) {
            std::string found = pyRes.output;
            while (!found.empty() && (found.back() == '\r' || found.back() == '\n' || found.back() == ' ')) {
                found.pop_back();
            }
            if (!found.empty()) {
                candidates.push_back(found);
            }
        }
    }

    for (const auto& exe : candidates) {
        auto res = RunProcessCapture({exe, "-version"});
        if (res.launched && res.exitCode == 0) {
            outInfo.available = 1;
            CopyStr(outInfo.resolvedPath, sizeof(outInfo.resolvedPath), exe);
            std::istringstream ss(res.output);
            std::string firstLine;
            std::getline(ss, firstLine);
            while (!firstLine.empty() && (firstLine.back() == '\r' || firstLine.back() == '\n')) firstLine.pop_back();
            CopyStr(outInfo.versionLine, sizeof(outInfo.versionLine), firstLine);
            return SE_OK;
        }
    }

    outInfo.available = 0;
    std::string msg = configuredPathUtf8.empty()
        ? "FFmpeg not found in system PATH or imageio-ffmpeg. Specify the ffmpeg executable path in Settings or Video Export."
        : ("FFmpeg executable failed or not found at: " + configuredPathUtf8);
    CopyStr(outInfo.errorMessage, sizeof(outInfo.errorMessage), msg);
    outError = msg;
    return SE_ERR_EXTERNAL_TOOL;
}

SEStatus ProjectManager::QueryGitStatus(const std::string& dirUtf8,
                                        SEGitStatusInfo& outInfo,
                                        std::string& outError) {
    std::memset(&outInfo, 0, sizeof(outInfo));
    auto verRes = RunProcessCapture({"git", "--version"});
    if (!verRes.launched || verRes.exitCode != 0) {
        outInfo.gitAvailable = 0;
        CopyStr(outInfo.summary, sizeof(outInfo.summary), "Git unavailable");
        outError = "git CLI is not installed or not in PATH";
        return SE_ERR_EXTERNAL_TOOL;
    }
    outInfo.gitAvailable = 1;

    std::string targetDir = dirUtf8.empty() ? PathToUtf8(std::filesystem::current_path()) : dirUtf8;
    auto checkRes = RunProcessCapture({"git", "-C", targetDir, "rev-parse", "--is-inside-work-tree"});
    if (!checkRes.launched || checkRes.exitCode != 0 || checkRes.output.find("true") == std::string::npos) {
        outInfo.isRepository = 0;
        CopyStr(outInfo.summary, sizeof(outInfo.summary), "No Git Repo");
        CopyStr(outInfo.details, sizeof(outInfo.details), "Directory is not a Git repository.");
        return SE_OK;
    }

    outInfo.isRepository = 1;
    auto stRes = RunProcessCapture({"git", "-C", targetDir, "status", "--porcelain=v1", "-b"});
    if (stRes.exitCode != 0) {
        outError = "git status failed: " + stRes.output;
        CopyStr(outInfo.summary, sizeof(outInfo.summary), "Git Error");
        return SE_ERR_EXTERNAL_TOOL;
    }

    std::istringstream ss(stRes.output);
    std::string line;
    std::string branch = "HEAD";
    int modified = 0;
    int untracked = 0;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("## ", 0) == 0) {
            std::string b = line.substr(3);
            auto dots = b.find("...");
            if (dots != std::string::npos) b = b.substr(0, dots);
            auto sp = b.find(' ');
            if (sp != std::string::npos) b = b.substr(0, sp);
            if (!b.empty()) branch = b;
        } else if (line.rfind("?? ", 0) == 0) {
            ++untracked;
        } else if (line.size() >= 3) {
            ++modified;
        }
    }

    outInfo.modifiedCount = modified;
    outInfo.untrackedCount = untracked;
    CopyStr(outInfo.branch, sizeof(outInfo.branch), branch);
    CopyStr(outInfo.details, sizeof(outInfo.details), stRes.output);

    std::string summary = "git: " + branch;
    if (modified == 0 && untracked == 0) {
        summary += " (clean)";
    } else {
        summary += " (" + std::to_string(modified) + "M, " + std::to_string(untracked) + "?)";
    }
    CopyStr(outInfo.summary, sizeof(outInfo.summary), summary);
    return SE_OK;
}

SEStatus ProjectManager::GitInitRepo(const std::string& dirUtf8, std::string& outError) {
    if (dirUtf8.empty()) {
        outError = "Repository directory is empty";
        return SE_ERR_INVALID_ARG;
    }
    auto res = RunProcessCapture({"git", "-C", dirUtf8, "init"});
    if (!res.launched || res.exitCode != 0) {
        outError = "git init failed: " + res.output;
        return SE_ERR_EXTERNAL_TOOL;
    }
    return SE_OK;
}

SEStatus ProjectManager::GitCommitAll(const std::string& dirUtf8,
                                      const std::string& message,
                                      std::string& outHash,
                                      std::string& outError) {
    if (dirUtf8.empty() || message.empty()) {
        outError = "Directory and commit message are required";
        return SE_ERR_INVALID_ARG;
    }
    auto addRes = RunProcessCapture({"git", "-C", dirUtf8, "add", "-A"});
    if (!addRes.launched || addRes.exitCode != 0) {
        outError = "git add failed: " + addRes.output;
        return SE_ERR_EXTERNAL_TOOL;
    }
    auto commitRes = RunProcessCapture({"git", "-C", dirUtf8, "commit", "-m", message});
    if (!commitRes.launched || commitRes.exitCode != 0) {
        outError = "git commit failed: " + commitRes.output;
        return SE_ERR_EXTERNAL_TOOL;
    }
    auto hashRes = RunProcessCapture({"git", "-C", dirUtf8, "rev-parse", "--short", "HEAD"});
    if (hashRes.launched && hashRes.exitCode == 0) {
        outHash = hashRes.output;
        while (!outHash.empty() && (outHash.back() == '\r' || outHash.back() == '\n' || outHash.back() == ' ')) {
            outHash.pop_back();
        }
    }
    return SE_OK;
}

} // namespace SpaceEngine::Project
