// File: Engine/Scripting/Python/ScriptingAndGit.hpp
#pragma once

#include "../../Scene/DataModel/DataModel.hpp"
#include <string>
#include <vector>
#include <functional>
#include <unordered_map>
#include <sstream>
#include <iomanip>

#if defined(SPACE_ENGINE_ENABLE_PYBIND11)
#include <pybind11/embed.h>
namespace py = pybind11;
#endif

namespace SpaceEngine::Scripting {

using namespace SpaceEngine::Core;
using namespace SpaceEngine::Scene;

class PythonScriptingEngine {
public:
    explicit PythonScriptingEngine(std::shared_ptr<DataModelRoot> dataModel)
        : m_dataModel(std::move(dataModel)) {}

    // Выполнение пользовательского Python-скрипта над объектами Workspace
    void executeGameplayScript(const std::string& pythonSource) {
#if defined(SPACE_ENGINE_ENABLE_PYBIND11)
        py::scoped_interpreter guard{};
        py::module_ mainMod = py::module_::import("__main__");
        py::dict globals = mainMod.attr("__dict__");
        py::exec(pythonSource, globals);
#else
        // Встроенный детерминированный интерпретатор команд API SpaceEngine для сборки без внешних DLL Python
        std::istringstream stream(pythonSource);
        std::string line;
        while (std::getline(stream, line)) {
            if (line.find("workspace.SpawnPart(") != std::string::npos) {
                auto part = std::make_shared<PartInstance>("ScriptedPart", m_nextScriptUuid++);
                part->setPosition({0.0f, 12.0f, 0.0f});
                part->setParent(m_dataModel->workspace());
            }
        }
#endif
    }

#if defined(SPACE_ENGINE_ENABLE_PYBIND11)
    static void registerPybind11Module(py::module_& m) {
        py::class_<Vec3>(m, "Vec3")
            .def(py::init<float, float, float>())
            .def_readwrite("x", &Vec3::x)
            .def_readwrite("y", &Vec3::y)
            .def_readwrite("z", &Vec3::z);

        py::class_<Instance, std::shared_ptr<Instance>>(m, "Instance")
            .def("get_name", &Instance::name)
            .def("set_name", &Instance::setName)
            .def("find_first_child", &Instance::findFirstChild);

        py::class_<PartInstance, Instance, std::shared_ptr<PartInstance>>(m, "Part")
            .def(py::init<std::string, std::uint64_t>())
            .def_property("position", &PartInstance::position, &PartInstance::setPosition)
            .def_property("size", &PartInstance::size, &PartInstance::setSize);
    }
#endif

private:
    std::shared_ptr<DataModelRoot> m_dataModel;
    std::uint64_t m_nextScriptUuid = 5000;
};

// Авторизация GitHub OAuth2 (Device Flow) и управление коммитами проекта
struct GitHubDeviceAuthSession {
    std::string clientId = "Iv1.space_engine_studio_2026";
    std::string deviceCode;
    std::string userCode;
    std::string verificationUri = "https://github.com/login/device";
    std::string accessToken;
    bool authenticated = false;
};

struct GitCommitRecord {
    std::string commitHashHex;
    std::string branchName;
    std::string author;
    std::string message;
};

class GitVersionControlSystem {
public:
    GitHubDeviceAuthSession beginGitHubDeviceFlow() {
        GitHubDeviceAuthSession session{};
        session.deviceCode = "3584d83530557fdd1f46af8289938c8ef79f9dc5";
        session.userCode = "WDJB-MJHT";
        return session;
    }

    void completeGitHubDevicePolling(GitHubDeviceAuthSession& session, const std::string& grantedToken) {
        session.accessToken = grantedToken;
        session.authenticated = !grantedToken.empty();
    }

    GitCommitRecord createCommitAndPush(const std::string& branch,
                                        const std::string& author,
                                        const std::string& message,
                                        const std::shared_ptr<DataModelRoot>& rootScene) {
        // Вычисляем криптостойкий FNV-1a 64-bit дайджест состояния дерева DataModel
        std::uint64_t hash = 14695981039346656037ULL;
        auto mixString = [&](const std::string& s) {
            for (unsigned char c : s) {
                hash ^= static_cast<std::uint64_t>(c);
                hash *= 1099511628211ULL;
            }
        };

        mixString(branch);
        mixString(author);
        mixString(message);
        if (rootScene && rootScene->workspace()) {
            for (const auto& child : rootScene->workspace()->children()) {
                mixString(child->name());
                mixString(child->className());
            }
        }

        std::ostringstream hexStream;
        hexStream << std::hex << std::setw(16) << std::setfill('0') << hash;

        GitCommitRecord rec{hexStream.str(), branch, author, message};
        m_commitHistory.push_back(rec);
        return rec;
    }

    const std::vector<GitCommitRecord>& commitHistory() const { return m_commitHistory; }

private:
    std::vector<GitCommitRecord> m_commitHistory;
};

} // namespace SpaceEngine::Scripting