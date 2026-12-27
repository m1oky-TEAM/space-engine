// File: src/Project/ProjectManager.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include "../../Engine/Scene/DataModel/DataModel.hpp"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace SpaceEngine::Project {

struct ProjectConfig {
    int schemaVersion = 1;
    std::string name;
    std::filesystem::path rootPath;
    std::filesystem::path projectFilePath;
    std::filesystem::path sceneFilePath;
    std::filesystem::path previewImagePath;
    std::filesystem::path webEntryFilePath;
    std::string lastOpenedUtc;

    SEProjectTemplate templateType = SE_TEMPLATE_3D_PC;
    SEPlatformTarget platform = SE_PLATFORM_PC;
    int targetWidth = 1920;
    int targetHeight = 1080;
    int targetFps = 60;

    bool mobilePortrait = true;
    bool showSafeZones = false;
    bool showGrid = true;
    bool videoUseOrtho = false;
    int videoBitrateKbps = 12000;
    int videoDurationSec = 18;
    float simGravity = -9.81f;
    float simTimeScale = 1.0f;
    bool showcaseTurntable = false;
};

struct RecentProjectEntry {
    std::string name;
    std::string rootPathUtf8;
    std::string projectFileUtf8;
    std::string previewImageUtf8;
    std::string lastOpenedUtc;
    SEProjectTemplate templateType = SE_TEMPLATE_3D_PC;
    SEPlatformTarget platform = SE_PLATFORM_PC;
    int targetWidth = 1920;
    int targetHeight = 1080;
    int targetFps = 60;
};

struct StudioGlobalSettings {
    std::string defaultProjectsDirUtf8;
    std::string ffmpegPathUtf8;
    std::string ttsProviderUtf8 = "auto";
    std::string localTtsEndpointUtf8;
    std::string elevenLabsApiKeyUtf8;
    int defaultTargetFps = 60;
    std::vector<RecentProjectEntry> recentProjects;
};

class ProjectManager {
public:
    explicit ProjectManager(const std::string& configDirOverrideUtf8 = {});

    static std::filesystem::path Utf8ToPath(const std::string& utf8);
    static std::string PathToUtf8(const std::filesystem::path& p);
    static std::string CurrentUtcIso8601();
    static std::string ComputeAspectLabel(int w, int h);

    static const char* TemplateToString(SEProjectTemplate t);
    static bool TemplateFromString(const std::string& s, SEProjectTemplate& out);
    static const char* PlatformToString(SEPlatformTarget p);
    static bool PlatformFromString(const std::string& s, SEPlatformTarget& out);

    // Global settings & recent list
    bool LoadGlobalSettings(std::string& outError);
    bool SaveGlobalSettings(std::string& outError) const;
    const StudioGlobalSettings& GetGlobalSettings() const { return m_Settings; }
    bool SetDefaultProjectsDir(const std::string& dirUtf8, std::string& outError);
    bool SetFFmpegPath(const std::string& pathUtf8, std::string& outError);
    bool SetTtsProvider(const std::string& providerUtf8, std::string& outError);
    bool SetLocalTtsEndpoint(const std::string& endpointUtf8, std::string& outError);
    bool SetElevenLabsApiKey(const std::string& keyUtf8, std::string& outError);
    bool SetDefaultTargetFps(int fps, std::string& outError);
    bool RemoveRecentProject(const std::string& rootPathUtf8, bool deleteFromDisk, std::string& outError);

    static bool LocateStudioAsset(const std::string& relativePathUtf8, std::filesystem::path& outResolved);
    static SEStatus RunProcessWithArgs(const std::vector<std::string>& args,
                                       const std::string& workingDirUtf8,
                                       int& outExitCode,
                                       std::string& outOutput);

    // Validation, creation, open, save
    SEStatus ValidateCreateParams(const SEProjectCreateParams& params, std::string& outError) const;
    SEStatus CreateProject(const SEProjectCreateParams& params,
                           ProjectConfig& outConfig,
                           std::shared_ptr<Scene::DataModelRoot>& outScene,
                           std::string& outError);
    SEStatus OpenProject(const std::string& pathUtf8,
                         ProjectConfig& outConfig,
                         std::shared_ptr<Scene::DataModelRoot>& outScene,
                         std::string& outError);
    SEStatus SaveProject(const ProjectConfig& config,
                         const std::shared_ptr<Scene::DataModelRoot>& scene,
                         std::string& outError);

    static void PopulateTemplateScene(SEProjectTemplate tpl,
                                      const std::shared_ptr<Scene::DataModelRoot>& scene);
    static void FillProjectInfo(const ProjectConfig& cfg, SEProjectInfo& outInfo);
    static void FillRecentInfo(const RecentProjectEntry& entry, SEProjectInfo& outInfo);

    // External tools (honest real CLI execution, no mocks)
    static SEStatus ProbeFFmpeg(const std::string& configuredPathUtf8, SEFFmpegStatusInfo& outInfo, std::string& outError);
    static SEStatus QueryGitStatus(const std::string& dirUtf8, SEGitStatusInfo& outInfo, std::string& outError);
    static SEStatus GitInitRepo(const std::string& dirUtf8, std::string& outError);
    static SEStatus GitCommitAll(const std::string& dirUtf8, const std::string& message, std::string& outHash, std::string& outError);

private:
    void TouchRecentProject(const ProjectConfig& config);
    SEStatus WriteProjectJson(const ProjectConfig& config, std::string& outError) const;
    SEStatus ReadAndValidateProjectJson(const std::filesystem::path& projectFile, ProjectConfig& outConfig, std::string& outError) const;
    SEStatus WriteSceneJson(const std::filesystem::path& sceneFile, const std::shared_ptr<Scene::DataModelRoot>& scene, std::string& outError) const;
    SEStatus ReadAndValidateSceneJson(const std::filesystem::path& sceneFile, std::shared_ptr<Scene::DataModelRoot>& outScene, std::string& outError) const;

    std::filesystem::path m_ConfigDir;
    std::filesystem::path m_ConfigFile;
    StudioGlobalSettings m_Settings;
};

} // namespace SpaceEngine::Project
