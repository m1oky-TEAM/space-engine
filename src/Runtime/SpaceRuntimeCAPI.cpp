// File: src/Runtime/SpaceRuntimeCAPI.cpp
// Standalone pure C++20 runtime (renderer + physics + camera + scene loader, zero Qt/ImGui)
#include "../../Engine/API/SpaceRuntimeCAPI.h"
#include "../../Engine/Scene/DataModel/DataModel.hpp"
#include "../Camera/EditorCamera.hpp"
#include "../Graphics/SceneRenderer.hpp"
#include "../Physics/PhysicsWorld.hpp"
#include "../Project/ProjectManager.hpp"
#include "../Scripting/ScriptManager.hpp"
#include "../Networking/NetworkEngine.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

struct SERuntimeHandle {
    SpaceEngine::Project::ProjectManager projectMgr;
    SpaceEngine::Project::ProjectConfig projectCfg;
    std::shared_ptr<SpaceEngine::Scene::DataModelRoot> scene;
    SpaceEngine::Camera::EditorCamera camera;
    SpaceEngine::Physics::PhysicsWorld physics;
    SpaceEngine::Graphics::SceneRenderer renderer;
    SpaceEngine::Scripting::ScriptManager scripts;
    SpaceEngine::Networking::NetworkEngine network;

    SERenderQuality quality = SE_QUALITY_HIGH;
    SEPostProcessParams postParams{1, 1.05f, 0.35f, 1, 0.45f, 1.0f};
    bool simPlaying = true;
    bool hasProject = false;
    std::string lastError;
};

namespace {

SpaceEngine::Graphics::SceneRenderConfig BuildRuntimeRenderConfig(const SERuntimeHandle& rt) {
    SpaceEngine::Graphics::SceneRenderConfig cfg;
    cfg.templateType = rt.hasProject ? rt.projectCfg.templateType : SE_TEMPLATE_3D_PC;
    cfg.quality = rt.quality;
    cfg.showGrid = rt.hasProject ? rt.projectCfg.showGrid : true;
    cfg.bloomEnabled = (rt.postParams.bloomEnabled != 0);
    cfg.bloomThreshold = rt.postParams.bloomThreshold;
    cfg.bloomIntensity = rt.postParams.bloomIntensity;
    cfg.ssaoEnabled = (rt.postParams.ssaoEnabled != 0);
    cfg.ssaoStrength = rt.postParams.ssaoStrength;
    cfg.exposure = rt.postParams.exposure;

    if (cfg.templateType == SE_TEMPLATE_2D_GAME) {
        cfg.shadowQuality = 0;
        cfg.acesEnabled = false;
    } else if (cfg.templateType == SE_TEMPLATE_3D_MOBILE || rt.quality == SE_QUALITY_LOW) {
        cfg.shadowQuality = 1;
        cfg.acesEnabled = true;
    } else {
        cfg.shadowQuality = 2;
        cfg.acesEnabled = true;
    }

    if (rt.scene && rt.scene->lighting()) {
        cfg.clockTime = rt.scene->lighting()->clockTime();
        cfg.lightBrightness = rt.scene->lighting()->brightness();
    }
    return cfg;
}

} // namespace

