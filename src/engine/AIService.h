#pragma once

#include "core/ComponentSystem.h"
#include "core/SceneBridge.h"
#include "core/Types.h"
#include "authoring/AIWorkflows.h"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace irrcry::engine {

struct AABB2D {
    float minX{0.0f};
    float minZ{0.0f};
    float maxX{0.0f};
    float maxZ{0.0f};
};

/**
 * @brief Modular Navigation Mesh (MNM) 2D A* Pathfinder & AI Behavior Tree runner
 *        with per-entity Blackboard state.
 */
class AIService final {
public:
    static constexpr int   kGridDim  = 25;
    static constexpr float kCellSize = 4.0f;
    static constexpr float kOriginXZ = -50.0f;

    AIService();

    void reset();
    /** Installs an authored behavior tree and initial typed blackboard for an entity. */
    bool setBehaviorTree(core::EntityId entityId, authoring::behavior::Tree tree, authoring::behavior::Blackboard blackboard = {});
    void clearBehaviorTree(core::EntityId entityId);
    void rebuildNavMesh(const std::vector<AABB2D>& staticObstacles);

    [[nodiscard]] std::vector<core::Vec3> findPath(const core::Vec3& start, const core::Vec3& goal) const;
    [[nodiscard]] bool isCellWalkable(int gx, int gz) const;

    bool setTarget(core::EntityId entityId, const core::Vec3& target, core::ComponentRegistry& components);
    void stepAI(
        float deltaSec,
        core::ISceneBridge& sceneBridge,
        core::ComponentRegistry& components
    );

    [[nodiscard]] const std::vector<bool>& walkableGrid() const noexcept { return m_walkable; }

private:
    struct AgentRuntime {
        core::Vec3 homePosition;
        bool hasHome{false};
        bool returningHome{false};
        std::vector<core::Vec3> waypoints;
        std::size_t waypointIdx{0};
        core::Vec3 cachedGoal;
    };

    [[nodiscard]] std::pair<int, int> worldToGrid(const core::Vec3& p) const;
    [[nodiscard]] core::Vec3 gridToWorld(int gx, int gz, float y = 1.0f) const;

    std::vector<bool> m_walkable;
    std::unordered_map<core::EntityId, AgentRuntime> m_agents;
    std::unordered_map<core::EntityId, authoring::behavior::Tree> m_authoredTrees;
    std::unordered_map<core::EntityId, authoring::behavior::Blackboard> m_authoredBlackboards;
};

} // namespace irrcry::engine
