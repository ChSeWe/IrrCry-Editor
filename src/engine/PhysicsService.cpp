#include "engine/PhysicsService.h"
#include "core/CVarSystem.h"
#include "engine/TerrainService.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace irrcry::engine {

void PhysicsService::reset() {
    m_elapsedSec = 0.0f;
    m_activeTriggerOverlaps.clear();
}

bool PhysicsService::applyImpulse(
    core::EntityId entityId,
    const core::Vec3& impulse,
    core::ComponentRegistry& components
) {
    auto* rb = components.findComponent<core::RigidBodyComponent>(entityId);
    if (rb == nullptr || !rb->enabled || rb->isStatic) {
        return false;
    }
    const float invMass = (rb->mass > 0.01f) ? (1.0f / rb->mass) : 1.0f;
    rb->velocity = rb->velocity + (impulse * invMass);
    return true;
}

void PhysicsService::stepSimulation(
    float deltaSec,
    core::ISceneBridge& sceneBridge,
    core::ComponentRegistry& components,
    const TerrainService* terrain,
    const core::Vec3& windVector,
    bool stepLegacyRigidBodies
) {
    const float dt = std::clamp(deltaSec, 0.0f, 0.05f);
    if (dt <= 0.0f) return;
    m_elapsedSec += dt;

    const auto rbEntities = components.entitiesWithComponent(core::ComponentKind::RigidBody);
    if (stepLegacyRigidBodies) {
        const float gravity = core::CVarSystem::instance().getFloat("p_gravity", -9.81f);

        struct BodyProxy {
            core::EntityId id;
            core::RigidBodyComponent* rb{nullptr};
            core::Vec3 pos;
        };
        std::vector<BodyProxy> bodies;
        bodies.reserve(rbEntities.size());

        for (core::EntityId id : rbEntities) {
            auto* rb = components.findComponent<core::RigidBodyComponent>(id);
            const auto posOpt = sceneBridge.getEntityPosition(id);
            if (rb == nullptr || !posOpt) continue;
            bodies.push_back({id, rb, *posOpt});
        }

        for (auto& body : bodies) {
            if (!body.rb->enabled || body.rb->isStatic) continue;

            if (body.rb->useGravity) {
                body.rb->velocity.y += gravity * dt;
            }
            body.pos = body.pos + (body.rb->velocity * dt);

            // Ground / Terrain contact
            const float terrainY = (terrain != nullptr && terrain->isVisible())
                ? terrain->heightAt(body.pos.x, body.pos.z)
                : 0.0f;
            const float minY = terrainY + body.rb->halfExtents.y;
            if (body.pos.y < minY) {
                body.pos.y = minY;
                if (body.rb->velocity.y < 0.0f) {
                    body.rb->velocity.y = -body.rb->velocity.y * std::clamp(body.rb->restitution, 0.0f, 0.95f);
                    if (std::abs(body.rb->velocity.y) < 0.15f) {
                        body.rb->velocity.y = 0.0f;
                    }
                }
                // Light ground friction
                body.rb->velocity.x *= std::max(0.0f, 1.0f - 2.5f * dt);
                body.rb->velocity.z *= std::max(0.0f, 1.0f - 2.5f * dt);
            }
        }

        // Simple pairwise AABB resolution between RigidBodies
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            for (std::size_t j = i + 1; j < bodies.size(); ++j) {
                auto& a = bodies[i];
                auto& b = bodies[j];
                if (!a.rb->enabled || !b.rb->enabled) continue;
                if (a.rb->isStatic && b.rb->isStatic) continue;

                const float sumX = a.rb->halfExtents.x + b.rb->halfExtents.x;
                const float sumY = a.rb->halfExtents.y + b.rb->halfExtents.y;
                const float sumZ = a.rb->halfExtents.z + b.rb->halfExtents.z;

                const float dx = b.pos.x - a.pos.x;
                const float dy = b.pos.y - a.pos.y;
                const float dz = b.pos.z - a.pos.z;

                const float penX = sumX - std::abs(dx);
                const float penY = sumY - std::abs(dy);
                const float penZ = sumZ - std::abs(dz);

                if (penX > 0.0f && penY > 0.0f && penZ > 0.0f) {
                    if (penY <= penX && penY <= penZ) {
                        const float sign = (dy >= 0.0f) ? 1.0f : -1.0f;
                        if (!a.rb->isStatic && !b.rb->isStatic) {
                            a.pos.y -= sign * penY * 0.5f;
                            b.pos.y += sign * penY * 0.5f;
                        } else if (a.rb->isStatic) {
                            b.pos.y += sign * penY;
                        } else {
                            a.pos.y -= sign * penY;
                        }
                        if (a.rb->velocity.y * sign > 0.0f) a.rb->velocity.y = 0.0f;
                        if (b.rb->velocity.y * sign < 0.0f) b.rb->velocity.y = 0.0f;
                    } else if (penX <= penZ) {
                        const float sign = (dx >= 0.0f) ? 1.0f : -1.0f;
                        if (!a.rb->isStatic && !b.rb->isStatic) {
                            a.pos.x -= sign * penX * 0.5f;
                            b.pos.x += sign * penX * 0.5f;
                        } else if (a.rb->isStatic) {
                            b.pos.x += sign * penX;
                        } else {
                            a.pos.x -= sign * penX;
                        }
                    } else {
                        const float sign = (dz >= 0.0f) ? 1.0f : -1.0f;
                        if (!a.rb->isStatic && !b.rb->isStatic) {
                            a.pos.z -= sign * penZ * 0.5f;
                            b.pos.z += sign * penZ * 0.5f;
                        } else if (a.rb->isStatic) {
                            b.pos.z += sign * penZ;
                        } else {
                            a.pos.z -= sign * penZ;
                        }
                    }
                }
            }
        }

        for (const auto& body : bodies) {
            if (!body.rb->isStatic) {
                sceneBridge.setEntityPosition(body.id, body.pos);
            }
        }
    }

    // 2. Step vCloth Wind Oscillation Components
    const float windSpeed = std::sqrt(windVector.x * windVector.x + windVector.z * windVector.z);
    for (core::EntityId clothId : components.entitiesWithComponent(core::ComponentKind::ClothWind)) {
        auto* cloth = components.findComponent<core::ClothWindComponent>(clothId);
        if (cloth == nullptr || !cloth->enabled) continue;
        if (const auto rotOpt = sceneBridge.getEntityRotation(clothId)) {
            const float sway = std::sin(m_elapsedSec * (2.2f + windSpeed * 0.5f)) *
                               cloth->windSensitivity * std::max(0.5f, windSpeed) * (1.0f - std::clamp(cloth->damping, 0.0f, 0.9f));
            core::Vec3 newRot = *rotOpt;
            newRot.z = sway * 6.0f;
            sceneBridge.setEntityRotation(clothId, newRot);
        }
    }

    // 3. Step TriggerVolume Enter/Exit Events
    const auto triggerEntities = components.entitiesWithComponent(core::ComponentKind::TriggerVolume);
    std::vector<core::EntityId> movers = rbEntities;
    for (core::EntityId aiId : components.entitiesWithComponent(core::ComponentKind::AIBehavior)) {
        if (std::find(movers.begin(), movers.end(), aiId) == movers.end()) {
            movers.push_back(aiId);
        }
    }

    for (core::EntityId trigId : triggerEntities) {
        auto* trig = components.findComponent<core::TriggerVolumeComponent>(trigId);
        const auto trigPosOpt = sceneBridge.getEntityPosition(trigId);
        if (trig == nullptr || !trig->enabled || !trigPosOpt) continue;

        std::unordered_set<core::EntityId> currentInside;
        for (core::EntityId moverId : movers) {
            if (moverId == trigId) continue;
            const auto mPosOpt = sceneBridge.getEntityPosition(moverId);
            if (!mPosOpt) continue;

            const bool inside =
                std::abs(mPosOpt->x - trigPosOpt->x) <= trig->halfExtents.x &&
                std::abs(mPosOpt->y - trigPosOpt->y) <= trig->halfExtents.y &&
                std::abs(mPosOpt->z - trigPosOpt->z) <= trig->halfExtents.z;
            if (inside) {
                currentInside.insert(moverId);
            }
        }

        auto& prevInside = m_activeTriggerOverlaps[trigId];
        for (core::EntityId entering : currentInside) {
            if (!prevInside.contains(entering) && m_triggerCallback) {
                m_triggerCallback(trig->eventName, entering, "Enter");
            }
        }
        for (core::EntityId exiting : prevInside) {
            if (!currentInside.contains(exiting) && m_triggerCallback) {
                m_triggerCallback(trig->eventName, exiting, "Exit");
            }
        }
        prevInside = std::move(currentInside);
    }
}

} // namespace irrcry::engine
