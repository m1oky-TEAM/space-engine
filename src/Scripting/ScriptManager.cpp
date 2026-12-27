// File: src/Scripting/ScriptManager.cpp
#include "ScriptManager.hpp"
#include "../Project/ProjectManager.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

struct SEScriptContext {
    std::shared_ptr<SpaceEngine::Scene::DataModelRoot> scene;
    SpaceEngine::Scripting::ScriptManager* manager = nullptr;
    SpaceEngine::Networking::NetworkEngine* network = nullptr;
    SpaceEngine::Scripting::ScriptInputState input;
};

namespace {

namespace fs = std::filesystem;
using namespace SpaceEngine;

std::string PathToUtf8(const fs::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

fs::path Utf8ToPath(const std::string& s) {
    return fs::path(reinterpret_cast<const char8_t*>(s.data()),
                    reinterpret_cast<const char8_t*>(s.data() + s.size()));
}

bool IsFiniteVec3(const SEScriptVec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

std::shared_ptr<Scene::PartInstance> FindPartSafe(SEScriptContext* ctx, uint64_t entityId) {
    if (!ctx || !ctx->scene || entityId == 0) return nullptr;
    return std::dynamic_pointer_cast<Scene::PartInstance>(ctx->scene->findByUuid(entityId));
}

fs::path LocateRepoIncludeDir() {
    std::error_code ec;
    fs::path p;
    if (Project::ProjectManager::LocateStudioAsset("include/space_script_api.h", p)) {
        return p.parent_path();
    }
    fs::path cwd = fs::current_path(ec);
    if (fs::exists(cwd / "include" / "space_script_api.h", ec)) {
        return cwd / "include";
    }
    return {};
}

fs::path LocatePythonSdkDir() {
    std::error_code ec;
    fs::path p;
    if (Project::ProjectManager::LocateStudioAsset("assets/scripting/python/space_api.py", p)) {
        return p.parent_path();
    }
    fs::path cwd = fs::current_path(ec);
    if (fs::exists(cwd / "assets" / "scripting" / "python" / "space_api.py", ec)) {
        return cwd / "assets" / "scripting" / "python";
    }
    return {};
}

int RunShellCapture(const std::string& cmdLine, std::string& outText) {
    outText.clear();
#ifdef _WIN32
    std::string wrapped = "cmd /c \"" + cmdLine + " 2>&1\"";
    FILE* pipe = _popen(wrapped.c_str(), "r");
#else
    std::string wrapped = cmdLine + " 2>&1";
    FILE* pipe = popen(wrapped.c_str(), "r");
#endif
    if (!pipe) {
        outText = "Failed to spawn process";
        return -1;
    }
    char buf[512];
    while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
        outText += buf;
    }
#ifdef _WIN32
    return _pclose(pipe);
#else
    return pclose(pipe);
#endif
}

std::string SanitizeIdentifier(const std::string& raw) {
    std::string out;
    for (unsigned char c : raw) {
        if (std::isalnum(c) || c == '_') out.push_back(static_cast<char>(c));
    }
    if (out.empty() || std::isdigit(static_cast<unsigned char>(out[0]))) {
        out = "Script_" + out;
    }
    return out;
}

#ifdef _WIN32
std::string FindExeWin(const std::string& name) {
    char buf[MAX_PATH * 2]{};
    if (SearchPathA(nullptr, name.c_str(), nullptr, static_cast<DWORD>(sizeof(buf)), buf, nullptr) > 0) {
        return std::string(buf);
    }
    return {};
}

std::string FindVcvarsWin() {
    std::error_code ec;
    fs::path vswhere = "C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe";
    if (fs::exists(vswhere, ec)) {
        std::string out;
        std::string cmd = "\"" + PathToUtf8(vswhere) + "\" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath";
        if (RunShellCapture(cmd, out) == 0) {
            std::istringstream iss(out);
            std::string line;
            if (std::getline(iss, line)) {
                while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
                fs::path bat = fs::path(line) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat";
                if (fs::exists(bat, ec)) return PathToUtf8(bat);
            }
        }
    }
    const char* known[] = {
        "C:/Program Files/Microsoft Visual Studio/18/Professional/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files/Microsoft Visual Studio/18/Community/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files/Microsoft Visual Studio/2022/Professional/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files/Microsoft Visual Studio/2022/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
    };
    for (const char* k : known) {
        if (fs::exists(k, ec)) return k;
    }
    return {};
}
#endif

// Minimal Python C API function pointers (loaded dynamically from python3xx.dll)
struct PyAPI {
    using PyObj = void*;
    int   (*Py_IsInitialized)(void) = nullptr;
    void  (*Py_InitializeEx)(int) = nullptr;
    int   (*PyRun_SimpleString)(const char*) = nullptr;
    PyObj (*PyImport_ImportModule)(const char*) = nullptr;
    PyObj (*PyObject_GetAttrString)(PyObj, const char*) = nullptr;
    PyObj (*PyObject_CallFunctionObjArgs)(PyObj, ...) = nullptr;
    PyObj (*PyLong_FromUnsignedLongLong)(unsigned long long) = nullptr;
    PyObj (*PyFloat_FromDouble)(double) = nullptr;
    PyObj (*PyUnicode_FromString)(const char*) = nullptr;
    long  (*PyLong_AsLong)(PyObj) = nullptr;
    void  (*Py_DecRef)(PyObj) = nullptr;
    PyObj (*PyErr_Occurred)(void) = nullptr;
    void  (*PyErr_Clear)(void) = nullptr;

    bool LoadFrom(void* lib) {
#ifdef _WIN32
        auto sym = [&](const char* n) -> void* { return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(lib), n)); };
#else
        auto sym = [&](const char* n) -> void* { return dlsym(lib, n); };
#endif
        Py_IsInitialized            = reinterpret_cast<decltype(Py_IsInitialized)>(sym("Py_IsInitialized"));
        Py_InitializeEx             = reinterpret_cast<decltype(Py_InitializeEx)>(sym("Py_InitializeEx"));
        PyRun_SimpleString          = reinterpret_cast<decltype(PyRun_SimpleString)>(sym("PyRun_SimpleString"));
        PyImport_ImportModule       = reinterpret_cast<decltype(PyImport_ImportModule)>(sym("PyImport_ImportModule"));
        PyObject_GetAttrString      = reinterpret_cast<decltype(PyObject_GetAttrString)>(sym("PyObject_GetAttrString"));
        PyObject_CallFunctionObjArgs= reinterpret_cast<decltype(PyObject_CallFunctionObjArgs)>(sym("PyObject_CallFunctionObjArgs"));
        PyLong_FromUnsignedLongLong = reinterpret_cast<decltype(PyLong_FromUnsignedLongLong)>(sym("PyLong_FromUnsignedLongLong"));
        PyFloat_FromDouble          = reinterpret_cast<decltype(PyFloat_FromDouble)>(sym("PyFloat_FromDouble"));
        PyUnicode_FromString        = reinterpret_cast<decltype(PyUnicode_FromString)>(sym("PyUnicode_FromString"));
        PyLong_AsLong               = reinterpret_cast<decltype(PyLong_AsLong)>(sym("PyLong_AsLong"));
        Py_DecRef                   = reinterpret_cast<decltype(Py_DecRef)>(sym("Py_DecRef"));
        PyErr_Occurred              = reinterpret_cast<decltype(PyErr_Occurred)>(sym("PyErr_Occurred"));
        PyErr_Clear                 = reinterpret_cast<decltype(PyErr_Clear)>(sym("PyErr_Clear"));
        return Py_IsInitialized && Py_InitializeEx && PyRun_SimpleString &&
               PyImport_ImportModule && PyObject_GetAttrString && PyObject_CallFunctionObjArgs &&
               PyLong_FromUnsignedLongLong && PyFloat_FromDouble && PyUnicode_FromString && Py_DecRef;
    }
};

PyAPI g_Py;

// Minimal .NET hostfxr C API (loaded dynamically from hostfxr.dll)
#ifdef _WIN32
using char_t = wchar_t;
#define HOSTFXR_CALLTYPE __cdecl
#define CORECLR_DELEGATE_CALLTYPE __stdcall
#else
using char_t = char;
#define HOSTFXR_CALLTYPE
#define CORECLR_DELEGATE_CALLTYPE
#endif

using hostfxr_handle = void*;
using hostfxr_initialize_for_runtime_config_fn = int32_t (HOSTFXR_CALLTYPE*)(const char_t* runtime_config_path, const void* parameters, hostfxr_handle* host_context_handle);
using hostfxr_get_runtime_delegate_fn = int32_t (HOSTFXR_CALLTYPE*)(hostfxr_handle host_context_handle, int32_t type, void** delegate);
using hostfxr_close_fn = int32_t (HOSTFXR_CALLTYPE*)(hostfxr_handle host_context_handle);
using load_assembly_and_get_function_pointer_fn = int32_t (CORECLR_DELEGATE_CALLTYPE*)(
    const char_t* assembly_path,
    const char_t* type_name,
    const char_t* method_name,
    const char_t* delegate_type_name,
    void* reserved,
    void** delegate);

constexpr int32_t kHdtLoadAssemblyAndGetFunctionPointer = 5;
const char_t* const kUnmanagedCallersOnlyMethod = reinterpret_cast<const char_t*>(-1);

using CsInitHostFn         = void (*)(void* apiPtr, void* ctxPtr);
using CsLoadUserAssemblyFn = int32_t (*)(const char* dllPathUtf8);
using CsDispatchStartFn    = void (*)(const char* classNameUtf8, uint64_t entityId);
using CsDispatchUpdateFn   = void (*)(const char* classNameUtf8, uint64_t entityId, float dt);
using CsDispatchCollisionFn= void (*)(const char* classNameUtf8, uint64_t entityId, uint64_t otherId);
using CsDispatchServerEvFn = void (*)(const char* classNameUtf8, uint32_t senderPeerId, const char* evName, const char* payload);
using CsDispatchClientEvFn = void (*)(const char* classNameUtf8, const char* evName, const char* payload);

const char* kSpaceApiCsSource = R"CS(// Auto-generated Space Engine Studio C# Native Host API
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;

