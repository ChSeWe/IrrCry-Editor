#include "engine/AIService.h"
#include "core/CVarSystem.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace irrcry::engine {

AIService::AIService() {
    m_walkable.assign(static_cast<std::size_t>(kGridDim * kGridDim), true);
}

void AIService::reset() {
    m_agents.clear();
    m_authoredTrees.clear();
    m_authoredBlackboards.clear();
}

bool AIService::setBehaviorTree(core::EntityId entityId, authoring::behavior::Tree tree,
                                authoring::behavior::Blackboard blackboard) {
    if (!entityId.isValid() || !tree.validate().empty()) return false;
    m_authoredTrees.insert_or_assign(entityId, std::move(tree));
    m_authoredBlackboards.insert_or_assign(entityId, std::move(blackboard));
    return true;
}

void AIService::clearBehaviorTree(core::EntityId entityId) {
    m_authoredTrees.erase(entityId);
    m_authoredBlackboards.erase(entityId);
}

std::pair<int, int> AIService::worldToGrid(const core::Vec3& p) const {
    const int gx = std::clamp(static_cast<int>(std::floor((p.x - kOriginXZ) / kCellSize)), 0, kGridDim - 1);
    const int gz = std::clamp(static_cast<int>(std::floor((p.z - kOriginXZ) / kCellSize)), 0, kGridDim - 1);
    return {gx, gz};
}

core::Vec3 AIService::gridToWorld(int gx, int gz, float y) const {
    return {
        kOriginXZ + (static_cast<float>(gx) + 0.5f) * kCellSize,
        y,
        kOriginXZ + (static_cast<float>(gz) + 0.5f) * kCellSize
    };
}

bool AIService::isCellWalkable(int gx, int gz) const {
    if (gx < 0 || gz < 0 || gx >= kGridDim || gz >= kGridDim) return false;
    return m_walkable[static_cast<std::size_t>(gz * kGridDim + gx)];
}

void AIService::rebuildNavMesh(const std::vector<AABB2D>& staticObstacles) {
    m_walkable.assign(static_cast<std::size_t>(kGridDim * kGridDim), true);

    for (int gz = 0; gz < kGridDim; ++gz) {
        for (int gx = 0; gx < kGridDim; ++gx) {
            const core::Vec3 center = gridToWorld(gx, gz);
            const float half = kCellSize * 0.4f;
            for (const auto& box : staticObstacles) {
                const bool overlaps =
                    (center.x + half >= box.minX && center.x - half <= box.maxX) &&
                    (center.z + half >= box.minZ && center.z - half <= box.maxZ);
                if (overlaps) {
                    m_walkable[static_cast<std::size_t>(gz * kGridDim + gx)] = false;
                    break;
                }
            }
        }
    }
}

