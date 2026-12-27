// File: src/Physics/PhysicsWorld.hpp
#pragma once

#include "../../Engine/Core/MathAndVulkanRAII.hpp"
#include "../../Engine/Scene/DataModel/DataModel.hpp"
#include <memory>
#include <unordered_map>
#include <vector>

namespace SpaceEngine::Physics {

using namespace SpaceEngine::Core;
using namespace SpaceEngine::Scene;

struct PartTransformSnapshot {
    Vec3 position;
    Vec3 rotation;
    Vec3 size;
    bool anchored = false;
};

struct SATContactManifold {
    bool intersecting = false;
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float penetrationDepth = 0.0f;
};

class PhysicsWorld {
public:
    PhysicsWorld() = default;

    void SetGravityY(float gravityY) { m_Gravity = {0.0f, gravityY, 0.0f}; }
    float GetGravityY() const { return m_Gravity.y; }

    void SetTimeScale(float scale) { m_TimeScale = std::clamp(scale, 0.05f, 4.0f); }
    float GetTimeScale() const { return m_TimeScale; }

    void SetConstrain2DPlane(bool constrain2D) { m_Constrain2DPlane = constrain2D; }
    bool IsConstrain2DPlane() const { return m_Constrain2DPlane; }

    void CaptureInitialState(const std::shared_ptr<DataModelRoot>& dataModel);
    void RestoreInitialState(const std::shared_ptr<DataModelRoot>& dataModel);
    void ClearSnapshots() { m_InitialSnapshots.clear(); }

    using CollisionCallback = std::function<void(std::uint64_t, std::uint64_t)>;
    void SetCollisionCallback(CollisionCallback cb) { m_OnCollision = std::move(cb); }

    void StepSimulation(const std::shared_ptr<DataModelRoot>& dataModel, float dt);

    static SATContactManifold TestSATBoxVsBox(const PartInstance& a, const PartInstance& b);

private:
    void ResolveImpulseAndFriction(PartInstance& a, PartInstance& b, const SATContactManifold& manifold);

    Vec3 m_Gravity{0.0f, -9.81f, 0.0f};
    float m_TimeScale = 1.0f;
    bool m_Constrain2DPlane = false;
    std::unordered_map<std::uint64_t, PartTransformSnapshot> m_InitialSnapshots;
    CollisionCallback m_OnCollision;
};

} // namespace SpaceEngine::Physics