namespace SpaceEngine.Scripting
{
    [StructLayout(LayoutKind.Sequential)]
    public struct Vec3
    {
        public float X;
        public float Y;
        public float Z;
        public Vec3(float x, float y, float z) { X = x; Y = y; Z = z; }
        public override string ToString() => $"({X:F3}, {Y:F3}, {Z:F3})";
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct RaycastHit
    {
        public int Hit;
        public ulong EntityId;
        public float Distance;
        public Vec3 Point;
        public Vec3 Normal;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct HostApiTable
    {
        public uint ApiVersion;
        public delegate* unmanaged[Cdecl]<IntPtr, byte*, ulong> FindEntityByName;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, int> EntityExists;
        public delegate* unmanaged[Cdecl]<IntPtr, byte*, byte*, ulong> CreateEntity;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, int> DestroyEntity;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, Vec3*, int> GetPosition;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, Vec3, int> SetPosition;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, Vec3*, int> GetRotation;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, Vec3, int> SetRotation;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, Vec3*, int> GetScale;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, Vec3, int> SetScale;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, byte*, float*, int> GetPropertyFloat;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, byte*, float, int> SetPropertyFloat;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, byte*, Vec3*, int> GetPropertyVec3;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, byte*, Vec3, int> SetPropertyVec3;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, byte*, int*, int> GetPropertyBool;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, byte*, int, int> SetPropertyBool;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, byte*, byte*, nuint, int> GetPropertyString;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, byte*, byte*, int> SetPropertyString;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, Vec3, int> ApplyForce;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, Vec3, int> SetVelocity;
        public delegate* unmanaged[Cdecl]<IntPtr, ulong, Vec3*, int> GetVelocity;
        public delegate* unmanaged[Cdecl]<IntPtr, Vec3, Vec3, float, RaycastHit*, int> Raycast;
        public delegate* unmanaged[Cdecl]<IntPtr, int, int> IsKeyDown;
        public delegate* unmanaged[Cdecl]<IntPtr, float*, float*, void> GetMouseDelta;
        public delegate* unmanaged[Cdecl]<IntPtr, byte*, void> LogInfo;
        public delegate* unmanaged[Cdecl]<IntPtr, byte*, void> LogWarn;
        public delegate* unmanaged[Cdecl]<IntPtr, byte*, void> LogError;
        public delegate* unmanaged[Cdecl]<IntPtr, int> NetGetRole;
        public delegate* unmanaged[Cdecl]<IntPtr, uint> NetGetLocalPeerId;
        public delegate* unmanaged[Cdecl]<IntPtr, byte*, byte*, int> NetFireServer;
        public delegate* unmanaged[Cdecl]<IntPtr, uint, byte*, byte*, int> NetFireClient;
        public delegate* unmanaged[Cdecl]<IntPtr, byte*, byte*, int> NetFireAllClients;
        public delegate* unmanaged[Cdecl]<IntPtr, byte*, byte*, byte*, nuint, int> NetInvokeServer;
    }

    public static unsafe class SpaceApi
    {
        private static HostApiTable* _api;
        private static IntPtr _ctx;

        internal static void Bind(IntPtr apiPtr, IntPtr ctxPtr)
        {
            _api = (HostApiTable*)apiPtr;
            _ctx = ctxPtr;
        }

        private static byte[] ToUtf8Z(string s)
        {
            var raw = System.Text.Encoding.UTF8.GetBytes(s ?? "");
            var buf = new byte[raw.Length + 1];
            Buffer.BlockCopy(raw, 0, buf, 0, raw.Length);
            return buf;
        }

        public static ulong FindEntity(string name)
        {
            var b = ToUtf8Z(name);
            fixed (byte* p = b) return _api->FindEntityByName(_ctx, p);
        }

        public static bool EntityExists(ulong id) => _api->EntityExists(_ctx, id) != 0;

        public static ulong CreateEntity(string name, string shape = "Cube")
        {
            var bn = ToUtf8Z(name);
            var bs = ToUtf8Z(shape);
            fixed (byte* pn = bn)
            fixed (byte* ps = bs)
                return _api->CreateEntity(_ctx, pn, ps);
        }

        public static bool DestroyEntity(ulong id) => _api->DestroyEntity(_ctx, id) != 0;

        public static Vec3 GetPosition(ulong id) { Vec3 v = default; _api->GetPosition(_ctx, id, &v); return v; }
        public static bool SetPosition(ulong id, Vec3 pos) => _api->SetPosition(_ctx, id, pos) != 0;
        public static Vec3 GetRotation(ulong id) { Vec3 v = default; _api->GetRotation(_ctx, id, &v); return v; }
        public static bool SetRotation(ulong id, Vec3 rot) => _api->SetRotation(_ctx, id, rot) != 0;
        public static Vec3 GetScale(ulong id) { Vec3 v = default; _api->GetScale(_ctx, id, &v); return v; }
        public static bool SetScale(ulong id, Vec3 scale) => _api->SetScale(_ctx, id, scale) != 0;

        public static float GetPropertyFloat(ulong id, string prop)
        {
            float v = 0f;
            var bp = ToUtf8Z(prop);
            fixed (byte* pp = bp) _api->GetPropertyFloat(_ctx, id, pp, &v);
            return v;
        }

        public static bool SetPropertyFloat(ulong id, string prop, float val)
        {
            var bp = ToUtf8Z(prop);
            fixed (byte* pp = bp) return _api->SetPropertyFloat(_ctx, id, pp, val) != 0;
        }

        public static bool ApplyForce(ulong id, Vec3 force) => _api->ApplyForce(_ctx, id, force) != 0;
        public static bool SetVelocity(ulong id, Vec3 vel) => _api->SetVelocity(_ctx, id, vel) != 0;
        public static Vec3 GetVelocity(ulong id) { Vec3 v = default; _api->GetVelocity(_ctx, id, &v); return v; }
        public static bool IsKeyDown(int keyCode) => _api->IsKeyDown(_ctx, keyCode) != 0;

        public static void LogInfo(string msg) { var b = ToUtf8Z(msg); fixed (byte* p = b) _api->LogInfo(_ctx, p); }
        public static void LogWarn(string msg) { var b = ToUtf8Z(msg); fixed (byte* p = b) _api->LogWarn(_ctx, p); }
        public static void LogError(string msg) { var b = ToUtf8Z(msg); fixed (byte* p = b) _api->LogError(_ctx, p); }

        public static int NetGetRole() => _api->NetGetRole(_ctx);
        public static uint NetGetLocalPeerId() => _api->NetGetLocalPeerId(_ctx);
        public static bool FireServer(string ev, string payload) { var be = ToUtf8Z(ev); var bp = ToUtf8Z(payload); fixed (byte* pe = be) fixed (byte* pp = bp) return _api->NetFireServer(_ctx, pe, pp) != 0; }
        public static bool FireClient(uint peerId, string ev, string payload) { var be = ToUtf8Z(ev); var bp = ToUtf8Z(payload); fixed (byte* pe = be) fixed (byte* pp = bp) return _api->NetFireClient(_ctx, peerId, pe, pp) != 0; }
        public static bool FireAllClients(string ev, string payload) { var be = ToUtf8Z(ev); var bp = ToUtf8Z(payload); fixed (byte* pe = be) fixed (byte* pp = bp) return _api->NetFireAllClients(_ctx, pe, pp) != 0; }
    }

    public abstract class SpaceScript
    {
        public virtual void OnStart(ulong entityId) {}
        public virtual void OnUpdate(ulong entityId, float dt) {}
        public virtual void OnFixedUpdate(ulong entityId, float fixedDt) {}
        public virtual void OnCollision(ulong entityId, ulong otherId) {}
        public virtual void OnDestroy(ulong entityId) {}
        public virtual void OnServerEvent(uint senderPeerId, string eventName, string payload) {}
        public virtual void OnClientEvent(string eventName, string payload) {}
    }

    internal sealed class CollectibleScriptAlc : AssemblyLoadContext
    {
        public CollectibleScriptAlc() : base(isCollectible: true) {}
        protected override Assembly? Load(AssemblyName assemblyName)
        {
            if (string.Equals(assemblyName.Name, "SpaceHostBridge", StringComparison.OrdinalIgnoreCase))
                return typeof(SpaceScript).Assembly;
            return null;
        }
    }

    public static class ScriptBridge
    {
        private static CollectibleScriptAlc? _alc;
        private static readonly Dictionary<string, SpaceScript> _instances = new(StringComparer.OrdinalIgnoreCase);

        [UnmanagedCallersOnly]
        public static void InitHost(IntPtr apiPtr, IntPtr ctxPtr)
        {
            SpaceApi.Bind(apiPtr, ctxPtr);
        }

        [UnmanagedCallersOnly]
        public static int LoadUserAssembly(IntPtr dllPathUtf8)
        {
            try
            {
                _instances.Clear();
                if (_alc != null)
                {
                    _alc.Unload();
                    _alc = null;
                    GC.Collect();
                    GC.WaitForPendingFinalizers();
                }

                string path = Marshal.PtrToStringUTF8(dllPathUtf8) ?? "";
                if (!File.Exists(path))
                {
                    SpaceApi.LogError($"[C#] User assembly not found: {path}");
                    return 0;
                }

                _alc = new CollectibleScriptAlc();
                using var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite);
                var asm = _alc.LoadFromStream(fs);
                foreach (var t in asm.GetTypes())
                {
                    if (!t.IsAbstract && typeof(SpaceScript).IsAssignableFrom(t))
                    {
                        if (Activator.CreateInstance(t) is SpaceScript inst)
                        {
                            _instances[t.Name] = inst;
                        }
                    }
                }
                return 1;
            }
            catch (Exception ex)
            {
                SpaceApi.LogError($"[C#] LoadUserAssembly failed: {ex}");
                return 0;
            }
        }

        private static SpaceScript? Resolve(IntPtr classNameUtf8)
        {
            string name = Marshal.PtrToStringUTF8(classNameUtf8) ?? "";
            if (_instances.TryGetValue(name, out var inst)) return inst;
            foreach (var kv in _instances) return kv.Value;
            return null;
        }

        [UnmanagedCallersOnly]
        public static void DispatchStart(IntPtr classNameUtf8, ulong entityId)
        {
            try { Resolve(classNameUtf8)?.OnStart(entityId); }
            catch (Exception ex) { SpaceApi.LogError($"[C#] OnStart exception: {ex}"); }
        }

        [UnmanagedCallersOnly]
        public static void DispatchUpdate(IntPtr classNameUtf8, ulong entityId, float dt)
        {
            try { Resolve(classNameUtf8)?.OnUpdate(entityId, dt); }
            catch (Exception ex) { SpaceApi.LogError($"[C#] OnUpdate exception: {ex}"); }
        }

        [UnmanagedCallersOnly]
        public static void DispatchFixedUpdate(IntPtr classNameUtf8, ulong entityId, float fixedDt)
        {
            try { Resolve(classNameUtf8)?.OnFixedUpdate(entityId, fixedDt); }
            catch (Exception ex) { SpaceApi.LogError($"[C#] OnFixedUpdate exception: {ex}"); }
        }

        [UnmanagedCallersOnly]
        public static void DispatchCollision(IntPtr classNameUtf8, ulong entityId, ulong otherId)
        {
            try { Resolve(classNameUtf8)?.OnCollision(entityId, otherId); }
            catch (Exception ex) { SpaceApi.LogError($"[C#] OnCollision exception: {ex}"); }
        }

        [UnmanagedCallersOnly]
        public static void DispatchDestroy(IntPtr classNameUtf8, ulong entityId)
        {
            try { Resolve(classNameUtf8)?.OnDestroy(entityId); }
            catch (Exception ex) { SpaceApi.LogError($"[C#] OnDestroy exception: {ex}"); }
        }

        [UnmanagedCallersOnly]
        public static void DispatchServerEvent(IntPtr classNameUtf8, uint senderPeerId, IntPtr evNameUtf8, IntPtr payloadUtf8)
        {
            try { Resolve(classNameUtf8)?.OnServerEvent(senderPeerId, Marshal.PtrToStringUTF8(evNameUtf8) ?? "", Marshal.PtrToStringUTF8(payloadUtf8) ?? ""); }
            catch (Exception ex) { SpaceApi.LogError($"[C#] OnServerEvent exception: {ex}"); }
        }

        [UnmanagedCallersOnly]
        public static void DispatchClientEvent(IntPtr classNameUtf8, IntPtr evNameUtf8, IntPtr payloadUtf8)
        {
            try { Resolve(classNameUtf8)?.OnClientEvent(Marshal.PtrToStringUTF8(evNameUtf8) ?? "", Marshal.PtrToStringUTF8(payloadUtf8) ?? ""); }
            catch (Exception ex) { SpaceApi.LogError($"[C#] OnClientEvent exception: {ex}"); }
        }
    }
}
)CS";

} // namespace

