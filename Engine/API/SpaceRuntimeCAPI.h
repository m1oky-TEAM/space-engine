// File: Engine/API/SpaceRuntimeCAPI.h
// Pure C ABI for standalone compiled Space Engine executables (ZERO Qt / editor dependency)
#pragma once

#include "SpaceEngineCAPI.h"
#include "../../include/space_script_api.h"

#if defined(_WIN32) || defined(__CYGWIN__)
  #if defined(SPACE_RUNTIME_EXPORTS)
    #define SPACE_RUNTIME_API __declspec(dllexport)
  #elif defined(SPACE_RUNTIME_STATIC)
    #define SPACE_RUNTIME_API
  #else
    #define SPACE_RUNTIME_API __declspec(dllimport)
  #endif
#else
  #if defined(__GNUC__) && __GNUC__ >= 4
    #define SPACE_RUNTIME_API __attribute__((visibility("default")))
  #else
    #define SPACE_RUNTIME_API
  #endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SERuntimeHandle SERuntimeHandle;

SPACE_RUNTIME_API SERuntimeHandle* sr_create(void);
SPACE_RUNTIME_API void sr_destroy(SERuntimeHandle* rt);
SPACE_RUNTIME_API const char* sr_get_last_error(const SERuntimeHandle* rt);

SPACE_RUNTIME_API SEStatus sr_load_project(SERuntimeHandle* rt, const char* projectRootOrFileUtf8, SEProjectInfo* outInfo);
SPACE_RUNTIME_API SEStatus sr_gpu_init(SERuntimeHandle* rt, SEGLProcLoader loader, void* userData);
SPACE_RUNTIME_API void sr_gpu_shutdown(SERuntimeHandle* rt);
SPACE_RUNTIME_API SEStatus sr_resize(SERuntimeHandle* rt, uint32_t width, uint32_t height);

SPACE_RUNTIME_API void sr_set_quality(SERuntimeHandle* rt, SERenderQuality quality);
SPACE_RUNTIME_API void sr_set_post_params(SERuntimeHandle* rt, const SEPostProcessParams* params);
SPACE_RUNTIME_API void sr_update_camera(SERuntimeHandle* rt, const SECameraInput* input);
SPACE_RUNTIME_API void sr_set_sim_playing(SERuntimeHandle* rt, int32_t playing);

SPACE_RUNTIME_API SEStatus sr_step_and_render(SERuntimeHandle* rt, uint32_t targetFBO, uint32_t width, uint32_t height, float dtSeconds);
SPACE_RUNTIME_API SEStatus sr_capture_rgba(SERuntimeHandle* rt, uint8_t* outRgba, size_t bufferBytes, uint32_t* outWidth, uint32_t* outHeight);
SPACE_RUNTIME_API SEStatus sr_get_render_stats(const SERuntimeHandle* rt, SERenderStats* outStats);
SPACE_RUNTIME_API const SEScriptHostAPI* sr_get_script_host_api(const SERuntimeHandle* rt);
SPACE_RUNTIME_API SEScriptContext* sr_get_script_context(SERuntimeHandle* rt);

// Standalone Runtime Networking (Headless Server & Client)
SPACE_RUNTIME_API SEStatus sr_net_start_server(SERuntimeHandle* rt, uint16_t port, uint32_t maxClients, uint32_t tickRateHz);
SPACE_RUNTIME_API SEStatus sr_net_connect_client(SERuntimeHandle* rt, const char* ipUtf8, uint16_t port);
SPACE_RUNTIME_API void     sr_net_stop(SERuntimeHandle* rt);
SPACE_RUNTIME_API void     sr_net_poll(SERuntimeHandle* rt, float dtSeconds);
SPACE_RUNTIME_API SEStatus sr_net_send_input(SERuntimeHandle* rt, float moveX, float moveY, float moveZ, float yawDeg, uint32_t buttons);
SPACE_RUNTIME_API SEStatus sr_net_get_stats(const SERuntimeHandle* rt, SENetStats* outStats);

#ifdef __cplusplus
}
#endif
