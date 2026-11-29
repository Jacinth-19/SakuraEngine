#include "sakura/engine/GpuModernRendering.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sakura {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

std::uint32_t pcgHash32(std::uint32_t input) noexcept {
    const std::uint32_t state = input * 747796405u + 2891336453u;
    const std::uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float rand01(std::uint32_t& rng) noexcept {
    rng = pcgHash32(rng);
    return static_cast<float>(rng & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

void orthonormalBasis(Vec3 n, Vec3& t, Vec3& b) noexcept {
    if (std::abs(n.y) < 0.92f) {
        t = normalize(cross(n, Vec3{0.0f, 1.0f, 0.0f}));
    } else {
        t = normalize(cross(n, Vec3{1.0f, 0.0f, 0.0f}));
    }
    b = cross(n, t);
}

Vec3 hsvToRgb(float h01, float s, float v) noexcept {
    const float h = (h01 - std::floor(h01)) * 6.0f;
    const int i = static_cast<int>(std::floor(h));
    const float f = h - static_cast<float>(i);
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    switch (i % 6) {
        case 0: return {v, t, p};
        case 1: return {q, v, p};
        case 2: return {p, v, t};
        case 3: return {p, q, v};
        case 4: return {t, p, v};
        default: return {v, p, q};
    }
}

Vec3 agxDefaultContrast(Vec3 x) noexcept {
    const Vec3 x2 = x * x;
    const Vec3 x4 = x2 * x2;
    return Vec3{15.5f, 15.5f, 15.5f} * x4 * x2 -
           Vec3{40.14f, 40.14f, 40.14f} * x4 * x +
           Vec3{31.96f, 31.96f, 31.96f} * x4 -
           Vec3{6.868f, 6.868f, 6.868f} * x2 * x +
           Vec3{0.4298f, 0.4298f, 0.4298f} * x2 +
           Vec3{0.1191f, 0.1191f, 0.1191f} * x -
           Vec3{0.00232f, 0.00232f, 0.00232f};
}

Vec3 agxToneMap(Vec3 val) noexcept {
    // True AgX Inset + 6th-order Log2 LUT + Gamma 2.2 Linearization + Outset + Punchy Chroma
    val = {std::max(val.x, 1.0e-6f), std::max(val.y, 1.0e-6f), std::max(val.z, 1.0e-6f)};
    Vec3 inset{
        0.842479062253094f * val.x + 0.0784335999999992f * val.y + 0.0792237451477643f * val.z,
        0.0423282422610123f * val.x + 0.878468636469772f * val.y + 0.0791661274605434f * val.z,
        0.0423756549057051f * val.x + 0.0784336f * val.y + 0.879142973793104f * val.z};
    inset = {
        std::clamp(std::log2(std::max(inset.x, 1.0e-6f)), -12.47393f, 4.026069f),
        std::clamp(std::log2(std::max(inset.y, 1.0e-6f)), -12.47393f, 4.026069f),
        std::clamp(std::log2(std::max(inset.z, 1.0e-6f)), -12.47393f, 4.026069f)};
    inset = (inset - Vec3{-12.47393f, -12.47393f, -12.47393f}) * (1.0f / (4.026069f + 12.47393f));
    Vec3 c = agxDefaultContrast(inset);
    c = {
        std::pow(std::clamp(c.x, 0.0f, 1.0f), 2.2f),
        std::pow(std::clamp(c.y, 0.0f, 1.0f), 2.2f),
        std::pow(std::clamp(c.z, 0.0f, 1.0f), 2.2f)};
    Vec3 outset{
        1.19687900512017f * c.x - 0.0980208811401368f * c.y - 0.0990297440797205f * c.z,
        -0.0528968517574562f * c.x + 1.15190312990417f * c.y - 0.0989611768448433f * c.z,
        -0.0529716355144438f * c.x - 0.0980434501171241f * c.y + 1.15107367264116f * c.z};
    outset = {
        std::pow(std::clamp(outset.x, 0.0f, 1.0f), 1.24f),
        std::pow(std::clamp(outset.y, 0.0f, 1.0f), 1.24f),
        std::pow(std::clamp(outset.z, 0.0f, 1.0f), 1.24f)};
    const float lum = 0.2126f * outset.x + 0.7152f * outset.y + 0.0722f * outset.z;
    outset = lerp(Vec3{lum, lum, lum}, outset, 1.30f);
    return {
        std::clamp(outset.x, 0.0f, 1.0f),
        std::clamp(outset.y, 0.0f, 1.0f),
        std::clamp(outset.z, 0.0f, 1.0f)};
}

std::uint8_t linearToSrgbByte(float lin) noexcept {
    const float c = std::clamp(lin, 0.0f, 1.0f);
    const float s = (c <= 0.0031308f) ? (12.92f * c) : (1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f);
    return static_cast<std::uint8_t>(std::clamp(std::lround(s * 255.0f), 0L, 255L));
}

Mat4 makeOrthoZeroToOne(float left, float right, float bottom, float top, float zNear, float zFar) noexcept {
    Mat4 m{};
    const float rl = std::max(1.0e-5f, right - left);
    const float tb = std::max(1.0e-5f, top - bottom);
    const float fn = std::max(1.0e-5f, zFar - zNear);
    m(0, 0) = 2.0f / rl;
    m(1, 1) = -2.0f / tb; // Vulkan clip-space Y flip
    m(2, 2) = -1.0f / fn; // Right-handed view space [-zNear..-zFar] -> [0..1]
    m(0, 3) = -(right + left) / rl;
    m(1, 3) = (top + bottom) / tb;
    m(2, 3) = -zNear / fn;
    m(3, 3) = 1.0f;
    return m;
}

} // namespace

// ============================================================================
// 1. MeshletClusterizer (VK_EXT_mesh_shader 64v / 124t + Normal Cone Culling)
// ============================================================================
MeshletGeometry MeshletClusterizer::buildMeshlets(const MeshData& mesh) {
    MeshletGeometry out{};
    if (mesh.vertices.empty() || mesh.indices.size() < 3u) return out;

    const std::size_t triTotal = mesh.indices.size() / 3u;
    // Spatial Morton/centroid + normal-cone clusterizer (meshoptimizer-style) so each 64v/124t
    // meshlet forms a tight, localized, angularly-coherent surface patch!
    struct TriRef {
        std::uint32_t i0, i1, i2;
        Vec3 centroid;
        Vec3 unitNormal;
        std::uint32_t mortonKey;
    };
    AABB meshBounds{};
    std::vector<TriRef> tris(triTotal);
    for (std::size_t t = 0u; t < triTotal; ++t) {
        const std::uint32_t i0 = mesh.indices[t * 3u + 0u];
        const std::uint32_t i1 = mesh.indices[t * 3u + 1u];
        const std::uint32_t i2 = mesh.indices[t * 3u + 2u];
        const Vec3 p0{mesh.vertices[i0].position[0], mesh.vertices[i0].position[1], mesh.vertices[i0].position[2]};
        const Vec3 p1{mesh.vertices[i1].position[0], mesh.vertices[i1].position[1], mesh.vertices[i1].position[2]};
        const Vec3 p2{mesh.vertices[i2].position[0], mesh.vertices[i2].position[1], mesh.vertices[i2].position[2]};
        const Vec3 c = (p0 + p1 + p2) * (1.0f / 3.0f);
        const Vec3 fn = cross(p1 - p0, p2 - p0);
        const float l2 = dot(fn, fn);
        const Vec3 un = (l2 > 1.0e-12f) ? (fn * (1.0f / std::sqrt(l2))) : Vec3{0.0f, 1.0f, 0.0f};
        meshBounds.expand(c);
        tris[t] = {i0, i1, i2, c, un, 0u};
    }

    const Vec3 span = meshBounds.max - meshBounds.min;
    const float maxPatchJump2 = std::max(1.0e-4f, dot(span, span) * 0.09f);
    const auto quant10 = [](float v) noexcept -> std::uint32_t {
        const auto q = static_cast<std::uint32_t>(std::clamp(v * 1023.0f, 0.0f, 1023.0f));
        std::uint32_t x = q;
        x = (x | (x << 16u)) & 0x030000FFu;
        x = (x | (x << 8u))  & 0x0300F00Fu;
        x = (x | (x << 4u))  & 0x030C30C3u;
        x = (x | (x << 2u))  & 0x09249249u;
        return x;
    };
    for (TriRef& tr : tris) {
        const float nx = (span.x > 1.0e-5f) ? (tr.centroid.x - meshBounds.min.x) / span.x : 0.0f;
        const float ny = (span.y > 1.0e-5f) ? (tr.centroid.y - meshBounds.min.y) / span.y : 0.0f;
        const float nz = (span.z > 1.0e-5f) ? (tr.centroid.z - meshBounds.min.z) / span.z : 0.0f;
        tr.mortonKey = (quant10(nx) << 2u) | (quant10(ny) << 1u) | quant10(nz);
    }
    std::sort(tris.begin(), tris.end(), [](const TriRef& a, const TriRef& b) {
        return a.mortonKey < b.mortonKey;
    });

    std::vector<std::int16_t> globalToLocal(mesh.vertices.size(), -1);
    std::vector<std::uint32_t> touchedGlobals;
    touchedGlobals.reserve(MeshletGeometry::kMaxVertices);

    Meshlet current{};
    auto finalizeMeshlet = [&]() {
        if (current.triangleCount == 0u) return;

        // Compute tight bounding sphere & normal cone over this meshlet
        Vec3 center{0.0f, 0.0f, 0.0f};
        for (std::uint32_t v = 0u; v < current.vertexCount; ++v) {
            const Vertex& vx = mesh.vertices[out.meshletVertices[current.vertexOffset + v]];
            center += Vec3{vx.position[0], vx.position[1], vx.position[2]};
        }
        center = center * (1.0f / static_cast<float>(current.vertexCount));

        float maxR2 = 0.0f;
        for (std::uint32_t v = 0u; v < current.vertexCount; ++v) {
            const Vertex& vx = mesh.vertices[out.meshletVertices[current.vertexOffset + v]];
            const Vec3 d = Vec3{vx.position[0], vx.position[1], vx.position[2]} - center;
            maxR2 = std::max(maxR2, dot(d, d));
        }
        current.boundingSphereCenter = center;
        current.boundingSphereRadius = std::sqrt(maxR2);

        std::vector<Vec3> triNormals;
        triNormals.reserve(current.triangleCount);
        Vec3 avgNormal{0.0f, 0.0f, 0.0f};
        for (std::uint32_t t = 0u; t < current.triangleCount; ++t) {
            const std::size_t base = static_cast<std::size_t>(current.triangleOffset + t) * 3u;
            const std::uint32_t gi0 = out.meshletVertices[current.vertexOffset + out.meshletTriangles[base + 0u]];
            const std::uint32_t gi1 = out.meshletVertices[current.vertexOffset + out.meshletTriangles[base + 1u]];
            const std::uint32_t gi2 = out.meshletVertices[current.vertexOffset + out.meshletTriangles[base + 2u]];
            const Vec3 p0{mesh.vertices[gi0].position[0], mesh.vertices[gi0].position[1], mesh.vertices[gi0].position[2]};
            const Vec3 p1{mesh.vertices[gi1].position[0], mesh.vertices[gi1].position[1], mesh.vertices[gi1].position[2]};
            const Vec3 p2{mesh.vertices[gi2].position[0], mesh.vertices[gi2].position[1], mesh.vertices[gi2].position[2]};
            const Vec3 fn = cross(p1 - p0, p2 - p0);
            const float l2 = dot(fn, fn);
            if (l2 > 1.0e-12f) {
                const Vec3 un = fn * (1.0f / std::sqrt(l2));
                triNormals.push_back(un);
                avgNormal += un;
            }
        }

        current.coneApex = center;
        if (!triNormals.empty() && dot(avgNormal, avgNormal) > 1.0e-8f) {
            current.coneAxis = normalize(avgNormal);
            float minDot = 1.0f;
            for (const Vec3& tn : triNormals) {
                minDot = std::min(minDot, dot(tn, current.coneAxis));
            }
            // If all normals lie strictly within a < 85 deg cone, store sin(halfAngle) cutoff; else 1.0 (uncullable)
            if (minDot > 0.087f) {
                current.coneCutoff = std::sqrt(std::max(0.0f, 1.0f - minDot * minDot));
            } else {
                current.coneCutoff = 1.0f;
            }
        } else {
            current.coneAxis = {0.0f, 1.0f, 0.0f};
            current.coneCutoff = 1.0f;
        }

        out.meshlets.push_back(current);
        for (std::uint32_t g : touchedGlobals) globalToLocal[g] = -1;
        touchedGlobals.clear();

        current = Meshlet{};
        current.vertexOffset = static_cast<std::uint32_t>(out.meshletVertices.size());
        current.triangleOffset = static_cast<std::uint32_t>(out.meshletTriangles.size() / 3u);
    };

    Vec3 runningNormalSum{0.0f, 0.0f, 0.0f};
    Vec3 runningCentroidSum{0.0f, 0.0f, 0.0f};

    for (const TriRef& tr : tris) {
        const std::uint32_t gIdx[3] = {tr.i0, tr.i1, tr.i2};
        std::uint32_t newVertsNeeded = 0u;
        if (globalToLocal[gIdx[0]] < 0) ++newVertsNeeded;
        if (gIdx[1] != gIdx[0] && globalToLocal[gIdx[1]] < 0) ++newVertsNeeded;
        if (gIdx[2] != gIdx[0] && gIdx[2] != gIdx[1] && globalToLocal[gIdx[2]] < 0) ++newVertsNeeded;

        bool splitForCoherence = false;
        if (current.triangleCount >= 6u) {
            const Vec3 avgC = runningCentroidSum * (1.0f / static_cast<float>(current.triangleCount));
            const Vec3 dC = tr.centroid - avgC;
            if (dot(dC, dC) > maxPatchJump2) {
                splitForCoherence = true;
            } else if (dot(runningNormalSum, runningNormalSum) > 1.0e-6f &&
                       dot(tr.unitNormal, normalize(runningNormalSum)) < 0.38f) {
                splitForCoherence = true;
            }
        }

        if (splitForCoherence ||
            current.vertexCount + newVertsNeeded > MeshletGeometry::kMaxVertices ||
            current.triangleCount + 1u > MeshletGeometry::kMaxTriangles) {
            finalizeMeshlet();
            runningNormalSum = {0.0f, 0.0f, 0.0f};
            runningCentroidSum = {0.0f, 0.0f, 0.0f};
        }

        for (int k = 0; k < 3; ++k) {
            const std::uint32_t g = gIdx[k];
            if (globalToLocal[g] < 0) {
                globalToLocal[g] = static_cast<std::int16_t>(current.vertexCount);
                out.meshletVertices.push_back(g);
                touchedGlobals.push_back(g);
                ++current.vertexCount;
            }
            out.meshletTriangles.push_back(static_cast<std::uint8_t>(globalToLocal[g]));
        }
        runningNormalSum += tr.unitNormal;
        runningCentroidSum += tr.centroid;
        ++current.triangleCount;
    }
    finalizeMeshlet();
    return out;
}

std::vector<std::uint32_t> MeshletClusterizer::cullMeshletsTaskShader(
    const MeshletGeometry& geom,
    const Mat4& worldMatrix,
    const Mat4& viewProj,
    Vec3 cameraPos,
    const GpuDrivenCuller* hizPyramid,
    MeshletCullStats* outStats) {

    MeshletCullStats stats{};
    stats.totalMeshlets = static_cast<std::uint32_t>(geom.meshlets.size());

    auto row = [&](int r) -> Vec4 {
        return {viewProj(r, 0), viewProj(r, 1), viewProj(r, 2), viewProj(r, 3)};
    };
    const Vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
    std::array<Vec4, 6> planes{{r3 + r0, r3 - r0, r3 + r1, r3 - r1, r2, r3 - r2}};
    for (Vec4& pl : planes) {
        const float invLen = 1.0f / std::max(1.0e-7f, std::sqrt(pl.x * pl.x + pl.y * pl.y + pl.z * pl.z));
        pl.x *= invLen; pl.y *= invLen; pl.z *= invLen; pl.w *= invLen;
    }

    const float sx = length(Vec3{worldMatrix(0, 0), worldMatrix(1, 0), worldMatrix(2, 0)});
    const float sy = length(Vec3{worldMatrix(0, 1), worldMatrix(1, 1), worldMatrix(2, 1)});
    const float sz = length(Vec3{worldMatrix(0, 2), worldMatrix(1, 2), worldMatrix(2, 2)});
    const float maxScale = std::max({sx, sy, sz, 1.0e-4f});

    std::vector<std::uint32_t> visible;
    visible.reserve(geom.meshlets.size());

    for (std::uint32_t mi = 0u; mi < static_cast<std::uint32_t>(geom.meshlets.size()); ++mi) {
        const Meshlet& m = geom.meshlets[mi];
        const Vec3 wCenter = transformPoint(worldMatrix, m.boundingSphereCenter);
        const float wRadius = m.boundingSphereRadius * maxScale;

        // 1. Sphere vs 6 Frustum Planes
        bool frustumOut = false;
        for (const Vec4& pl : planes) {
            if (pl.x * wCenter.x + pl.y * wCenter.y + pl.z * wCenter.z + pl.w < -wRadius) {
                frustumOut = true;
                break;
            }
        }
        if (frustumOut) {
            ++stats.frustumCulled;
            continue;
        }

        // 2. Normal Cone Backface Cluster Test:
        //    Guaranteed backfacing if dot(wCenter - camPos, wAxis) >= coneCutoff * dist + wRadius
        if (m.coneCutoff < 0.999f) {
            const Vec3 wAxis = normalize(transformDirection(worldMatrix, m.coneAxis));
            const Vec3 camToCenter = wCenter - cameraPos;
            const float dist = length(camToCenter);
            if (dist > wRadius && dot(camToCenter, wAxis) >= m.coneCutoff * dist + wRadius) {
                ++stats.backfaceConeCulled;
                continue;
            }
        }

        // 3. Optional Hi-Z Depth Pyramid Test
        if (hizPyramid != nullptr && hizPyramid->mipCount() > 0u) {
            CullableInstance box{};
            box.worldBounds.min = wCenter - Vec3{wRadius, wRadius, wRadius};
            box.worldBounds.max = wCenter + Vec3{wRadius, wRadius, wRadius};
            box.indexCount = m.triangleCount * 3u;
            GpuCullTelemetry sub{};
            if (hizPyramid->cullAndBuildMDI({box}, viewProj, &sub).empty() && sub.hizOccluded > 0u) {
                ++stats.hizCulled;
                continue;
            }
        }

        visible.push_back(mi);
    }

    stats.survivingMeshlets = static_cast<std::uint32_t>(visible.size());
    if (outStats != nullptr) *outStats = stats;
    return visible;
}

MeshData MeshletClusterizer::buildMeshletDebugMesh(const MeshData& sourceMesh, const MeshletGeometry& geom) {
    MeshData dbg{};
    dbg.vertices.reserve(geom.meshletTriangles.size());
    dbg.indices.reserve(geom.meshletTriangles.size());

    for (std::size_t mi = 0u; mi < geom.meshlets.size(); ++mi) {
        const Meshlet& m = geom.meshlets[mi];
        const Vec3 rgb = hsvToRgb(std::fmod(static_cast<float>(mi) * 0.6180339887f, 1.0f), 0.62f, 0.96f);
        for (std::uint32_t t = 0u; t < m.triangleCount; ++t) {
            const std::size_t base = static_cast<std::size_t>(m.triangleOffset + t) * 3u;
            for (std::size_t k = 0u; k < 3u; ++k) {
                const std::uint32_t gIdx = geom.meshletVertices[m.vertexOffset + geom.meshletTriangles[base + k]];
                Vertex v = sourceMesh.vertices[gIdx];
                v.color[0] = rgb.x;
                v.color[1] = rgb.y;
                v.color[2] = rgb.z;
                v.color[3] = 1.0f;
                dbg.indices.push_back(static_cast<std::uint32_t>(dbg.vertices.size()));
                dbg.vertices.push_back(v);
            }
        }
    }
    return dbg;
}

// ============================================================================
// 2. CascadedShadowMap (4-Cascade Practical Split + Texel-Grid Snapping + PCF)
// ============================================================================
CascadedShadowMap::CascadedShadowMap(std::uint32_t resolutionPerCascade)
    : res_(std::max(128u, resolutionPerCascade)) {
    for (auto& dm : depthMaps_) {
        dm.assign(static_cast<std::size_t>(res_) * res_, 1.0f);
    }
}

void CascadedShadowMap::clearDepth() {
    for (auto& dm : depthMaps_) {
        std::fill(dm.begin(), dm.end(), 1.0f);
    }
}

void CascadedShadowMap::updateCascades(const Mat4& cameraView,
                                       float verticalFovRad, float aspect,
                                       float zNear, float zFar,
                                       Vec3 dirToSun,
                                       float splitLambda) {
    dirToSun_ = normalize(dirToSun);
    const Mat4 invView = inverse(cameraView);
    const float safeNear = std::max(0.08f, zNear);
    const float safeFar  = std::max(safeNear + 1.0f, zFar);
    const float ratio = safeFar / safeNear;

    float prevSplit = safeNear;
    for (int c = 0; c < kCascadeCount; ++c) {
        const float p = static_cast<float>(c + 1) / static_cast<float>(kCascadeCount);
        const float logSplit = safeNear * std::pow(ratio, p);
        const float uniSplit = safeNear + (safeFar - safeNear) * p;
        const float d = splitLambda * logSplit + (1.0f - splitLambda) * uniSplit;
        splitNear_[static_cast<std::size_t>(c)] = prevSplit;
        splitFar_[static_cast<std::size_t>(c)]  = d;
        prevSplit = d;
    }

    const float tanHalfY = std::tan(verticalFovRad * 0.5f);
    const float tanHalfX = tanHalfY * aspect;
    const Vec3 upRef = (std::abs(dirToSun_.y) > 0.94f) ? Vec3{0.0f, 0.0f, 1.0f} : Vec3{0.0f, 1.0f, 0.0f};

    for (int c = 0; c < kCascadeCount; ++c) {
        const float dn = splitNear_[static_cast<std::size_t>(c)];
        const float df = splitFar_[static_cast<std::size_t>(c)];

        std::array<Vec3, 8> corners{};
        const float xs[2] = {-1.0f, 1.0f};
        const float ys[2] = {-1.0f, 1.0f};
        int idx = 0;
        for (int zi = 0; zi < 2; ++zi) {
            const float zDist = (zi == 0) ? dn : df;
            const float hx = zDist * tanHalfX;
            const float hy = zDist * tanHalfY;
            for (float sy : ys) {
                for (float sx : xs) {
                    corners[static_cast<std::size_t>(idx++)] = transformPoint(invView, Vec3{sx * hx, sy * hy, -zDist});
                }
            }
        }

        Vec3 center{0.0f, 0.0f, 0.0f};
        for (const Vec3& pt : corners) center += pt;
        center = center * (1.0f / 8.0f);

        float radius = 0.0f;
        for (const Vec3& pt : corners) {
            radius = std::max(radius, length(pt - center));
        }
        // Quantize bounding radius to 1/16m so camera rotation produces zero scale jitter!
        radius = std::ceil(radius * 16.0f) * (1.0f / 16.0f);

        const float texelSize = (radius * 2.0f) / static_cast<float>(res_);
        worldTexelSize_[static_cast<std::size_t>(c)] = texelSize;

        // Build rotation-only light basis at origin, snap light-space XY center to exact texel grid!
        const Mat4 lightBasis = lookAt(dirToSun_ * 25.0f, Vec3{0.0f, 0.0f, 0.0f}, upRef);
        Vec3 centerLS = transformPoint(lightBasis, center);
        centerLS.x = std::floor(centerLS.x / texelSize) * texelSize;
        centerLS.y = std::floor(centerLS.y / texelSize) * texelSize;

        const float zNearLight = std::max(0.5f, -centerLS.z - radius - 20.0f);
        const float zFarLight  = std::max(zNearLight + 2.0f, -centerLS.z + radius + 20.0f);
        const Mat4 lightProj = makeOrthoZeroToOne(
            centerLS.x - radius, centerLS.x + radius,
            centerLS.y - radius, centerLS.y + radius,
            zNearLight, zFarLight);

        lightViewProj_[static_cast<std::size_t>(c)] = lightProj * lightBasis;
    }
}

void CascadedShadowMap::rasterizeTriangleInCascade(int c, const Vec4& p0, const Vec4& p1, const Vec4& p2) noexcept {
    if (p0.w <= 0.0f || p1.w <= 0.0f || p2.w <= 0.0f) return;
    const float fRes = static_cast<float>(res_);
    auto toScreen = [fRes](const Vec4& clip) noexcept -> Vec3 {
        const float invW = 1.0f / clip.w;
        return {(clip.x * invW * 0.5f + 0.5f) * fRes,
                (clip.y * invW * 0.5f + 0.5f) * fRes,
                clip.z * invW};
    };
    const Vec3 s0 = toScreen(p0);
    const Vec3 s1 = toScreen(p1);
    const Vec3 s2 = toScreen(p2);

    const int minX = std::max(0, static_cast<int>(std::floor(std::min({s0.x, s1.x, s2.x}))));
    const int maxX = std::min(static_cast<int>(res_) - 1, static_cast<int>(std::ceil(std::max({s0.x, s1.x, s2.x}))));
    const int minY = std::max(0, static_cast<int>(std::floor(std::min({s0.y, s1.y, s2.y}))));
    const int maxY = std::min(static_cast<int>(res_) - 1, static_cast<int>(std::ceil(std::max({s0.y, s1.y, s2.y}))));
    if (minX > maxX || minY > maxY) return;

    const float area = (s1.x - s0.x) * (s2.y - s0.y) - (s1.y - s0.y) * (s2.x - s0.x);
    if (std::abs(area) < 1.0e-6f) return;
    const float invArea = 1.0f / area;

    auto& depthBuf = depthMaps_[static_cast<std::size_t>(c)];
    for (int py = minY; py <= maxY; ++py) {
        const float fy = static_cast<float>(py) + 0.5f;
        for (int px = minX; px <= maxX; ++px) {
            const float fx = static_cast<float>(px) + 0.5f;
            float w0 = ((s1.x - fx) * (s2.y - fy) - (s1.y - fy) * (s2.x - fx)) * invArea;
            float w1 = ((s2.x - fx) * (s0.y - fy) - (s2.y - fy) * (s0.x - fx)) * invArea;
            float w2 = 1.0f - w0 - w1;
            if (w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f) {
                const float z = w0 * s0.z + w1 * s1.z + w2 * s2.z;
                if (z >= 0.0f && z <= 1.0f) {
                    float& dst = depthBuf[static_cast<std::size_t>(py) * res_ + static_cast<std::size_t>(px)];
                    if (z < dst) dst = z;
                }
            }
        }
    }
}

void CascadedShadowMap::rasterizeMesh(const MeshData& mesh, const Mat4& worldMatrix) {
    if (mesh.vertices.empty() || mesh.indices.size() < 3u) return;
    std::vector<Vec4> worldVerts(mesh.vertices.size());
    for (std::size_t v = 0u; v < mesh.vertices.size(); ++v) {
        const Vec3 wp = transformPoint(worldMatrix, {
            mesh.vertices[v].position[0], mesh.vertices[v].position[1], mesh.vertices[v].position[2]});
        worldVerts[v] = {wp.x, wp.y, wp.z, 1.0f};
    }

    for (int c = 0; c < kCascadeCount; ++c) {
        const Mat4& lvp = lightViewProj_[static_cast<std::size_t>(c)];
        for (std::size_t i = 0u; i + 2u < mesh.indices.size(); i += 3u) {
            const Vec4 c0 = lvp * worldVerts[mesh.indices[i + 0u]];
            const Vec4 c1 = lvp * worldVerts[mesh.indices[i + 1u]];
            const Vec4 c2 = lvp * worldVerts[mesh.indices[i + 2u]];
            rasterizeTriangleInCascade(c, c0, c1, c2);
        }
    }
}

float CascadedShadowMap::sampleSingleCascadePCF(int c, Vec3 worldPos, Vec3 worldNormal) const noexcept {
    const float texelWorld = worldTexelSize_[static_cast<std::size_t>(c)];
    const float ndl = std::clamp(dot(worldNormal, dirToSun_), 0.0f, 1.0f);
    const Vec3 biasedPos = worldPos + worldNormal * (texelWorld * (1.35f - 0.65f * ndl));
    const Vec4 clip = lightViewProj_[static_cast<std::size_t>(c)] * Vec4{biasedPos.x, biasedPos.y, biasedPos.z, 1.0f};
    if (clip.w <= 1.0e-5f) return 1.0f;

    const float u = clip.x / clip.w * 0.5f + 0.5f;
    const float v = clip.y / clip.w * 0.5f + 0.5f;
    const float refZ = clip.z / clip.w - 0.0018f;
    if (u < 0.002f || u > 0.998f || v < 0.002f || v > 0.998f || refZ <= 0.0f || refZ >= 1.0f) {
        return 1.0f;
    }

    // 5-tap Vogel-disk PCF filter
    static constexpr std::array<Vec2, 5> kTapOffsets{{
        {0.0f, 0.0f}, {0.95f, 0.31f}, {-0.59f, 0.81f}, {-0.59f, -0.81f}, {0.95f, -0.31f}}};
    const float invRes = 1.15f / static_cast<float>(res_);
    const auto& map = depthMaps_[static_cast<std::size_t>(c)];
    float lit = 0.0f;
    for (const Vec2& tap : kTapOffsets) {
        const int sx = std::clamp(static_cast<int>((u + tap.x * invRes) * static_cast<float>(res_)), 0, static_cast<int>(res_) - 1);
        const int sy = std::clamp(static_cast<int>((v + tap.y * invRes) * static_cast<float>(res_)), 0, static_cast<int>(res_) - 1);
        const float mapZ = map[static_cast<std::size_t>(sy) * res_ + static_cast<std::size_t>(sx)];
        lit += (refZ <= mapZ) ? 1.0f : 0.0f;
    }
    return lit * 0.2f;
}

float CascadedShadowMap::sampleShadowVisibility(Vec3 worldPos, Vec3 worldNormal,
                                                float cameraLinearDepth,
                                                int* outPrimaryCascade) const noexcept {
    int c = kCascadeCount - 1;
    for (int i = 0; i < kCascadeCount; ++i) {
        if (cameraLinearDepth <= splitFar_[static_cast<std::size_t>(i)]) {
            c = i;
            break;
        }
    }
    if (outPrimaryCascade != nullptr) *outPrimaryCascade = c;

    const float v0 = sampleSingleCascadePCF(c, worldPos, worldNormal);
    if (c + 1 < kCascadeCount) {
        const float cNear = splitNear_[static_cast<std::size_t>(c)];
        const float cFar  = splitFar_[static_cast<std::size_t>(c)];
        const float bandStart = cNear + (cFar - cNear) * 0.86f;
        if (cameraLinearDepth > bandStart) {
            const float t = saturate((cameraLinearDepth - bandStart) / std::max(1.0e-4f, cFar - bandStart));
            const float v1 = sampleSingleCascadePCF(c + 1, worldPos, worldNormal);
            return v0 * (1.0f - t) + v1 * t;
        }
    }
    return v0;
}

Vec3 CascadedShadowMap::cascadeDebugTint(int cascadeIdx) noexcept {
    switch (std::clamp(cascadeIdx, 0, 3)) {
        case 0: return {1.00f, 0.56f, 0.72f}; // Cascade 0: Sakura Rose (Character & Close-up)
        case 1: return {0.52f, 0.96f, 0.74f}; // Cascade 1: Emerald Mint (Shrine Courtyard)
        case 2: return {0.50f, 0.80f, 1.00f}; // Cascade 2: Cerulean Sky (Mid Highlands)
        default: return {0.82f, 0.64f, 1.00f}; // Cascade 3: Wisteria Violet (Far Mountains)
    }
}

// ============================================================================
// 3. DDGIVolume (Octahedral 8x8 Irradiance + 16x16 Chebyshev Visibility Probes)
// ============================================================================
DDGIVolume::DDGIVolume(const DDGIVolumeDesc& desc) {
    configure(desc);
}

void DDGIVolume::configure(const DDGIVolumeDesc& desc) {
    desc_ = desc;
    desc_.countX = std::max(2, desc_.countX);
    desc_.countY = std::max(2, desc_.countY);
    desc_.countZ = std::max(2, desc_.countZ);
    maxProbeRayDist_ = length(Vec3{
        desc_.spacing.x * 2.5f, desc_.spacing.y * 2.5f, desc_.spacing.z * 2.5f});
    probes_.assign(static_cast<std::size_t>(probeCount()), ProbeData{});
    for (ProbeData& p : probes_) {
        p.irradiance.fill(Vec3{0.18f, 0.16f, 0.22f});
        p.depthMoments.fill(Vec2{maxProbeRayDist_, maxProbeRayDist_ * maxProbeRayDist_});
    }
}

Vec2 DDGIVolume::octEncode(Vec3 n) noexcept {
    const float invL1 = 1.0f / std::max(1.0e-7f, std::abs(n.x) + std::abs(n.y) + std::abs(n.z));
    float ox = n.x * invL1;
    float oy = n.y * invL1;
    if (n.z < 0.0f) {
        const float tx = (1.0f - std::abs(oy)) * (ox >= 0.0f ? 1.0f : -1.0f);
        const float ty = (1.0f - std::abs(ox)) * (oy >= 0.0f ? 1.0f : -1.0f);
        ox = tx;
        oy = ty;
    }
    return {std::clamp(ox, -1.0f, 1.0f), std::clamp(oy, -1.0f, 1.0f)};
}

Vec3 DDGIVolume::octDecode(Vec2 e) noexcept {
    Vec3 v{e.x, e.y, 1.0f - std::abs(e.x) - std::abs(e.y)};
    if (v.z < 0.0f) {
        const float tx = (1.0f - std::abs(v.y)) * (v.x >= 0.0f ? 1.0f : -1.0f);
        const float ty = (1.0f - std::abs(v.x)) * (v.y >= 0.0f ? 1.0f : -1.0f);
        v.x = tx;
        v.y = ty;
    }
    return normalize(v);
}

Vec3 DDGIVolume::probeWorldPosition(int px, int py, int pz) const noexcept {
    return {
        desc_.origin.x + static_cast<float>(px) * desc_.spacing.x,
        desc_.origin.y + static_cast<float>(py) * desc_.spacing.y,
        desc_.origin.z + static_cast<float>(pz) * desc_.spacing.z};
}

void DDGIVolume::copyOctahedralBorderIrradiance(ProbeData& p) noexcept {
    constexpr int N = kIrradianceInterior;
    constexpr int S = kIrradianceSide;
    auto at = [&](int x, int y) -> Vec3& { return p.irradiance[static_cast<std::size_t>(y * S + x)]; };
    for (int i = 1; i <= N; ++i) {
        at(i, 0)     = at(N + 1 - i, 1);
        at(i, N + 1) = at(N + 1 - i, N);
        at(0, i)     = at(1, N + 1 - i);
        at(N + 1, i) = at(N, N + 1 - i);
    }
    at(0, 0)         = at(N, N);
    at(N + 1, 0)     = at(1, N);
    at(0, N + 1)     = at(N, 1);
    at(N + 1, N + 1) = at(1, 1);
}

void DDGIVolume::copyOctahedralBorderDistance(ProbeData& p) noexcept {
    constexpr int N = kDistanceInterior;
    constexpr int S = kDistanceSide;
    auto at = [&](int x, int y) -> Vec2& { return p.depthMoments[static_cast<std::size_t>(y * S + x)]; };
    for (int i = 1; i <= N; ++i) {
        at(i, 0)     = at(N + 1 - i, 1);
        at(i, N + 1) = at(N + 1 - i, N);
        at(0, i)     = at(1, N + 1 - i);
        at(N + 1, i) = at(N, N + 1 - i);
    }
    at(0, 0)         = at(N, N);
    at(N + 1, 0)     = at(1, N);
    at(0, N + 1)     = at(N, 1);
    at(N + 1, N + 1) = at(1, 1);
}

void DDGIVolume::updateProbes(const SceneBVH& bvh,
                              Vec3 dirToSun, Vec3 sunRadiance,
                              Vec3 skyZenith, Vec3 skyGround,
                              std::uint32_t frameIndex,
                              JobSystem* jobSystem) {
    const Vec3 sunDir = normalize(dirToSun);
    const int total = probeCount();
    const int rayCount = std::max(12, desc_.raysPerProbe);

    // Per-frame golden-angle spherical rotation for temporal super-sampling across probe updates
    const float framePhi = static_cast<float>(frameIndex) * 2.39996323f;
    const float cosP = std::cos(framePhi), sinP = std::sin(framePhi);

    auto updateOneProbe = [&](std::uint32_t idx) {
        const int pIdx = static_cast<int>(idx);
        const int pz = pIdx / (desc_.countX * desc_.countY);
        const int rem = pIdx % (desc_.countX * desc_.countY);
        const int py = rem / desc_.countX;
        const int px = rem % desc_.countX;
        const Vec3 probePos = probeWorldPosition(px, py, pz);

        std::vector<Vec3> rayDirs(static_cast<std::size_t>(rayCount));
        std::vector<Vec3> rayRad(static_cast<std::size_t>(rayCount));
        std::vector<float> rayDist(static_cast<std::size_t>(rayCount), maxProbeRayDist_);

        for (int r = 0; r < rayCount; ++r) {
            // Spherical Fibonacci point set rotated around Y by framePhi
            const float z = 1.0f - 2.0f * (static_cast<float>(r) + 0.5f) / static_cast<float>(rayCount);
            const float radXY = std::sqrt(std::max(0.0f, 1.0f - z * z));
            const float theta = 2.39996323f * static_cast<float>(r);
            const float lx = radXY * std::cos(theta);
            const float lz = radXY * std::sin(theta);
            const Vec3 dir{lx * cosP - lz * sinP, z, lx * sinP + lz * cosP};
            rayDirs[static_cast<std::size_t>(r)] = dir;

            if (!bvh.empty()) {
                Ray ray{probePos, dir, 0.02f, maxProbeRayDist_};
                const RayHit hit = bvh.raycastClosest(ray);
                if (hit.hit) {
                    rayDist[static_cast<std::size_t>(r)] = std::min(hit.t, maxProbeRayDist_);
                    const float ndl = std::max(0.0f, dot(hit.normal, sunDir));
                    float sunVis = 0.0f;
                    if (ndl > 0.0f) {
                        Ray sRay{hit.position + hit.normal * 0.02f, sunDir, 0.01f, 35.0f};
                        sunVis = bvh.raycastAny(sRay) ? 0.0f : 1.0f;
                    }
                    const Vec3 skyAmb = lerp(skyGround, skyZenith, hit.normal.y * 0.5f + 0.5f) * 0.35f;
                    const Vec3 direct = sunRadiance * (ndl * sunVis);
                    rayRad[static_cast<std::size_t>(r)] = {
                        hit.baseColor.x * (direct.x + skyAmb.x) + hit.emission.x,
                        hit.baseColor.y * (direct.y + skyAmb.y) + hit.emission.y,
                        hit.baseColor.z * (direct.z + skyAmb.z) + hit.emission.z};
                    continue;
                }
            }
            rayDist[static_cast<std::size_t>(r)] = maxProbeRayDist_;
            rayRad[static_cast<std::size_t>(r)] = lerp(skyGround, skyZenith, saturate(dir.y * 0.5f + 0.5f));
        }

        ProbeData& pd = probes_[static_cast<std::size_t>(pIdx)];
        const float alpha = pd.initialized ? (1.0f - std::clamp(desc_.hysteresis, 0.0f, 0.98f)) : 1.0f;

        for (int ty = 0; ty < kIrradianceInterior; ++ty) {
            for (int tx = 0; tx < kIrradianceInterior; ++tx) {
                const Vec2 octUv{
                    ((static_cast<float>(tx) + 0.5f) / static_cast<float>(kIrradianceInterior)) * 2.0f - 1.0f,
                    ((static_cast<float>(ty) + 0.5f) / static_cast<float>(kIrradianceInterior)) * 2.0f - 1.0f};
                const Vec3 texelDir = octDecode(octUv);
                Vec3 sum{0.0f, 0.0f, 0.0f};
                float wSum = 0.0f;
                for (int r = 0; r < rayCount; ++r) {
                    const float w = std::max(0.0f, dot(texelDir, rayDirs[static_cast<std::size_t>(r)]));
                    if (w > 1.0e-4f) {
                        sum += rayRad[static_cast<std::size_t>(r)] * w;
                        wSum += w;
                    }
                }
                const Vec3 newIrr = (wSum > 1.0e-5f) ? (sum * (1.0f / wSum)) : Vec3{0.0f, 0.0f, 0.0f};
                Vec3& dst = pd.irradiance[static_cast<std::size_t>((ty + 1) * kIrradianceSide + (tx + 1))];
                dst = lerp(dst, newIrr, alpha);
            }
        }

        for (int ty = 0; ty < kDistanceInterior; ++ty) {
            for (int tx = 0; tx < kDistanceInterior; ++tx) {
                const Vec2 octUv{
                    ((static_cast<float>(tx) + 0.5f) / static_cast<float>(kDistanceInterior)) * 2.0f - 1.0f,
                    ((static_cast<float>(ty) + 0.5f) / static_cast<float>(kDistanceInterior)) * 2.0f - 1.0f};
                const Vec3 texelDir = octDecode(octUv);
                Vec2 mSum{0.0f, 0.0f};
                float wSum = 0.0f;
                for (int r = 0; r < rayCount; ++r) {
                    const float dCos = std::max(0.0f, dot(texelDir, rayDirs[static_cast<std::size_t>(r)]));
                    const float w = std::pow(dCos, 16.0f);
                    if (w > 1.0e-5f) {
                        const float dist = rayDist[static_cast<std::size_t>(r)];
                        mSum.x += dist * w;
                        mSum.y += (dist * dist) * w;
                        wSum += w;
                    }
                }
                const Vec2 newMom = (wSum > 1.0e-5f)
                    ? Vec2{mSum.x / wSum, mSum.y / wSum}
                    : Vec2{maxProbeRayDist_, maxProbeRayDist_ * maxProbeRayDist_};
                Vec2& dst = pd.depthMoments[static_cast<std::size_t>((ty + 1) * kDistanceSide + (tx + 1))];
                dst.x = dst.x * (1.0f - alpha) + newMom.x * alpha;
                dst.y = dst.y * (1.0f - alpha) + newMom.y * alpha;
            }
        }

        copyOctahedralBorderIrradiance(pd);
        copyOctahedralBorderDistance(pd);
        pd.initialized = true;
    };

    if (jobSystem != nullptr) {
        jobSystem->parallelFor(static_cast<std::uint32_t>(total), 4u, updateOneProbe);
    } else {
        for (int i = 0; i < total; ++i) updateOneProbe(static_cast<std::uint32_t>(i));
    }
}

Vec3 DDGIVolume::sampleProbeIrradianceBilinear(int probeIdx, Vec3 dir) const noexcept {
    const Vec2 oct = octEncode(dir);
    // Map [-1, 1] -> interior [1.0, 1.0 + N] in texel space (centers at x + 0.5)
    const float fx = (oct.x * 0.5f + 0.5f) * static_cast<float>(kIrradianceInterior) + 0.5f;
    const float fy = (oct.y * 0.5f + 0.5f) * static_cast<float>(kIrradianceInterior) + 0.5f;
    const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, kIrradianceSide - 2);
    const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, kIrradianceSide - 2);
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);

    const auto& tex = probes_[static_cast<std::size_t>(probeIdx)].irradiance;
    const Vec3 c00 = tex[static_cast<std::size_t>(y0 * kIrradianceSide + x0)];
    const Vec3 c10 = tex[static_cast<std::size_t>(y0 * kIrradianceSide + x0 + 1)];
    const Vec3 c01 = tex[static_cast<std::size_t>((y0 + 1) * kIrradianceSide + x0)];
    const Vec3 c11 = tex[static_cast<std::size_t>((y0 + 1) * kIrradianceSide + x0 + 1)];
    return lerp(lerp(c00, c10, tx), lerp(c01, c11, tx), ty);
}

