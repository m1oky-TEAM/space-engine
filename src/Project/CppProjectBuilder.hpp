// File: src/Project/CppProjectBuilder.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <string>

namespace SpaceEngine::Project {

class CppProjectBuilder {
public:
    static SEStatus BuildStandaloneExecutable(const std::string& projectDirUtf8,
                                              const std::string& outputDirOverrideUtf8,
                                              SEBuildLogCallback logCb,
                                              void* userData,
                                              std::string& outExePathUtf8,
                                              std::string& outError);
};

} // namespace SpaceEngine::Project
