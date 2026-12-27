// File: Engine/API/SpaceEngineCAPI.h
#pragma once

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) || defined(__CYGWIN__)
  #if defined(SPACE_ENGINE_CORE_EXPORTS)
    #define SPACE_ENGINE_API __declspec(dllexport)
  #elif defined(SPACE_ENGINE_CORE_STATIC)
    #define SPACE_ENGINE_API
  #else
    #define SPACE_ENGINE_API __declspec(dllimport)
  #endif
#else
  #if defined(__GNUC__) && __GNUC__ >= 4
    #define SPACE_ENGINE_API __attribute__((visibility("default")))
  #else
    #define SPACE_ENGINE_API
  #endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SEEngineHandle SEEngineHandle;
typedef void* (*SEGLProcLoader)(const char* procName, void* userData);

typedef enum SEStatus {
    SE_OK = 0,
    SE_ERR_INVALID_ARG = 1,
    SE_ERR_IO = 2,
    SE_ERR_JSON_SCHEMA = 3,
    SE_ERR_NOT_FOUND = 4,
    SE_ERR_GL_INIT = 5,
    SE_ERR_EXTERNAL_TOOL = 6,
    SE_ERR_STATE = 7,
    SE_ERR_INTERNAL = 8
} SEStatus;

typedef enum SEProjectTemplate {
    SE_TEMPLATE_3D_PC = 0,
    SE_TEMPLATE_3D_MOBILE = 1,
    SE_TEMPLATE_2D_GAME = 2,
    SE_TEMPLATE_VIDEO_SIM = 3,
    SE_TEMPLATE_SHOWCASE = 4,
    SE_TEMPLATE_WEB_ANIM = 5
} SEProjectTemplate;

typedef enum SEPlatformTarget {
    SE_PLATFORM_PC = 0,
    SE_PLATFORM_MOBILE = 1,
    SE_PLATFORM_VIDEO = 2
} SEPlatformTarget;

typedef enum SESimulationState {
    SE_SIM_EDIT = 0,
    SE_SIM_PLAY = 1,
    SE_SIM_PAUSE = 2
} SESimulationState;

typedef enum SEGizmoOp {
    SE_GIZMO_SELECT = 0,
    SE_GIZMO_TRANSLATE = 1,
    SE_GIZMO_SCALE = 2,
    SE_GIZMO_ROTATE = 3
} SEGizmoOp;

typedef enum SECameraMode {
    SE_CAM_PERSPECTIVE_FLY = 0,
    SE_CAM_ORTHO_2D = 1,
    SE_CAM_VIDEO_DIORAMA = 2,
    SE_CAM_SHOWCASE_ORBIT = 3
} SECameraMode;

typedef enum SEShowcaseCameraPreset {
    SE_SHOWCASE_CAM_HERO = 0,
    SE_SHOWCASE_CAM_FRONT = 1,
    SE_SHOWCASE_CAM_SIDE = 2,
    SE_SHOWCASE_CAM_TOP = 3,
    SE_SHOWCASE_CAM_LOW = 4
} SEShowcaseCameraPreset;

typedef enum SEShowcaseLightPreset {
    SE_SHOWCASE_LIGHT_NEUTRAL = 0,
    SE_SHOWCASE_LIGHT_WARM = 1,
    SE_SHOWCASE_LIGHT_COOL = 2,
    SE_SHOWCASE_LIGHT_DRAMATIC = 3
} SEShowcaseLightPreset;

typedef enum SERenderQuality {
    SE_QUALITY_LOW = 0,
    SE_QUALITY_MEDIUM = 1,
    SE_QUALITY_HIGH = 2
} SERenderQuality;

typedef enum SELightType {
    SE_LIGHT_DIRECTIONAL = 0,
    SE_LIGHT_POINT = 1,
    SE_LIGHT_SPOT = 2
} SELightType;

typedef enum SENetRole {
    SE_NET_NONE = 0,
    SE_NET_SERVER = 1,
    SE_NET_CLIENT = 2
} SENetRole;

