// File: include/space_script_api.h
// Space Engine Studio — Unified Native C ABI for C++, Python, and C# Scripts
#pragma once

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) || defined(__CYGWIN__)
  #if defined(SPACE_SCRIPT_API_EXPORTS)
    #define SPACE_SCRIPT_API __declspec(dllexport)
  #elif defined(SPACE_SCRIPT_API_STATIC)
    #define SPACE_SCRIPT_API
  #else
    #define SPACE_SCRIPT_API __declspec(dllimport)
  #endif
  #define SPACE_SCRIPT_EXPORT extern "C" __declspec(dllexport)
#else
  #if defined(__GNUC__) && __GNUC__ >= 4
    #define SPACE_SCRIPT_API __attribute__((visibility("default")))
    #define SPACE_SCRIPT_EXPORT extern "C" __attribute__((visibility("default")))
  #else
    #define SPACE_SCRIPT_API
    #define SPACE_SCRIPT_EXPORT extern "C"
  #endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SEScriptContext SEScriptContext;

typedef struct SEScriptVec3 {
    float x;
    float y;
    float z;
} SEScriptVec3;

typedef struct SEScriptRaycastHit {
    int32_t hit;
    uint64_t entityId;
    float distance;
    SEScriptVec3 point;
    SEScriptVec3 normal;
} SEScriptRaycastHit;

typedef enum SEScriptLogLevel {
    SE_LOG_INFO = 0,
    SE_LOG_WARN = 1,
    SE_LOG_ERROR = 2
} SEScriptLogLevel;

typedef enum SEScriptLanguage {
    SE_SCRIPT_NONE = 0,
    SE_SCRIPT_CPP = 1,
    SE_SCRIPT_PYTHON = 2,
    SE_SCRIPT_CSHARP = 3
} SEScriptLanguage;

// Function-pointer table passed to loaded C++ / Python / C# runtimes so scripts
// can call into the active engine host with zero DLL-name coupling.
typedef struct SEScriptHostAPI {
    uint32_t apiVersion; // = 1

    // Entity management
    uint64_t (*FindEntityByName)(SEScriptContext* ctx, const char* nameUtf8);
    int32_t  (*EntityExists)(SEScriptContext* ctx, uint64_t entityId);
    uint64_t (*CreateEntity)(SEScriptContext* ctx, const char* nameUtf8, const char* shapeUtf8);
    int32_t  (*DestroyEntity)(SEScriptContext* ctx, uint64_t entityId);

    // Transform
    int32_t  (*GetPosition)(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outPos);
    int32_t  (*SetPosition)(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 pos);
    int32_t  (*GetRotation)(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outRot);
    int32_t  (*SetRotation)(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 rot);
    int32_t  (*GetScale)(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outScale);
    int32_t  (*SetScale)(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 scale);

    // Generic Properties
    int32_t  (*GetPropertyFloat)(SEScriptContext* ctx, uint64_t entityId, const char* propName, float* outVal);
    int32_t  (*SetPropertyFloat)(SEScriptContext* ctx, uint64_t entityId, const char* propName, float val);
    int32_t  (*GetPropertyVec3)(SEScriptContext* ctx, uint64_t entityId, const char* propName, SEScriptVec3* outVal);
    int32_t  (*SetPropertyVec3)(SEScriptContext* ctx, uint64_t entityId, const char* propName, SEScriptVec3 val);
    int32_t  (*GetPropertyBool)(SEScriptContext* ctx, uint64_t entityId, const char* propName, int32_t* outVal);
    int32_t  (*SetPropertyBool)(SEScriptContext* ctx, uint64_t entityId, const char* propName, int32_t val);
    int32_t  (*GetPropertyString)(SEScriptContext* ctx, uint64_t entityId, const char* propName, char* outBuf, size_t bufSize);
    int32_t  (*SetPropertyString)(SEScriptContext* ctx, uint64_t entityId, const char* propName, const char* valUtf8);

    // Physics & Input
    int32_t  (*ApplyForce)(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 force);
    int32_t  (*SetVelocity)(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 velocity);
    int32_t  (*GetVelocity)(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outVelocity);
    int32_t  (*Raycast)(SEScriptContext* ctx, SEScriptVec3 origin, SEScriptVec3 direction, float maxDistance, SEScriptRaycastHit* outHit);
    int32_t  (*IsKeyDown)(SEScriptContext* ctx, int32_t keyCode);
    void     (*GetMouseDelta)(SEScriptContext* ctx, float* outDx, float* outDy);

    // Console logging
    void     (*LogInfo)(SEScriptContext* ctx, const char* messageUtf8);
    void     (*LogWarn)(SEScriptContext* ctx, const char* messageUtf8);
    void     (*LogError)(SEScriptContext* ctx, const char* messageUtf8);

    // Multiplayer (Authoritative Client-Server + RemoteEvent / RemoteFunction)
    int32_t  (*NetGetRole)(SEScriptContext* ctx); // 0=None, 1=Server, 2=Client
    uint32_t (*NetGetLocalPeerId)(SEScriptContext* ctx);
    int32_t  (*NetFireServer)(SEScriptContext* ctx, const char* eventNameUtf8, const char* payloadUtf8);
    int32_t  (*NetFireClient)(SEScriptContext* ctx, uint32_t peerId, const char* eventNameUtf8, const char* payloadUtf8);
    int32_t  (*NetFireAllClients)(SEScriptContext* ctx, const char* eventNameUtf8, const char* payloadUtf8);
    int32_t  (*NetInvokeServer)(SEScriptContext* ctx, const char* funcNameUtf8, const char* payloadUtf8, char* outRespBuf, size_t respBufSize);
} SEScriptHostAPI;

