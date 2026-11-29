#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace sakura {

struct NavObstacleCylinder {
    Vec3 center{};
    float radius{0.35f};
};

struct NavTriangle {
    Vec3 v0{}, v1{}, v2{};
    Vec3 center{};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    std::array<int, 3> neighbors{{-1, -1, -1}};
    std::array<Vec3, 3> portalLeft{};
    std::array<Vec3, 3> portalRight{};
};

class NavMesh {
public:
    void buildFromMesh(const MeshData& terrainOrStageMesh,
                       const std::vector<NavObstacleCylinder>& carvedObstacles = {},
                       float maxSlopeDegrees = 42.0f);

    int findNearestPoly(Vec3 worldPos) const noexcept;
    std::vector<Vec3> findSmoothPath(Vec3 startWorld, Vec3 goalWorld) const;

    const std::vector<NavTriangle>& polygons() const noexcept { return polys_; }
    std::size_t polygonCount() const noexcept { return polys_.size(); }
    bool empty() const noexcept { return polys_.empty(); }

private:
    std::vector<NavTriangle> polys_;
};

enum class AIAgentBehavior : std::uint8_t {
    PatrolShrine = 0,
    ChaseTarget = 1,
    OrbitCombat = 2
};

struct AICrowdAgent {
    std::uint32_t id{0};
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    float radius{0.28f};
    float maxSpeed{2.65f};
    AIAgentBehavior behavior{AIAgentBehavior::PatrolShrine};
    std::vector<Vec3> activePath;
    std::size_t pathCursor{0};
    float repathTimer{0.0f};
    Vec3 patrolGoal{1.5f, 0.0f, -1.5f};
};

class AICrowdSystem {
public:
    std::uint32_t addAgent(Vec3 startPos, Vec3 initialGoal, float maxSpeed = 2.65f,
                           AIAgentBehavior behavior = AIAgentBehavior::PatrolShrine);

    void updateAgents(float dtSeconds, const NavMesh& navMesh, Vec3 heroineWorldPos);

    const std::vector<AICrowdAgent>& agents() const noexcept { return agents_; }
    std::vector<AICrowdAgent>& agents() noexcept { return agents_; }

private:
    std::vector<AICrowdAgent> agents_;
};

} // namespace sakura