Vec2 DDGIVolume::sampleProbeMomentsBilinear(int probeIdx, Vec3 dir) const noexcept {
    const Vec2 oct = octEncode(dir);
    const float fx = (oct.x * 0.5f + 0.5f) * static_cast<float>(kDistanceInterior) + 0.5f;
    const float fy = (oct.y * 0.5f + 0.5f) * static_cast<float>(kDistanceInterior) + 0.5f;
    const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, kDistanceSide - 2);
    const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, kDistanceSide - 2);
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);

    const auto& tex = probes_[static_cast<std::size_t>(probeIdx)].depthMoments;
    const Vec2 c00 = tex[static_cast<std::size_t>(y0 * kDistanceSide + x0)];
    const Vec2 c10 = tex[static_cast<std::size_t>(y0 * kDistanceSide + x0 + 1)];
    const Vec2 c01 = tex[static_cast<std::size_t>((y0 + 1) * kDistanceSide + x0)];
    const Vec2 c11 = tex[static_cast<std::size_t>((y0 + 1) * kDistanceSide + x0 + 1)];
    return {
        (c00.x * (1.0f - tx) + c10.x * tx) * (1.0f - ty) + (c01.x * (1.0f - tx) + c11.x * tx) * ty,
        (c00.y * (1.0f - tx) + c10.y * tx) * (1.0f - ty) + (c01.y * (1.0f - tx) + c11.y * tx) * ty};
}