// Exported flat C ABI functions (for direct P/Invoke, ctypes, or linked native scripts)
SPACE_SCRIPT_API uint64_t se_script_find_entity_by_name(SEScriptContext* ctx, const char* nameUtf8);
SPACE_SCRIPT_API int32_t  se_script_entity_exists(SEScriptContext* ctx, uint64_t entityId);
SPACE_SCRIPT_API uint64_t se_script_create_entity(SEScriptContext* ctx, const char* nameUtf8, const char* shapeUtf8);
SPACE_SCRIPT_API int32_t  se_script_destroy_entity(SEScriptContext* ctx, uint64_t entityId);

SPACE_SCRIPT_API int32_t  se_script_get_position(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outPos);
SPACE_SCRIPT_API int32_t  se_script_set_position(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 pos);
SPACE_SCRIPT_API int32_t  se_script_get_rotation(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outRot);
SPACE_SCRIPT_API int32_t  se_script_set_rotation(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 rot);
SPACE_SCRIPT_API int32_t  se_script_get_scale(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outScale);
SPACE_SCRIPT_API int32_t  se_script_set_scale(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 scale);

SPACE_SCRIPT_API int32_t  se_script_get_property_float(SEScriptContext* ctx, uint64_t entityId, const char* propName, float* outVal);
SPACE_SCRIPT_API int32_t  se_script_set_property_float(SEScriptContext* ctx, uint64_t entityId, const char* propName, float val);
SPACE_SCRIPT_API int32_t  se_script_get_property_vec3(SEScriptContext* ctx, uint64_t entityId, const char* propName, SEScriptVec3* outVal);
SPACE_SCRIPT_API int32_t  se_script_set_property_vec3(SEScriptContext* ctx, uint64_t entityId, const char* propName, SEScriptVec3 val);
SPACE_SCRIPT_API int32_t  se_script_get_property_bool(SEScriptContext* ctx, uint64_t entityId, const char* propName, int32_t* outVal);
SPACE_SCRIPT_API int32_t  se_script_set_property_bool(SEScriptContext* ctx, uint64_t entityId, const char* propName, int32_t val);
SPACE_SCRIPT_API int32_t  se_script_get_property_string(SEScriptContext* ctx, uint64_t entityId, const char* propName, char* outBuf, size_t bufSize);
SPACE_SCRIPT_API int32_t  se_script_set_property_string(SEScriptContext* ctx, uint64_t entityId, const char* propName, const char* valUtf8);

