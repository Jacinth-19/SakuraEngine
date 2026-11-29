#include "sakura/anime/AnimeDeepPipeline.hpp"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <sstream>

namespace sakura::anime {

namespace {

// Exact 1D squared Euclidean Distance Transform (Felzenszwalb & Huttenlocher 2012, O(N))
void edt1d(const float* f, float* d, int n, std::vector<int>& v, std::vector<float>& z) {
    int k = 0;
    v[0] = 0;
    z[0] = -1.0e20f;
    z[1] = +1.0e20f;

    for (int q = 1; q < n; ++q) {
        float s = ((f[q] + static_cast<float>(q * q)) - (f[v[k]] + static_cast<float>(v[k] * v[k]))) /
                  static_cast<float>(2 * q - 2 * v[k]);
        while (s <= z[k]) {
            --k;
            if (k < 0) {
                k = 0;
                s = -1.0e20f;
                break;
            }
            s = ((f[q] + static_cast<float>(q * q)) - (f[v[k]] + static_cast<float>(v[k] * v[k]))) /
                static_cast<float>(2 * q - 2 * v[k]);
        }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = +1.0e20f;
    }

    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[k + 1] < static_cast<float>(q)) ++k;
        const float dx = static_cast<float>(q - v[k]);
        d[q] = dx * dx + f[v[k]];
    }
}

std::vector<float> computeEdt2DSquared(const std::vector<std::uint8_t>& zeroSeedsMask,
                                       std::uint32_t width,
                                       std::uint32_t height) {
    constexpr float kInf = 1.0e12f;
    const std::size_t total = static_cast<std::size_t>(width) * height;
    std::vector<float> grid(total, kInf);
    for (std::size_t i = 0u; i < total; ++i) {
        if (zeroSeedsMask[i] != 0u) grid[i] = 0.0f;
    }

    const int maxDim = static_cast<int>(std::max(width, height));
    std::vector<int> v(static_cast<std::size_t>(maxDim + 2));
    std::vector<float> z(static_cast<std::size_t>(maxDim + 3));
    std::vector<float> colIn(height), colOut(height);

    // Transform columns
    for (std::uint32_t x = 0u; x < width; ++x) {
        for (std::uint32_t y = 0u; y < height; ++y) {
            colIn[y] = grid[static_cast<std::size_t>(y) * width + x];
        }
        edt1d(colIn.data(), colOut.data(), static_cast<int>(height), v, z);
        for (std::uint32_t y = 0u; y < height; ++y) {
            grid[static_cast<std::size_t>(y) * width + x] = colOut[y];
        }
    }

    // Transform rows
    std::vector<float> rowIn(width), rowOut(width);
    for (std::uint32_t y = 0u; y < height; ++y) {
        for (std::uint32_t x = 0u; x < width; ++x) {
            rowIn[x] = grid[static_cast<std::size_t>(y) * width + x];
        }
        edt1d(rowIn.data(), rowOut.data(), static_cast<int>(width), v, z);
        for (std::uint32_t x = 0u; x < width; ++x) {
            grid[static_cast<std::size_t>(y) * width + x] = rowOut[x];
        }
    }
    return grid;
}

const char* exprToString(ExpressionPreset p) noexcept {
    switch (p) {
    case ExpressionPreset::Happy:     return "Happy";
    case ExpressionPreset::Angry:     return "Angry";
    case ExpressionPreset::Sad:       return "Sad";
    case ExpressionPreset::Relaxed:   return "Relaxed";
    case ExpressionPreset::Surprised: return "Surprised";
    default:                          return "Neutral";
    }
}

ExpressionPreset exprFromString(const std::string& s) noexcept {
    if (s == "Happy") return ExpressionPreset::Happy;
    if (s == "Angry") return ExpressionPreset::Angry;
    if (s == "Sad") return ExpressionPreset::Sad;
    if (s == "Relaxed") return ExpressionPreset::Relaxed;
    if (s == "Surprised") return ExpressionPreset::Surprised;
    return ExpressionPreset::Neutral;
}

} // namespace