Vec3 DDGIVolume::sampleIndirectIrradiance(Vec3 worldPos, Vec3 worldNormal, Vec3 cameraPos) const noexcept {
    if (probes_.empty()) return {};
    const Vec3 toCam = normalize(cameraPos - worldPos);
    const float minSpacing = std::min({desc_.spacing.x, desc_.spacing.y, desc_.spacing.z});
    const Vec3 biasedPos = worldPos + (worldNormal * 0.22f + toCam * 0.12f) * minSpacing;

    const float gx = std::clamp((biasedPos.x - desc_.origin.x) / desc_.spacing.x, 0.0f, static_cast<float>(desc_.countX - 1) - 1.0e-4f);
    const float gy = std::clamp((biasedPos.y - desc_.origin.y) / desc_.spacing.y, 0.0f, static_cast<float>(desc_.countY - 1) - 1.0e-4f);
    const float gz = std::clamp((biasedPos.z - desc_.origin.z) / desc_.spacing.z, 0.0f, static_cast<float>(desc_.countZ - 1) - 1.0e-4f);

    const int baseX = static_cast<int>(std::floor(gx));
    const int baseY = static_cast<int>(std::floor(gy));
    const int baseZ = static_cast<int>(std::floor(gz));
    const Vec3 alpha{gx - static_cast<float>(baseX), gy - static_cast<float>(baseY), gz - static_cast<float>(baseZ)};

    Vec3 sumIrr{0.0f, 0.0f, 0.0f};
    float sumWeight = 0.0f;

    for (int corner = 0; corner < 8; ++corner) {
        const int ox = corner & 1;
        const int oy = (corner >> 1) & 1;
        const int oz = (corner >> 2) & 1;
        const int px = std::min(baseX + ox, desc_.countX - 1);
        const int py = std::min(baseY + oy, desc_.countY - 1);
        const int pz = std::min(baseZ + oz, desc_.countZ - 1);
        const int pIdx = (pz * desc_.countY + py) * desc_.countX + px;

        const float triW =
            (ox ? alpha.x : (1.0f - alpha.x)) *
            (oy ? alpha.y : (1.0f - alpha.y)) *
            (oz ? alpha.z : (1.0f - alpha.z));

        const Vec3 pPos = probeWorldPosition(px, py, pz);
        const Vec3 dirToProbe = normalize(pPos - worldPos);
        const Vec3 probeToPoint = pPos - biasedPos;
        const float distToBiased = length(probeToPoint);
        const Vec3 dirFromProbe = (distToBiased > 1.0e-5f) ? (probeToPoint * (-1.0f / distToBiased)) : worldNormal;

        // Smooth backface weight
        const float wrap = (dot(dirToProbe, worldNormal) + 1.0f) * 0.5f;
        float weight = std::max(0.0002f, wrap * wrap + 0.15f);

        // Chebyshev variance shadow test (prevents light leaking across pillars & thin walls!)
        const Vec2 moments = sampleProbeMomentsBilinear(pIdx, dirFromProbe);
        if (distToBiased > moments.x) {
            const float variance = std::abs(moments.x * moments.x - moments.y);
            const float dDiff = distToBiased - moments.x;
            const float chebyshev = variance / std::max(1.0e-5f, variance + dDiff * dDiff);
            weight *= std::max(0.02f, chebyshev * chebyshev * chebyshev);
        }

        weight *= std::max(0.001f, triW);
        sumIrr += sampleProbeIrradianceBilinear(pIdx, worldNormal) * weight;
        sumWeight += weight;
    }

    return (sumWeight > 1.0e-6f) ? (sumIrr * (1.0f / sumWeight)) : Vec3{0.0f, 0.0f, 0.0f};
}