// ======================= Exported Native C ABI (space_script_api.h) =======================

extern "C" {

SPACE_SCRIPT_API uint64_t se_script_find_entity_by_name(SEScriptContext* ctx, const char* nameUtf8) {
    if (!ctx || !ctx->scene || !ctx->scene->workspace() || !nameUtf8 || !nameUtf8[0]) return 0;
    auto node = ctx->scene->workspace()->findFirstChild(nameUtf8);
    return node ? node->uuid() : 0;
}

SPACE_SCRIPT_API int32_t se_script_entity_exists(SEScriptContext* ctx, uint64_t entityId) {
    return FindPartSafe(ctx, entityId) ? 1 : 0;
}

SPACE_SCRIPT_API uint64_t se_script_create_entity(SEScriptContext* ctx, const char* nameUtf8, const char* shapeUtf8) {
    if (!ctx || !ctx->scene || !ctx->scene->workspace()) return 0;
    uint64_t id = ctx->scene->allocateUuid();
    std::string name = (nameUtf8 && nameUtf8[0]) ? nameUtf8 : ("Entity_" + std::to_string(id));
    std::string shape = (shapeUtf8 && shapeUtf8[0]) ? shapeUtf8 : "Cube";
    if (shape != "Cube" && shape != "Sphere" && shape != "Cylinder" && shape != "Wedge") shape = "Cube";
    auto part = std::make_shared<Scene::PartInstance>(name, id);
    part->setShape(shape);
    part->setParent(ctx->scene->workspace());
    return id;
}

SPACE_SCRIPT_API int32_t se_script_destroy_entity(SEScriptContext* ctx, uint64_t entityId) {
    if (!ctx || !ctx->scene || entityId <= 5) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p || p->name() == "Baseplate") return 0;
    return ctx->scene->removeChildByUuid(entityId) ? 1 : 0;
}