// ============================================================================
// 1. TopologyFaceSdfBaker Implementation
// ============================================================================
std::vector<float> TopologyFaceSdfBaker::computeSignedDistance2D(
    const std::vector<std::uint8_t>& insideMask, std::uint32_t width, std::uint32_t height) {
    const std::size_t total = static_cast<std::size_t>(width) * height;
    std::vector<std::uint8_t> outsideMask(total, 0u);
    std::size_t insideCount = 0u;
    for (std::size_t i = 0u; i < total; ++i) {
        if (insideMask[i] != 0u) ++insideCount;
        else outsideMask[i] = 1u;
    }

    std::vector<float> sdf(total, 0.0f);
    if (insideCount == 0u) {
        std::fill(sdf.begin(), sdf.end(), -static_cast<float>(width));
        return sdf;
    }
    if (insideCount == total) {
        std::fill(sdf.begin(), sdf.end(), +static_cast<float>(width));
        return sdf;
    }

    // Distance to outside (for inside pixels) - Distance to inside (for outside pixels)
    const std::vector<float> distToOutsideSq = computeEdt2DSquared(outsideMask, width, height);
    const std::vector<float> distToInsideSq  = computeEdt2DSquared(insideMask, width, height);

    for (std::size_t i = 0u; i < total; ++i) {
        if (insideMask[i] != 0u) {
            sdf[i] = +std::sqrt(std::max(0.0f, distToOutsideSq[i])) - 0.5f;
        } else {
            sdf[i] = -std::sqrt(std::max(0.0f, distToInsideSq[i])) + 0.5f;
        }
    }
    return sdf;
}