// ============================================================================
// 4. AnimePathTracer + 3-Pass Edge-Stopping A-Trous SVGF Wavelet Denoiser
// ============================================================================
void AnimePathTracer::resizeAndReset(std::uint32_t width, std::uint32_t height) {
    width_ = width;
    height_ = height;
    totalAccumulatedSpp_ = 0u;
    const std::size_t n = static_cast<std::size_t>(width_) * height_;
    accumRadiance_.assign(n, Vec3{0.0f, 0.0f, 0.0f});
    gAlbedo_.assign(n, Vec3{1.0f, 1.0f, 1.0f});
    gEmission_.assign(n, Vec3{0.0f, 0.0f, 0.0f});
    gNormal_.assign(n, Vec3{0.0f, 0.0f, 1.0f});
    gDepth_.assign(n, 1.0e4f);
    gInstanceId_.assign(n, 0xFFFFFFFFu);
}

void AnimePathTracer::traceProgressiveSamples(
    const SceneBVH& bvh,
    Vec3 cameraPos, Vec3 cameraTarget, float verticalFovDeg,
    Vec3 dirToSun, Vec3 sunRadiance,
    Vec3 skyZenith, Vec3 skyHorizon, Vec3 skyGround,
    const std::vector<DynamicPointLight>& emissiveLanterns,
    const PathTracerSettings& settings,
    JobSystem* jobSystem) {

    if (width_ != settings.width || height_ != settings.height) {
        resizeAndReset(settings.width, settings.height);
    }
    if (width_ == 0u || height_ == 0u) return;

    const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
    const Mat4 view = lookAt(cameraPos, cameraTarget, Vec3{0.0f, 1.0f, 0.0f});
    const Mat4 proj = perspective(radians(verticalFovDeg), aspect, 0.08f, 120.0f);
    const Mat4 invVP = inverse(proj * view);
    const Vec3 sunDir = normalize(dirToSun);
    Vec3 sunT1{}, sunT2{};
    orthonormalBasis(sunDir, sunT1, sunT2);

    const auto evalSky = [&](Vec3 d) noexcept -> Vec3 {
        const float y = std::clamp(d.y, -1.0f, 1.0f);
        Vec3 sky = (y >= 0.0f)
            ? lerp(skyHorizon, skyZenith, std::pow(saturate(y), 0.58f))
            : lerp(skyHorizon * 0.72f, skyGround, saturate(-y * 2.5f));
        sky += skyHorizon * (std::exp(-std::abs(y) * 5.8f) * 0.30f);

        // Stylized twilight cloud puffs in upper sky
        if (y > 0.04f) {
            const float cu = d.x / (y + 0.28f) * 1.15f;
            const float cv = d.z / (y + 0.28f) * 1.15f + 2.4f;
            const float wave = 0.5f + 0.5f * std::sin(cu * 2.2f + std::cos(cv * 1.7f) * 1.6f) *
                                             std::cos(cv * 2.1f - std::sin(cu * 1.5f) * 1.3f);
            const float puff = smoothstep(0.56f, 0.84f, wave) * smoothstep(0.04f, 0.22f, y) *
                               (1.0f - smoothstep(0.62f, 0.94f, y));
            if (puff > 0.005f) {
                const Vec3 cloudCol = lerp(skyZenith * 1.4f, Vec3{1.0f, 0.86f, 0.88f}, 0.62f);
                sky = lerp(sky, cloudCol, puff * 0.65f);
            }
        }

        const float sunCos = dot(d, sunDir);
        if (sunCos > 0.75f) {
            const float sunAngle = std::acos(std::clamp(sunCos, -1.0f, 1.0f));
            const float disc = 1.0f - smoothstep(0.032f, 0.045f, sunAngle);
            const float corona = std::exp(-sunAngle * 11.0f) * 0.55f + std::exp(-sunAngle * 3.5f) * 0.18f;
            sky += sunRadiance * (disc * 2.8f + corona * 0.75f);
        }
        return sky;
    };

    const int sppBatch = std::max(1, settings.samplesPerPixel);
    const std::uint32_t baseSample = totalAccumulatedSpp_;

    auto traceRow = [&](std::uint32_t y) {
        for (std::uint32_t x = 0u; x < width_; ++x) {
            const std::size_t pIdx = static_cast<std::size_t>(y) * width_ + x;
            std::uint32_t rng = pcgHash32((y * 1973u + x * 9277u + 1u) ^ (baseSample * 26699u));

            // Capture deterministic center primary ray G-buffer on sample 0 for crisp SVGF edge stopping
            if (baseSample == 0u) {
                const Ray centerRay = SceneBVH::unprojectScreenRay(
                    static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f,
                    static_cast<float>(width_), static_cast<float>(height_), invVP);
                const RayHit gh = bvh.raycastClosest(centerRay);
                if (gh.hit) {
                    gAlbedo_[pIdx] = {
                        std::max(0.04f, gh.baseColor.x),
                        std::max(0.04f, gh.baseColor.y),
                        std::max(0.04f, gh.baseColor.z)};
                    gEmission_[pIdx] = gh.emission;
                    gNormal_[pIdx] = gh.normal;
                    gDepth_[pIdx] = gh.t;
                    gInstanceId_[pIdx] = gh.entityOrInstanceId;
                } else {
                    gAlbedo_[pIdx] = {1.0f, 1.0f, 1.0f};
                    gEmission_[pIdx] = evalSky(centerRay.direction);
                    gNormal_[pIdx] = centerRay.direction * -1.0f;
                    gDepth_[pIdx] = 1.0e4f;
                    gInstanceId_[pIdx] = 0xFFFFFFFFu;
                }
            }

            Vec3 batchSum{0.0f, 0.0f, 0.0f};
            for (int s = 0; s < sppBatch; ++s) {
                // Subpixel Halton/stratified jitter on bounces, subtle 0.35px filter on primary ray
                const float jx = (rand01(rng) - 0.5f) * 0.45f;
                const float jy = (rand01(rng) - 0.5f) * 0.45f;
                Ray ray = SceneBVH::unprojectScreenRay(
                    static_cast<float>(x) + 0.5f + jx,
                    static_cast<float>(y) + 0.5f + jy,
                    static_cast<float>(width_), static_cast<float>(height_), invVP);

                Vec3 throughput{1.0f, 1.0f, 1.0f};
                Vec3 radiance{0.0f, 0.0f, 0.0f};

                for (int bounce = 0; bounce <= settings.maxBounces; ++bounce) {
                    const RayHit hit = bvh.raycastClosest(ray);
                    if (!hit.hit) {
                        const Vec3 env = evalSky(ray.direction);
                        radiance += Vec3{throughput.x * env.x, throughput.y * env.y, throughput.z * env.z};
                        break;
                    }

                    radiance += Vec3{
                        throughput.x * hit.emission.x,
                        throughput.y * hit.emission.y,
                        throughput.z * hit.emission.z};

                    // Next-Event Estimation (NEE): Jittered soft-disk sun shadow ray
                    const float su1 = rand01(rng);
                    const float su2 = rand01(rng);
                    const float diskR = std::sqrt(su1) * settings.sunAngularRadius;
                    const float diskPhi = 2.0f * kPi * su2;
                    const Vec3 jSunDir = normalize(sunDir + sunT1 * (std::cos(diskPhi) * diskR) + sunT2 * (std::sin(diskPhi) * diskR));
                    const float ndl = dot(hit.normal, jSunDir);
                    if (ndl > 0.0f) {
                        Ray shadowRay{hit.position + hit.normal * 0.003f, jSunDir, 0.001f, 45.0f};
                        if (!bvh.raycastAny(shadowRay)) {
                            // Stylized anime-friendly soft cel ramp on bounce 0, physical Lambert on GI bounces!
                            const float shadeTerm = (bounce == 0)
                                ? (0.28f + 0.72f * smoothstep(0.02f, 0.24f, ndl))
                                : (ndl * (1.0f / kPi));
                            const Vec3 direct{
                                hit.baseColor.x * sunRadiance.x * shadeTerm,
                                hit.baseColor.y * sunRadiance.y * shadeTerm,
                                hit.baseColor.z * sunRadiance.z * shadeTerm};
                            radiance += Vec3{throughput.x * direct.x, throughput.y * direct.y, throughput.z * direct.z};
                        }
                    }

                    // Sample 1 stochastic nearby shrine lantern for NEE local emissive glow
                    if (!emissiveLanterns.empty()) {
                        const std::size_t lIdx = static_cast<std::size_t>(rng % emissiveLanterns.size());
                        const DynamicPointLight& L = emissiveLanterns[lIdx];
                        const Vec3 toL = L.position - hit.position;
                        const float d = length(toL);
                        if (d < L.radius * 1.4f && d > 1.0e-3f) {
                            const float lCos = std::max(0.0f, dot(hit.normal, toL * (1.0f / d)));
                            const float att = std::pow(std::max(0.0f, 1.0f - d / (L.radius * 1.4f)), 2.0f);
                            const float pdfScale = std::min(8.0f, static_cast<float>(emissiveLanterns.size()) * 0.12f);
                            const Vec3 lContrib = L.color * (L.intensity * att * lCos * pdfScale * 0.35f);
                            radiance += Vec3{
                                throughput.x * hit.baseColor.x * lContrib.x,
                                throughput.y * hit.baseColor.y * lContrib.y,
                                throughput.z * hit.baseColor.z * lContrib.z};
                        }
                    }

                    if (bounce == settings.maxBounces) break;

                    // Choose specular glossy lobe (water-mirror courtyard / metallic katana) vs cosine diffuse bounce
                    const float specProb = (settings.enableGlossyFloorMirror && hit.roughness < 0.24f) ? 0.38f : 0.0f;
                    Vec3 nextDir{};
                    if (specProb > 0.0f && rand01(rng) < specProb) {
                        const Vec3 refl = reflect(ray.direction, hit.normal);
                        Vec3 b1{}, b2{};
                        orthonormalBasis(refl, b1, b2);
                        const float rRough = hit.roughness * hit.roughness;
                        const float ru1 = rand01(rng), ru2 = rand01(rng);
                        const float rr = std::sqrt(ru1) * rRough;
                        const float rp = 2.0f * kPi * ru2;
                        nextDir = normalize(refl + b1 * (std::cos(rp) * rr) + b2 * (std::sin(rp) * rr));
                        if (dot(nextDir, hit.normal) <= 0.01f) nextDir = refl;
                        const Vec3 fresnelTint = lerp(Vec3{0.85f, 0.88f, 0.96f}, hit.baseColor, hit.metallic);
                        throughput = Vec3{
                            throughput.x * fresnelTint.x / specProb,
                            throughput.y * fresnelTint.y / specProb,
                            throughput.z * fresnelTint.z / specProb};
                    } else {
                        Vec3 b1{}, b2{};
                        orthonormalBasis(hit.normal, b1, b2);
                        const float u1 = rand01(rng), u2 = rand01(rng);
                        const float rDisk = std::sqrt(u1);
                        const float phi = 2.0f * kPi * u2;
                        const float cz = std::sqrt(std::max(0.0f, 1.0f - u1));
                        nextDir = normalize(b1 * (rDisk * std::cos(phi)) + b2 * (rDisk * std::sin(phi)) + hit.normal * cz);
                        const float diffScale = 1.0f / (1.0f - specProb);
                        throughput = Vec3{
                            throughput.x * hit.baseColor.x * diffScale,
                            throughput.y * hit.baseColor.y * diffScale,
                            throughput.z * hit.baseColor.z * diffScale};
                    }

                    // Russian Roulette termination after bounce 1
                    if (bounce >= 1) {
                        const float pSurvive = std::clamp(std::max({throughput.x, throughput.y, throughput.z}), 0.12f, 0.95f);
                        if (rand01(rng) > pSurvive) break;
                        throughput = throughput * (1.0f / pSurvive);
                    }

                    ray = Ray{hit.position + hit.normal * 0.003f, nextDir, 0.001f, 65.0f};
                }

                // Firefly clamp to prevent extreme single-ray specular spikes
                const float lum = 0.2126f * radiance.x + 0.7152f * radiance.y + 0.0722f * radiance.z;
                if (lum > settings.fireflyClamp) {
                    radiance = radiance * (settings.fireflyClamp / lum);
                }
                batchSum += radiance;
            }

            const Vec3 batchMean = batchSum * (1.0f / static_cast<float>(sppBatch));
            const float prevW = static_cast<float>(baseSample);
            const float newW  = static_cast<float>(sppBatch);
            accumRadiance_[pIdx] = (accumRadiance_[pIdx] * prevW + batchMean * newW) * (1.0f / (prevW + newW));
        }
    };

    if (jobSystem != nullptr) {
        jobSystem->parallelFor(height_, 4u, traceRow);
    } else {
        for (std::uint32_t y = 0u; y < height_; ++y) traceRow(y);
    }
    totalAccumulatedSpp_ += static_cast<std::uint32_t>(sppBatch);
}

