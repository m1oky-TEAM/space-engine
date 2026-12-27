// File: src/Scripting/ScriptManager.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include "../../Engine/Scene/DataModel/DataModel.hpp"
#include "../../include/space_script_api.h"
#include "../Networking/NetworkEngine.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace SpaceEngine::Scripting {

struct ScriptLogRecord {
    int32_t level = SE_LOG_INFO;
    std::string message;
};

struct ScriptInputState {
    std::array<uint8_t, 512> keys{};
    float mouseDeltaX = 0.0f;
    float mouseDeltaY = 0.0f;
};

class ScriptManager {
public:
    ScriptManager();
    ~ScriptManager();

    ScriptManager(const ScriptManager&) = delete;
    ScriptManager& operator=(const ScriptManager&) = delete;

    void BindScene(const std::filesystem::path& projectRoot,
                   const std::shared_ptr<Scene::DataModelRoot>& scene);
    void BindNetwork(Networking::NetworkEngine* net);
    void UnbindScene();

    // Lifecycle driven by EngineSession / Runtime
    SEStatus ReloadAll();
    void StartAll();
    void StepUpdate(float dtSeconds);
    void StepFixedUpdate(float fixedDtSeconds);
    void NotifyCollision(std::uint64_t entityA, std::uint64_t entityB);
    void NotifyServerEvent(std::uint32_t senderPeerId, const std::string& eventName, const std::string& payload);
    void NotifyClientEvent(const std::string& eventName, const std::string& payload);
    void StopAll();

    // Input forwarding
    void SetKeyState(int32_t keyCode, bool down);
    void SetMouseDelta(float dx, float dy);

    // Template creation (C++, Python, C#)
    SEStatus CreateScriptTemplate(SEScriptLanguage lang,
                                  const std::string& scriptName,
                                  std::string& outRelPath,
                                  std::string& outError);

    // Runtime diagnostics & console logs
    void FillRuntimeStatus(SEScriptRuntimeStatus& outStatus) const;
    std::size_t GetLogCount() const;
    bool GetLogEntry(std::size_t index, SEScriptLogEntry& outEntry) const;
    void ClearLogs();
    void PushLog(int32_t level, const std::string& msg);

    // Access host API & context for static/standalone C++ scripts
    static const SEScriptHostAPI* GetHostAPI();
    SEScriptContext* GetContext();

private:
    struct CppModule {
        std::filesystem::path sourcePath;
        std::filesystem::path dllPath;
        std::filesystem::file_time_type lastWrite{};
        void* nativeHandle = nullptr;
        SEScriptInitFn fnInit = nullptr;
        SEScriptOnStartFn fnStart = nullptr;
        SEScriptOnUpdateFn fnUpdate = nullptr;
        SEScriptOnFixedUpdateFn fnFixedUpdate = nullptr;
        SEScriptOnCollisionFn fnCollision = nullptr;
        SEScriptOnDestroyFn fnDestroy = nullptr;
        SEScriptOnServerEventFn fnServerEvent = nullptr;
        SEScriptOnClientEventFn fnClientEvent = nullptr;
    };

    struct AttachedInstance {
        std::uint64_t entityId = 0;
        SEScriptLanguage language = SE_SCRIPT_NONE;
        std::filesystem::path absPath;
        std::string csharpClassName;
        bool started = false;
    };

    void ProbeToolchains();
    bool EnsurePythonInitialized();
    bool EnsureCSharpHostInitialized();

    bool LoadOrCompileCppModule(const std::filesystem::path& sourcePath, CppModule& outMod);
    void UnloadCppModule(CppModule& mod);
    void UnloadAllCppModules();

    bool LoadPythonScript(const std::filesystem::path& scriptPath);
    bool BuildAndLoadCSharpScripts(const std::vector<std::filesystem::path>& csFiles);

    void CheckHotReloadFiles();

    std::filesystem::path m_ProjectRoot;
    std::shared_ptr<Scene::DataModelRoot> m_Scene;
    std::unique_ptr<SEScriptContext> m_Context;

    bool m_IsRunning = false;
    int m_CppReloadGen = 0;
    int m_CSharpReloadGen = 0;
    float m_HotReloadPollAccum = 0.0f;

    std::vector<AttachedInstance> m_Attached;
    std::unordered_map<std::string, CppModule> m_CppModules;
    std::unordered_map<std::string, std::filesystem::file_time_type> m_PyTimestamps;
    std::unordered_map<std::string, std::filesystem::file_time_type> m_CsTimestamps;

    // Toolchain probe state
    bool m_Probed = false;
    bool m_CppAvailable = false;
    bool m_PythonAvailable = false;
    bool m_CSharpAvailable = false;
    std::string m_CppSummary;
    std::string m_PythonSummary;
    std::string m_CSharpSummary;
    std::string m_VcvarsPath;
    std::string m_GppPath;
    std::string m_PythonDllPath;
    std::string m_DotnetExePath;
    std::string m_HostfxrDllPath;
    std::string m_DotnetTfm;

    // Embedded Python runtime state (dynamically loaded)
    bool m_PyInitialized = false;
    void* m_PyDllHandle = nullptr;
    void* m_PySpaceApiModule = nullptr;

    // Embedded .NET CoreCLR hostfxr state (dynamically loaded)
    bool m_CsHostInitialized = false;
    void* m_HostfxrHandle = nullptr;
    void* m_HostfxrContext = nullptr;
    void* m_CsInitHostFn = nullptr;
    void* m_CsLoadUserAssemblyFn = nullptr;
    void* m_CsDispatchStartFn = nullptr;
    void* m_CsDispatchUpdateFn = nullptr;
    void* m_CsDispatchFixedUpdateFn = nullptr;
    void* m_CsDispatchCollisionFn = nullptr;
    void* m_CsDispatchDestroyFn = nullptr;
    void* m_CsDispatchServerEventFn = nullptr;
    void* m_CsDispatchClientEventFn = nullptr;

    mutable std::mutex m_LogMutex;
    std::vector<ScriptLogRecord> m_Logs;
};

} // namespace SpaceEngine::Scripting