typedef struct SENetStats {
    SENetRole role;
    int32_t connected;
    uint32_t localPeerId;
    uint64_t localAvatarNetId;
    uint32_t playerCount;
    float pingMs;
    uint32_t packetsSentPerSec;
    uint32_t packetsRecvPerSec;
    uint32_t replicatedEntityCount;
    uint16_t port;
    char endpointLabel[128];
} SENetStats;

typedef void (*SENetServerEventCb)(uint32_t senderPeerId, const char* eventNameUtf8, const char* payloadUtf8, void* userData);
typedef void (*SENetClientEventCb)(const char* eventNameUtf8, const char* payloadUtf8, void* userData);

typedef void (*SEBuildLogCallback)(const char* lineUtf8, void* userData);

typedef struct SEVec2 {
    float x;
    float y;
} SEVec2;

typedef struct SEVec3 {
    float x;
    float y;
    float z;
} SEVec3;

typedef struct SEProjectCreateParams {
    const char* name;
    const char* directoryPath;
    SEProjectTemplate templateType;
    SEPlatformTarget platform;
    int32_t targetWidth;
    int32_t targetHeight;
    int32_t targetFps; // 30, 60, or 0 for unlimited
} SEProjectCreateParams;

typedef struct SEProjectInfo {
    char name[128];
    char rootPath[512];
    char projectFilePath[512];
    char sceneFilePath[512];
    char previewImagePath[512];
    char webEntryFilePath[512];
    char aspectLabel[32];
    char lastOpenedUtc[64];
    SEProjectTemplate templateType;
    SEPlatformTarget platform;
    int32_t targetWidth;
    int32_t targetHeight;
    int32_t targetFps;
    int32_t mobilePortrait;
    int32_t showSafeZones;
    int32_t showGrid;
    int32_t videoUseOrtho;
    int32_t videoBitrateKbps;
    int32_t videoDurationSec;
    float simGravity;
    float simTimeScale;
    int32_t showcaseTurntable;
} SEProjectInfo;

typedef struct SECameraInput {
    float dt;
    float mouseDeltaX;
    float mouseDeltaY;
    float wheelDelta;
    int32_t rmbDown;
    int32_t mmbDown;
    int32_t keyW;
    int32_t keyA;
    int32_t keyS;
    int32_t keyD;
    int32_t keyQ;
    int32_t keyE;
    int32_t keyShift;
    int32_t viewportHovered;
    int32_t viewportFocused;
} SECameraInput;

typedef struct SENodeInfo {
    uint64_t uuid;
    uint64_t parentUuid;
    char name[128];
    char className[64];
    int32_t isPart;
    int32_t isLighting;
    int32_t isProtected;
    int32_t isLight;
} SENodeInfo;

typedef struct SEPartState {
    uint64_t uuid;
    char name[128];
    char shape[32];
    SEVec3 position;
    SEVec3 rotation;
    SEVec3 size;
    SEVec3 color;
    int32_t anchored;
    float roughness;
    int32_t layerOrder;
    int32_t isBaseplate;
    float metallic;
    float ao;
    SEVec3 emissiveColor;
    float emissiveStrength;
    float normalStrength;
    char normalMapPath[260];
    int32_t scriptLanguage; // 0=None, 1=C++, 2=Python, 3=C#
    int32_t scriptEnabled;
    char scriptPath[260];
    uint64_t netId;
    uint32_t ownerPeerId;
    int32_t replicateTransform;
    int32_t replicateProperties;
} SEPartState;

typedef struct SEScriptRuntimeStatus {
    int32_t cppAvailable;
    int32_t pythonAvailable;
    int32_t csharpAvailable;
    char cppSummary[160];
    char pythonSummary[160];
    char csharpSummary[256];
} SEScriptRuntimeStatus;

typedef struct SEScriptLogEntry {
    int32_t level; // 0=Info, 1=Warn, 2=Error
    char message[512];
} SEScriptLogEntry;

typedef struct SELightState {
    uint64_t uuid;
    char name[128];
    SELightType lightType;
    SEVec3 position;
    SEVec3 direction;
    SEVec3 color;
    float intensity;
    float range;
    float innerConeDeg;
    float outerConeDeg;
    int32_t enabled;
} SELightState;

typedef struct SEPostProcessParams {
    int32_t bloomEnabled;
    float bloomThreshold;
    float bloomIntensity;
    int32_t ssaoEnabled;
    float ssaoStrength;
    float exposure;
} SEPostProcessParams;