extern "C" {

SERuntimeHandle* sr_create(void) {
    try {
        auto* rt = new SERuntimeHandle();
        rt->scene = std::make_shared<SpaceEngine::Scene::DataModelRoot>();
        rt->scene->initializeCoreServices();
        return rt;
    } catch (...) {
        return nullptr;
    }
}

void sr_destroy(SERuntimeHandle* rt) {
    if (!rt) return;
    rt->renderer.ShutdownGPU();
    delete rt;
}

const char* sr_get_last_error(const SERuntimeHandle* rt) {
    return rt ? rt->lastError.c_str() : "Null runtime handle";
}

SEStatus sr_load_project(SERuntimeHandle* rt, const char* projectRootOrFileUtf8, SEProjectInfo* outInfo) {
    if (!rt || !projectRootOrFileUtf8) return SE_ERR_INVALID_ARG;
    std::string err;
    SpaceEngine::Project::ProjectConfig cfg;
    std::shared_ptr<SpaceEngine::Scene::DataModelRoot> loadedScene;
    SEStatus st = rt->projectMgr.OpenProject(projectRootOrFileUtf8, cfg, loadedScene, err);
    if (st != SE_OK) {
        rt->lastError = err;
        return st;
    }
    rt->projectCfg = std::move(cfg);
    rt->scene = std::move(loadedScene);
    rt->hasProject = true;
    rt->lastError.clear();

    // Configure camera for project template
    if (rt->projectCfg.templateType == SE_TEMPLATE_2D_GAME) {
        rt->camera.SetMode(SE_CAM_ORTHO_2D);
    } else if (rt->projectCfg.templateType == SE_TEMPLATE_SHOWCASE) {
        rt->camera.SetMode(SE_CAM_SHOWCASE_ORBIT);
    } else if (rt->projectCfg.templateType == SE_TEMPLATE_VIDEO_SIM) {
        rt->camera.SetMode(SE_CAM_VIDEO_DIORAMA);
    } else {
        rt->camera.SetMode(SE_CAM_PERSPECTIVE_FLY);
    }
    rt->camera.Reset();
    rt->physics.SetGravityY(rt->projectCfg.simGravity);
    rt->physics.SetTimeScale(rt->projectCfg.simTimeScale);
    rt->scripts.BindScene(rt->projectCfg.rootPath, rt->scene);
    rt->scripts.BindNetwork(&rt->network);
    rt->network.BindScene(rt->scene);

    if (outInfo) {
        SpaceEngine::Project::ProjectManager::FillProjectInfo(rt->projectCfg, *outInfo);
    }
    return SE_OK;
}

SEStatus sr_gpu_init(SERuntimeHandle* rt, SEGLProcLoader loader, void* userData) {
    if (!rt) return SE_ERR_INVALID_ARG;
    std::string err;
    if (!rt->renderer.InitializeGPU(loader, userData, &err)) {
        rt->lastError = err;
        return SE_ERR_GL_INIT;
    }
    rt->lastError.clear();
    return SE_OK;
}

void sr_gpu_shutdown(SERuntimeHandle* rt) {
    if (rt) rt->renderer.ShutdownGPU();
}

SEStatus sr_resize(SERuntimeHandle* rt, uint32_t width, uint32_t height) {
    if (!rt) return SE_ERR_INVALID_ARG;
    rt->camera.SetViewportSize(static_cast<float>(std::max(width, 64u)), static_cast<float>(std::max(height, 64u)));
    std::string err;
    if (!rt->renderer.Resize(width, height, &err)) {
        rt->lastError = err;
        return SE_ERR_GL_INIT;
    }
    return SE_OK;
}

void sr_set_quality(SERuntimeHandle* rt, SERenderQuality quality) {
    if (rt) rt->quality = quality;
}

void sr_set_post_params(SERuntimeHandle* rt, const SEPostProcessParams* params) {
    if (rt && params) rt->postParams = *params;
}

void sr_update_camera(SERuntimeHandle* rt, const SECameraInput* input) {
    if (!rt || !input) return;
    rt->camera.OnUpdate(*input, false);
}

void sr_set_sim_playing(SERuntimeHandle* rt, int32_t playing) {
    if (rt) rt->simPlaying = (playing != 0);
}

SEStatus sr_step_and_render(SERuntimeHandle* rt, uint32_t targetFBO, uint32_t width, uint32_t height, float dtSeconds) {
    if (!rt || !rt->renderer.IsInitialized()) return SE_ERR_STATE;
    const float dt = std::clamp(dtSeconds, 0.0f, 0.1f);
    rt->network.Poll(dt);
    if (rt->simPlaying && rt->scene && rt->network.GetRole() != SE_NET_CLIENT) {
        rt->physics.StepSimulation(rt->scene, dt);
    }
    auto cfg = BuildRuntimeRenderConfig(*rt);
    rt->renderer.Render(rt->scene, rt->camera, 0, cfg, targetFBO, width, height, dt,
                        rt->simPlaying ? SE_SIM_PLAY : SE_SIM_PAUSE);
    return SE_OK;
}

SEStatus sr_capture_rgba(SERuntimeHandle* rt, uint8_t* outRgba, size_t bufferBytes, uint32_t* outWidth, uint32_t* outHeight) {
    if (!rt || !outRgba || !outWidth || !outHeight) return SE_ERR_INVALID_ARG;
    std::vector<std::uint8_t> pixels;
    std::uint32_t w = 0, h = 0;
    if (!rt->renderer.CaptureResolvedRGBA(pixels, w, h)) {
        rt->lastError = "Failed to capture runtime framebuffer";
        return SE_ERR_STATE;
    }
    if (bufferBytes < pixels.size()) {
        rt->lastError = "Capture buffer too small";
        return SE_ERR_INVALID_ARG;
    }
    std::memcpy(outRgba, pixels.data(), pixels.size());
    *outWidth = w;
    *outHeight = h;
    return SE_OK;
}

SEStatus sr_get_render_stats(const SERuntimeHandle* rt, SERenderStats* outStats) {
    if (!rt || !outStats) return SE_ERR_INVALID_ARG;
    std::memset(outStats, 0, sizeof(*outStats));
    auto cfg = BuildRuntimeRenderConfig(*rt);
    rt->renderer.FillRenderStats(rt->camera, cfg, *outStats);
    return SE_OK;
}

const SEScriptHostAPI* sr_get_script_host_api(const SERuntimeHandle* rt) {
    (void)rt;
    return SpaceEngine::Scripting::ScriptManager::GetHostAPI();
}

SEScriptContext* sr_get_script_context(SERuntimeHandle* rt) {
    return rt ? rt->scripts.GetContext() : nullptr;
}

SEStatus sr_net_start_server(SERuntimeHandle* rt, uint16_t port, uint32_t maxClients, uint32_t tickRateHz) {
    if (!rt) return SE_ERR_INVALID_ARG;
    std::string err;
    SEStatus st = rt->network.StartServer(port, maxClients, tickRateHz, err);
    if (st != SE_OK) rt->lastError = err;
    return st;
}

SEStatus sr_net_connect_client(SERuntimeHandle* rt, const char* ipUtf8, uint16_t port) {
    if (!rt || !ipUtf8) return SE_ERR_INVALID_ARG;
    std::string err;
    SEStatus st = rt->network.ConnectClient(ipUtf8, port, err);
    if (st != SE_OK) rt->lastError = err;
    return st;
}

void sr_net_stop(SERuntimeHandle* rt) { if (rt) rt->network.Stop(); }
void sr_net_poll(SERuntimeHandle* rt, float dtSeconds) { if (rt) rt->network.Poll(dtSeconds); }

SEStatus sr_net_send_input(SERuntimeHandle* rt, float moveX, float moveY, float moveZ, float yawDeg, uint32_t buttons) {
    return rt ? rt->network.SendClientInput(moveX, moveY, moveZ, yawDeg, buttons) : SE_ERR_INVALID_ARG;
}

SEStatus sr_net_get_stats(const SERuntimeHandle* rt, SENetStats* outStats) {
    if (!rt || !outStats) return SE_ERR_INVALID_ARG;
    rt->network.FillStats(*outStats);
    return SE_OK;
}

} // extern "C"