std::vector<std::uint8_t> AnimePathTracer::resolveDenoisedRGBA8(const PathTracerSettings& settings) const {
    const std::size_t n = static_cast<std::size_t>(width_) * height_;
    std::vector<std::uint8_t> out(n * 4u, 255u);
    if (n == 0u) return out;

    // 1. Demodulate albedo: isolate noisy indirect+direct illumination from crisp surface textures
    std::vector<Vec3> ping(n), pong(n);
    for (std::size_t i = 0u; i < n; ++i) {
        if (gDepth_[i] >= 9999.0f) {
            ping[i] = accumRadiance_[i];
        } else {
            const Vec3 litOnly{
                std::max(0.0f, accumRadiance_[i].x - gEmission_[i].x),
                std::max(0.0f, accumRadiance_[i].y - gEmission_[i].y),
                std::max(0.0f, accumRadiance_[i].z - gEmission_[i].z)};
            ping[i] = {
                litOnly.x / gAlbedo_[i].x,
                litOnly.y / gAlbedo_[i].y,
                litOnly.z / gAlbedo_[i].z};
        }
    }

    // 2. Multi-pass Edge-Stopping A-Trous Wavelet SVGF Filter (5x5 B3-spline kernel, step = 1, 2, 4)
    static constexpr std::array<float, 5> kKernel1D{{1.0f / 16.0f, 1.0f / 4.0f, 3.0f / 8.0f, 1.0f / 4.0f, 1.0f / 16.0f}};
    const int passes = std::clamp(settings.svfgAtrousIterations, 0, 4);
    for (int pass = 0; pass < passes; ++pass) {
        const int step = 1 << pass;
        const float phiLuminance = 1.65f / static_cast<float>(pass + 1);

        for (std::uint32_t y = 0u; y < height_; ++y) {
            for (std::uint32_t x = 0u; x < width_; ++x) {
                const std::size_t cIdx = static_cast<std::size_t>(y) * width_ + x;
                const float centerZ = gDepth_[cIdx];
                if (centerZ >= 9999.0f) {
                    pong[cIdx] = ping[cIdx];
                    continue;
                }
                const Vec3 centerC = ping[cIdx];
                const Vec3 centerN = gNormal_[cIdx];
                const std::uint32_t centerInst = gInstanceId_[cIdx];
                const float centerLum = 0.2126f * centerC.x + 0.7152f * centerC.y + 0.0722f * centerC.z;

                Vec3 sum{0.0f, 0.0f, 0.0f};
                float wTotal = 0.0f;

                for (int ky = -2; ky <= 2; ++ky) {
                    const int sy = std::clamp(static_cast<int>(y) + ky * step, 0, static_cast<int>(height_) - 1);
                    for (int kx = -2; kx <= 2; ++kx) {
                        const int sx = std::clamp(static_cast<int>(x) + kx * step, 0, static_cast<int>(width_) - 1);
                        const std::size_t sIdx = static_cast<std::size_t>(sy) * width_ + static_cast<std::size_t>(sx);
                        if (gDepth_[sIdx] >= 9999.0f) continue;

                        const float kw = kKernel1D[static_cast<std::size_t>(kx + 2)] * kKernel1D[static_cast<std::size_t>(ky + 2)];
                        const float nDot = std::max(0.0f, dot(centerN, gNormal_[sIdx]));
                        const float wNormal = std::pow(nDot, 48.0f);
                        const float zDiff = std::abs(centerZ - gDepth_[sIdx]) / std::max(0.15f, centerZ * 0.06f);
                        const float wDepth = std::exp(-zDiff) * ((gInstanceId_[sIdx] == centerInst) ? 1.0f : 0.15f);
                        const Vec3 sampleC = ping[sIdx];
                        const float sampleLum = 0.2126f * sampleC.x + 0.7152f * sampleC.y + 0.0722f * sampleC.z;
                        const float wLum = std::exp(-std::abs(centerLum - sampleLum) / std::max(0.05f, phiLuminance));

                        const float w = kw * wNormal * wDepth * wLum;
                        sum += sampleC * w;
                        wTotal += w;
                    }
                }
                pong[cIdx] = (wTotal > 1.0e-6f) ? (sum * (1.0f / wTotal)) : centerC;
            }
        }
        std::swap(ping, pong);
    }

    // 3. Remodulate crisp surface albedo + emission + stylized anime ink outlines + AgX / HDR10 PQ output
    for (std::uint32_t y = 0u; y < height_; ++y) {
        for (std::uint32_t x = 0u; x < width_; ++x) {
            const std::size_t idx = static_cast<std::size_t>(y) * width_ + x;
            Vec3 hdr = (gDepth_[idx] >= 9999.0f)
                ? ping[idx]
                : Vec3{
                    ping[idx].x * gAlbedo_[idx].x + gEmission_[idx].x,
                    ping[idx].y * gAlbedo_[idx].y + gEmission_[idx].z * 0.0f + gEmission_[idx].y,
                    ping[idx].z * gAlbedo_[idx].z + gEmission_[idx].z};

            if (settings.stylizedAnimeOutline && x > 0u && y > 0u && x + 1u < width_ && y + 1u < height_) {
                const float zC = gDepth_[idx];
                const float zR = gDepth_[idx + 1u];
                const float zD = gDepth_[idx + width_];
                const bool instEdge = (gInstanceId_[idx] != gInstanceId_[idx + 1u]) ||
                                      (gInstanceId_[idx] != gInstanceId_[idx + width_]);
                const float relDepthJump = std::max(std::abs(zC - zR), std::abs(zC - zD)) / std::max(0.5f, std::min({zC, zR, zD}));
                if (instEdge || relDepthJump > 0.085f) {
                    const float inkFactor = instEdge ? 0.72f : saturate((relDepthJump - 0.085f) * 5.0f) * 0.65f;
                    hdr = lerp(hdr, Vec3{0.08f, 0.04f, 0.12f}, inkFactor);
                }
            }

            if (settings.outputHDR10PQ) {
                const Vec3 rec2020 = HDR10OutputEncoder::rec709ToRec2020(hdr);
                const Vec3 pq = HDR10OutputEncoder::encodeST2084PQ(rec2020 * 203.0f);
                out[idx * 4u + 0u] = static_cast<std::uint8_t>(std::clamp(std::lround(pq.x * 255.0f), 0L, 255L));
                out[idx * 4u + 1u] = static_cast<std::uint8_t>(std::clamp(std::lround(pq.y * 255.0f), 0L, 255L));
                out[idx * 4u + 2u] = static_cast<std::uint8_t>(std::clamp(std::lround(pq.z * 255.0f), 0L, 255L));
            } else {
                const Vec3 mapped = agxToneMap(hdr * 1.15f);
                out[idx * 4u + 0u] = linearToSrgbByte(mapped.x);
                out[idx * 4u + 1u] = linearToSrgbByte(mapped.y);
                out[idx * 4u + 2u] = linearToSrgbByte(mapped.z);
            }
            out[idx * 4u + 3u] = 255u;
        }
    }
    return out;
}

