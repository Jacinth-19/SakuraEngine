#include "sakura/engine/NavMeshAI.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>

namespace sakura {

namespace {

struct QuantVertKey {
    std::int32_t x{0}, y{0}, z{0};
    bool operator==(const QuantVertKey& o) const noexcept { return x == o.x && y == o.y && z == o.z; }
};

struct EdgeKey {
    QuantVertKey a{}, b{};
    bool operator==(const EdgeKey& o) const noexcept { return a == o.a && b == o.b; }
};

struct EdgeKeyHash {
    std::size_t operator()(const EdgeKey& k) const noexcept {
        auto hv = [](const QuantVertKey& v) noexcept -> std::size_t {
            return static_cast<std::size_t>(v.x * 73856093) ^
                   static_cast<std::size_t>(v.y * 19349663) ^
                   static_cast<std::size_t>(v.z * 83492791);
        };
        return hv(k.a) ^ (hv(k.b) << 1u);
    }
};

QuantVertKey quantizePos(Vec3 p) noexcept {
    return {static_cast<std::int32_t>(std::llround(p.x * 500.0f)),
            static_cast<std::int32_t>(std::llround(p.y * 500.0f)),
            static_cast<std::int32_t>(std::llround(p.z * 500.0f))};
}

EdgeKey canonicalEdge(QuantVertKey u, QuantVertKey v) noexcept {
    const bool less = (u.x != v.x) ? (u.x < v.x) : ((u.y != v.y) ? (u.y < v.y) : (u.z < v.z));
    return less ? EdgeKey{u, v} : EdgeKey{v, u};
}

float triArea2D(Vec3 a, Vec3 b, Vec3 c) noexcept {
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}

} // namespace

void NavMesh::buildFromMesh(const MeshData& mesh,
                            const std::vector<NavObstacleCylinder>& carvedObstacles,
                            float maxSlopeDegrees) {
    polys_.clear();
    if (mesh.indices.size() < 3u || mesh.vertices.empty()) return;

    const float minNormalY = std::cos(radians(clamp(maxSlopeDegrees, 5.0f, 85.0f)));

    struct HalfEdgeRef { int polyIdx; int edgeSlot; };
    std::unordered_map<EdgeKey, HalfEdgeRef, EdgeKeyHash> edgeMap;
    edgeMap.reserve(mesh.indices.size());

    for (std::size_t i = 0u; i + 2u < mesh.indices.size(); i += 3u) {
        const Vertex& va = mesh.vertices[mesh.indices[i + 0u]];
        const Vertex& vb = mesh.vertices[mesh.indices[i + 1u]];
        const Vertex& vc = mesh.vertices[mesh.indices[i + 2u]];
        const Vec3 p0{va.position[0], va.position[1], va.position[2]};
        const Vec3 p1{vb.position[0], vb.position[1], vb.position[2]};
        const Vec3 p2{vc.position[0], vc.position[1], vc.position[2]};

        const Vec3 fn = cross(p1 - p0, p2 - p0);
        const float len = length(fn);
        if (len < 1.0e-5f) continue;
        const Vec3 nrm = fn * (1.0f / len);
        if (nrm.y < minNormalY) continue;

        const Vec3 centroid = (p0 + p1 + p2) * (1.0f / 3.0f);
        bool blocked = false;
        for (const NavObstacleCylinder& obs : carvedObstacles) {
            const float dx = centroid.x - obs.center.x;
            const float dz = centroid.z - obs.center.z;
            if (dx * dx + dz * dz < obs.radius * obs.radius) {
                blocked = true;
                break;
            }
        }
        if (blocked) continue;

        const int pIdx = static_cast<int>(polys_.size());
        NavTriangle nt{};
        nt.v0 = p0; nt.v1 = p1; nt.v2 = p2;
        nt.center = centroid;
        nt.normal = nrm;
        nt.portalLeft  = {p0, p1, p2};
        nt.portalRight = {p1, p2, p0};
        polys_.push_back(nt);

        const std::array<Vec3, 3> verts{p0, p1, p2};
        for (int e = 0; e < 3; ++e) {
            const EdgeKey ek = canonicalEdge(quantizePos(verts[static_cast<std::size_t>(e)]),
                                             quantizePos(verts[static_cast<std::size_t>((e + 1) % 3)]));
            auto it = edgeMap.find(ek);
            if (it == edgeMap.end()) {
                edgeMap.emplace(ek, HalfEdgeRef{pIdx, e});
            } else {
                const int otherPoly = it->second.polyIdx;
                const int otherSlot = it->second.edgeSlot;
                polys_[static_cast<std::size_t>(pIdx)].neighbors[static_cast<std::size_t>(e)] = otherPoly;
                polys_[static_cast<std::size_t>(otherPoly)].neighbors[static_cast<std::size_t>(otherSlot)] = pIdx;
            }
        }
    }
}

int NavMesh::findNearestPoly(Vec3 worldPos) const noexcept {
    int best = -1;
    float bestDist2 = 1.0e30f;
    for (std::size_t i = 0u; i < polys_.size(); ++i) {
        const Vec3 d = polys_[i].center - worldPos;
        const float d2 = d.x * d.x + d.z * d.z + d.y * d.y * 0.25f;
        if (d2 < bestDist2) {
            bestDist2 = d2;
            best = static_cast<int>(i);
        }
    }
    return best;
}

std::vector<Vec3> NavMesh::findSmoothPath(Vec3 startWorld, Vec3 goalWorld) const {
    if (polys_.empty()) return {};
    const int startIdx = findNearestPoly(startWorld);
    const int goalIdx  = findNearestPoly(goalWorld);
    if (startIdx < 0 || goalIdx < 0) return {};
    if (startIdx == goalIdx) return {startWorld, goalWorld};

    const std::size_t N = polys_.size();
    std::vector<float> gScore(N, 1.0e30f);
    std::vector<int> cameFrom(N, -1);
    std::vector<int> cameEdge(N, -1);
    std::vector<std::uint8_t> closed(N, 0u);

    struct OpenNode {
        float f;
        int poly;
        bool operator>(const OpenNode& o) const noexcept { return f > o.f; }
    };
    std::priority_queue<OpenNode, std::vector<OpenNode>, std::greater<OpenNode>> open;

    gScore[static_cast<std::size_t>(startIdx)] = 0.0f;
    open.push({length(polys_[static_cast<std::size_t>(startIdx)].center - polys_[static_cast<std::size_t>(goalIdx)].center), startIdx});

    bool found = false;
    while (!open.empty()) {
        const OpenNode cur = open.top();
        open.pop();
        if (closed[static_cast<std::size_t>(cur.poly)] != 0u) continue;
        closed[static_cast<std::size_t>(cur.poly)] = 1u;
        if (cur.poly == goalIdx) {
            found = true;
            break;
        }
        const NavTriangle& tri = polys_[static_cast<std::size_t>(cur.poly)];
        for (int e = 0; e < 3; ++e) {
            const int nb = tri.neighbors[static_cast<std::size_t>(e)];
            if (nb < 0 || closed[static_cast<std::size_t>(nb)] != 0u) continue;
            const float tentativeG = gScore[static_cast<std::size_t>(cur.poly)] +
                                     length(polys_[static_cast<std::size_t>(nb)].center - tri.center);
            if (tentativeG < gScore[static_cast<std::size_t>(nb)]) {
                gScore[static_cast<std::size_t>(nb)] = tentativeG;
                cameFrom[static_cast<std::size_t>(nb)] = cur.poly;
                cameEdge[static_cast<std::size_t>(nb)] = e;
                const float h = length(polys_[static_cast<std::size_t>(nb)].center - polys_[static_cast<std::size_t>(goalIdx)].center);
                open.push({tentativeG + h, nb});
            }
        }
    }

    if (!found) return {};

    // Reconstruct corridor & collect portals for Simple Stupid Funnel Algorithm (SSFA) string-pulling!
    std::vector<int> corridor;
    std::vector<int> edges;
    for (int p = goalIdx; p != -1; p = cameFrom[static_cast<std::size_t>(p)]) {
        corridor.push_back(p);
        edges.push_back(cameEdge[static_cast<std::size_t>(p)]);
    }
    std::reverse(corridor.begin(), corridor.end());
    std::reverse(edges.begin(), edges.end());

    std::vector<Vec3> pLeft{startWorld};
    std::vector<Vec3> pRight{startWorld};
    for (std::size_t i = 0u; i + 1u < corridor.size(); ++i) {
        const NavTriangle& t = polys_[static_cast<std::size_t>(corridor[i])];
        const int slot = edges[i + 1u];
        pLeft.push_back(t.portalLeft[static_cast<std::size_t>(slot)]);
        pRight.push_back(t.portalRight[static_cast<std::size_t>(slot)]);
    }
    pLeft.push_back(goalWorld);
    pRight.push_back(goalWorld);

    // SSFA Funnel String-Pulling in XZ plane
    std::vector<Vec3> smoothPath;
    smoothPath.push_back(startWorld);

    Vec3 portalApex = startWorld;
    Vec3 portalLeft = startWorld;
    Vec3 portalRight = startWorld;
    std::size_t apexIndex = 0u, leftIndex = 0u, rightIndex = 0u;

    for (std::size_t i = 1u; i < pLeft.size(); ++i) {
        const Vec3 left = pLeft[i];
        const Vec3 right = pRight[i];

        if (triArea2D(portalApex, portalRight, right) <= 0.0f) {
            if (length(portalApex - portalRight) < 1.0e-4f || triArea2D(portalApex, portalLeft, right) > 0.0f) {
                portalRight = right;
                rightIndex = i;
            } else {
                smoothPath.push_back(portalLeft);
                portalApex = portalLeft;
                apexIndex = leftIndex;
                portalLeft = portalApex;
                portalRight = portalApex;
                leftIndex = apexIndex;
                rightIndex = apexIndex;
                i = apexIndex;
                continue;
            }
        }
        if (triArea2D(portalApex, portalLeft, left) >= 0.0f) {
            if (length(portalApex - portalLeft) < 1.0e-4f || triArea2D(portalApex, portalRight, left) < 0.0f) {
                portalLeft = left;
                leftIndex = i;
            } else {
                smoothPath.push_back(portalRight);
                portalApex = portalRight;
                apexIndex = rightIndex;
                portalLeft = portalApex;
                portalRight = portalApex;
                leftIndex = apexIndex;
                rightIndex = apexIndex;
                i = apexIndex;
                continue;
            }
        }
    }
    if (length(smoothPath.back() - goalWorld) > 1.0e-3f) {
        smoothPath.push_back(goalWorld);
    }

    // Laplacian interior waypoint smoothing (eliminates grid-diagonal sawtooth while preserving start & goal!)
    if (smoothPath.size() >= 4u) {
        for (int pass = 0; pass < 4; ++pass) {
            std::vector<Vec3> next = smoothPath;
            for (std::size_t k = 1u; k + 1u < smoothPath.size(); ++k) {
                next[k] = smoothPath[k] * 0.40f + (smoothPath[k - 1u] + smoothPath[k + 1u]) * 0.30f;
            }
            smoothPath = std::move(next);
        }
    }
    return smoothPath;
}

std::uint32_t AICrowdSystem::addAgent(Vec3 startPos, Vec3 initialGoal, float maxSpeed, AIAgentBehavior behavior) {
    const std::uint32_t id = static_cast<std::uint32_t>(agents_.size());
    AICrowdAgent a{};
    a.id = id;
    a.position = startPos;
    a.patrolGoal = initialGoal;
    a.maxSpeed = maxSpeed;
    a.behavior = behavior;
    agents_.push_back(a);
    return id;
}

void AICrowdSystem::updateAgents(float dtSeconds, const NavMesh& navMesh, Vec3 heroineWorldPos) {
    if (dtSeconds <= 0.0f || navMesh.empty()) return;

    for (std::size_t i = 0u; i < agents_.size(); ++i) {
        AICrowdAgent& ag = agents_[i];
        ag.repathTimer -= dtSeconds;

        Vec3 desiredGoal = ag.patrolGoal;
        if (ag.behavior == AIAgentBehavior::ChaseTarget) {
            desiredGoal = heroineWorldPos;
        } else if (ag.behavior == AIAgentBehavior::OrbitCombat) {
            const float angle = static_cast<float>(ag.id) * 2.1f + ag.repathTimer * 0.4f;
            desiredGoal = heroineWorldPos + Vec3{std::cos(angle) * 1.85f, 0.0f, std::sin(angle) * 1.85f};
        }

        if (ag.activePath.empty() || ag.repathTimer <= 0.0f) {
            ag.activePath = navMesh.findSmoothPath(ag.position, desiredGoal);
            ag.pathCursor = (ag.activePath.size() > 1u) ? 1u : 0u;
            ag.repathTimer = 0.45f;
        }

        Vec3 steerDir{0.0f, 0.0f, 0.0f};
        while (ag.pathCursor < ag.activePath.size()) {
            const Vec3 wp = ag.activePath[ag.pathCursor];
            const Vec3 toWp{wp.x - ag.position.x, 0.0f, wp.z - ag.position.z};
            const float dist = length(toWp);
            if (dist < 0.28f) {
                ++ag.pathCursor;
                if (ag.pathCursor >= ag.activePath.size() && ag.behavior == AIAgentBehavior::PatrolShrine) {
                    ag.patrolGoal = {-ag.patrolGoal.x, ag.patrolGoal.y, -ag.patrolGoal.z};
                    ag.repathTimer = 0.0f;
                }
            } else {
                steerDir = toWp * (1.0f / dist);
                break;
            }
        }

        // Crowd neighbor separation force
        Vec3 sep{0.0f, 0.0f, 0.0f};
        for (std::size_t j = 0u; j < agents_.size(); ++j) {
            if (i == j) continue;
            const Vec3 diff{ag.position.x - agents_[j].position.x, 0.0f, ag.position.z - agents_[j].position.z};
            const float d = length(diff);
            const float minDist = (ag.radius + agents_[j].radius) * 1.8f;
            if (d > 1.0e-4f && d < minDist) {
                sep += diff * ((minDist - d) / (d * minDist));
            }
        }

        const Vec3 targetVel = (length(steerDir + sep * 1.4f) > 1.0e-4f)
            ? normalize(steerDir + sep * 1.4f) * ag.maxSpeed
            : Vec3{0.0f, 0.0f, 0.0f};
        ag.velocity = mix(ag.velocity, targetVel, saturate(dtSeconds * 8.0f));
        ag.position += ag.velocity * dtSeconds;
        ag.position.y = TerrainWorld::sampleHeight(ag.position.x, ag.position.z);
    }
}

} // namespace sakura