typedef struct SELightingState {
    float clockTime;
    float brightness;
    int32_t sdfGiEnabled;
} SELightingState;

typedef struct SEGizmoRenderState {
    int32_t visible;
    int32_t is2DConstrained;
    SEGizmoOp op;
    SEVec2 originScreen;
    SEVec2 axisEndScreen[3];
    int32_t axisVisible[3];
    int32_t hoveredAxis;
    int32_t activeAxis;
} SEGizmoRenderState;

typedef struct SERenderStats {
    uint32_t viewportWidth;
    uint32_t viewportHeight;
    uint32_t shadowMapResolution;
    uint32_t drawCalls;
    uint32_t partCount;
    int32_t shadowQuality;     // 0=off, 1=PCF 3x3 (Mobile), 2=PCF 5x5 + Poisson
    int32_t acesEnabled;
    int32_t imguiDebugAvailable;
    int32_t imguiDebugVisible;
    char renderSummary[128];
    char glRenderer[128];
    SEVec3 cameraPosition;
    uint32_t culledPartCount;
    uint32_t lightCount;
    SERenderQuality renderQuality;
    int32_t bloomEnabled;
    int32_t ssaoEnabled;
} SERenderStats;

typedef struct SEGitStatusInfo {
    int32_t gitAvailable;
    int32_t isRepository;
    char branch[128];
    int32_t modifiedCount;
    int32_t untrackedCount;
    char summary[256];
    char details[2048];
} SEGitStatusInfo;

typedef struct SEFFmpegStatusInfo {
    int32_t available;
    char resolvedPath[512];
    char versionLine[256];
    char errorMessage[256];
} SEFFmpegStatusInfo;

typedef struct SEAudioMixReport {
    double totalDurationSec;
    float masterRms;
    float masterPeak;
    int32_t voiceLineCount;
    int32_t lipSyncFrameCount;
} SEAudioMixReport;

typedef struct SEWebQAReport {
    int32_t passed;
    int32_t capturedFrames;
    int32_t contactSheetCount;
    int32_t jsErrorCount;
    int32_t nanDetected;
    int32_t audioValid;
    int32_t subtitleOverlapCount;
    char outputDir[512];
    char summary[1024];
} SEWebQAReport;