// ============================================================================
// 5. VariableRateShadingImage (VK_KHR_fragment_shading_rate 16x16 Classifier)
// ============================================================================
void VariableRateShadingImage::classifyFrame(const std::uint8_t* rgba8Pixels,
                                             const float* linearDepth,
                                             const std::uint8_t* heroStencilMask,
                                             std::uint32_t width, std::uint32_t height) {
    stats_ = VrsTelemetry{};
    if (rgba8Pixels == nullptr || width == 0u || height == 0u) return;

    stats_.tileGridW = (width + kTileSize - 1u) / kTileSize;
    stats_.tileGridH = (height + kTileSize - 1u) / kTileSize;
    tileRates_.assign(static_cast<std::size_t>(stats_.tileGridW) * stats_.tileGridH, ShadingRate::Rate1x1);

    auto lumaAt = [&](std::uint32_t x, std::uint32_t y) noexcept -> float {
        const std::size_t off = (static_cast<std::size_t>(y) * width + x) * 4u;
        return (0.2126f * static_cast<float>(rgba8Pixels[off + 0u]) +
                0.7152f * static_cast<float>(rgba8Pixels[off + 1u]) +
                0.0722f * static_cast<float>(rgba8Pixels[off + 2u])) * (1.0f / 255.0f);
    };

    double weightedFragmentCost = 0.0;
    const double fullCost = static_cast<double>(stats_.tileGridW) * stats_.tileGridH;

    for (std::uint32_t ty = 0u; ty < stats_.tileGridH; ++ty) {
        for (std::uint32_t tx = 0u; tx < stats_.tileGridW; ++tx) {
            const std::uint32_t x0 = tx * kTileSize;
            const std::uint32_t y0 = ty * kTileSize;
            const std::uint32_t x1 = std::min(width, x0 + kTileSize);
            const std::uint32_t y1 = std::min(height, y0 + kTileSize);

            bool touchesHero = false;
            float gradX = 0.0f, gradY = 0.0f, maxDepthDelta = 0.0f;
            int samples = 0;

            for (std::uint32_t y = y0; y < y1; y += 2u) {
                for (std::uint32_t x = x0; x < x1; x += 2u) {
                    const std::size_t pIdx = static_cast<std::size_t>(y) * width + x;
                    if (heroStencilMask != nullptr && heroStencilMask[pIdx] != 0u) {
                        touchesHero = true;
                    }
                    const std::uint32_t rx = std::min(width - 1u, x + 1u);
                    const std::uint32_t dy = std::min(height - 1u, y + 1u);
                    const float lc = lumaAt(x, y);
                    gradX += std::abs(lumaAt(rx, y) - lc);
                    gradY += std::abs(lumaAt(x, dy) - lc);
                    if (linearDepth != nullptr) {
                        const float dz = std::max(
                            std::abs(linearDepth[pIdx] - linearDepth[static_cast<std::size_t>(y) * width + rx]),
                            std::abs(linearDepth[pIdx] - linearDepth[static_cast<std::size_t>(dy) * width + x]));
                        maxDepthDelta = std::max(maxDepthDelta, dz);
                    }
                    ++samples;
                }
            }

            const float invS = 1.0f / static_cast<float>(std::max(1, samples));
            const float gx = gradX * invS;
            const float gy = gradY * invS;
            const float gTotal = gx + gy;

            ShadingRate rate = ShadingRate::Rate1x1;
            if (touchesHero || gTotal > 0.065f || maxDepthDelta > 0.45f) {
                rate = ShadingRate::Rate1x1;
                ++stats_.tiles1x1;
                weightedFragmentCost += 1.0;
            } else if (gx > gy * 1.65f && gx > 0.022f) {
                rate = ShadingRate::Rate1x2;
                ++stats_.tiles1x2_2x1;
                weightedFragmentCost += 0.5;
            } else if (gy > gx * 1.65f && gy > 0.022f) {
                rate = ShadingRate::Rate2x1;
                ++stats_.tiles1x2_2x1;
                weightedFragmentCost += 0.5;
            } else if (gTotal > 0.014f || maxDepthDelta > 0.12f) {
                rate = ShadingRate::Rate2x2;
                ++stats_.tiles2x2;
                weightedFragmentCost += 0.25;
            } else {
                rate = ShadingRate::Rate4x4;
                ++stats_.tiles4x4;
                weightedFragmentCost += 0.0625;
            }
            tileRates_[static_cast<std::size_t>(ty) * stats_.tileGridW + tx] = rate;
        }
    }

    stats_.savedFragmentPercent = (fullCost > 0.0)
        ? static_cast<float>((1.0 - weightedFragmentCost / fullCost) * 100.0)
        : 0.0f;
}