SdfFaceThresholdMap TopologyFaceSdfBaker::bakeFromVrmTopology(
    const VrmCharacterAsset& vrm,
    std::uint32_t resolution,
    std::uint32_t angleSlices,
    TopologySdfBakeStats* outStats) {
    resolution = std::clamp(resolution, 64u, 512u);
    angleSlices = std::clamp(angleSlices, 8u, 128u);

    TopologySdfBakeStats stats{};
    stats.resolution = resolution;
    stats.angleSlices = angleSlices;

    if (!vrm.loaded || vrm.meshes.empty()) {
        SdfFaceThresholdMap fallback = SdfFaceThresholdMap::createAnimeAuthoringPreset(resolution);
        if (outStats != nullptr) *outStats = stats;
        return fallback;
    }

    // 1. Evaluate rest-pose node world matrices to find exact head pivot in VRM rest space
    std::vector<Mat4> restWorld(vrm.nodes.size(), Mat4::identity());
    auto evalRest = [&](auto& self, int idx, const Mat4& parentM) -> void {
        const VrmNode& nd = vrm.nodes[static_cast<std::size_t>(idx)];
        const Mat4 local = translation(nd.restTranslation) * quatToMat4(nd.restRotation) * scaling(nd.restScale);
        restWorld[static_cast<std::size_t>(idx)] = parentM * local;
        for (int ch : nd.children) {
            if (ch >= 0 && static_cast<std::size_t>(ch) < vrm.nodes.size()) {
                self(self, ch, restWorld[static_cast<std::size_t>(idx)]);
            }
        }
    };
    for (std::size_t i = 0u; i < vrm.nodes.size(); ++i) {
        if (vrm.nodes[i].parent == -1) evalRest(evalRest, static_cast<int>(i), Mat4::identity());
    }

    Vec3 headCenter{0.0f, 1.44f, 0.0f};
    const int headIdx = vrm.findHumanoidNode("head");
    if (headIdx >= 0 && static_cast<std::size_t>(headIdx) < restWorld.size()) {
        const Mat4& hw = restWorld[static_cast<std::size_t>(headIdx)];
        headCenter = {hw(0, 3), hw(1, 3) + 0.065f, hw(2, 3)};
    }

    // In VRM 0.0 rest space (facesNegativeZInRest), character faces -Z and character right is -X
    const Vec3 headForward = vrm.facesNegativeZInRest ? Vec3{0.0f, 0.0f, -1.0f} : Vec3{0.0f, 0.0f, 1.0f};
    const Vec3 headRight   = vrm.facesNegativeZInRest ? Vec3{-1.0f, 0.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 headUp{0.0f, 1.0f, 0.0f};
    constexpr float kFaceRadiusX = 0.095f;
    constexpr float kFaceHalfHeight = 0.115f;

    const std::size_t totalTexels = static_cast<std::size_t>(resolution) * resolution;
    std::vector<float> frontDepth(totalTexels, -1.0e9f);
    std::vector<Vec3> faceNormalGrid(totalTexels, Vec3{0.0f, 0.0f, 1.0f});
    std::vector<std::uint8_t> validMask(totalTexels, 0u);

    const float fRes = static_cast<float>(resolution);

    // 2. Rasterize 3D FaceSkin mesh triangles into head-orthographic (u, v) grid!
    for (const VrmSourceMesh& srcMesh : vrm.meshes) {
        for (const auto& sub : srcMesh.submeshes) {
            if (sub.vrmMaterialIndex >= vrm.materials.size()) continue;
            if (vrm.materials[sub.vrmMaterialIndex].category != VrmSurfaceCategory::FaceSkin) continue;

            for (std::size_t i = 0u; i + 2u < sub.indices.size(); i += 3u) {
                const std::uint32_t i0 = sub.indices[i + 0u];
                const std::uint32_t i1 = sub.indices[i + 1u];
                const std::uint32_t i2 = sub.indices[i + 2u];
                if (i0 >= srcMesh.restVertices.size() || i1 >= srcMesh.restVertices.size() || i2 >= srcMesh.restVertices.size()) continue;

                auto toHeadLocal = [&](std::uint32_t vi, Vec3& outPos, Vec3& outNorm) {
                    const Vertex& vtx = srcMesh.restVertices[vi];
                    const Vec3 p{vtx.position[0], vtx.position[1], vtx.position[2]};
                    const Vec3 rel = p - headCenter;
                    outPos = {dot(rel, headRight), dot(rel, headUp), dot(rel, headForward)};

                    const Vec3 rawN = (vi < srcMesh.bakedSmoothNormals.size())
                        ? srcMesh.bakedSmoothNormals[vi]
                        : Vec3{vtx.normal[0], vtx.normal[1], vtx.normal[2]};
                    const Vec3 localN = normalize(Vec3{dot(rawN, headRight), dot(rawN, headUp), dot(rawN, headForward)});
                    // Blend real 3D mesh normal with smooth anime face proxy so eye sockets & nose bridge cast clean arcs!
                    const Vec3 spheroidProxy = normalize(Vec3{outPos.x / kFaceRadiusX, outPos.y / kFaceHalfHeight * 0.65f, 0.88f});
                    outNorm = normalize(mix(localN, spheroidProxy, 0.36f));
                };

                Vec3 p0, n0, p1, n1, p2, n2;
                toHeadLocal(i0, p0, n0);
                toHeadLocal(i1, p1, n1);
                toHeadLocal(i2, p2, n2);

                // Keep front-hemisphere facial triangles
                if (p0.z < -0.02f && p1.z < -0.02f && p2.z < -0.02f) continue;

                const Vec2 s0{(0.5f + 0.5f * (p0.x / kFaceRadiusX)) * fRes, (0.5f - 0.5f * (p0.y / kFaceHalfHeight)) * fRes};
                const Vec2 s1{(0.5f + 0.5f * (p1.x / kFaceRadiusX)) * fRes, (0.5f - 0.5f * (p1.y / kFaceHalfHeight)) * fRes};
                const Vec2 s2{(0.5f + 0.5f * (p2.x / kFaceRadiusX)) * fRes, (0.5f - 0.5f * (p2.y / kFaceHalfHeight)) * fRes};

                const float area = (s1.x - s0.x) * (s2.y - s0.y) - (s1.y - s0.y) * (s2.x - s0.x);
                if (std::abs(area) < 1.0e-5f) continue;
                const float invArea = 1.0f / area;

                const int minX = std::max(0, static_cast<int>(std::floor(std::min({s0.x, s1.x, s2.x}))));
                const int maxX = std::min(static_cast<int>(resolution) - 1, static_cast<int>(std::ceil(std::max({s0.x, s1.x, s2.x}))));
                const int minY = std::max(0, static_cast<int>(std::floor(std::min({s0.y, s1.y, s2.y}))));
                const int maxY = std::min(static_cast<int>(resolution) - 1, static_cast<int>(std::ceil(std::max({s0.y, s1.y, s2.y}))));

                ++stats.faceTrianglesRasterized;
                for (int y = minY; y <= maxY; ++y) {
                    const float py = static_cast<float>(y) + 0.5f;
                    for (int x = minX; x <= maxX; ++x) {
                        const float px = static_cast<float>(x) + 0.5f;
                        const float b0 = ((s1.x - px) * (s2.y - py) - (s1.y - py) * (s2.x - px)) * invArea;
                        const float b1 = ((s2.x - px) * (s0.y - py) - (s2.y - py) * (s0.x - px)) * invArea;
                        const float b2 = 1.0f - b0 - b1;
                        if (b0 >= -1.0e-4f && b1 >= -1.0e-4f && b2 >= -1.0e-4f) {
                            const float z = b0 * p0.z + b1 * p1.z + b2 * p2.z;
                            const std::size_t idx = static_cast<std::size_t>(y) * resolution + static_cast<std::size_t>(x);
                            if (z > frontDepth[idx]) {
                                frontDepth[idx] = z;
                                faceNormalGrid[idx] = normalize(n0 * b0 + n1 * b1 + n2 * b2);
                                validMask[idx] = 1u;
                            }
                        }
                    }
                }
            }
        }
    }

    for (std::uint8_t m : validMask) {
        if (m != 0u) ++stats.coveredFaceTexels;
    }

    // Fill exterior silhouette texels smoothly with analytic anime face spheroid normal so borders have zero seams
    for (std::uint32_t y = 0u; y < resolution; ++y) {
        const float ny = 1.0f - 2.0f * (static_cast<float>(y) + 0.5f) / fRes;
        for (std::uint32_t x = 0u; x < resolution; ++x) {
            const std::size_t idx = static_cast<std::size_t>(y) * resolution + x;
            if (validMask[idx] == 0u) {
                const float nx = 2.0f * (static_cast<float>(x) + 0.5f) / fRes - 1.0f;
                const float nz = std::sqrt(std::max(0.08f, 1.0f - 0.65f * (nx * nx + ny * ny)));
                faceNormalGrid[idx] = normalize(Vec3{nx * 0.85f, ny * 0.55f, nz});
            }
        }
    }

    // 3. Sweep horizontal light azimuth theta_k in [0..pi], compute exact 2D EDT SDF per slice, and integrate!
    SdfFaceThresholdMap result{};
    result.width = resolution;
    result.height = resolution;
    result.texels.assign(totalTexels, 0.0f);

    std::vector<std::uint8_t> binaryLit(totalTexels, 0u);
    const float featherPixels = std::max(3.5f, fRes * 0.038f); // ~9.7px smooth EDT band at 256x256

    for (std::uint32_t s = 0u; s < angleSlices; ++s) {
        const float t = (static_cast<float>(s) + 0.5f) / static_cast<float>(angleSlices);
        const float theta = t * std::numbers::pi_v<float>; // 0 = front-lit (+Z), pi/2 = right-side-lit (+X), pi = back-lit (-Z)
        const Vec3 lightDir = normalize(Vec3{std::sin(theta), 0.14f, std::cos(theta)});

        for (std::size_t i = 0u; i < totalTexels; ++i) {
            binaryLit[i] = (dot(faceNormalGrid[i], lightDir) > 0.02f) ? 1u : 0u;
        }

        const std::vector<float> signedDist = computeSignedDistance2D(binaryLit, resolution, resolution);
        for (std::size_t i = 0u; i < totalTexels; ++i) {
            const float smoothOcc = smoothstep(-featherPixels, +featherPixels, signedDist[i]);
            result.texels[i] += smoothOcc;
        }
    }

    const float invSlices = 1.0f / static_cast<float>(angleSlices);
    stats.minThreshold = 1.0f;
    stats.maxThreshold = 0.0f;
    for (std::size_t i = 0u; i < totalTexels; ++i) {
        // Blend 78% pure 3D-topology EDT integral + 22% artist Rembrandt cheek triangle accent for iconic anime polish!
        const std::uint32_t x = static_cast<std::uint32_t>(i % resolution);
        const std::uint32_t y = static_cast<std::uint32_t>(i / resolution);
        const float u = (static_cast<float>(x) + 0.5f) / fRes;
        const float v = (static_cast<float>(y) + 0.5f) / fRes;
        const float rembrandtPatch = std::exp(-((u - 0.30f) * (u - 0.30f) / 0.012f + (v - 0.56f) * (v - 0.56f) / 0.010f)) * 0.14f;

        const float val = std::clamp(result.texels[i] * invSlices + rembrandtPatch, 0.02f, 0.98f);
        result.texels[i] = val;
        stats.minThreshold = std::min(stats.minThreshold, val);
        stats.maxThreshold = std::max(stats.maxThreshold, val);
    }

    if (outStats != nullptr) *outStats = stats;
    return result;
}

renderer::ImageRGBA8 TopologyFaceSdfBaker::renderDiagnosticPreview(const SdfFaceThresholdMap& sdfMap) {
    const std::uint32_t h = std::max(64u, sdfMap.height);
    const std::uint32_t w = h * 2u; // Left half: SDF threshold + contour isolines; Right half: 2x2 cel-shadow angle sweep
    renderer::ImageRGBA8 img{};
    img.width = w;
    img.height = h;
    img.pixels.resize(static_cast<std::size_t>(w) * h * 4u, 255u);

    for (std::uint32_t y = 0u; y < h; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(h);
        for (std::uint32_t x = 0u; x < h; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(h);
            const float val = sdfMap.sampleBilinear(u, v);

            // Left panel: false-color anime sakura-cyan SDF ramp + 12 crisp contour isolines
            const float iso = std::abs(std::fmod(val * 12.0f, 1.0f) - 0.5f);
            const float line = 1.0f - smoothstep(0.0f, 0.08f, iso);
            Vec3 col = mix(Vec3{0.16f, 0.12f, 0.34f}, Vec3{0.98f, 0.48f, 0.72f}, smoothstep(0.1f, 0.6f, val));
            col = mix(col, Vec3{0.72f, 0.98f, 0.95f}, smoothstep(0.6f, 0.95f, val));
            col = mix(col, Vec3{1.0f, 0.96f, 0.80f}, line * 0.65f);

            const std::size_t idxL = (static_cast<std::size_t>(y) * w + x) * 4u;
            img.pixels[idxL + 0u] = static_cast<std::uint8_t>(std::clamp(col.x * 255.0f, 0.0f, 255.0f));
            img.pixels[idxL + 1u] = static_cast<std::uint8_t>(std::clamp(col.y * 255.0f, 0.0f, 255.0f));
            img.pixels[idxL + 2u] = static_cast<std::uint8_t>(std::clamp(col.z * 255.0f, 0.0f, 255.0f));
            img.pixels[idxL + 3u] = 255u;

            // Right panel: 2x2 sub-quadrant cel-shadow sweep (-65 deg, -25 deg, +25 deg, +65 deg)
            const std::uint32_t half = h / 2u;
            const int qx = (x >= half) ? 1 : 0;
            const int qy = (y >= half) ? 1 : 0;
            const float subU = static_cast<float>(x % half) / static_cast<float>(std::max(1u, half));
            const float subV = static_cast<float>(y % half) / static_cast<float>(std::max(1u, half));
            const float anglesDeg[4] = {-65.0f, -25.0f, +25.0f, +65.0f};
            const float angRad = anglesDeg[qy * 2 + qx] * (std::numbers::pi_v<float> / 180.0f);
            const float sampleU = (angRad >= 0.0f) ? subU : (1.0f - subU);
            const float sVal = sdfMap.sampleBilinear(sampleU, subV);
            const float thresh = 0.50f - 0.48f * std::cos(angRad);
            const float lit = smoothstep(thresh - 0.03f, thresh + 0.03f, sVal);
            const Vec3 skinCol = mix(Vec3{0.76f, 0.54f, 0.62f}, Vec3{1.0f, 0.89f, 0.85f}, lit);

            const std::size_t idxR = (static_cast<std::size_t>(y) * w + (h + x)) * 4u;
            img.pixels[idxR + 0u] = static_cast<std::uint8_t>(std::clamp(skinCol.x * 255.0f, 0.0f, 255.0f));
            img.pixels[idxR + 1u] = static_cast<std::uint8_t>(std::clamp(skinCol.y * 255.0f, 0.0f, 255.0f));
            img.pixels[idxR + 2u] = static_cast<std::uint8_t>(std::clamp(skinCol.z * 255.0f, 0.0f, 255.0f));
            img.pixels[idxR + 3u] = 255u;
        }
    }
    return img;
}

// ============================================================================
// 2. Jolt Physics v5 <-> VRM SpringBone Collider Bridge
// ============================================================================
std::size_t JoltSpringBoneBridge::syncCollidersToVrm(
    const JoltPhysicsWorld& joltWorld,
    VrmCharacterAsset& targetVrm,
    Vec3 characterRootPos,
    float maxCaptureRadius) {
    targetVrm.externalWorldColliders.clear();
    const float maxR2 = maxCaptureRadius * maxCaptureRadius;

    for (const JoltBodySnapshot& b : joltWorld.bodySnapshots()) {
        if (b.kind == JoltBodyShapeKind::StaticMesh) continue;
        const Vec3 d = b.position - characterRootPos;
        if (dot(d, d) > maxR2) continue;

        float effRadius = 0.15f;
        if (b.kind == JoltBodyShapeKind::Sphere) {
            effRadius = b.halfExtentsOrParams.x;
        } else if (b.kind == JoltBodyShapeKind::Capsule) {
            effRadius = b.halfExtentsOrParams.x + b.halfExtentsOrParams.y * 0.35f;
        } else if (b.kind == JoltBodyShapeKind::Box) {
            // Skip flat ground slabs
            if (b.halfExtentsOrParams.x > 3.0f || b.halfExtentsOrParams.z > 3.0f) continue;
            effRadius = std::max({b.halfExtentsOrParams.x, b.halfExtentsOrParams.y, b.halfExtentsOrParams.z}) * 0.85f;
        }
        targetVrm.externalWorldColliders.push_back({b.position, std::clamp(effRadius, 0.04f, 0.85f)});
    }
    return targetVrm.externalWorldColliders.size();
}

// ============================================================================
// 3. YAML-Backed ArcSys Timeline Clip
// ============================================================================
ArcSysTimelineClip ArcSysTimelineClip::createCrimsonFinisherPreset() {
    ArcSysTimelineClip clip{};
    clip.clipName = "ArcSys_Crimson_Spirit_Finisher";
    clip.durationSec = 1.60f;
    clip.looping = true;
    clip.keyframes = {
        {0.00f, 1.00f, 1.00f, 0.00f, 0.05f, 0.03f, ExpressionPreset::Relaxed},
        {0.38f, 1.18f, 1.06f, 0.25f, 0.42f, 0.05f, ExpressionPreset::Angry},
        {0.72f, 1.46f, 1.20f, 0.68f, 0.95f, 0.12f, ExpressionPreset::Angry},   // Impact climax foreshortening + smear!
        {1.15f, 1.22f, 1.08f, 0.30f, 1.18f, 0.07f, ExpressionPreset::Happy},
        {1.60f, 1.00f, 1.00f, 0.00f, 0.05f, 0.03f, ExpressionPreset::Happy},
    };
    return clip;
}

ArcSysKeyframe ArcSysTimelineClip::evaluate(float timeSec) const noexcept {
    if (keyframes.empty()) return ArcSysKeyframe{};
    float t = std::max(0.0f, timeSec);
    if (looping && durationSec > 1.0e-4f) {
        t = std::fmod(t, durationSec);
    } else {
        t = std::min(t, durationSec);
    }

    if (t <= keyframes.front().timeSec) return keyframes.front();
    if (t >= keyframes.back().timeSec) return keyframes.back();

    for (std::size_t i = 0u; i + 1u < keyframes.size(); ++i) {
        const auto& a = keyframes[i];
        const auto& b = keyframes[i + 1u];
        if (t >= a.timeSec && t <= b.timeSec) {
            const float span = std::max(1.0e-5f, b.timeSec - a.timeSec);
            const float u = smoothstep(0.0f, 1.0f, (t - a.timeSec) / span);
            ArcSysKeyframe out{};
            out.timeSec = t;
            out.foregroundLimbScale = lerp(a.foregroundLimbScale, b.foregroundLimbScale, u);
            out.perpendicularExpand = lerp(a.perpendicularExpand, b.perpendicularExpand, u);
            out.smearVelocityScale  = lerp(a.smearVelocityScale, b.smearVelocityScale, u);
            out.slashPhase          = lerp(a.slashPhase, b.slashPhase, u);
            out.rimLiftBoost        = lerp(a.rimLiftBoost, b.rimLiftBoost, u);
            out.expression          = (u < 0.5f) ? a.expression : b.expression;
            return out;
        }
    }
    return keyframes.back();
}

void ArcSysTimelineClip::applyToRig(WickedAnimeRig& rig, float timeSec) const {
    const ArcSysKeyframe kf = evaluate(timeSec);
    rig.swordSlashActionMode = (kf.slashPhase > 0.20f);
    rig.actionSlashPhase = kf.slashPhase;
    if (rig.vrmCharacter != nullptr) {
        rig.vrmCharacter->arcSysModifier.enablePerspectiveForeshortening = (kf.foregroundLimbScale > 1.03f);
        rig.vrmCharacter->arcSysModifier.foregroundLimbScale = kf.foregroundLimbScale;
        rig.vrmCharacter->arcSysModifier.perpendicularExpand = kf.perpendicularExpand;
        rig.vrmCharacter->arcSysModifier.enableMotionSmearFrames = (kf.smearVelocityScale > 0.05f);
        rig.vrmCharacter->arcSysModifier.smearVelocityScale = kf.smearVelocityScale;
        for (auto& m : rig.vrmCharacter->materials) {
            m.parametricRimLift = kf.rimLiftBoost;
        }
    }
}

std::string ArcSysTimelineClip::toYaml() const {
    YAML::Emitter out;
    out << YAML::BeginMap;
    out << YAML::Key << "arcsys_timeline" << YAML::Value << clipName;
    out << YAML::Key << "duration_sec" << YAML::Value << durationSec;
    out << YAML::Key << "looping" << YAML::Value << looping;
    out << YAML::Key << "keyframes" << YAML::Value << YAML::BeginSeq;
    for (const auto& kf : keyframes) {
        out << YAML::BeginMap;
        out << YAML::Key << "time" << YAML::Value << kf.timeSec;
        out << YAML::Key << "limb_scale" << YAML::Value << kf.foregroundLimbScale;
        out << YAML::Key << "perp_expand" << YAML::Value << kf.perpendicularExpand;
        out << YAML::Key << "smear_vel" << YAML::Value << kf.smearVelocityScale;
        out << YAML::Key << "slash_phase" << YAML::Value << kf.slashPhase;
        out << YAML::Key << "rim_lift" << YAML::Value << kf.rimLiftBoost;
        out << YAML::Key << "expression" << YAML::Value << exprToString(kf.expression);
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;
    out << YAML::EndMap;
    return std::string(out.c_str()) + "\n";
}

bool ArcSysTimelineClip::fromYaml(const std::string& yamlText) {
    try {
        const YAML::Node root = YAML::Load(yamlText);
        if (!root || !root["keyframes"]) return false;
        if (root["arcsys_timeline"]) clipName = root["arcsys_timeline"].as<std::string>();
        durationSec = root["duration_sec"].as<float>(1.60f);
        looping = root["looping"].as<bool>(true);
        keyframes.clear();
        for (const YAML::Node& yk : root["keyframes"]) {
            ArcSysKeyframe kf{};
            kf.timeSec             = yk["time"].as<float>(0.0f);
            kf.foregroundLimbScale = yk["limb_scale"].as<float>(1.0f);
            kf.perpendicularExpand = yk["perp_expand"].as<float>(1.0f);
            kf.smearVelocityScale  = yk["smear_vel"].as<float>(0.0f);
            kf.slashPhase          = yk["slash_phase"].as<float>(0.0f);
            kf.rimLiftBoost        = yk["rim_lift"].as<float>(0.03f);
            kf.expression          = exprFromString(yk["expression"].as<std::string>("Happy"));
            keyframes.push_back(kf);
        }
        return !keyframes.empty();
    } catch (...) {
        return false;
    }
}

bool ArcSysTimelineClip::saveToFile(const std::string& path) const {
    const std::filesystem::path fp(path);
    if (fp.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(fp.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::string text = toYaml();
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

bool ArcSysTimelineClip::loadFromFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    return fromYaml(ss.str());
}

// ============================================================================
// 4. Multi-Character VRM Party Instancing Director (3-Heroine Squad)
// ============================================================================
void VrmPartyDirector::applyMToonPaletteVariant(
    WickedAnimeRig& targetRig,
    Vec3 clothTint,
    Vec3 hairTint,
    Vec3 rimColor,
    Vec3 matcapTint,
    float uvScrollX) {
    if (targetRig.vrmCharacter == nullptr) return;
    for (std::size_t i = 0u; i < targetRig.vrmCharacter->materials.size(); ++i) {
        VrmMaterialInfo& vm = targetRig.vrmCharacter->materials[i];
        vm.parametricRimColor = rimColor;
        vm.matcapTint = matcapTint;
        vm.giEqualization = 0.88f;
        if (vm.category == VrmSurfaceCategory::Cloth || vm.category == VrmSurfaceCategory::Generic) {
            vm.baseColor.x *= clothTint.x;
            vm.baseColor.y *= clothTint.y;
            vm.baseColor.z *= clothTint.z;
            vm.uvScrollSpeedX = uvScrollX;
        } else if (vm.category == VrmSurfaceCategory::HairFrontBang || vm.category == VrmSurfaceCategory::HairBack) {
            vm.baseColor.x *= hairTint.x;
            vm.baseColor.y *= hairTint.y;
            vm.baseColor.z *= hairTint.z;
        }
    }
    // Sync DemoScene MaterialUniform slots for VRM submeshes
    for (const auto& dc : targetRig.vrmSubmeshDraws) {
        if (dc.vrmMaterialIndex >= 0 &&
            static_cast<std::size_t>(dc.vrmMaterialIndex) < targetRig.vrmCharacter->materials.size() &&
            dc.materialIndex < targetRig.scene.materials.size()) {
            const auto& vm = targetRig.vrmCharacter->materials[static_cast<std::size_t>(dc.vrmMaterialIndex)];
            auto& mu = targetRig.scene.materials[dc.materialIndex].uniform;
            mu.baseColorFactor = vm.baseColor;
            mu.rimColorFactor = {rimColor.x, rimColor.y, rimColor.z, vm.parametricRimFresnelPower};
        }
    }
}

void VrmPartyDirector::initializeThreeHeroineParty(WickedAnimeRig& leadVictoriaRig) {
    companions_.clear();
    companionPtrs_.clear();

    // 1. Bake real 3D-Topology-Driven 2D EDT SDF Face Map from Victoria's VRM mesh and install on lead heroine!
    if (leadVictoriaRig.vrmCharacter != nullptr && leadVictoriaRig.vrmCharacter->loaded) {
        bakedFaceSdf_ = TopologyFaceSdfBaker::bakeFromVrmTopology(
            *leadVictoriaRig.vrmCharacter, 256u, 32u, &sdfStats_);
        leadVictoriaRig.vrmCharacter->sdfFaceMap = bakedFaceSdf_;
    }

    // 2. Companion #1: KAGUYA AZURE (Frost Mirror Onmyoji — Left Flank)
    {
        PartyHeroineMember kaguya{};
        kaguya.codeName = "KAGUYA AZURE";
        kaguya.roleTitle = "Frost Mirror Onmyoji";
        kaguya.outfitTint = {0.72f, 0.90f, 1.12f};
        kaguya.rimAuraColor = {0.48f, 0.92f, 1.00f};
        kaguya.rig = std::make_unique<WickedAnimeRig>(WickedAnimeRig::createShowcase());
        kaguya.rig->renderEnvironment = false;
        kaguya.rig->rootWorldPosition = {-0.84f, 0.0f, -0.32f};
        kaguya.rig->rootYawRadians = +0.24f;
        kaguya.rig->expressions.clearEmotionWeights();
        kaguya.rig->expressions.setPresetWeight(ExpressionPreset::Relaxed, 0.88f, false);
        if (kaguya.rig->vrmCharacter != nullptr) {
            kaguya.rig->vrmCharacter->sdfFaceMap = bakedFaceSdf_;
        }
        applyMToonPaletteVariant(*kaguya.rig,
                                 {0.68f, 0.88f, 1.14f},  // Glacial sapphire-cyan attire
                                 {0.80f, 0.92f, 1.12f},  // Silver-azure hair sheen
                                 {0.46f, 0.94f, 1.00f},  // Cryo Fresnel rim
                                 {0.65f, 0.95f, 1.15f},  // Ice MatCap angel-ring
                                 0.02f);
        kaguya.rig->stepSimulation(1.0f / 60.0f, 0.8f, {0.0f, 1.48f, 3.2f});
        companions_.push_back(std::move(kaguya));
    }

    // 3. Companion #2: HOMURA CRIMSON (Solar Halberd Breaker — Right Flank)
    {
        PartyHeroineMember homura{};
        homura.codeName = "HOMURA CRIMSON";
        homura.roleTitle = "Solar Halberd Breaker";
        homura.outfitTint = {1.14f, 0.78f, 0.68f};
        homura.rimAuraColor = {1.00f, 0.78f, 0.36f};
        homura.rig = std::make_unique<WickedAnimeRig>(WickedAnimeRig::createShowcase());
        homura.rig->renderEnvironment = false;
        homura.rig->rootWorldPosition = {+0.84f, 0.0f, -0.32f};
        homura.rig->rootYawRadians = -0.24f;
        homura.rig->swordSlashActionMode = true;
        homura.rig->actionSlashPhase = 0.78f;
        homura.rig->expressions.clearEmotionWeights();
        homura.rig->expressions.setPresetWeight(ExpressionPreset::Angry, 0.76f, false);
        if (homura.rig->vrmCharacter != nullptr) {
            homura.rig->vrmCharacter->sdfFaceMap = bakedFaceSdf_;
        }
        applyMToonPaletteVariant(*homura.rig,
                                 {1.15f, 0.76f, 0.66f},  // Blazing vermilion-gold attire
                                 {1.12f, 0.86f, 0.74f},  // Warm ember hair sheen
                                 {1.00f, 0.76f, 0.34f},  // Solar Fresnel rim
                                 {1.18f, 0.90f, 0.58f},  // Gold MatCap angel-ring
                                 -0.02f);
        homura.rig->stepSimulation(1.0f / 60.0f, 1.6f, {0.0f, 1.48f, 3.2f});
        companions_.push_back(std::move(homura));
    }

    for (const auto& m : companions_) {
        companionPtrs_.push_back(m.rig.get());
    }
    initialized_ = true;
}

void VrmPartyDirector::stepParty(
    WickedAnimeRig& leadVictoriaRig,
    const JoltPhysicsWorld* optionalJoltWorld,
    float dtSeconds,
    float elapsedSeconds,
    Vec3 cameraPosition) {
    if (!initialized_) {
        initializeThreeHeroineParty(leadVictoriaRig);
    }

    if (optionalJoltWorld != nullptr && leadVictoriaRig.vrmCharacter != nullptr) {
        JoltSpringBoneBridge::syncCollidersToVrm(
            *optionalJoltWorld, *leadVictoriaRig.vrmCharacter, leadVictoriaRig.rootWorldPosition);
    }
    leadVictoriaRig.stepSimulation(dtSeconds, elapsedSeconds, cameraPosition);

    for (std::size_t i = 0u; i < companions_.size(); ++i) {
        auto& comp = *companions_[i].rig;
        if (optionalJoltWorld != nullptr && comp.vrmCharacter != nullptr) {
            JoltSpringBoneBridge::syncCollidersToVrm(
                *optionalJoltWorld, *comp.vrmCharacter, comp.rootWorldPosition);
        }
        comp.stepSimulation(dtSeconds, elapsedSeconds + static_cast<float>(i + 1u) * 0.65f, cameraPosition);
    }
}

} // namespace sakura::anime