// Lifecycle & error reporting
SPACE_ENGINE_API SEEngineHandle* se_engine_create(const char* configDirOverrideUtf8);
SPACE_ENGINE_API void se_engine_destroy(SEEngineHandle* engine);
SPACE_ENGINE_API const char* se_get_last_error(const SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_locate_studio_asset(const char* relativePathUtf8, char* outBuf, size_t bufSize);

// Studio global settings & recent projects
SPACE_ENGINE_API SEStatus se_get_default_projects_dir(const SEEngineHandle* engine, char* outBuf, size_t bufSize);
SPACE_ENGINE_API SEStatus se_set_default_projects_dir(SEEngineHandle* engine, const char* dirUtf8);
SPACE_ENGINE_API SEStatus se_get_ffmpeg_path(const SEEngineHandle* engine, char* outBuf, size_t bufSize);
SPACE_ENGINE_API SEStatus se_set_ffmpeg_path(SEEngineHandle* engine, const char* pathUtf8);
SPACE_ENGINE_API SEStatus se_get_tts_provider(const SEEngineHandle* engine, char* outBuf, size_t bufSize);
SPACE_ENGINE_API SEStatus se_set_tts_provider(SEEngineHandle* engine, const char* providerUtf8);
SPACE_ENGINE_API SEStatus se_get_local_tts_endpoint(const SEEngineHandle* engine, char* outBuf, size_t bufSize);
SPACE_ENGINE_API SEStatus se_set_local_tts_endpoint(SEEngineHandle* engine, const char* endpointUtf8);
SPACE_ENGINE_API SEStatus se_get_elevenlabs_api_key(const SEEngineHandle* engine, char* outBuf, size_t bufSize);
SPACE_ENGINE_API SEStatus se_set_elevenlabs_api_key(SEEngineHandle* engine, const char* keyUtf8);
SPACE_ENGINE_API int32_t se_get_default_target_fps(const SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_set_default_target_fps(SEEngineHandle* engine, int32_t fps);
SPACE_ENGINE_API SEStatus se_probe_ffmpeg(const SEEngineHandle* engine, const char* pathOverrideUtf8, SEFFmpegStatusInfo* outInfo);

SPACE_ENGINE_API size_t se_recent_project_count(const SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_recent_project_get(const SEEngineHandle* engine, size_t index, SEProjectInfo* outInfo);
SPACE_ENGINE_API SEStatus se_recent_project_remove(SEEngineHandle* engine, const char* rootPathUtf8, int32_t deleteFromDisk);
SPACE_ENGINE_API SEStatus se_validate_project_create(const SEEngineHandle* engine, const SEProjectCreateParams* params);

// Project lifecycle (create / open / save / unload)
SPACE_ENGINE_API SEStatus se_project_create(SEEngineHandle* engine, const SEProjectCreateParams* params, SEProjectInfo* outInfo);
SPACE_ENGINE_API SEStatus se_project_open(SEEngineHandle* engine, const char* pathUtf8, SEProjectInfo* outInfo);
SPACE_ENGINE_API SEStatus se_project_save(SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_project_close(SEEngineHandle* engine);
SPACE_ENGINE_API int32_t se_project_is_open(const SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_project_get_info(const SEEngineHandle* engine, SEProjectInfo* outInfo);
SPACE_ENGINE_API SEStatus se_project_update_settings(SEEngineHandle* engine, const SEProjectInfo* updatedInfo);

// GPU / OpenGL 3.3 Core lifecycle & rendering (host provides active GL 3.3 Core context)
SPACE_ENGINE_API SEStatus se_gpu_initialize(SEEngineHandle* engine, SEGLProcLoader loader, void* userData);
SPACE_ENGINE_API void se_gpu_shutdown(SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_viewport_resize(SEEngineHandle* engine, uint32_t width, uint32_t height);
SPACE_ENGINE_API SEStatus se_viewport_render(SEEngineHandle* engine, uint32_t targetFramebufferId, uint32_t viewportWidth, uint32_t viewportHeight, float dtSeconds);
SPACE_ENGINE_API SEStatus se_viewport_capture_rgba(SEEngineHandle* engine, uint8_t* outPixels, size_t bufferBytes, uint32_t* outWidth, uint32_t* outHeight);
SPACE_ENGINE_API SEStatus se_get_render_stats(const SEEngineHandle* engine, SERenderStats* outStats);
SPACE_ENGINE_API void se_renderer_set_quality(SEEngineHandle* engine, SERenderQuality quality);
SPACE_ENGINE_API SERenderQuality se_renderer_get_quality(const SEEngineHandle* engine);
SPACE_ENGINE_API void se_renderer_set_post_params(SEEngineHandle* engine, const SEPostProcessParams* params);
SPACE_ENGINE_API SEStatus se_renderer_get_post_params(const SEEngineHandle* engine, SEPostProcessParams* outParams);

// Optional Dear ImGui Debug Overlay
SPACE_ENGINE_API int32_t se_imgui_debug_is_compiled(void);
SPACE_ENGINE_API void se_imgui_debug_set_visible(SEEngineHandle* engine, int32_t visible);
SPACE_ENGINE_API int32_t se_imgui_debug_is_visible(const SEEngineHandle* engine);

// Camera, input, gizmo & picking
SPACE_ENGINE_API void se_camera_reset(SEEngineHandle* engine);
SPACE_ENGINE_API void se_camera_update(SEEngineHandle* engine, const SECameraInput* input);
SPACE_ENGINE_API void se_camera_set_showcase_preset(SEEngineHandle* engine, SEShowcaseCameraPreset preset);
SPACE_ENGINE_API void se_lighting_set_showcase_preset(SEEngineHandle* engine, SEShowcaseLightPreset preset);

SPACE_ENGINE_API void se_gizmo_set_op(SEEngineHandle* engine, SEGizmoOp op);
SPACE_ENGINE_API SEGizmoOp se_gizmo_get_op(const SEEngineHandle* engine);
SPACE_ENGINE_API void se_gizmo_set_snap(SEEngineHandle* engine, int32_t enabled, float moveStep, float rotateDeg);
SPACE_ENGINE_API int32_t se_gizmo_is_snap_enabled(const SEEngineHandle* engine);
SPACE_ENGINE_API float se_gizmo_get_move_snap(const SEEngineHandle* engine);
SPACE_ENGINE_API float se_gizmo_get_rotate_snap(const SEEngineHandle* engine);
SPACE_ENGINE_API int32_t se_gizmo_on_pointer_move(SEEngineHandle* engine, float localX, float localY, float vpW, float vpH, int32_t leftButtonDown);
SPACE_ENGINE_API int32_t se_gizmo_on_pointer_press(SEEngineHandle* engine, float localX, float localY, float vpW, float vpH);
SPACE_ENGINE_API void se_gizmo_on_pointer_release(SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_gizmo_get_render_state(const SEEngineHandle* engine, float vpW, float vpH, SEGizmoRenderState* outState);
SPACE_ENGINE_API uint64_t se_viewport_pick(SEEngineHandle* engine, float localX, float localY, float vpW, float vpH);

// Simulation (Play / Pause / Stop)
SPACE_ENGINE_API SEStatus se_sim_set_state(SEEngineHandle* engine, SESimulationState state);
SPACE_ENGINE_API SESimulationState se_sim_get_state(const SEEngineHandle* engine);
SPACE_ENGINE_API void se_sim_step(SEEngineHandle* engine, float dtSeconds);

// Scene / DataModel hierarchy & properties
SPACE_ENGINE_API size_t se_scene_node_count(const SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_scene_node_get(const SEEngineHandle* engine, size_t index, SENodeInfo* outNode);
SPACE_ENGINE_API uint64_t se_scene_get_selected(const SEEngineHandle* engine);
SPACE_ENGINE_API void se_scene_set_selected(SEEngineHandle* engine, uint64_t uuid);
SPACE_ENGINE_API uint64_t se_scene_spawn_part(SEEngineHandle* engine, const char* shapeUtf8);
SPACE_ENGINE_API uint64_t se_scene_spawn_light(SEEngineHandle* engine, SELightType lightType);
SPACE_ENGINE_API uint64_t se_scene_duplicate_node(SEEngineHandle* engine, uint64_t uuid);
SPACE_ENGINE_API SEStatus se_scene_delete_node(SEEngineHandle* engine, uint64_t uuid);
SPACE_ENGINE_API SEStatus se_scene_rename_node(SEEngineHandle* engine, uint64_t uuid, const char* newNameUtf8);

SPACE_ENGINE_API SEStatus se_part_get_state(const SEEngineHandle* engine, uint64_t uuid, SEPartState* outState);
SPACE_ENGINE_API SEStatus se_part_set_state(SEEngineHandle* engine, const SEPartState* state);
SPACE_ENGINE_API SEStatus se_light_get_state(const SEEngineHandle* engine, uint64_t uuid, SELightState* outState);
SPACE_ENGINE_API SEStatus se_light_set_state(SEEngineHandle* engine, const SELightState* state);
SPACE_ENGINE_API SEStatus se_lighting_get_state(const SEEngineHandle* engine, SELightingState* outState);
SPACE_ENGINE_API SEStatus se_lighting_set_state(SEEngineHandle* engine, const SELightingState* state);

// Real Git CLI Source Control
SPACE_ENGINE_API SEStatus se_git_query_status(SEEngineHandle* engine, const char* directoryUtf8, SEGitStatusInfo* outInfo);
SPACE_ENGINE_API SEStatus se_git_init_repo(SEEngineHandle* engine, const char* directoryUtf8);
SPACE_ENGINE_API SEStatus se_git_commit_all(SEEngineHandle* engine, const char* directoryUtf8, const char* messageUtf8, char* outCommitHash, size_t hashBufSize);

// Real Video Frame Export via FFmpeg (arbitrary duration, streaming pipe)
SPACE_ENGINE_API SEStatus se_video_export_mp4(SEEngineHandle* engine, const char* outputMp4PathUtf8, int32_t width, int32_t height, int32_t fps, int32_t durationSeconds, int32_t bitrateKbps);

// 2D/2.5D Web Animation Studio: Audio/LipSync, QA Sampler & Streaming MP4 Export
SPACE_ENGINE_API SEStatus se_audio_mix_project(SEEngineHandle* engine, const char* projectDirUtf8, int32_t fps, SEAudioMixReport* outReport);
SPACE_ENGINE_API SEStatus se_web_build_audio(SEEngineHandle* engine, const char* projectDirUtf8, int32_t fps, const char* providerOverrideUtf8, SEAudioMixReport* outReport);
SPACE_ENGINE_API SEStatus se_web_qa_capture(SEEngineHandle* engine, const char* projectDirUtf8, int32_t frameStep, int32_t makeContactSheets, int32_t cleanupAfter, SEWebQAReport* outReport);
SPACE_ENGINE_API SEStatus se_web_export_mp4(SEEngineHandle* engine, const char* projectDirUtf8, const char* outputMp4PathUtf8, int32_t width, int32_t height, int32_t fps, int32_t bitrateKbps);
SPACE_ENGINE_API SEStatus se_web_export_mp4_ex(SEEngineHandle* engine, const char* projectDirUtf8, const char* outputMp4PathUtf8, int32_t width, int32_t height, int32_t fps, int32_t bitrateKbps, int32_t workers);

// Standalone Native C++ Project Compiler
SPACE_ENGINE_API SEStatus se_project_build_cpp(SEEngineHandle* engine, const char* projectDirUtf8, const char* outputDirOverrideUtf8, SEBuildLogCallback logCb, void* userData, char* outExePathBuf, size_t outExePathBufSize);

// Multi-Language Scripting (C++, Python, C#)
SPACE_ENGINE_API SEStatus se_script_reload_all(SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_script_create_template(SEEngineHandle* engine, int32_t language, const char* scriptNameUtf8, char* outRelPathBuf, size_t outBufSize);
SPACE_ENGINE_API SEStatus se_script_get_runtime_status(const SEEngineHandle* engine, SEScriptRuntimeStatus* outStatus);
SPACE_ENGINE_API size_t   se_script_get_log_count(const SEEngineHandle* engine);
SPACE_ENGINE_API SEStatus se_script_get_log_entry(const SEEngineHandle* engine, size_t index, SEScriptLogEntry* outEntry);
SPACE_ENGINE_API void     se_script_clear_logs(SEEngineHandle* engine);
SPACE_ENGINE_API void     se_input_set_key_state(SEEngineHandle* engine, int32_t keyCode, int32_t down);
SPACE_ENGINE_API void     se_input_set_mouse_delta(SEEngineHandle* engine, float dx, float dy);

// Authoritative Client-Server Multiplayer (Roblox Studio Architecture)
SPACE_ENGINE_API SEStatus se_net_start_server(SEEngineHandle* engine, uint16_t port, uint32_t maxClients, uint32_t tickRateHz);
SPACE_ENGINE_API SEStatus se_net_connect_client(SEEngineHandle* engine, const char* ipUtf8, uint16_t port);
SPACE_ENGINE_API void     se_net_stop(SEEngineHandle* engine);
SPACE_ENGINE_API void     se_net_poll(SEEngineHandle* engine, float dtSeconds);
SPACE_ENGINE_API SEStatus se_net_send_client_input(SEEngineHandle* engine, float moveX, float moveY, float moveZ, float yawDeg, uint32_t buttons);
SPACE_ENGINE_API SEStatus se_net_get_stats(const SEEngineHandle* engine, SENetStats* outStats);
SPACE_ENGINE_API SEStatus se_net_fire_server(SEEngineHandle* engine, const char* eventNameUtf8, const char* payloadUtf8);
SPACE_ENGINE_API SEStatus se_net_fire_client(SEEngineHandle* engine, uint32_t peerId, const char* eventNameUtf8, const char* payloadUtf8);
SPACE_ENGINE_API SEStatus se_net_fire_all_clients(SEEngineHandle* engine, const char* eventNameUtf8, const char* payloadUtf8);
SPACE_ENGINE_API void     se_net_set_event_callbacks(SEEngineHandle* engine, SENetServerEventCb serverCb, SENetClientEventCb clientCb, void* userData);

#ifdef __cplusplus
}
#endif