SPACE_SCRIPT_API int32_t  se_script_apply_force(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 force);
SPACE_SCRIPT_API int32_t  se_script_set_velocity(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3 velocity);
SPACE_SCRIPT_API int32_t  se_script_get_velocity(SEScriptContext* ctx, uint64_t entityId, SEScriptVec3* outVelocity);
SPACE_SCRIPT_API int32_t  se_script_raycast(SEScriptContext* ctx, SEScriptVec3 origin, SEScriptVec3 direction, float maxDistance, SEScriptRaycastHit* outHit);
SPACE_SCRIPT_API int32_t  se_script_is_key_down(SEScriptContext* ctx, int32_t keyCode);
SPACE_SCRIPT_API void     se_script_get_mouse_delta(SEScriptContext* ctx, float* outDx, float* outDy);

SPACE_SCRIPT_API void     se_script_log_info(SEScriptContext* ctx, const char* messageUtf8);
SPACE_SCRIPT_API void     se_script_log_warn(SEScriptContext* ctx, const char* messageUtf8);
SPACE_SCRIPT_API void     se_script_log_error(SEScriptContext* ctx, const char* messageUtf8);

SPACE_SCRIPT_API int32_t  se_script_net_get_role(SEScriptContext* ctx);
SPACE_SCRIPT_API uint32_t se_script_net_get_local_peer_id(SEScriptContext* ctx);
SPACE_SCRIPT_API int32_t  se_script_net_fire_server(SEScriptContext* ctx, const char* eventNameUtf8, const char* payloadUtf8);
SPACE_SCRIPT_API int32_t  se_script_net_fire_client(SEScriptContext* ctx, uint32_t peerId, const char* eventNameUtf8, const char* payloadUtf8);
SPACE_SCRIPT_API int32_t  se_script_net_fire_all_clients(SEScriptContext* ctx, const char* eventNameUtf8, const char* payloadUtf8);
SPACE_SCRIPT_API int32_t  se_script_net_invoke_server(SEScriptContext* ctx, const char* funcNameUtf8, const char* payloadUtf8, char* outRespBuf, size_t respBufSize);

// Lifecycle function pointer typedefs for native C++ script modules (.dll or statically compiled)
typedef void (*SEScriptInitFn)(const SEScriptHostAPI* api, SEScriptContext* ctx);
typedef void (*SEScriptOnStartFn)(uint64_t entityId);
typedef void (*SEScriptOnUpdateFn)(uint64_t entityId, float dt);
typedef void (*SEScriptOnFixedUpdateFn)(uint64_t entityId, float fixedDt);
typedef void (*SEScriptOnCollisionFn)(uint64_t entityId, uint64_t otherId);
typedef void (*SEScriptOnDestroyFn)(uint64_t entityId);
typedef void (*SEScriptOnServerEventFn)(uint32_t senderPeerId, const char* eventNameUtf8, const char* payloadUtf8);
typedef void (*SEScriptOnClientEventFn)(const char* eventNameUtf8, const char* payloadUtf8);

#ifdef __cplusplus
}
#endif

// Convenience macro for user C++ scripts so the exact same .cpp compiles BOTH:
//   1) as a hot-reloadable DLL in the editor (default), AND
//   2) statically linked inside a standalone compiled .exe (-DSPACE_SCRIPT_STATIC_UNIT=ScriptName)
#ifdef __cplusplus
  #if defined(SPACE_SCRIPT_STATIC_UNIT)
    #define SE_SCRIPT_FN(ret, name) static ret name
  #else
    #define SE_SCRIPT_FN(ret, name) SPACE_SCRIPT_EXPORT ret name
  #endif
#endif
