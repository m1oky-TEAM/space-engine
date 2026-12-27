// File: src/Physics/PhysicsWorld.cpp
#include "PhysicsWorld.hpp"
#include "../Graphics/ShadowRenderer.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace SpaceEngine::Physics {

namespace {

struct OBBAxes {
    Vec3 center;
    std::array<Vec3, 3> axis;
    std::array<float, 3> halfExtents;
};

OBBAxes BuildOBB(const PartInstance& part) {
    OBBAxes obb{};
    obb.center = part.position();
    Vec3 h = part.size() * 0.5f;
    obb.halfExtents = { h.x, h.y, h.z };

    Mat4 rotMat = Graphics::ShadowRenderer::MakeTransformMatrix({0.0f, 0.0f, 0.0f}, part.rotation(), {1.0f, 1.0f, 1.0f});
    obb.axis[0] = Vec3{rotMat.m[0], rotMat.m[1], rotMat.m[2]}.normalized();
    obb.axis[1] = Vec3{rotMat.m[4], rotMat.m[5], rotMat.m[6]}.normalized();
    obb.axis[2] = Vec3{rotMat.m[8], rotMat.m[9], rotMat.m[10]}.normalized();
    return obb;
}

float ProjectOBBOnAxis(const OBBAxes& obb, const Vec3& axis) {
    return obb.halfExtents[0] * std::fabs(axis.dot(obb.axis[0])) +
           obb.halfExtents[1] * std::fabs(axis.dot(obb.axis[1])) +
           obb.halfExtents[2] * std::fabs(axis.dot(obb.axis[2]));
}

} // namespace

void PhysicsWorld::CaptureInitialState(const std::shared_ptr<DataModelRoot>& dataModel) {
    m_InitialSnapshots.clear();
    if (!dataModel || !dataModel->workspace()) return;

    for (const auto& child : dataModel->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<PartInstance>(child);
        if (!part) continue;
        part->velocity = {0.0f, 0.0f, 0.0f};
        m_InitialSnapshots[part->uuid()] = PartTransformSnapshot{
            part->position(),
            part->rotation(),
            part->size(),
            part->anchored()
        };
    }
}

void PhysicsWorld::RestoreInitialState(const std::shared_ptr<DataModelRoot>& dataModel) {
    if (!dataModel || !dataModel->workspace()) return;

    for (const auto& child : dataModel->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<PartInstance>(child);
        if (!part) continue;
        part->velocity = {0.0f, 0.0f, 0.0f};

        auto it = m_InitialSnapshots.find(part->uuid());
        if (it != m_InitialSnapshots.end()) {
            part->setPosition(it->second.position);
            part->setRotation(it->second.rotation);
            part->setSize(it->second.size);
            part->setAnchored(it->second.anchored);
        }
    }
}

SATContactManifold PhysicsWorld::TestSATBoxVsBox(const PartInstance& a, const PartInstance& b) {
    SATContactManifold result{};
    OBBAxes obbA = BuildOBB(a);
    OBBAxes obbB = BuildOBB(b);

    Vec3 centerDiff = obbB.center - obbA.center;
    float minOverlap = 1e30f;
    Vec3 bestAxis{0.0f, 1.0f, 0.0f};

    std::array<Vec3, 15> testAxes = {
        obbA.axis[0], obbA.axis[1], obbA.axis[2],
        obbB.axis[0], obbB.axis[1], obbB.axis[2],
        obbA.axis[0].cross(obbB.axis[0]), obbA.axis[0].cross(obbB.axis[1]), obbA.axis[0].cross(obbB.axis[2]),
        obbA.axis[1].cross(obbB.axis[0]), obbA.axis[1].cross(obbB.axis[1]), obbA.axis[1].cross(obbB.axis[2]),
        obbA.axis[2].cross(obbB.axis[0]), obbA.axis[2].cross(obbB.axis[1]), obbA.axis[2].cross(obbB.axis[2])
    };

    for (const auto& rawAxis : testAxes) {
        float lenSq = rawAxis.lengthSq();
        if (lenSq < 1e-5f) continue;
        Vec3 axis = rawAxis / std::sqrt(lenSq);

        float rA = ProjectOBBOnAxis(obbA, axis);
        float rB = ProjectOBBOnAxis(obbB, axis);
        float distance = std::fabs(centerDiff.dot(axis));
        float overlap = (rA + rB) - distance;

        if (overlap <= 0.0f) {
            return SATContactManifold{false, {}, 0.0f};
        }

        if (overlap < minOverlap) {
            minOverlap = overlap;
            bestAxis = (centerDiff.dot(axis) < 0.0f) ? (axis * -1.0f) : axis;
        }
    }

    result.intersecting = true;
    result.normal = bestAxis;
    result.penetrationDepth = minOverlap;
    return result;
}