ShadingRate VariableRateShadingImage::tileRate(std::uint32_t tileX, std::uint32_t tileY) const noexcept {
    if (tileRates_.empty() || tileX >= stats_.tileGridW || tileY >= stats_.tileGridH) {
        return ShadingRate::Rate1x1;
    }
    return tileRates_[static_cast<std::size_t>(tileY) * stats_.tileGridW + tileX];
}

void VariableRateShadingImage::compositeHeatmapOverlay(
    std::uint8_t* rgba8Pixels, std::uint32_t width, std::uint32_t height, float opacity) const noexcept {
    if (rgba8Pixels == nullptr || tileRates_.empty()) return;

    for (std::uint32_t y = 0u; y < height; ++y) {
        const std::uint32_t ty = std::min(stats_.tileGridH - 1u, y / kTileSize);
        const bool gridBorderY = (y % kTileSize == 0u);
        for (std::uint32_t x = 0u; x < width; ++x) {
            const std::uint32_t tx = std::min(stats_.tileGridW - 1u, x / kTileSize);
            const bool gridBorder = gridBorderY || (x % kTileSize == 0u);
            const ShadingRate r = tileRates_[static_cast<std::size_t>(ty) * stats_.tileGridW + tx];

            Vec3 tint{0.25f, 0.98f, 0.52f}; // 1x1 Emerald Green (Full Hero Rate)
            if (r == ShadingRate::Rate1x2 || r == ShadingRate::Rate2x1) tint = {0.35f, 0.88f, 1.00f}; // Cyan
            else if (r == ShadingRate::Rate2x2) tint = {1.00f, 0.86f, 0.30f};                         // Amber
            else if (r == ShadingRate::Rate4x4) tint = {0.98f, 0.36f, 0.72f};                         // Magenta (1/16x)

            const float a = gridBorder ? std::min(0.75f, opacity * 1.9f) : opacity;
            const std::size_t off = (static_cast<std::size_t>(y) * width + x) * 4u;
            rgba8Pixels[off + 0u] = static_cast<std::uint8_t>(std::clamp(
                static_cast<float>(rgba8Pixels[off + 0u]) * (1.0f - a) + tint.x * 255.0f * a, 0.0f, 255.0f));
            rgba8Pixels[off + 1u] = static_cast<std::uint8_t>(std::clamp(
                static_cast<float>(rgba8Pixels[off + 1u]) * (1.0f - a) + tint.y * 255.0f * a, 0.0f, 255.0f));
            rgba8Pixels[off + 2u] = static_cast<std::uint8_t>(std::clamp(
                static_cast<float>(rgba8Pixels[off + 2u]) * (1.0f - a) + tint.z * 255.0f * a, 0.0f, 255.0f));
        }
    }
}

// ============================================================================
// 6. VirtualTextureSystem (16K x 16K Page Table + Feedback + LRU Physical Cache)
// ============================================================================
VirtualTextureSystem::VirtualTextureSystem(std::uint32_t maxPhysicalPages)
    : capacity_(std::max(4u, maxPhysicalPages)) {
    physicalAtlas_.resize(capacity_);
    // Always pin the coarsest root fallback page (mip 7: 1x1 page covering the entire 16K virtual space)
    VirtualTexturePageId rootPage{0u, 0u, static_cast<std::uint8_t>(kMipCount - 1u)};
    std::vector<std::uint8_t> rootPixels;
    synthesizeProceduralShrineTile(rootPage, rootPixels);
    installPageInSlot(0u, rootPage, std::move(rootPixels));
    physicalAtlas_[0].lastUsedTick = UINT64_MAX; // Root fallback page is permanently pinned!
}

void VirtualTextureSystem::synthesizeProceduralShrineTile(
    VirtualTexturePageId id, std::vector<std::uint8_t>& outRgba) {
    outRgba.resize(static_cast<std::size_t>(kPageSizeTexels) * kPageSizeTexels * 4u);
    const std::uint32_t pagesPerAxis = std::max(1u, (kVirtualSizeTexels / kPageSizeTexels) >> id.mip);
    const float invPages = 1.0f / static_cast<float>(pagesPerAxis);

    for (std::uint32_t py = 0u; py < kPageSizeTexels; ++py) {
        for (std::uint32_t px = 0u; px < kPageSizeTexels; ++px) {
            const float u = (static_cast<float>(id.pageX) + (static_cast<float>(px) + 0.5f) / kPageSizeTexels) * invPages;
            const float v = (static_cast<float>(id.pageY) + (static_cast<float>(py) + 0.5f) / kPageSizeTexels) * invPages;

            // Intricate shrine stone paver + blossom petal inlay pattern
            const float tileU = std::abs( std::fmod(u * 64.0f, 1.0f) - 0.5f ) * 2.0f;
            const float tileV = std::abs( std::fmod(v * 64.0f, 1.0f) - 0.5f ) * 2.0f;
            const float mortar = smoothstep(0.86f, 0.97f, std::max(tileU, tileV));
            const float blossom = 0.5f + 0.5f * std::sin(u * 125.66f) * std::cos(v * 125.66f);

            const Vec3 stoneBase = lerp(Vec3{0.44f, 0.40f, 0.52f}, Vec3{0.78f, 0.56f, 0.68f}, blossom * 0.35f);
            const Vec3 col = lerp(stoneBase, Vec3{0.20f, 0.16f, 0.26f}, mortar);

            const std::size_t off = (static_cast<std::size_t>(py) * kPageSizeTexels + px) * 4u;
            outRgba[off + 0u] = static_cast<std::uint8_t>(std::clamp(col.x * 255.0f, 0.0f, 255.0f));
            outRgba[off + 1u] = static_cast<std::uint8_t>(std::clamp(col.y * 255.0f, 0.0f, 255.0f));
            outRgba[off + 2u] = static_cast<std::uint8_t>(std::clamp(col.z * 255.0f, 0.0f, 255.0f));
            outRgba[off + 3u] = 255u;
        }
    }
}

void VirtualTextureSystem::installPageInSlot(
    std::uint32_t slotIdx, VirtualTexturePageId id, std::vector<std::uint8_t>&& pixels) {
    PhysicalSlot& slot = physicalAtlas_[slotIdx];
    if (slot.occupied) {
        pageTable_.erase(packKey(slot.page));
        ++evictedTotal_;
    }
    slot.occupied = true;
    slot.page = id;
    slot.lastUsedTick = ++tickCounter_;
    slot.rgbaPixels = std::move(pixels);
    pageTable_[packKey(id)] = slotIdx;
    ++streamedTotal_;
}