std::vector<core::Vec3> AIService::findPath(const core::Vec3& start, const core::Vec3& goal) const {
    const auto [sx, sz] = worldToGrid(start);
    const auto [gx, gz] = worldToGrid(goal);
    const int total = kGridDim * kGridDim;
    const int startIdx = sz * kGridDim + sx;
    const int goalIdx = gz * kGridDim + gx;

    if (startIdx == goalIdx) {
        return {goal};
    }

    auto heuristic = [&](int x, int z) -> float {
        const float dx = static_cast<float>(gx - x);
        const float dz = static_cast<float>(gz - z);
        return std::sqrt(dx * dx + dz * dz);
    };

    std::vector<float> gScore(static_cast<std::size_t>(total), std::numeric_limits<float>::infinity());
    std::vector<int> cameFrom(static_cast<std::size_t>(total), -1);
    std::vector<bool> closed(static_cast<std::size_t>(total), false);

    struct QueueEntry {
        float f;
        int idx;
        bool operator>(const QueueEntry& rhs) const { return f > rhs.f; }
    };
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> open;

    gScore[startIdx] = 0.0f;
    open.push({heuristic(sx, sz), startIdx});

    static constexpr int kDx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static constexpr int kDz[8] = {0, 0, 1, -1, 1, -1, 1, -1};

    int reachedIdx = -1;
    while (!open.empty()) {
        const int cur = open.top().idx;
        open.pop();
        if (closed[cur]) continue;
        closed[cur] = true;

        if (cur == goalIdx) {
            reachedIdx = cur;
            break;
        }

        const int cx = cur % kGridDim;
        const int cz = cur / kGridDim;
        for (int dir = 0; dir < 8; ++dir) {
            const int nx = cx + kDx[dir];
            const int nz = cz + kDz[dir];
            if (nx < 0 || nz < 0 || nx >= kGridDim || nz >= kGridDim) continue;
            const int nIdx = nz * kGridDim + nx;
            if (closed[nIdx]) continue;
            if (!m_walkable[nIdx] && nIdx != goalIdx) continue;

            const float stepCost = (dir < 4) ? 1.0f : 1.4142f;
            const float tentativeG = gScore[cur] + stepCost;
            if (tentativeG < gScore[nIdx]) {
                cameFrom[nIdx] = cur;
                gScore[nIdx] = tentativeG;
                open.push({tentativeG + heuristic(nx, nz), nIdx});
            }
        }
    }

    if (reachedIdx == -1) {
        return {goal}; // Fallback direct steer
    }

    std::vector<core::Vec3> path;
    int cur = reachedIdx;
    while (cur != -1 && cur != startIdx) {
        const int px = cur % kGridDim;
        const int pz = cur / kGridDim;
        path.push_back(gridToWorld(px, pz, goal.y));
        cur = cameFrom[cur];
    }
    std::reverse(path.begin(), path.end());
    if (!path.empty()) {
        path.back() = goal;
    } else {
        path.push_back(goal);
    }
    return path;
}

bool AIService::setTarget(
    core::EntityId entityId,
    const core::Vec3& target,
    core::ComponentRegistry& components
) {
    auto* ai = components.findComponent<core::AIBehaviorComponent>(entityId);
    if (ai == nullptr) {
        return false;
    }
    ai->patrolTarget = target;
    m_agents[entityId].waypoints.clear();
    m_agents[entityId].returningHome = false;
    return true;
}