void PhysicsWorld::ResolveImpulseAndFriction(PartInstance& a, PartInstance& b, const SATContactManifold& manifold) {
    bool aStatic = a.anchored() || (a.name() == "Baseplate");
    bool bStatic = b.anchored() || (b.name() == "Baseplate");
    if (aStatic && bStatic) return;

    float invMassA = aStatic ? 0.0f : 1.0f / std::max(a.size().x * a.size().y * a.size().z, 0.1f);
    float invMassB = bStatic ? 0.0f : 1.0f / std::max(b.size().x * b.size().y * b.size().z, 0.1f);
    float totalInvMass = invMassA + invMassB;
    if (totalInvMass <= 0.0f) return;

    const float percent = 0.85f;
    const float slop = 0.002f;
    float corrMag = std::max(manifold.penetrationDepth - slop, 0.0f) / totalInvMass * percent;
    Vec3 correction = manifold.normal * corrMag;

    if (!aStatic) a.setPosition(a.position() - correction * invMassA);
    if (!bStatic) b.setPosition(b.position() + correction * invMassB);

    Vec3 relVel = b.velocity - a.velocity;
    float velAlongNormal = relVel.dot(manifold.normal);
    if (velAlongNormal > 0.0f) return;

    const float restitution = 0.25f;
    float j = -(1.0f + restitution) * velAlongNormal / totalInvMass;
    Vec3 impulse = manifold.normal * j;

    if (!aStatic) a.velocity -= impulse * invMassA;
    if (!bStatic) b.velocity += impulse * invMassB;

    relVel = b.velocity - a.velocity;
    Vec3 tangent = relVel - manifold.normal * relVel.dot(manifold.normal);
    if (tangent.lengthSq() > 1e-6f) {
        tangent = tangent.normalized();
        float jt = -relVel.dot(tangent) / totalInvMass;
        const float frictionCoeff = 0.45f;
        Vec3 frictionImpulse = (std::fabs(jt) < j * frictionCoeff)
            ? (tangent * jt)
            : (tangent * (-j * frictionCoeff));

        if (!aStatic) a.velocity -= frictionImpulse * invMassA;
        if (!bStatic) b.velocity += frictionImpulse * invMassB;
    }

    if (m_Constrain2DPlane) {
        if (!aStatic) {
            a.velocity.z = 0.0f;
            Vec3 p = a.position();
            p.z = static_cast<float>(a.layerOrder()) * 0.05f;
            a.setPosition(p);
        }
        if (!bStatic) {
            b.velocity.z = 0.0f;
            Vec3 p = b.position();
            p.z = static_cast<float>(b.layerOrder()) * 0.05f;
            b.setPosition(p);
        }
    }
}

void PhysicsWorld::StepSimulation(const std::shared_ptr<DataModelRoot>& dataModel, float dt) {
    if (!dataModel || !dataModel->workspace()) return;

    std::vector<std::shared_ptr<PartInstance>> parts;
    bool hasBaseplate = false;
    for (const auto& child : dataModel->workspace()->children()) {
        if (auto p = std::dynamic_pointer_cast<PartInstance>(child)) {
            if (p->name() == "Baseplate") hasBaseplate = true;
            parts.push_back(p);
        }
    }

    constexpr int kSubSteps = 4;
    float clampedDt = std::clamp(dt, 0.0f, 1.0f / 30.0f) * m_TimeScale;
    float subDt = clampedDt / static_cast<float>(kSubSteps);
    if (subDt <= 0.0f) return;

    std::vector<std::pair<std::uint64_t, std::uint64_t>> collidedPairs;

    for (int step = 0; step < kSubSteps; ++step) {
        for (auto& part : parts) {
            if (part->anchored() || part->name() == "Baseplate") {
                part->velocity = {0.0f, 0.0f, 0.0f};
                part->accumulatedForce = {0.0f, 0.0f, 0.0f};
                continue;
            }

            const float mass = std::max(part->size().x * part->size().y * part->size().z, 0.1f);
            part->velocity += (m_Gravity + part->accumulatedForce * (1.0f / mass)) * subDt;
            if (m_Constrain2DPlane) {
                part->velocity.z = 0.0f;
            }
            Vec3 nextPos = part->position() + part->velocity * subDt;
            if (m_Constrain2DPlane) {
                nextPos.z = static_cast<float>(part->layerOrder()) * 0.05f;
            }
            part->setPosition(nextPos);

            if (hasBaseplate) {
                OBBAxes obb = BuildOBB(*part);
                float verticalProj = ProjectOBBOnAxis(obb, Vec3{0.0f, 1.0f, 0.0f});
                float lowestY = obb.center.y - verticalProj;

                if (lowestY < 0.0f) {
                    Vec3 pos = part->position();
                    pos.y += -lowestY;
                    part->setPosition(pos);

                    if (part->velocity.y < 0.0f) {
                        part->velocity.y = (std::fabs(part->velocity.y) > 1.2f) ? (-part->velocity.y * 0.25f) : 0.0f;
                        part->velocity.x *= 0.90f;
                        part->velocity.z *= 0.90f;
                    }
                }
            }
        }

        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (parts[i]->name() == "Baseplate") continue;
            for (std::size_t j = i + 1; j < parts.size(); ++j) {
                if (parts[j]->name() == "Baseplate") continue;
                if (parts[i]->anchored() && parts[j]->anchored()) continue;

                SATContactManifold manifold = TestSATBoxVsBox(*parts[i], *parts[j]);
                if (manifold.intersecting) {
                    ResolveImpulseAndFriction(*parts[i], *parts[j], manifold);
                    if (m_OnCollision) {
                        auto pairId = std::make_pair(parts[i]->uuid(), parts[j]->uuid());
                        if (std::find(collidedPairs.begin(), collidedPairs.end(), pairId) == collidedPairs.end()) {
                            collidedPairs.push_back(pairId);
                        }
                    }
                }
            }
        }
    }

    for (auto& part : parts) {
        part->accumulatedForce = {0.0f, 0.0f, 0.0f};
    }

    if (m_OnCollision) {
        for (const auto& pairId : collidedPairs) {
            m_OnCollision(pairId.first, pairId.second);
            m_OnCollision(pairId.second, pairId.first);
        }
    }
}

} // namespace SpaceEngine::Physics