SPACE_SCRIPT_API int32_t se_script_get_position(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outPos) {
    if (!outPos) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    auto v = p->position();
    *outPos = {v.x, v.y, v.z};
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_set_position(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 pos) {
    if (!IsFiniteVec3(pos)) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    p->setPosition({pos.x, pos.y, pos.z});
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_get_rotation(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outRot) {
    if (!outRot) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    auto v = p->rotation();
    *outRot = {v.x, v.y, v.z};
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_set_rotation(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 rot) {
    if (!IsFiniteVec3(rot)) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    p->setRotation({rot.x, rot.y, rot.z});
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_get_scale(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outScale) {
    if (!outScale) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    auto v = p->size();
    *outScale = {v.x, v.y, v.z};
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_set_scale(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 scale) {
    if (!IsFiniteVec3(scale)) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    p->setSize({scale.x, scale.y, scale.z});
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_get_property_float(SEScriptContext* ctx, uint64_t entityId, const char* propName, float* outVal) {
    if (!propName || !outVal) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    std::string k(propName);
    if (k == "roughness" || k == "Roughness") { *outVal = p->roughness(); return 1; }
    if (k == "metallic" || k == "Metallic") { *outVal = p->metallic(); return 1; }
    if (k == "ao" || k == "AO") { *outVal = p->ao(); return 1; }
    if (k == "emissiveStrength" || k == "EmissiveStrength") { *outVal = p->emissiveStrength(); return 1; }
    if (k == "normalStrength" || k == "NormalStrength") { *outVal = p->normalStrength(); return 1; }
    return 0;
}

SPACE_SCRIPT_API int32_t se_script_set_property_float(SEScriptContext* ctx, uint64_t entityId, const char* propName, float val) {
    if (!propName || !std::isfinite(val)) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    std::string k(propName);
    if (k == "roughness" || k == "Roughness") { p->setRoughness(val); return 1; }
    if (k == "metallic" || k == "Metallic") { p->setMetallic(val); return 1; }
    if (k == "ao" || k == "AO") { p->setAo(val); return 1; }
    if (k == "emissiveStrength" || k == "EmissiveStrength") { p->setEmissiveStrength(val); return 1; }
    if (k == "normalStrength" || k == "NormalStrength") { p->setNormalStrength(val); return 1; }
    return 0;
}

SPACE_SCRIPT_API int32_t se_script_get_property_vec3(SEScriptContext* ctx, uint64_t entityId, const char* propName, SEScriptVec3* outVal) {
    if (!propName || !outVal) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    std::string k(propName);
    Core::Vec3 v{};
    if (k == "color" || k == "Color") v = p->color();
    else if (k == "emissiveColor" || k == "EmissiveColor") v = p->emissiveColor();
    else if (k == "position" || k == "Position") v = p->position();
    else if (k == "rotation" || k == "Rotation") v = p->rotation();
    else if (k == "size" || k == "Size") v = p->size();
    else if (k == "velocity" || k == "Velocity") v = p->velocity;
    else return 0;
    *outVal = {v.x, v.y, v.z};
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_set_property_vec3(SEScriptContext* ctx, uint64_t entityId, const char* propName, SEScriptVec3 val) {
    if (!propName || !IsFiniteVec3(val)) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    std::string k(propName);
    Core::Vec3 v{val.x, val.y, val.z};
    if (k == "color" || k == "Color") { p->setColor(v); return 1; }
    if (k == "emissiveColor" || k == "EmissiveColor") { p->setEmissiveColor(v); return 1; }
    if (k == "position" || k == "Position") { p->setPosition(v); return 1; }
    if (k == "rotation" || k == "Rotation") { p->setRotation(v); return 1; }
    if (k == "size" || k == "Size") { p->setSize(v); return 1; }
    if (k == "velocity" || k == "Velocity") { p->velocity = v; return 1; }
    return 0;
}

SPACE_SCRIPT_API int32_t se_script_get_property_bool(SEScriptContext* ctx, uint64_t entityId, const char* propName, int32_t* outVal) {
    if (!propName || !outVal) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    std::string k(propName);
    if (k == "anchored" || k == "Anchored") { *outVal = p->anchored() ? 1 : 0; return 1; }
    return 0;
}

SPACE_SCRIPT_API int32_t se_script_set_property_bool(SEScriptContext* ctx, uint64_t entityId, const char* propName, int32_t val) {
    if (!propName) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p || p->name() == "Baseplate") return 0;
    std::string k(propName);
    if (k == "anchored" || k == "Anchored") { p->setAnchored(val != 0); return 1; }
    return 0;
}

SPACE_SCRIPT_API int32_t se_script_get_property_string(SEScriptContext* ctx, uint64_t entityId, const char* propName, char* outBuf, size_t bufSize) {
    if (!propName || !outBuf || bufSize == 0) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    std::string k(propName);
    std::string val;
    if (k == "name" || k == "Name") val = p->name();
    else if (k == "shape" || k == "Shape") val = p->shape();
    else if (k == "normalMapPath" || k == "NormalMapPath") val = p->normalMapPath();
    else return 0;
    std::size_t n = std::min(val.size(), bufSize - 1);
    std::memcpy(outBuf, val.data(), n);
    outBuf[n] = '\0';
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_set_property_string(SEScriptContext* ctx, uint64_t entityId, const char* propName, const char* valUtf8) {
    if (!propName || !valUtf8) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    std::string k(propName);
    if ((k == "name" || k == "Name") && p->name() != "Baseplate") { p->setName(valUtf8); return 1; }
    if (k == "normalMapPath" || k == "NormalMapPath") { p->setNormalMapPath(valUtf8); return 1; }
    return 0;
}

SPACE_SCRIPT_API int32_t se_script_apply_force(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 force) {
    if (!IsFiniteVec3(force)) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p || p->anchored()) return 0;
    p->accumulatedForce += Core::Vec3{force.x, force.y, force.z};
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_set_velocity(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 velocity) {
    if (!IsFiniteVec3(velocity)) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p || p->anchored()) return 0;
    p->velocity = {velocity.x, velocity.y, velocity.z};
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_get_velocity(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outVelocity) {
    if (!outVelocity) return 0;
    auto p = FindPartSafe(ctx, entityId);
    if (!p) return 0;
    *outVelocity = {p->velocity.x, p->velocity.y, p->velocity.z};
    return 1;
}

SPACE_SCRIPT_API int32_t se_script_raycast(SEScriptContext* ctx, SEScriptVec3 origin, SEScriptVec3 direction, float maxDistance, SEScriptRaycastHit* outHit) {
    if (!ctx || !ctx->scene || !ctx->scene->workspace() || !outHit || !IsFiniteVec3(origin) || !IsFiniteVec3(direction) || maxDistance <= 0.0f) {
        return 0;
    }
    std::memset(outHit, 0, sizeof(*outHit));
    Core::Vec3 ro{origin.x, origin.y, origin.z};
    Core::Vec3 rd = Core::Vec3{direction.x, direction.y, direction.z};
    if (rd.lengthSq() < 1e-8f) return 0;
    rd = rd.normalized();

    float bestT = maxDistance;
    uint64_t bestId = 0;
    Core::Vec3 bestNormal{0.0f, 1.0f, 0.0f};

    for (const auto& ch : ctx->scene->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(ch);
        if (!part) continue;
        Core::Vec3 c = part->position();
        Core::Vec3 h = part->size() * 0.5f;
        Core::Vec3 bmin = c - h;
        Core::Vec3 bmax = c + h;

        float tmin = 0.0f, tmax = bestT;
        Core::Vec3 hitNorm{0.0f, 1.0f, 0.0f};
        auto slab = [&](float roA, float rdA, float minA, float maxA, Core::Vec3 nNeg, Core::Vec3 nPos) -> bool {
            if (std::fabs(rdA) < 1e-6f) {
                return roA >= minA && roA <= maxA;
            }
            float inv = 1.0f / rdA;
            float t1 = (minA - roA) * inv;
            float t2 = (maxA - roA) * inv;
            Core::Vec3 n = nNeg;
            if (t1 > t2) { std::swap(t1, t2); n = nPos; }
            if (t1 > tmin) { tmin = t1; hitNorm = n; }
            tmax = std::min(tmax, t2);
            return tmin <= tmax;
        };

        if (slab(ro.x, rd.x, bmin.x, bmax.x, {-1,0,0}, {1,0,0}) &&
            slab(ro.y, rd.y, bmin.y, bmax.y, {0,-1,0}, {0,1,0}) &&
            slab(ro.z, rd.z, bmin.z, bmax.z, {0,0,-1}, {0,0,1})) {
            if (tmin >= 0.0f && tmin < bestT) {
                bestT = tmin;
                bestId = part->uuid();
                bestNormal = hitNorm;
            }
        }
    }

    if (bestId != 0) {
        outHit->hit = 1;
        outHit->entityId = bestId;
        outHit->distance = bestT;
        Core::Vec3 pt = ro + rd * bestT;
        outHit->point = {pt.x, pt.y, pt.z};
        outHit->normal = {bestNormal.x, bestNormal.y, bestNormal.z};
        return 1;
    }
    return 0;
}

SPACE_SCRIPT_API int32_t se_script_is_key_down(SEScriptContext* ctx, int32_t keyCode) {
    if (!ctx || keyCode < 0 || keyCode >= static_cast<int32_t>(ctx->input.keys.size())) return 0;
    return ctx->input.keys[static_cast<std::size_t>(keyCode)] ? 1 : 0;
}

SPACE_SCRIPT_API void se_script_get_mouse_delta(SEScriptContext* ctx, float* outDx, float* outDy) {
    if (!ctx) return;
    if (outDx) *outDx = ctx->input.mouseDeltaX;
    if (outDy) *outDy = ctx->input.mouseDeltaY;
}

SPACE_SCRIPT_API void se_script_log_info(SEScriptContext* ctx, const char* messageUtf8) {
    if (ctx && ctx->manager && messageUtf8) ctx->manager->PushLog(SE_LOG_INFO, messageUtf8);
}

SPACE_SCRIPT_API void se_script_log_warn(SEScriptContext* ctx, const char* messageUtf8) {
    if (ctx && ctx->manager && messageUtf8) ctx->manager->PushLog(SE_LOG_WARN, messageUtf8);
}

SPACE_SCRIPT_API void se_script_log_error(SEScriptContext* ctx, const char* messageUtf8) {
    if (ctx && ctx->manager && messageUtf8) ctx->manager->PushLog(SE_LOG_ERROR, messageUtf8);
}

SPACE_SCRIPT_API int32_t se_script_net_get_role(SEScriptContext* ctx) {
    return (ctx && ctx->network) ? static_cast<int32_t>(ctx->network->GetRole()) : 0;
}

SPACE_SCRIPT_API uint32_t se_script_net_get_local_peer_id(SEScriptContext* ctx) {
    return (ctx && ctx->network) ? ctx->network->GetLocalPeerId() : 0u;
}

SPACE_SCRIPT_API int32_t se_script_net_fire_server(SEScriptContext* ctx, const char* eventNameUtf8, const char* payloadUtf8) {
    if (!ctx || !ctx->network || !eventNameUtf8) return 0;
    return ctx->network->FireServer(eventNameUtf8, payloadUtf8 ? payloadUtf8 : "") ? 1 : 0;
}

SPACE_SCRIPT_API int32_t se_script_net_fire_client(SEScriptContext* ctx, uint32_t peerId, const char* eventNameUtf8, const char* payloadUtf8) {
    if (!ctx || !ctx->network || !eventNameUtf8) return 0;
    return ctx->network->FireClient(peerId, eventNameUtf8, payloadUtf8 ? payloadUtf8 : "") ? 1 : 0;
}

SPACE_SCRIPT_API int32_t se_script_net_fire_all_clients(SEScriptContext* ctx, const char* eventNameUtf8, const char* payloadUtf8) {
    if (!ctx || !ctx->network || !eventNameUtf8) return 0;
    return ctx->network->FireAllClients(eventNameUtf8, payloadUtf8 ? payloadUtf8 : "") ? 1 : 0;
}

SPACE_SCRIPT_API int32_t se_script_net_invoke_server(SEScriptContext* ctx, const char* funcNameUtf8, const char* payloadUtf8, char* outRespBuf, size_t respBufSize) {
    if (!ctx || !ctx->network || !funcNameUtf8) return 0;
    std::string resp;
    if (!ctx->network->InvokeServer(funcNameUtf8, payloadUtf8 ? payloadUtf8 : "", resp)) return 0;
    if (outRespBuf && respBufSize > 0) {
        std::size_t n = std::min(resp.size(), respBufSize - 1);
        std::memcpy(outRespBuf, resp.data(), n);
        outRespBuf[n] = '\0';
    }
    return 1;
}

} // extern "C"

namespace SpaceEngine::Scripting {

const SEScriptHostAPI* ScriptManager::GetHostAPI() {
    static const SEScriptHostAPI kTable = {
        1u,
        &se_script_find_entity_by_name,
        &se_script_entity_exists,
        &se_script_create_entity,
        &se_script_destroy_entity,
        &se_script_get_position,
        &se_script_set_position,
        &se_script_get_rotation,
        &se_script_set_rotation,
        &se_script_get_scale,
        &se_script_set_scale,
        &se_script_get_property_float,
        &se_script_set_property_float,
        &se_script_get_property_vec3,
        &se_script_set_property_vec3,
        &se_script_get_property_bool,
        &se_script_set_property_bool,
        &se_script_get_property_string,
        &se_script_set_property_string,
        &se_script_apply_force,
        &se_script_set_velocity,
        &se_script_get_velocity,
        &se_script_raycast,
        &se_script_is_key_down,
        &se_script_get_mouse_delta,
        &se_script_log_info,
        &se_script_log_warn,
        &se_script_log_error,
        &se_script_net_get_role,
        &se_script_net_get_local_peer_id,
        &se_script_net_fire_server,
        &se_script_net_fire_client,
        &se_script_net_fire_all_clients,
        &se_script_net_invoke_server
    };
    return &kTable;
}

ScriptManager::ScriptManager() {
    m_Context = std::make_unique<SEScriptContext>();
    m_Context->manager = this;
    ProbeToolchains();
}

ScriptManager::~ScriptManager() {
    StopAll();
    UnloadAllCppModules();
#ifdef _WIN32
    if (m_HostfxrContext && m_HostfxrHandle) {
        auto closeFn = reinterpret_cast<hostfxr_close_fn>(
            GetProcAddress(static_cast<HMODULE>(m_HostfxrHandle), "hostfxr_close"));
        if (closeFn) closeFn(m_HostfxrContext);
        m_HostfxrContext = nullptr;
    }
#endif
}

SEScriptContext* ScriptManager::GetContext() {
    return m_Context.get();
}

void ScriptManager::PushLog(int32_t level, const std::string& msg) {
    std::lock_guard<std::mutex> lock(m_LogMutex);
    m_Logs.push_back({level, msg});
    if (m_Logs.size() > 500) {
        m_Logs.erase(m_Logs.begin());
    }
}

std::size_t ScriptManager::GetLogCount() const {
    std::lock_guard<std::mutex> lock(m_LogMutex);
    return m_Logs.size();
}

bool ScriptManager::GetLogEntry(std::size_t index, SEScriptLogEntry& outEntry) const {
    std::lock_guard<std::mutex> lock(m_LogMutex);
    if (index >= m_Logs.size()) return false;
    outEntry.level = m_Logs[index].level;
    std::size_t n = std::min(m_Logs[index].message.size(), sizeof(outEntry.message) - 1);
    std::memcpy(outEntry.message, m_Logs[index].message.data(), n);
    outEntry.message[n] = '\0';
    return true;
}

void ScriptManager::ClearLogs() {
    std::lock_guard<std::mutex> lock(m_LogMutex);
    m_Logs.clear();
}

void ScriptManager::SetKeyState(int32_t keyCode, bool down) {
    if (m_Context && keyCode >= 0 && keyCode < static_cast<int32_t>(m_Context->input.keys.size())) {
        m_Context->input.keys[static_cast<std::size_t>(keyCode)] = down ? 1 : 0;
    }
}

void ScriptManager::SetMouseDelta(float dx, float dy) {
    if (m_Context) {
        m_Context->input.mouseDeltaX = dx;
        m_Context->input.mouseDeltaY = dy;
    }
}

void ScriptManager::ProbeToolchains() {
    if (m_Probed) return;
    m_Probed = true;
    std::error_code ec;

#ifdef _WIN32
    // 1. C++ compiler
    m_VcvarsPath = FindVcvarsWin();
    m_GppPath = FindExeWin("g++.exe");
    if (!m_VcvarsPath.empty()) {
        m_CppAvailable = true;
        m_CppSummary = "MSVC C++20 (Hot-Reload DLL)";
    } else if (!m_GppPath.empty()) {
        m_CppAvailable = true;
        m_CppSummary = "MinGW g++ C++20 (Hot-Reload DLL)";
    } else {
        m_CppAvailable = false;
        m_CppSummary = "C++ compiler not found (install Visual Studio Build Tools or MinGW)";
    }

    // 2. Python 3.x DLL
    std::string pyPrefixOut;
    if (RunShellCapture("python -c \"import sys; print(sys.prefix); print(f'{sys.version_info.major}{sys.version_info.minor}')\"", pyPrefixOut) == 0) {
        std::istringstream iss(pyPrefixOut);
        std::string prefix, verTag;
        if (std::getline(iss, prefix) && std::getline(iss, verTag)) {
            while (!prefix.empty() && (prefix.back() == '\r' || prefix.back() == '\n')) prefix.pop_back();
            while (!verTag.empty() && (verTag.back() == '\r' || verTag.back() == '\n')) verTag.pop_back();
            fs::path dllPath = fs::path(prefix) / ("python" + verTag + ".dll");
            if (fs::exists(dllPath, ec)) {
                m_PythonDllPath = PathToUtf8(dllPath);
                m_PythonAvailable = true;
                m_PythonSummary = "Python " + verTag.substr(0, 1) + "." + verTag.substr(1) + " (Embedded C API)";
            }
        }
    }
    if (!m_PythonAvailable) {
        m_PythonSummary = "Python 3.x DLL not found in PATH";
    }

    // 3. .NET SDK + hostfxr.dll
    m_DotnetExePath = FindExeWin("dotnet.exe");
    if (m_DotnetExePath.empty() && fs::exists("C:/Program Files/dotnet/dotnet.exe", ec)) {
        m_DotnetExePath = "C:/Program Files/dotnet/dotnet.exe";
    }
    if (!m_DotnetExePath.empty()) {
        std::string verOut;
        if (RunShellCapture("\"" + m_DotnetExePath + "\" --version", verOut) == 0) {
            while (!verOut.empty() && (verOut.back() == '\r' || verOut.back() == '\n' || verOut.back() == ' ')) verOut.pop_back();
            fs::path fxrRoot = fs::path(m_DotnetExePath).parent_path() / "host" / "fxr";
            fs::path bestFxr;
            int bestMajor = 0;
            if (fs::exists(fxrRoot, ec)) {
                for (const auto& entry : fs::directory_iterator(fxrRoot, ec)) {
                    if (!entry.is_directory()) continue;
                    std::string fn = entry.path().filename().string();
                    int maj = std::atoi(fn.c_str());
                    fs::path cand = entry.path() / "hostfxr.dll";
                    if (fs::exists(cand, ec) && maj >= bestMajor) {
                        bestMajor = maj;
                        bestFxr = cand;
                    }
                }
            }
            if (!bestFxr.empty() && bestMajor >= 8) {
                m_HostfxrDllPath = PathToUtf8(bestFxr);
                m_DotnetTfm = "net" + std::to_string(bestMajor) + ".0";
                m_CSharpAvailable = true;
                m_CSharpSummary = ".NET SDK " + verOut + " (" + m_DotnetTfm + " / hostfxr)";
            } else {
                m_CSharpAvailable = false;
                m_CSharpSummary = "dotnet found (" + verOut + ") but hostfxr.dll (.NET 8+) is missing";
            }
        }
    }
    if (!m_CSharpAvailable && m_CSharpSummary.empty()) {
        m_CSharpSummary = ".NET SDK 8.0+ not found — install from https://dotnet.microsoft.com/download";
    }
#else
    m_CppAvailable = true;
    m_CppSummary = "GCC/Clang C++20";
    m_PythonSummary = "Python 3.x (Linux)";
    m_CSharpSummary = ".NET SDK probe not configured on Linux";
#endif
}

void ScriptManager::FillRuntimeStatus(SEScriptRuntimeStatus& outStatus) const {
    std::memset(&outStatus, 0, sizeof(outStatus));
    outStatus.cppAvailable = m_CppAvailable ? 1 : 0;
    outStatus.pythonAvailable = m_PythonAvailable ? 1 : 0;
    outStatus.csharpAvailable = m_CSharpAvailable ? 1 : 0;
    std::snprintf(outStatus.cppSummary, sizeof(outStatus.cppSummary), "%s", m_CppSummary.c_str());
    std::snprintf(outStatus.pythonSummary, sizeof(outStatus.pythonSummary), "%s", m_PythonSummary.c_str());
    std::snprintf(outStatus.csharpSummary, sizeof(outStatus.csharpSummary), "%s", m_CSharpSummary.c_str());
}

void ScriptManager::BindScene(const fs::path& projectRoot,
                              const std::shared_ptr<Scene::DataModelRoot>& scene) {
    StopAll();
    m_ProjectRoot = projectRoot;
    m_Scene = scene;
    m_Context->scene = scene;
}

void ScriptManager::BindNetwork(Networking::NetworkEngine* net) {
    if (m_Context) m_Context->network = net;
}

void ScriptManager::UnbindScene() {
    StopAll();
    UnloadAllCppModules();
    m_Attached.clear();
    m_Scene.reset();
    m_Context->scene.reset();
    m_ProjectRoot.clear();
}

// ======================= C++ DLL Runtime =======================

void ScriptManager::UnloadCppModule(CppModule& mod) {
#ifdef _WIN32
    if (mod.nativeHandle) {
        FreeLibrary(static_cast<HMODULE>(mod.nativeHandle));
        mod.nativeHandle = nullptr;
    }
#else
    if (mod.nativeHandle) {
        dlclose(mod.nativeHandle);
        mod.nativeHandle = nullptr;
    }
#endif
    mod.fnInit = nullptr;
    mod.fnStart = nullptr;
    mod.fnUpdate = nullptr;
    mod.fnFixedUpdate = nullptr;
    mod.fnCollision = nullptr;
    mod.fnDestroy = nullptr;
    if (!mod.dllPath.empty()) {
        std::error_code ec;
        fs::remove(mod.dllPath, ec);
        mod.dllPath.clear();
    }
}

void ScriptManager::UnloadAllCppModules() {
    for (auto& kv : m_CppModules) {
        UnloadCppModule(kv.second);
    }
    m_CppModules.clear();
}

bool ScriptManager::LoadOrCompileCppModule(const fs::path& sourcePath, CppModule& outMod) {
    if (!m_CppAvailable) {
        PushLog(SE_LOG_ERROR, "[C++] Cannot compile script: " + m_CppSummary);
        return false;
    }
    std::error_code ec;
    if (!fs::exists(sourcePath, ec)) {
        PushLog(SE_LOG_ERROR, "[C++] Script file not found: " + PathToUtf8(sourcePath));
        return false;
    }

    fs::path incDir = LocateRepoIncludeDir();
    if (incDir.empty()) {
        PushLog(SE_LOG_ERROR, "[C++] Cannot locate include/space_script_api.h");
        return false;
    }

    fs::path cacheDir = m_ProjectRoot / ".space_cache" / "scripts";
    fs::create_directories(cacheDir, ec);

    ++m_CppReloadGen;
    std::string stem = SanitizeIdentifier(sourcePath.stem().string());
#ifdef _WIN32
    fs::path dllPath = cacheDir / (stem + "_g" + std::to_string(m_CppReloadGen) + ".dll");
    fs::path objPath = cacheDir / (stem + "_g" + std::to_string(m_CppReloadGen) + ".obj");
    std::string cmd;
    if (!m_VcvarsPath.empty()) {
        cmd = "call \"" + m_VcvarsPath + "\" >nul && cl /nologo /LD /O2 /EHsc /std:c++20 /utf-8 /I\"" +
              PathToUtf8(incDir) + "\" \"" + PathToUtf8(sourcePath) + "\" /Fe:\"" + PathToUtf8(dllPath) +
              "\" /Fo:\"" + PathToUtf8(objPath) + "\"";
    } else {
        cmd = "\"" + m_GppPath + "\" -shared -O2 -std=c++20 -I\"" + PathToUtf8(incDir) +
              "\" \"" + PathToUtf8(sourcePath) + "\" -o \"" + PathToUtf8(dllPath) + "\"";
    }
#else
    fs::path dllPath = cacheDir / (stem + "_g" + std::to_string(m_CppReloadGen) + ".so");
    std::string cmd = "g++ -shared -fPIC -O2 -std=c++20 -I\"" + PathToUtf8(incDir) +
                      "\" \"" + PathToUtf8(sourcePath) + "\" -o \"" + PathToUtf8(dllPath) + "\"";
#endif

    std::string buildOut;
    int rc = RunShellCapture(cmd, buildOut);
#ifdef _WIN32
    fs::remove(objPath, ec);
#endif
    if (rc != 0 || !fs::exists(dllPath, ec)) {
        PushLog(SE_LOG_ERROR, "[C++] Compile failed for " + sourcePath.filename().string() + ":\n" + buildOut);
        return false;
    }

#ifdef _WIN32
    HMODULE h = LoadLibraryW(dllPath.wstring().c_str());
    if (!h) {
        PushLog(SE_LOG_ERROR, "[C++] LoadLibraryW failed for " + PathToUtf8(dllPath));
        return false;
    }
    outMod.nativeHandle = h;
    outMod.fnInit        = reinterpret_cast<SEScriptInitFn>(GetProcAddress(h, "SpaceScript_Init"));
    outMod.fnStart       = reinterpret_cast<SEScriptOnStartFn>(GetProcAddress(h, "OnStart"));
    outMod.fnUpdate      = reinterpret_cast<SEScriptOnUpdateFn>(GetProcAddress(h, "OnUpdate"));
    outMod.fnFixedUpdate = reinterpret_cast<SEScriptOnFixedUpdateFn>(GetProcAddress(h, "OnFixedUpdate"));
    outMod.fnCollision   = reinterpret_cast<SEScriptOnCollisionFn>(GetProcAddress(h, "OnCollision"));
    outMod.fnDestroy     = reinterpret_cast<SEScriptOnDestroyFn>(GetProcAddress(h, "OnDestroy"));
    outMod.fnServerEvent = reinterpret_cast<SEScriptOnServerEventFn>(GetProcAddress(h, "OnServerEvent"));
    outMod.fnClientEvent = reinterpret_cast<SEScriptOnClientEventFn>(GetProcAddress(h, "OnClientEvent"));
#else
    void* h = dlopen(dllPath.c_str(), RTLD_NOW);
    if (!h) {
        PushLog(SE_LOG_ERROR, "[C++] dlopen failed: " + std::string(dlerror()));
        return false;
    }
    outMod.nativeHandle = h;
    outMod.fnInit        = reinterpret_cast<SEScriptInitFn>(dlsym(h, "SpaceScript_Init"));
    outMod.fnStart       = reinterpret_cast<SEScriptOnStartFn>(dlsym(h, "OnStart"));
    outMod.fnUpdate      = reinterpret_cast<SEScriptOnUpdateFn>(dlsym(h, "OnUpdate"));
    outMod.fnFixedUpdate = reinterpret_cast<SEScriptOnFixedUpdateFn>(dlsym(h, "OnFixedUpdate"));
    outMod.fnCollision   = reinterpret_cast<SEScriptOnCollisionFn>(dlsym(h, "OnCollision"));
    outMod.fnDestroy     = reinterpret_cast<SEScriptOnDestroyFn>(dlsym(h, "OnDestroy"));
#endif

    outMod.sourcePath = sourcePath;
    outMod.dllPath = dllPath;
    outMod.lastWrite = fs::last_write_time(sourcePath, ec);
    if (outMod.fnInit) {
        outMod.fnInit(GetHostAPI(), m_Context.get());
    }
    PushLog(SE_LOG_INFO, "[C++] Loaded native module: " + sourcePath.filename().string() + " (gen " + std::to_string(m_CppReloadGen) + ")");
    return true;
}

// ======================= Embedded Python 3.x C API Runtime =======================

bool ScriptManager::EnsurePythonInitialized() {
    if (m_PyInitialized) return true;
    if (!m_PythonAvailable || m_PythonDllPath.empty()) {
        PushLog(SE_LOG_ERROR, "[Python] " + m_PythonSummary);
        return false;
    }
#ifdef _WIN32
    HMODULE h = LoadLibraryW(Utf8ToPath(m_PythonDllPath).wstring().c_str());
    if (!h) {
        PushLog(SE_LOG_ERROR, "[Python] Failed to load " + m_PythonDllPath);
        return false;
    }
    m_PyDllHandle = h;
#endif
    if (!g_Py.LoadFrom(m_PyDllHandle)) {
        PushLog(SE_LOG_ERROR, "[Python] Missing required Python C API symbols in " + m_PythonDllPath);
        return false;
    }

    if (!g_Py.Py_IsInitialized()) {
        g_Py.Py_InitializeEx(0);
    }

    fs::path sdkDir = LocatePythonSdkDir();
    if (sdkDir.empty()) {
        PushLog(SE_LOG_ERROR, "[Python] Cannot locate assets/scripting/python/space_api.py");
        return false;
    }

    std::string sdkNorm = PathToUtf8(sdkDir);
    std::replace(sdkNorm.begin(), sdkNorm.end(), '\\', '/');
    std::string bootstrap = "import sys\nif r'" + sdkNorm + "' not in sys.path: sys.path.insert(0, r'" + sdkNorm + "')\n";
    g_Py.PyRun_SimpleString(bootstrap.c_str());

    m_PySpaceApiModule = g_Py.PyImport_ImportModule("space_api");
    if (!m_PySpaceApiModule) {
        if (g_Py.PyErr_Occurred && g_Py.PyErr_Occurred()) g_Py.PyErr_Clear();
        PushLog(SE_LOG_ERROR, "[Python] Failed to import space_api from " + sdkNorm);
        return false;
    }

    // Bind host C ABI table + context pointer directly into Python space_api
    void* bindFn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_bind_host");
    if (bindFn) {
        void* pApi = g_Py.PyLong_FromUnsignedLongLong(reinterpret_cast<unsigned long long>(GetHostAPI()));
        void* pCtx = g_Py.PyLong_FromUnsignedLongLong(reinterpret_cast<unsigned long long>(m_Context.get()));
        void* res = g_Py.PyObject_CallFunctionObjArgs(bindFn, pApi, pCtx, nullptr);
        if (res) g_Py.Py_DecRef(res);
        if (pApi) g_Py.Py_DecRef(pApi);
        if (pCtx) g_Py.Py_DecRef(pCtx);
        g_Py.Py_DecRef(bindFn);
    }

    m_PyInitialized = true;
    PushLog(SE_LOG_INFO, "[Python] Embedded runtime initialized (" + m_PythonSummary + ")");
    return true;
}

bool ScriptManager::LoadPythonScript(const fs::path& scriptPath) {
    if (!EnsurePythonInitialized()) return false;
    std::error_code ec;
    if (!fs::exists(scriptPath, ec)) {
        PushLog(SE_LOG_ERROR, "[Python] Script file not found: " + PathToUtf8(scriptPath));
        return false;
    }

    void* loadFn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_load_script");
    if (!loadFn) return false;
    std::string pathStr = PathToUtf8(scriptPath);
    void* pPath = g_Py.PyUnicode_FromString(pathStr.c_str());
    void* res = g_Py.PyObject_CallFunctionObjArgs(loadFn, pPath, nullptr);
    long ok = (res && g_Py.PyLong_AsLong) ? g_Py.PyLong_AsLong(res) : 0;
    if (res) g_Py.Py_DecRef(res);
    if (pPath) g_Py.Py_DecRef(pPath);
    g_Py.Py_DecRef(loadFn);
    if (g_Py.PyErr_Occurred && g_Py.PyErr_Occurred()) g_Py.PyErr_Clear();

    if (ok) {
        m_PyTimestamps[pathStr] = fs::last_write_time(scriptPath, ec);
        PushLog(SE_LOG_INFO, "[Python] Loaded script: " + scriptPath.filename().string());
        return true;
    }
    return false;
}

// ======================= Embedded .NET CoreCLR (hostfxr) C# Runtime =======================

bool ScriptManager::EnsureCSharpHostInitialized() {
    if (m_CsHostInitialized) return true;
    if (!m_CSharpAvailable) {
        PushLog(SE_LOG_ERROR, "[C#] " + m_CSharpSummary);
        return false;
    }

    std::error_code ec;
    fs::path hostDir = m_ProjectRoot / ".space_cache" / "csharp_host";
    fs::create_directories(hostDir, ec);

    // 1. Write SpaceHostBridge.csproj + SpaceApi.cs
    fs::path csproj = hostDir / "SpaceHostBridge.csproj";
    {
        std::ofstream ofs(csproj, std::ios::binary | std::ios::trunc);
        ofs << "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
            << "  <PropertyGroup>\n"
            << "    <TargetFramework>" << m_DotnetTfm << "</TargetFramework>\n"
            << "    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>\n"
            << "    <Nullable>enable</Nullable>\n"
            << "    <EnableDynamicLoading>true</EnableDynamicLoading>\n"
            << "    <ImplicitUsings>disable</ImplicitUsings>\n"
            << "  </PropertyGroup>\n"
            << "</Project>\n";
    }
    {
        std::ofstream ofs(hostDir / "SpaceApi.cs", std::ios::binary | std::ios::trunc);
        ofs << kSpaceApiCsSource;
    }

    fs::path outDir = hostDir / "bin";
    fs::path bridgeDll = outDir / "SpaceHostBridge.dll";
    fs::path runtimeCfg = outDir / "SpaceHostBridge.runtimeconfig.json";

    if (!fs::exists(bridgeDll, ec) || !fs::exists(runtimeCfg, ec)) {
        std::string buildOut;
        std::string cmd = "\"" + m_DotnetExePath + "\" build \"" + PathToUtf8(csproj) +
                          "\" -c Release --nologo -o \"" + PathToUtf8(outDir) + "\"";
        int rc = RunShellCapture(cmd, buildOut);
        if (rc != 0 || !fs::exists(bridgeDll, ec)) {
            PushLog(SE_LOG_ERROR, "[C#] Failed to build SpaceHostBridge:\n" + buildOut);
            return false;
        }
    }

#ifdef _WIN32
    HMODULE hFxr = LoadLibraryW(Utf8ToPath(m_HostfxrDllPath).wstring().c_str());
    if (!hFxr) {
        PushLog(SE_LOG_ERROR, "[C#] LoadLibraryW failed for " + m_HostfxrDllPath);
        return false;
    }
    m_HostfxrHandle = hFxr;
    auto initFn = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(
        GetProcAddress(hFxr, "hostfxr_initialize_for_runtime_config"));
    auto getDelFn = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(
        GetProcAddress(hFxr, "hostfxr_get_runtime_delegate"));
    if (!initFn || !getDelFn) {
        PushLog(SE_LOG_ERROR, "[C#] Missing hostfxr entrypoints in " + m_HostfxrDllPath);
        return false;
    }

    std::wstring cfgW = runtimeCfg.wstring();
    int32_t hr = initFn(cfgW.c_str(), nullptr, &m_HostfxrContext);
    if (hr < 0 || !m_HostfxrContext) {
        PushLog(SE_LOG_ERROR, "[C#] hostfxr_initialize_for_runtime_config failed (hr=" + std::to_string(hr) + ")");
        return false;
    }

    void* loadAsmVoid = nullptr;
    hr = getDelFn(m_HostfxrContext, kHdtLoadAssemblyAndGetFunctionPointer, &loadAsmVoid);
    if (hr != 0 || !loadAsmVoid) {
        PushLog(SE_LOG_ERROR, "[C#] hostfxr_get_runtime_delegate failed (hr=" + std::to_string(hr) + ")");
        return false;
    }
    auto loadAsmFn = reinterpret_cast<load_assembly_and_get_function_pointer_fn>(loadAsmVoid);

    std::wstring dllW = bridgeDll.wstring();
    const wchar_t* typeW = L"SpaceEngine.Scripting.ScriptBridge, SpaceHostBridge";

    auto resolve = [&](const wchar_t* methodW, void*& outPtr) -> bool {
        int32_t r = loadAsmFn(dllW.c_str(), typeW, methodW, kUnmanagedCallersOnlyMethod, nullptr, &outPtr);
        return (r == 0 && outPtr != nullptr);
    };

    if (!resolve(L"InitHost", m_CsInitHostFn) ||
        !resolve(L"LoadUserAssembly", m_CsLoadUserAssemblyFn) ||
        !resolve(L"DispatchStart", m_CsDispatchStartFn) ||
        !resolve(L"DispatchUpdate", m_CsDispatchUpdateFn) ||
        !resolve(L"DispatchFixedUpdate", m_CsDispatchFixedUpdateFn) ||
        !resolve(L"DispatchCollision", m_CsDispatchCollisionFn) ||
        !resolve(L"DispatchDestroy", m_CsDispatchDestroyFn) ||
        !resolve(L"DispatchServerEvent", m_CsDispatchServerEventFn) ||
        !resolve(L"DispatchClientEvent", m_CsDispatchClientEventFn)) {
        PushLog(SE_LOG_ERROR, "[C#] Failed to resolve managed ScriptBridge entrypoints");
        return false;
    }

    reinterpret_cast<CsInitHostFn>(m_CsInitHostFn)(
        const_cast<SEScriptHostAPI*>(GetHostAPI()), m_Context.get());
    m_CsHostInitialized = true;
    PushLog(SE_LOG_INFO, "[C#] CoreCLR runtime initialized (" + m_CSharpSummary + ")");
    return true;
#else
    return false;
#endif
}

bool ScriptManager::BuildAndLoadCSharpScripts(const std::vector<fs::path>& csFiles) {
    if (csFiles.empty()) return true;
    if (!EnsureCSharpHostInitialized()) return false;

    std::error_code ec;
    fs::path hostDir = m_ProjectRoot / ".space_cache" / "csharp_host";
    fs::path userDir = m_ProjectRoot / ".space_cache" / "csharp_user";
    fs::create_directories(userDir, ec);

    ++m_CSharpReloadGen;
    std::string asmName = "SpaceUserScripts_g" + std::to_string(m_CSharpReloadGen);
    fs::path csproj = userDir / (asmName + ".csproj");
    fs::path bridgeDll = hostDir / "bin" / "SpaceHostBridge.dll";

    {
        std::ofstream ofs(csproj, std::ios::binary | std::ios::trunc);
        ofs << "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
            << "  <PropertyGroup>\n"
            << "    <TargetFramework>" << m_DotnetTfm << "</TargetFramework>\n"
            << "    <AssemblyName>" << asmName << "</AssemblyName>\n"
            << "    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>\n"
            << "    <Nullable>enable</Nullable>\n"
            << "  </PropertyGroup>\n"
            << "  <ItemGroup>\n"
            << "    <Reference Include=\"SpaceHostBridge\"><HintPath>" << PathToUtf8(bridgeDll) << "</HintPath></Reference>\n";
        for (const auto& f : csFiles) {
            ofs << "    <Compile Include=\"" << PathToUtf8(f) << "\" />\n";
        }
        ofs << "  </ItemGroup>\n"
            << "</Project>\n";
    }

    fs::path outDir = userDir / ("bin_g" + std::to_string(m_CSharpReloadGen));
    std::string buildOut;
    std::string cmd = "\"" + m_DotnetExePath + "\" build \"" + PathToUtf8(csproj) +
                      "\" -c Release --nologo -o \"" + PathToUtf8(outDir) + "\"";
    int rc = RunShellCapture(cmd, buildOut);
    fs::path userDll = outDir / (asmName + ".dll");
    if (rc != 0 || !fs::exists(userDll, ec)) {
        PushLog(SE_LOG_ERROR, "[C#] Compilation failed:\n" + buildOut);
        return false;
    }

    // Re-bind context pointer before loading
    reinterpret_cast<CsInitHostFn>(m_CsInitHostFn)(
        const_cast<SEScriptHostAPI*>(GetHostAPI()), m_Context.get());
    std::string dllUtf8 = PathToUtf8(userDll);
    int32_t ok = reinterpret_cast<CsLoadUserAssemblyFn>(m_CsLoadUserAssemblyFn)(dllUtf8.c_str());
    if (!ok) return false;

    for (const auto& f : csFiles) {
        m_CsTimestamps[PathToUtf8(f)] = fs::last_write_time(f, ec);
    }
    PushLog(SE_LOG_INFO, "[C#] Loaded managed assembly: " + asmName + ".dll (" + std::to_string(csFiles.size()) + " script(s))");
    return true;
}

// ======================= Lifecycle Orchestration =======================

SEStatus ScriptManager::ReloadAll() {
    if (!m_Scene || !m_Scene->workspace()) return SE_ERR_STATE;

    const bool wasRunning = m_IsRunning;
    if (wasRunning) {
        for (auto& inst : m_Attached) {
            if (!inst.started) continue;
            if (inst.language == SE_SCRIPT_CPP) {
                auto it = m_CppModules.find(PathToUtf8(inst.absPath));
                if (it != m_CppModules.end() && it->second.fnDestroy) {
                    it->second.fnDestroy(inst.entityId);
                }
            } else if (inst.language == SE_SCRIPT_PYTHON && m_PyInitialized && m_PySpaceApiModule) {
                void* fn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_dispatch");
                if (fn) {
                    std::string pStr = PathToUtf8(inst.absPath);
                    void* a1 = g_Py.PyUnicode_FromString(pStr.c_str());
                    void* a2 = g_Py.PyUnicode_FromString("on_destroy");
                    void* a3 = g_Py.PyLong_FromUnsignedLongLong(inst.entityId);
                    void* r = g_Py.PyObject_CallFunctionObjArgs(fn, a1, a2, a3, nullptr);
                    if (r) g_Py.Py_DecRef(r);
                    g_Py.Py_DecRef(a1); g_Py.Py_DecRef(a2); g_Py.Py_DecRef(a3); g_Py.Py_DecRef(fn);
                }
            } else if (inst.language == SE_SCRIPT_CSHARP && m_CsHostInitialized && m_CsDispatchDestroyFn) {
                reinterpret_cast<CsDispatchStartFn>(m_CsDispatchDestroyFn)(inst.csharpClassName.c_str(), inst.entityId);
            }
            inst.started = false;
        }
    }

    UnloadAllCppModules();
    m_Attached.clear();
    m_PyTimestamps.clear();
    m_CsTimestamps.clear();

    std::vector<fs::path> csFiles;
    bool anyError = false;

    for (const auto& ch : m_Scene->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(ch);
        if (!part || !part->scriptEnabled() || part->scriptLanguage() == SE_SCRIPT_NONE || part->scriptPath().empty()) {
            continue;
        }
        fs::path rel = Utf8ToPath(part->scriptPath());
        fs::path abs = rel.is_absolute() ? rel : (m_ProjectRoot / rel);
        std::error_code ec;
        abs = fs::weakly_canonical(abs, ec);

        AttachedInstance inst;
        inst.entityId = part->uuid();
        inst.language = static_cast<SEScriptLanguage>(part->scriptLanguage());
        inst.absPath = abs;
        inst.csharpClassName = SanitizeIdentifier(abs.stem().string());

        if (inst.language == SE_SCRIPT_CPP) {
            std::string key = PathToUtf8(abs);
            if (m_CppModules.find(key) == m_CppModules.end()) {
                CppModule mod;
                if (LoadOrCompileCppModule(abs, mod)) {
                    m_CppModules[key] = std::move(mod);
                } else {
                    anyError = true;
                }
            }
        } else if (inst.language == SE_SCRIPT_PYTHON) {
            if (!LoadPythonScript(abs)) {
                anyError = true;
            }
        } else if (inst.language == SE_SCRIPT_CSHARP) {
            if (std::find(csFiles.begin(), csFiles.end(), abs) == csFiles.end()) {
                csFiles.push_back(abs);
            }
        }

        m_Attached.push_back(std::move(inst));
    }

    if (!csFiles.empty()) {
        if (!BuildAndLoadCSharpScripts(csFiles)) {
            anyError = true;
        }
    }

    if (wasRunning) {
        StartAll();
    }

    return anyError ? SE_ERR_EXTERNAL_TOOL : SE_OK;
}

void ScriptManager::StartAll() {
    if (!m_Scene) return;
    if (m_Attached.empty()) {
        ReloadAll();
    }
    m_IsRunning = true;
    for (auto& inst : m_Attached) {
        if (inst.started) continue;
        inst.started = true;
        if (inst.language == SE_SCRIPT_CPP) {
            auto it = m_CppModules.find(PathToUtf8(inst.absPath));
            if (it != m_CppModules.end() && it->second.fnStart) {
                it->second.fnStart(inst.entityId);
            }
        } else if (inst.language == SE_SCRIPT_PYTHON && m_PyInitialized && m_PySpaceApiModule) {
            void* fn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_dispatch");
            if (fn) {
                std::string pStr = PathToUtf8(inst.absPath);
                void* a1 = g_Py.PyUnicode_FromString(pStr.c_str());
                void* a2 = g_Py.PyUnicode_FromString("on_start");
                void* a3 = g_Py.PyLong_FromUnsignedLongLong(inst.entityId);
                void* r = g_Py.PyObject_CallFunctionObjArgs(fn, a1, a2, a3, nullptr);
                if (r) g_Py.Py_DecRef(r);
                g_Py.Py_DecRef(a1); g_Py.Py_DecRef(a2); g_Py.Py_DecRef(a3); g_Py.Py_DecRef(fn);
                if (g_Py.PyErr_Occurred && g_Py.PyErr_Occurred()) g_Py.PyErr_Clear();
            }
        } else if (inst.language == SE_SCRIPT_CSHARP && m_CsHostInitialized && m_CsDispatchStartFn) {
            reinterpret_cast<CsDispatchStartFn>(m_CsDispatchStartFn)(inst.csharpClassName.c_str(), inst.entityId);
        }
    }
}

void ScriptManager::CheckHotReloadFiles() {
    std::error_code ec;
    bool needReload = false;
    for (const auto& kv : m_CppModules) {
        if (fs::exists(kv.second.sourcePath, ec) && fs::last_write_time(kv.second.sourcePath, ec) != kv.second.lastWrite) {
            needReload = true;
            break;
        }
    }
    if (!needReload) {
        for (const auto& kv : m_PyTimestamps) {
            fs::path p = Utf8ToPath(kv.first);
            if (fs::exists(p, ec) && fs::last_write_time(p, ec) != kv.second) {
                needReload = true;
                break;
            }
        }
    }
    if (!needReload) {
        for (const auto& kv : m_CsTimestamps) {
            fs::path p = Utf8ToPath(kv.first);
            if (fs::exists(p, ec) && fs::last_write_time(p, ec) != kv.second) {
                needReload = true;
                break;
            }
        }
    }
    if (needReload) {
        PushLog(SE_LOG_INFO, "[Hot-Reload] Detected script file change — reloading...");
        ReloadAll();
    }
}

void ScriptManager::StepUpdate(float dtSeconds) {
    if (!m_IsRunning || !m_Scene) return;

    m_HotReloadPollAccum += dtSeconds;
    if (m_HotReloadPollAccum >= 0.75f) {
        m_HotReloadPollAccum = 0.0f;
        CheckHotReloadFiles();
    }

    for (const auto& inst : m_Attached) {
        if (!inst.started) continue;
        if (inst.language == SE_SCRIPT_CPP) {
            auto it = m_CppModules.find(PathToUtf8(inst.absPath));
            if (it != m_CppModules.end() && it->second.fnUpdate) {
                it->second.fnUpdate(inst.entityId, dtSeconds);
            }
        } else if (inst.language == SE_SCRIPT_PYTHON && m_PyInitialized && m_PySpaceApiModule) {
            void* fn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_dispatch");
            if (fn) {
                std::string pStr = PathToUtf8(inst.absPath);
                void* a1 = g_Py.PyUnicode_FromString(pStr.c_str());
                void* a2 = g_Py.PyUnicode_FromString("on_update");
                void* a3 = g_Py.PyLong_FromUnsignedLongLong(inst.entityId);
                void* a4 = g_Py.PyFloat_FromDouble(static_cast<double>(dtSeconds));
                void* r = g_Py.PyObject_CallFunctionObjArgs(fn, a1, a2, a3, a4, nullptr);
                if (r) g_Py.Py_DecRef(r);
                g_Py.Py_DecRef(a1); g_Py.Py_DecRef(a2); g_Py.Py_DecRef(a3); g_Py.Py_DecRef(a4); g_Py.Py_DecRef(fn);
                if (g_Py.PyErr_Occurred && g_Py.PyErr_Occurred()) g_Py.PyErr_Clear();
            }
        } else if (inst.language == SE_SCRIPT_CSHARP && m_CsHostInitialized && m_CsDispatchUpdateFn) {
            reinterpret_cast<CsDispatchUpdateFn>(m_CsDispatchUpdateFn)(inst.csharpClassName.c_str(), inst.entityId, dtSeconds);
        }
    }
}

void ScriptManager::StepFixedUpdate(float fixedDtSeconds) {
    if (!m_IsRunning || !m_Scene) return;
    for (const auto& inst : m_Attached) {
        if (!inst.started) continue;
        if (inst.language == SE_SCRIPT_CPP) {
            auto it = m_CppModules.find(PathToUtf8(inst.absPath));
            if (it != m_CppModules.end() && it->second.fnFixedUpdate) {
                it->second.fnFixedUpdate(inst.entityId, fixedDtSeconds);
            }
        } else if (inst.language == SE_SCRIPT_PYTHON && m_PyInitialized && m_PySpaceApiModule) {
            void* fn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_dispatch");
            if (fn) {
                std::string pStr = PathToUtf8(inst.absPath);
                void* a1 = g_Py.PyUnicode_FromString(pStr.c_str());
                void* a2 = g_Py.PyUnicode_FromString("on_fixed_update");
                void* a3 = g_Py.PyLong_FromUnsignedLongLong(inst.entityId);
                void* a4 = g_Py.PyFloat_FromDouble(static_cast<double>(fixedDtSeconds));
                void* r = g_Py.PyObject_CallFunctionObjArgs(fn, a1, a2, a3, a4, nullptr);
                if (r) g_Py.Py_DecRef(r);
                g_Py.Py_DecRef(a1); g_Py.Py_DecRef(a2); g_Py.Py_DecRef(a3); g_Py.Py_DecRef(a4); g_Py.Py_DecRef(fn);
                if (g_Py.PyErr_Occurred && g_Py.PyErr_Occurred()) g_Py.PyErr_Clear();
            }
        } else if (inst.language == SE_SCRIPT_CSHARP && m_CsHostInitialized && m_CsDispatchFixedUpdateFn) {
            reinterpret_cast<CsDispatchUpdateFn>(m_CsDispatchFixedUpdateFn)(inst.csharpClassName.c_str(), inst.entityId, fixedDtSeconds);
        }
    }
}

void ScriptManager::NotifyCollision(std::uint64_t entityA, std::uint64_t entityB) {
    if (!m_IsRunning) return;
    for (const auto& inst : m_Attached) {
        if (!inst.started || inst.entityId != entityA) continue;
        if (inst.language == SE_SCRIPT_CPP) {
            auto it = m_CppModules.find(PathToUtf8(inst.absPath));
            if (it != m_CppModules.end() && it->second.fnCollision) {
                it->second.fnCollision(entityA, entityB);
            }
        } else if (inst.language == SE_SCRIPT_PYTHON && m_PyInitialized && m_PySpaceApiModule) {
            void* fn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_dispatch");
            if (fn) {
                std::string pStr = PathToUtf8(inst.absPath);
                void* a1 = g_Py.PyUnicode_FromString(pStr.c_str());
                void* a2 = g_Py.PyUnicode_FromString("on_collision");
                void* a3 = g_Py.PyLong_FromUnsignedLongLong(entityA);
                void* a4 = g_Py.PyLong_FromUnsignedLongLong(entityB);
                void* r = g_Py.PyObject_CallFunctionObjArgs(fn, a1, a2, a3, a4, nullptr);
                if (r) g_Py.Py_DecRef(r);
                g_Py.Py_DecRef(a1); g_Py.Py_DecRef(a2); g_Py.Py_DecRef(a3); g_Py.Py_DecRef(a4); g_Py.Py_DecRef(fn);
                if (g_Py.PyErr_Occurred && g_Py.PyErr_Occurred()) g_Py.PyErr_Clear();
            }
        } else if (inst.language == SE_SCRIPT_CSHARP && m_CsHostInitialized && m_CsDispatchCollisionFn) {
            reinterpret_cast<CsDispatchCollisionFn>(m_CsDispatchCollisionFn)(inst.csharpClassName.c_str(), entityA, entityB);
        }
    }
}

void ScriptManager::NotifyServerEvent(std::uint32_t senderPeerId, const std::string& eventName, const std::string& payload) {
    for (const auto& inst : m_Attached) {
        if (inst.language == SE_SCRIPT_CPP) {
            auto it = m_CppModules.find(PathToUtf8(inst.absPath));
            if (it != m_CppModules.end() && it->second.fnServerEvent) {
                it->second.fnServerEvent(senderPeerId, eventName.c_str(), payload.c_str());
            }
        } else if (inst.language == SE_SCRIPT_PYTHON && m_PyInitialized && m_PySpaceApiModule) {
            void* fn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_dispatch_server_event");
            if (fn) {
                std::string pStr = PathToUtf8(inst.absPath);
                void* a1 = g_Py.PyUnicode_FromString(pStr.c_str());
                void* a2 = g_Py.PyLong_FromUnsignedLongLong(senderPeerId);
                void* a3 = g_Py.PyUnicode_FromString(eventName.c_str());
                void* a4 = g_Py.PyUnicode_FromString(payload.c_str());
                void* r = g_Py.PyObject_CallFunctionObjArgs(fn, a1, a2, a3, a4, nullptr);
                if (r) g_Py.Py_DecRef(r);
                g_Py.Py_DecRef(a1); g_Py.Py_DecRef(a2); g_Py.Py_DecRef(a3); g_Py.Py_DecRef(a4); g_Py.Py_DecRef(fn);
                if (g_Py.PyErr_Occurred && g_Py.PyErr_Occurred()) g_Py.PyErr_Clear();
            }
        } else if (inst.language == SE_SCRIPT_CSHARP && m_CsHostInitialized && m_CsDispatchServerEventFn) {
            reinterpret_cast<CsDispatchServerEvFn>(m_CsDispatchServerEventFn)(inst.csharpClassName.c_str(), senderPeerId, eventName.c_str(), payload.c_str());
        }
    }
}

void ScriptManager::NotifyClientEvent(const std::string& eventName, const std::string& payload) {
    for (const auto& inst : m_Attached) {
        if (inst.language == SE_SCRIPT_CPP) {
            auto it = m_CppModules.find(PathToUtf8(inst.absPath));
            if (it != m_CppModules.end() && it->second.fnClientEvent) {
                it->second.fnClientEvent(eventName.c_str(), payload.c_str());
            }
        } else if (inst.language == SE_SCRIPT_PYTHON && m_PyInitialized && m_PySpaceApiModule) {
            void* fn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_dispatch_client_event");
            if (fn) {
                std::string pStr = PathToUtf8(inst.absPath);
                void* a1 = g_Py.PyUnicode_FromString(pStr.c_str());
                void* a2 = g_Py.PyUnicode_FromString(eventName.c_str());
                void* a3 = g_Py.PyUnicode_FromString(payload.c_str());
                void* r = g_Py.PyObject_CallFunctionObjArgs(fn, a1, a2, a3, nullptr);
                if (r) g_Py.Py_DecRef(r);
                g_Py.Py_DecRef(a1); g_Py.Py_DecRef(a2); g_Py.Py_DecRef(a3); g_Py.Py_DecRef(fn);
                if (g_Py.PyErr_Occurred && g_Py.PyErr_Occurred()) g_Py.PyErr_Clear();
            }
        } else if (inst.language == SE_SCRIPT_CSHARP && m_CsHostInitialized && m_CsDispatchClientEventFn) {
            reinterpret_cast<CsDispatchClientEvFn>(m_CsDispatchClientEventFn)(inst.csharpClassName.c_str(), eventName.c_str(), payload.c_str());
        }
    }
}

void ScriptManager::StopAll() {
    if (!m_IsRunning) return;
    for (auto& inst : m_Attached) {
        if (!inst.started) continue;
        if (inst.language == SE_SCRIPT_CPP) {
            auto it = m_CppModules.find(PathToUtf8(inst.absPath));
            if (it != m_CppModules.end() && it->second.fnDestroy) {
                it->second.fnDestroy(inst.entityId);
            }
        } else if (inst.language == SE_SCRIPT_PYTHON && m_PyInitialized && m_PySpaceApiModule) {
            void* fn = g_Py.PyObject_GetAttrString(m_PySpaceApiModule, "_dispatch");
            if (fn) {
                std::string pStr = PathToUtf8(inst.absPath);
                void* a1 = g_Py.PyUnicode_FromString(pStr.c_str());
                void* a2 = g_Py.PyUnicode_FromString("on_destroy");
                void* a3 = g_Py.PyLong_FromUnsignedLongLong(inst.entityId);
                void* r = g_Py.PyObject_CallFunctionObjArgs(fn, a1, a2, a3, nullptr);
                if (r) g_Py.Py_DecRef(r);
                g_Py.Py_DecRef(a1); g_Py.Py_DecRef(a2); g_Py.Py_DecRef(a3); g_Py.Py_DecRef(fn);
                if (g_Py.PyErr_Occurred && g_Py.PyErr_Occurred()) g_Py.PyErr_Clear();
            }
        } else if (inst.language == SE_SCRIPT_CSHARP && m_CsHostInitialized && m_CsDispatchDestroyFn) {
            reinterpret_cast<CsDispatchStartFn>(m_CsDispatchDestroyFn)(inst.csharpClassName.c_str(), inst.entityId);
        }
        inst.started = false;
    }
    m_IsRunning = false;
}

SEStatus ScriptManager::CreateScriptTemplate(SEScriptLanguage lang,
                                             const std::string& scriptName,
                                             std::string& outRelPath,
                                             std::string& outError) {
    if (m_ProjectRoot.empty()) {
        outError = "No open project";
        return SE_ERR_STATE;
    }
    std::string ident = SanitizeIdentifier(scriptName);
    std::error_code ec;
    fs::path scriptsDir = m_ProjectRoot / "scripts";
    fs::create_directories(scriptsDir, ec);
    if (ec) {
        outError = "Failed to create scripts/ directory: " + ec.message();
        return SE_ERR_IO;
    }

    fs::path target;
    std::ostringstream src;
    if (lang == SE_SCRIPT_CPP) {
        target = scriptsDir / (ident + ".cpp");
        outRelPath = "scripts/" + ident + ".cpp";
        src << "// Space Engine Studio — Native C++20 Script\n"
            << "#include <space_script_api.h>\n"
            << "#include <cmath>\n\n"
            << "static const SEScriptHostAPI* g_Api = nullptr;\n"
            << "static SEScriptContext* g_Ctx = nullptr;\n\n"
            << "SE_SCRIPT_FN(void, SpaceScript_Init)(const SEScriptHostAPI* api, SEScriptContext* ctx) {\n"
            << "    g_Api = api;\n"
            << "    g_Ctx = ctx;\n"
            << "}\n\n"
            << "SE_SCRIPT_FN(void, OnStart)(uint64_t entityId) {\n"
            << "    if (g_Api) g_Api->LogInfo(g_Ctx, \"[C++ " << ident << "] OnStart\");\n"
            << "    (void)entityId;\n"
            << "}\n\n"
            << "SE_SCRIPT_FN(void, OnUpdate)(uint64_t entityId, float dt) {\n"
            << "    if (!g_Api) return;\n"
            << "    SEScriptVec3 rot{};\n"
            << "    if (g_Api->GetRotation(g_Ctx, entityId, &rot)) {\n"
            << "        rot.y += 90.0f * dt;\n"
            << "        g_Api->SetRotation(g_Ctx, entityId, rot);\n"
            << "    }\n"
            << "}\n\n"
            << "SE_SCRIPT_FN(void, OnFixedUpdate)(uint64_t entityId, float fixedDt) { (void)entityId; (void)fixedDt; }\n"
            << "SE_SCRIPT_FN(void, OnCollision)(uint64_t entityId, uint64_t otherId) { (void)entityId; (void)otherId; }\n"
            << "SE_SCRIPT_FN(void, OnDestroy)(uint64_t entityId) { (void)entityId; }\n";
    } else if (lang == SE_SCRIPT_PYTHON) {
        target = scriptsDir / (ident + ".py");
        outRelPath = "scripts/" + ident + ".py";
        src << "# Space Engine Studio — Python Script\n"
            << "import math\n"
            << "import space_api\n\n"
            << "_elapsed = 0.0\n\n"
            << "def on_start(entity_id: int):\n"
            << "    space_api.log_info(f'[Python " << ident << "] OnStart entity={entity_id}')\n\n"
            << "def on_update(entity_id: int, dt: float):\n"
            << "    global _elapsed\n"
            << "    _elapsed += dt\n"
            << "    pos = space_api.get_position(entity_id)\n"
            << "    space_api.set_position(entity_id, pos.x, pos.y + math.sin(_elapsed * 3.0) * 0.8 * dt, pos.z)\n\n"
            << "def on_fixed_update(entity_id: int, fixed_dt: float):\n"
            << "    pass\n\n"
            << "def on_collision(entity_id: int, other_id: int):\n"
            << "    space_api.log_info(f'[Python " << ident << "] Collision {entity_id} <-> {other_id}')\n\n"
            << "def on_destroy(entity_id: int):\n"
            << "    pass\n";
    } else if (lang == SE_SCRIPT_CSHARP) {
        target = scriptsDir / (ident + ".cs");
        outRelPath = "scripts/" + ident + ".cs";
        src << "// Space Engine Studio — C# (.NET) Script\n"
            << "using System;\n"
            << "using SpaceEngine.Scripting;\n\n"
            << "public sealed class " << ident << " : SpaceScript\n"
            << "{\n"
            << "    public override void OnStart(ulong entityId)\n"
            << "    {\n"
            << "        SpaceApi.LogInfo($\"[C# " << ident << "] OnStart entity={entityId}\");\n"
            << "    }\n\n"
            << "    public override void OnUpdate(ulong entityId, float dt)\n"
            << "    {\n"
            << "        var rot = SpaceApi.GetRotation(entityId);\n"
            << "        rot.Y += 60.0f * dt;\n"
            << "        SpaceApi.SetRotation(entityId, rot);\n"
            << "    }\n"
            << "}\n";
    } else {
        outError = "Unsupported script language";
        return SE_ERR_INVALID_ARG;
    }

    std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        outError = "Failed to write script file: " + PathToUtf8(target);
        return SE_ERR_IO;
    }
    ofs << src.str();
    PushLog(SE_LOG_INFO, "Created script template: " + outRelPath);
    return SE_OK;
}

} // namespace SpaceEngine::Scripting