void AIService::stepAI(
    float deltaSec,
    core::ISceneBridge& sceneBridge,
    core::ComponentRegistry& components
) {
    if (!core::CVarSystem::instance().getBool("ai_enabled", true)) {
        return;
    }
    const float dt = std::clamp(deltaSec, 0.0f, 0.05f);
    if (dt <= 0.0f) return;

    const auto aiEntities = components.entitiesWithComponent(core::ComponentKind::AIBehavior);
    for (core::EntityId id : aiEntities) {
        auto* ai = components.findComponent<core::AIBehaviorComponent>(id);
        const auto posOpt = sceneBridge.getEntityPosition(id);
        if (ai == nullptr || !ai->enabled || !posOpt) continue;

        auto& runtime = m_agents[id];
        if (!runtime.hasHome) {
            runtime.homePosition = *posOpt;
            runtime.hasHome = true;
        }

        if (auto authored = m_authoredTrees.find(id); authored != m_authoredTrees.end()) {
            auto blackboardIt = m_authoredBlackboards.find(id);
            auto& blackboard = blackboardIt == m_authoredBlackboards.end()
                ? m_authoredBlackboards[id] : blackboardIt->second;
            const auto status = authored->second.tick(blackboard, dt,
                [this, id, ai, pos = *posOpt, &sceneBridge](std::string_view action, auto& board, double step) -> authoring::behavior::Status {
                    if (action == "stop") return authoring::behavior::Status::Success;
                    if (action == "set_target") {
                        const auto target = board.find("target");
                        if (target == board.end() || !std::holds_alternative<core::Vec3>(target->second)) return authoring::behavior::Status::Failure;
                        ai->patrolTarget = std::get<core::Vec3>(target->second);
                        auto& agent = m_agents[id]; agent.waypoints.clear();
                        return authoring::behavior::Status::Success;
                    }
                    if (action == "play_trigger") {
                        const auto trigger = board.find("audio.trigger");
                        if (trigger == board.end() || !std::holds_alternative<std::string>(trigger->second)) return authoring::behavior::Status::Failure;
                        return sceneBridge.playAudioTrigger(std::get<std::string>(trigger->second), id)
                            ? authoring::behavior::Status::Success : authoring::behavior::Status::Failure;
                    }
                    if (action == "patrol" || action == "move_to_target" || action == "navigate_to_target") {
                        core::Vec3 goal = ai->patrolTarget;
                        if (const auto target = board.find("target"); target != board.end() && std::holds_alternative<core::Vec3>(target->second))
                            goal = std::get<core::Vec3>(target->second);
                        auto& agent = m_agents[id];
                        const float goalDelta = std::abs(goal.x-agent.cachedGoal.x)+std::abs(goal.z-agent.cachedGoal.z);
                        if (agent.waypoints.empty() || goalDelta > 0.25f) {
                            agent.waypoints = findPath(pos, goal); agent.waypointIdx = 0; agent.cachedGoal = goal;
                        }
                        if (agent.waypointIdx >= agent.waypoints.size()) return authoring::behavior::Status::Success;
                        const auto wp = agent.waypoints[agent.waypointIdx];
                        const float dx=wp.x-pos.x, dz=wp.z-pos.z, distance=std::sqrt(dx*dx+dz*dz);
                        if (distance < 0.35f) {
                            ++agent.waypointIdx;
                            return agent.waypointIdx >= agent.waypoints.size() ? authoring::behavior::Status::Success : authoring::behavior::Status::Running;
                        }
                        const float move=std::min(distance,ai->moveSpeed*static_cast<float>(step));
                        core::Vec3 next=pos;next.x+=(dx/distance)*move;next.z+=(dz/distance)*move;
                        sceneBridge.setEntityPosition(id,next);
                        if (auto rotation=sceneBridge.getEntityRotation(id)) { rotation->y=std::atan2(dx/distance,dz/distance)*(180.0f/3.14159265f);sceneBridge.setEntityRotation(id,*rotation); }
                        return authoring::behavior::Status::Running;
                    }
                    return authoring::behavior::Status::Failure;
                });
            // An authored tree fully owns this entity's AI tick. Do not also run the
            // legacy PatrolAndSeek controller on the same frame.
            (void)status;
            continue;
        }

        const core::Vec3 activeGoal = runtime.returningHome ? runtime.homePosition : ai->patrolTarget;
        const float goalDelta = std::abs(activeGoal.x - runtime.cachedGoal.x) +
                                std::abs(activeGoal.z - runtime.cachedGoal.z);
        if (runtime.waypoints.empty() || goalDelta > 0.25f) {
            runtime.waypoints = findPath(*posOpt, activeGoal);
            runtime.waypointIdx = 0;
            runtime.cachedGoal = activeGoal;
        }

        if (runtime.waypointIdx < runtime.waypoints.size()) {
            const core::Vec3 wp = runtime.waypoints[runtime.waypointIdx];
            const float dx = wp.x - posOpt->x;
            const float dz = wp.z - posOpt->z;
            const float dist = std::sqrt(dx * dx + dz * dz);

            if (dist < 0.35f) {
                ++runtime.waypointIdx;
                if (runtime.waypointIdx >= runtime.waypoints.size()) {
                    // Patrol loop toggles between home and patrolTarget
                    if (ai->behaviorTreeName == "PatrolAndSeek") {
                        runtime.returningHome = !runtime.returningHome;
                        runtime.waypoints.clear();
                    }
                }
            } else {
                const float moveStep = std::min(dist, ai->moveSpeed * dt);
                const float nx = dx / dist;
                const float nz = dz / dist;
                core::Vec3 newPos = *posOpt;
                newPos.x += nx * moveStep;
                newPos.z += nz * moveStep;
                sceneBridge.setEntityPosition(id, newPos);

                if (auto rotOpt = sceneBridge.getEntityRotation(id)) {
                    rotOpt->y = std::atan2(nx, nz) * (180.0f / 3.14159265f);
                    sceneBridge.setEntityRotation(id, *rotOpt);
                }
            }
        }
    }
}

} // namespace irrcry::engine