void VirtualTextureSystem::recordFeedback(float u, float v, float footprintTexels) {
    const float uw = u - std::floor(u);
    const float vw = v - std::floor(v);
    const int rawMip = static_cast<int>(std::floor(std::log2(std::max(1.0f, footprintTexels))));
    const auto mip = static_cast<std::uint8_t>(std::clamp(rawMip, 0, static_cast<int>(kMipCount) - 1));
    const std::uint32_t pagesPerAxis = std::max(1u, (kVirtualSizeTexels / kPageSizeTexels) >> mip);
    const auto px = static_cast<std::uint16_t>(std::min<std::uint32_t>(pagesPerAxis - 1u, static_cast<std::uint32_t>(uw * pagesPerAxis)));
    const auto py = static_cast<std::uint16_t>(std::min<std::uint32_t>(pagesPerAxis - 1u, static_cast<std::uint32_t>(vw * pagesPerAxis)));

    const std::uint32_t key = packKey({px, py, mip});
    auto it = pageTable_.find(key);
    if (it != pageTable_.end()) {
        PhysicalSlot& s = physicalAtlas_[it->second];
        if (s.lastUsedTick != UINT64_MAX) s.lastUsedTick = ++tickCounter_;
        return;
    }
    if (std::find(pendingFeedbackKeys_.begin(), pendingFeedbackKeys_.end(), key) == pendingFeedbackKeys_.end()) {
        pendingFeedbackKeys_.push_back(key);
    }
}

std::uint32_t VirtualTextureSystem::updateStreaming(std::uint32_t maxUploadsThisFrame, JobSystem& jobSystem) {
    if (pendingFeedbackKeys_.empty() || maxUploadsThisFrame == 0u) return 0u;

    // Sort so coarser mips stream first (preventing holes before fine mip 0 arrives!)
    std::sort(pendingFeedbackKeys_.begin(), pendingFeedbackKeys_.end(), std::greater<std::uint32_t>());
    const std::uint32_t batchCount = std::min<std::uint32_t>(
        maxUploadsThisFrame, static_cast<std::uint32_t>(pendingFeedbackKeys_.size()));

    std::vector<VirtualTexturePageId> pagesToGenerate(batchCount);
    std::vector<std::vector<std::uint8_t>> generatedPixels(batchCount);
    for (std::uint32_t i = 0u; i < batchCount; ++i) {
        const std::uint32_t key = pendingFeedbackKeys_[i];
        pagesToGenerate[i] = VirtualTexturePageId{
            static_cast<std::uint16_t>(key & 0x3FFFu),
            static_cast<std::uint16_t>((key >> 14u) & 0x3FFFu),
            static_cast<std::uint8_t>((key >> 28u) & 0x0Fu)};
    }
    pendingFeedbackKeys_.erase(pendingFeedbackKeys_.begin(),
                               pendingFeedbackKeys_.begin() + static_cast<std::ptrdiff_t>(batchCount));

    jobSystem.parallelFor(batchCount, 1u, [&](std::uint32_t i) {
        synthesizeProceduralShrineTile(pagesToGenerate[i], generatedPixels[i]);
    });

    for (std::uint32_t i = 0u; i < batchCount; ++i) {
        // Find free physical slot or LRU evictable slot (never evicting slot 0 root mip!)
        std::uint32_t targetSlot = 1u;
        bool foundFree = false;
        for (std::uint32_t s = 1u; s < capacity_; ++s) {
            if (!physicalAtlas_[s].occupied) {
                targetSlot = s;
                foundFree = true;
                break;
            }
        }
        if (!foundFree) {
            std::uint64_t oldest = UINT64_MAX;
            for (std::uint32_t s = 1u; s < capacity_; ++s) {
                if (physicalAtlas_[s].lastUsedTick < oldest) {
                    oldest = physicalAtlas_[s].lastUsedTick;
                    targetSlot = s;
                }
            }
        }
        installPageInSlot(targetSlot, pagesToGenerate[i], std::move(generatedPixels[i]));
    }
    return batchCount;
}

Vec3 VirtualTextureSystem::sampleVirtualTexture(
    float u, float v, std::uint8_t desiredMip, std::uint8_t* outSampledMip) noexcept {
    const float uw = u - std::floor(u);
    const float vw = v - std::floor(v);
    const std::uint8_t startMip = std::min<std::uint8_t>(desiredMip, static_cast<std::uint8_t>(kMipCount - 1u));

    for (std::uint8_t m = startMip; m < kMipCount; ++m) {
        const std::uint32_t pagesPerAxis = std::max(1u, (kVirtualSizeTexels / kPageSizeTexels) >> m);
        const float scaledU = uw * static_cast<float>(pagesPerAxis);
        const float scaledV = vw * static_cast<float>(pagesPerAxis);
        const auto pageX = static_cast<std::uint16_t>(std::min<std::uint32_t>(pagesPerAxis - 1u, static_cast<std::uint32_t>(scaledU)));
        const auto pageY = static_cast<std::uint16_t>(std::min<std::uint32_t>(pagesPerAxis - 1u, static_cast<std::uint32_t>(scaledV)));

        auto it = pageTable_.find(packKey({pageX, pageY, m}));
        if (it != pageTable_.end()) {
            PhysicalSlot& slot = physicalAtlas_[it->second];
            if (slot.lastUsedTick != UINT64_MAX) slot.lastUsedTick = ++tickCounter_;
            if (outSampledMip != nullptr) *outSampledMip = m;

            const float localU = scaledU - static_cast<float>(pageX);
            const float localV = scaledV - static_cast<float>(pageY);
            const int tx = std::clamp(static_cast<int>(localU * kPageSizeTexels), 0, static_cast<int>(kPageSizeTexels) - 1);
            const int ty = std::clamp(static_cast<int>(localV * kPageSizeTexels), 0, static_cast<int>(kPageSizeTexels) - 1);
            const std::size_t off = (static_cast<std::size_t>(ty) * kPageSizeTexels + static_cast<std::size_t>(tx)) * 4u;
            return {
                static_cast<float>(slot.rgbaPixels[off + 0u]) * (1.0f / 255.0f),
                static_cast<float>(slot.rgbaPixels[off + 1u]) * (1.0f / 255.0f),
                static_cast<float>(slot.rgbaPixels[off + 2u]) * (1.0f / 255.0f)};
        }
    }
    if (outSampledMip != nullptr) *outSampledMip = static_cast<std::uint8_t>(kMipCount - 1u);
    return {0.5f, 0.45f, 0.55f};
}

VirtualTextureTelemetry VirtualTextureSystem::telemetry() const noexcept {
    VirtualTextureTelemetry t{};
    t.residentPages = static_cast<std::uint32_t>(pageTable_.size());
    t.physicalCapacityPages = capacity_;
    t.streamedPagesTotal = streamedTotal_;
    t.evictedPagesTotal = evictedTotal_;
    t.pendingFeedbackRequests = static_cast<std::uint32_t>(pendingFeedbackKeys_.size());
    return t;
}

// ============================================================================
// 7. HDR10OutputEncoder (ITU-R BT.2020 + SMPTE ST.2084 PQ + A2B10G10R10)
// ============================================================================
Vec3 HDR10OutputEncoder::rec709ToRec2020(Vec3 c) noexcept {
    c.x = std::max(0.0f, c.x);
    c.y = std::max(0.0f, c.y);
    c.z = std::max(0.0f, c.z);
    return {
        0.6274040f * c.x + 0.3292820f * c.y + 0.0433136f * c.z,
        0.0690970f * c.x + 0.9195400f * c.y + 0.0113612f * c.z,
        0.0163916f * c.x + 0.0880132f * c.y + 0.8955950f * c.z};
}

Vec3 HDR10OutputEncoder::encodeST2084PQ(Vec3 nitsRec2020) noexcept {
    constexpr float m1 = 0.1593017578125f;
    constexpr float m2 = 78.84375f;
    constexpr float c1 = 0.8359375f;
    constexpr float c2 = 18.8515625f;
    constexpr float c3 = 18.6875f;

    auto pqChannel = [&](float nits) noexcept -> float {
        const float y = std::clamp(nits / 10000.0f, 0.0f, 1.0f);
        const float ym1 = std::pow(y, m1);
        return std::pow((c1 + c2 * ym1) / (1.0f + c3 * ym1), m2);
    };
    return {pqChannel(nitsRec2020.x), pqChannel(nitsRec2020.y), pqChannel(nitsRec2020.z)};
}

Vec3 HDR10OutputEncoder::decodeST2084PQ(Vec3 pqSignal01) noexcept {
    constexpr float m1 = 0.1593017578125f;
    constexpr float m2 = 78.84375f;
    constexpr float c1 = 0.8359375f;
    constexpr float c2 = 18.8515625f;
    constexpr float c3 = 18.6875f;

    auto invPq = [&](float e) noexcept -> float {
        const float vp = std::pow(std::clamp(e, 0.0f, 1.0f), 1.0f / m2);
        const float num = std::max(0.0f, vp - c1);
        const float den = std::max(1.0e-7f, c2 - c3 * vp);
        return std::pow(num / den, 1.0f / m1) * 10000.0f;
    };
    return {invPq(pqSignal01.x), invPq(pqSignal01.y), invPq(pqSignal01.z)};
}

std::uint32_t HDR10OutputEncoder::packHDR10_A2B10G10R10(
    Vec3 linearSceneRec709, float paperWhiteNits, float peakLuminanceNits) noexcept {
    // Soft-knee shoulder rolloff toward peakLuminanceNits before PQ quantization
    const Vec3 rec2020 = rec709ToRec2020(linearSceneRec709);
    auto rollNits = [&](float ch) noexcept -> float {
        const float nits = std::max(0.0f, ch * paperWhiteNits);
        return (peakLuminanceNits * nits) / (peakLuminanceNits + nits * 0.35f);
    };
    const Vec3 pq = encodeST2084PQ({rollNits(rec2020.x), rollNits(rec2020.y), rollNits(rec2020.z)});
    const auto r10 = static_cast<std::uint32_t>(std::clamp(std::lround(pq.x * 1023.0f), 0L, 1023L));
    const auto g10 = static_cast<std::uint32_t>(std::clamp(std::lround(pq.y * 1023.0f), 0L, 1023L));
    const auto b10 = static_cast<std::uint32_t>(std::clamp(std::lround(pq.z * 1023.0f), 0L, 1023L));
    return (3u << 30u) | (b10 << 20u) | (g10 << 10u) | r10;
}

Vec3 HDR10OutputEncoder::falseColorNitHeatmap(float nits) noexcept {
    // ITU-R BT.2408 HDR10 false-color monitor scope:
    //  0..100 nits (SDR range) -> Deep Blue / Cool Teal
    //  100..203 nits (Paper White) -> Crisp Emerald / Neutral White
    //  203..600 nits (HDR Speculars) -> Golden Amber
    //  600..1000+ nits (Peak Spirit Blade / Sun Highlights) -> Hot Sakura Magenta-White!
    if (nits <= 100.0f) {
        return lerp(Vec3{0.08f, 0.14f, 0.42f}, Vec3{0.18f, 0.72f, 0.86f}, saturate(nits / 100.0f));
    }
    if (nits <= 203.0f) {
        return lerp(Vec3{0.18f, 0.72f, 0.86f}, Vec3{0.42f, 0.96f, 0.58f}, saturate((nits - 100.0f) / 103.0f));
    }
    if (nits <= 600.0f) {
        return lerp(Vec3{0.42f, 0.96f, 0.58f}, Vec3{1.00f, 0.78f, 0.24f}, saturate((nits - 203.0f) / 397.0f));
    }
    return lerp(Vec3{1.00f, 0.78f, 0.24f}, Vec3{1.00f, 0.36f, 0.78f}, saturate((nits - 600.0f) / 400.0f));
}

} // namespace sakura
