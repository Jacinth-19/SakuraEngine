#include "sakura/anime/HairCardsAndJiggle.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "sakura/renderer/SoftwareRenderer.hpp"

namespace sakura::anime {

const char* hairMassKindName(HairMassKind kind) noexcept {
    switch (kind) {
    case HairMassKind::Bangs:        return "Bangs";
    case HairMassKind::SideLock:     return "Side Lock";
    case HairMassKind::Ponytail:     return "Ponytail";
    case HairMassKind::TwinTail:     return "Twin Tail";
    case HairMassKind::LongBackHair: return "Long Back Hair";
    default:                         return "Hair";
    }
}

JiggleTuning jiggleTuningFor(HairMassKind kind) noexcept {
    JiggleTuning t{};
    switch (kind) {
    case HairMassKind::Bangs:
        t.stiffness = 120.0f; t.damping = 8.0f; t.gravity = 0.45f;
        t.maxSwingDegrees = 12.0f; t.restLengthMeters = 0.14f; t.inheritHeadMotion = 0.55f;
        break;
    case HairMassKind::SideLock:
        t.stiffness = 80.0f; t.damping = 7.0f; t.gravity = 0.8f;
        t.maxSwingDegrees = 22.0f; t.restLengthMeters = 0.26f; t.inheritHeadMotion = 0.8f;
        break;
    case HairMassKind::Ponytail:
        t.stiffness = 46.0f; t.damping = 5.0f; t.gravity = 1.25f;
        t.maxSwingDegrees = 38.0f; t.restLengthMeters = 0.46f; t.inheritHeadMotion = 1.0f;
        break;
    case HairMassKind::TwinTail:
        t.stiffness = 54.0f; t.damping = 5.4f; t.gravity = 1.1f;
        t.maxSwingDegrees = 34.0f; t.restLengthMeters = 0.38f; t.inheritHeadMotion = 0.95f;
        break;
    case HairMassKind::LongBackHair:
    default:
        t.stiffness = 40.0f; t.damping = 4.8f; t.gravity = 1.35f;
        t.maxSwingDegrees = 42.0f; t.restLengthMeters = 0.55f; t.inheritHeadMotion = 1.0f;
        break;
    }
    return t;
}

void JiggleBoneChain::initialize(const Vec3& rootWorld, const Vec3& restDirection) {
    tuning = jiggleTuningFor(kind);
    jointCount = std::clamp(jointCount, 2, 4);
    const Vec3 dir = normalize(restDirection);
    joints_.assign(static_cast<std::size_t>(jointCount), rootWorld);
    velocities_.assign(static_cast<std::size_t>(jointCount), Vec3{0.0f, 0.0f, 0.0f});
    const float segment = tuning.restLengthMeters / static_cast<float>(jointCount);
    for (int i = 0; i < jointCount; ++i) {
        joints_[static_cast<std::size_t>(i)] = rootWorld + dir * (segment * static_cast<float>(i + 1));
    }
    rootWorld_ = rootWorld;
    restTipWorld_ = joints_.back();
    lastRestDirection_ = dir;
    lastSwingDegrees_ = 0.0f;
    sleeping_ = false;
}

void JiggleBoneChain::simulate(float dtSeconds, const Vec3& rootWorld, const Vec3& restDirection,
                               const Vec3& headWorldVelocity, bool springsEnabled) {
    if (joints_.empty()) return;
    const Vec3 dir = normalize(restDirection);
    lastRestDirection_ = dir;
    const float dt = std::clamp(dtSeconds, 0.0f, 1.0f / 30.0f);

    const float segment = tuning.restLengthMeters / static_cast<float>(jointCount);
    rootWorld_ = rootWorld;
    restTipWorld_ = rootWorld + dir * tuning.restLengthMeters;

    if (!springsEnabled) {
        // Low tier: hair becomes rigid secondary motion (LOD1 behaviour), zero cost.
        for (int i = 0; i < jointCount; ++i) {
            joints_[static_cast<std::size_t>(i)] = rootWorld + dir * (segment * static_cast<float>(i + 1));
            velocities_[static_cast<std::size_t>(i)] = Vec3{0.0f, 0.0f, 0.0f};
        }
        lastSwingDegrees_ = 0.0f;
        sleeping_ = true;
        return;
    }

    // Idle skip: when the head is effectively still and the chain has settled,
    // do not integrate anything (the documented "zero cost when idle" behaviour).
    const bool headStill = length(headWorldVelocity) < tuning.idleSpeedEpsilon;
    if (headStill && sleeping_) return;

    const Vec3 gravity{0.0f, -1.0f, 0.0f};
    const std::vector<Vec3> previous = joints_;
    for (std::size_t i = 0; i < joints_.size(); ++i) {
        // Root joint follows the skull rigidly; deeper joints lag behind.
        const float t = static_cast<float>(i + 1) / static_cast<float>(jointCount);
        const Vec3 rest = rootWorld + dir * (segment * static_cast<float>(i + 1));
        if (i == 0u) {
            joints_[i] = rest;
            velocities_[i] = Vec3{0.0f, 0.0f, 0.0f};
            continue;
        }
        const float stiffness = tuning.stiffness * (0.65f + 0.35f * t);
        Vec3 accel = (rest - joints_[i]) * stiffness
                   - velocities_[i] * tuning.damping
                   + gravity * (tuning.gravity * t)
                   - headWorldVelocity * (tuning.inheritHeadMotion * 1.8f * t);
        velocities_[i] += accel * dt;
        joints_[i] += velocities_[i] * dt;
    }
    solveConstraints(rootWorld, dir, springsEnabled);

    // Re-derive velocity from the positions the solver actually agreed on. Without
    // this the constraint keeps the geometry still while gravity keeps pumping the
    // stored velocity, and the chain could never fall asleep.
    for (std::size_t i = 0; i < joints_.size(); ++i) {
        velocities_[i] = (joints_[i] - previous[i]) / dt;
    }

    const Vec3 tipOffset = joints_.back() - rootWorld;
    const float swing = degrees(std::acos(clamp(dot(normalize(tipOffset), dir), -1.0f, 1.0f)));
    lastSwingDegrees_ = swing;
    const float speed = length(velocities_.back());
    sleeping_ = headStill && speed < tuning.idleSpeedEpsilon && swing < 0.35f;
}

void JiggleBoneChain::solveConstraints(const Vec3& rootWorld, const Vec3& restDirection, bool springsEnabled) {
    (void)springsEnabled;
    const float segment = tuning.restLengthMeters / static_cast<float>(jointCount);
    // Forward pass: enforce segment length (inextensible strand, tiny stretch allowance).
    Vec3 prev = rootWorld;
    for (std::size_t i = 0; i < joints_.size(); ++i) {
        Vec3 delta = joints_[i] - prev;
        const float len = length(delta);
        const float maxLen = segment + tuning.maxStretchMeters / static_cast<float>(jointCount);
        if (len > 1.0e-5f && len > maxLen) {
            joints_[i] = prev + delta * (maxLen / len);
        } else if (len <= 1.0e-5f) {
            joints_[i] = prev + restDirection * segment;
        }
        prev = joints_[i];
    }
    // Backward pass: keep the tail near the animated rest direction (swing clamp).
    const float maxSwingRad = radians(tuning.maxSwingDegrees);
    Vec3 rootDir = normalize(joints_.back() - rootWorld);
    const float angle = std::acos(clamp(dot(rootDir, restDirection), -1.0f, 1.0f));
    if (angle > maxSwingRad) {
        const Vec3 end = rootWorld + restDirection * tuning.restLengthMeters;
        const Vec3 axis = cross(restDirection, joints_.back() - rootWorld);
                if (length(axis) > 1.0e-5f) {
            const Vec3 axisN = normalize(axis);
            const Vec3 target = rotateVec3(quatFromAxisAngle(axisN, maxSwingRad), restDirection);
            const Vec3 correctedTip = rootWorld + normalize(target) * length(joints_.back() - rootWorld);
            for (std::size_t i = 1; i < joints_.size(); ++i) {
                const float t = static_cast<float>(i + 1) / static_cast<float>(jointCount);
                const Vec3 lerped = joints_[i] + (correctedTip - joints_.back()) * t;
                joints_[i] = lerped;
            }
        }
    }
}

Vec3 JiggleBoneChain::sampleAt(float t) const {
    if (joints_.empty()) return rootWorld_;
    // The scalp root is joint zero of the sampled curve; joints_ holds the rest.
    const std::size_t count = joints_.size() + 1u;
    const float clamped = clamp(t, 0.0f, 1.0f);
    const float scaled = clamped * static_cast<float>(count - 1u);
    const std::size_t i0 = static_cast<std::size_t>(std::floor(scaled));
    const std::size_t i1 = std::min(i0 + 1u, count - 1u);
    const float f = scaled - static_cast<float>(i0);
    auto pointAt = [this](std::size_t i) -> Vec3 {
        return (i == 0u) ? rootWorld_ : joints_[i - 1u];
    };
    return mix(pointAt(i0), pointAt(i1), f);
}

// ---------------------------------------------------------------------------
// Cards
// ---------------------------------------------------------------------------
HairCardMesh buildHairCardMesh(const JiggleBoneChain& chain, int cardsAcross, int segmentsAlong,
                               float widthMeters, float layerLift, float fanSpreadRadians,
                               float lateralSpreadMeters) {
    HairCardMesh mesh{};
    cardsAcross = std::max(1, cardsAcross);
    segmentsAlong = std::max(1, segmentsAlong);
    mesh.cardCount = cardsAcross;

    const Vec3 root = chain.sampleAt(0.0f);
    const Vec3 tip = chain.tip();
    const Vec3 strandAxis = normalize(tip - root);

    // Stable frame around the strand: `right` runs laterally across the scalp,
    // `toward` points at the viewer so the middle cards are never edge-on.
    const Vec3 refUp = (std::abs(strandAxis.z) > 0.95f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f};
    const Vec3 right = normalize(cross(strandAxis, refUp));
    const Vec3 toward = normalize(cross(right, strandAxis));
    const float spread = (lateralSpreadMeters > 0.0f) ? lateralSpreadMeters : widthMeters;

    for (int c = 0; c < cardsAcross; ++c) {
        // Cards tile a scalp-wide strip; each one is rolled a little so the mass
        // curves around the skull instead of stacking into a flat sheet.
        const float u = (cardsAcross == 1)
                            ? 0.0f
                            : ((static_cast<float>(c) + 0.5f) / static_cast<float>(cardsAcross) * 2.0f - 1.0f);
        const float theta = u * 0.5f * fanSpreadRadians;
        const Vec3 cardNormal = normalize(right * std::sin(theta) + toward * std::cos(theta));
        const Vec3 cardSide = normalize(cross(strandAxis, cardNormal));

        // Edges wrap forward around the skull; every third card lifts a touch so
        // overlapping ribbons do not z-fight.
        // Scalp dome: roots ride an arc, so the top of the mass is a curve instead
        // of a ruler-straight edge.
        const Vec3 baseOffset = right * (u * spread) +
                                toward * (0.022f * u * u + layerLift * static_cast<float>(c % 3)) +
                                Vec3{0.0f, -0.030f * u * u, 0.0f};
        // Outer cards are cut shorter *and* narrower so the mass has a silhouette
        // instead of a straight bottom edge, and the tips splay outward.
        const float lengthScale = 0.62f + 0.36f * (1.0f - std::abs(u));
        const float widthScale = 1.0f - 0.45f * std::abs(u);
        const std::uint32_t baseIndex = static_cast<std::uint32_t>(mesh.vertices.size());

        for (int s = 0; s < segmentsAlong; ++s) {
            const float t0 = static_cast<float>(s) / static_cast<float>(segmentsAlong);
            const float t1 = static_cast<float>(s + 1) / static_cast<float>(segmentsAlong);
            const float curve0 = 0.026f * std::sin(t0 * 3.14159265f);
            const float curve1 = 0.026f * std::sin(t1 * 3.14159265f);
            const Vec3 splay0 = right * (u * spread * 0.32f * t0);
            const Vec3 splay1 = right * (u * spread * 0.32f * t1);
            const Vec3 p0 = chain.sampleAt(t0 * lengthScale) + baseOffset + toward * curve0 + splay0;
            const Vec3 p1 = chain.sampleAt(t1 * lengthScale) + baseOffset + toward * curve1 + splay1;
            const float w0 = widthMeters * widthScale * (1.0f - 0.72f * t0);
            const float w1 = widthMeters * widthScale * (1.0f - 0.72f * t1);
            const Vec3 tangent = normalize(p1 - p0);

            HairCardVertex a{}, b{}, cc{}, d{};
            a.position = p0 - cardSide * (w0 * 0.5f);
            b.position = p0 + cardSide * (w0 * 0.5f);
            cc.position = p1 - cardSide * (w1 * 0.5f);
            d.position = p1 + cardSide * (w1 * 0.5f);
            a.uv = {0.0f, t0}; b.uv = {1.0f, t0}; cc.uv = {0.0f, t1}; d.uv = {1.0f, t1};
            a.taper = 1.0f - t0; b.taper = 1.0f - t0;
            cc.taper = 1.0f - t1; d.taper = 1.0f - t1;
            for (auto* v : {&a, &b, &cc, &d}) {
                v->tangent = tangent;
                v->normal = cardNormal;
            }
            const std::uint32_t i = baseIndex + static_cast<std::uint32_t>(s * 4);
            mesh.vertices.push_back(a);
            mesh.vertices.push_back(b);
            mesh.vertices.push_back(cc);
            mesh.vertices.push_back(d);
            mesh.indices.push_back(i + 0u);
            mesh.indices.push_back(i + 1u);
            mesh.indices.push_back(i + 2u);
            mesh.indices.push_back(i + 1u);
            mesh.indices.push_back(i + 3u);
            mesh.indices.push_back(i + 2u);
        }
    }
    return mesh;
}

HairCardLod hairCardLodFor(int lodLevel) noexcept {
    HairCardLod lod{};
    switch (lodLevel) {
    case 0: lod = {14, 6, true, 900}; break;
    case 1: lod = {7, 4, false, 360}; break;
    default: lod = {2, 2, false, 40}; break; // painted shell / implicit card
    }
    return lod;
}

// ---------------------------------------------------------------------------
// Kajiya-Kay style anisotropic lobe
// ---------------------------------------------------------------------------
float hairAnisotropicSpecular(const Vec3& tangent, const Vec3& viewDir, const Vec3& lightDir,
                              float exponent, float shift) noexcept {
    const Vec3 t = normalize(tangent);
    const Vec3 h = normalize(viewDir + lightDir);
    const Vec3 shiftAxis = normalize(cross(t, Vec3{0.0f, 1.0f, 0.0f}));
    const Vec3 ts = normalize(t + shiftAxis * shift);
    const float tdH = clamp(dot(ts, h), -1.0f, 1.0f);
    const float sinTH = std::sqrt(std::max(0.0f, 1.0f - tdH * tdH));
    return std::pow(sinTH, std::max(1.0f, exponent));
}

namespace {

Vec3 projectToScreen(const Mat4& viewProj, const Vec3& p, float& outDepth) {
    const Vec4 clip = viewProj * Vec4{p.x, p.y, p.z, 1.0f};
    if (clip.w <= 1.0e-5f) {
        outDepth = -1.0f;
        return {0.0f, 0.0f, 0.0f};
    }
    const Vec3 ndc{clip.x / clip.w, clip.y / clip.w, clip.z / clip.w};
    outDepth = ndc.z;
    return ndc;
}

} // namespace

int renderHairCardsOnto(renderer::ImageRGBA8& target, const HairCardMesh& mesh, const Mat4& viewProj,
                        const Vec3& cameraPosition, const HairShadeParams& params) {
    if (target.width == 0u || target.height == 0u || mesh.indices.empty()) return 0;

    struct Tri {
        Vec3 p[3];
        Vec2 uv[3];
        Vec3 n[3];
        Vec3 tangent;
        float depth;
    };
    std::vector<Tri> tris;
    tris.reserve(mesh.indices.size() / 3u);

    std::vector<float> depths(mesh.vertices.size(), -1.0f);
    std::vector<Vec3> ndc(mesh.vertices.size());
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        ndc[i] = projectToScreen(viewProj, mesh.vertices[i].position, depths[i]);
    }
    for (std::size_t t = 0; t + 2u < mesh.indices.size(); t += 3u) {
        Tri tri{};
        bool visible = true;
        float avgDepth = 0.0f;
        for (int k = 0; k < 3; ++k) {
            const std::uint32_t vi = mesh.indices[t + static_cast<std::size_t>(k)];
            if (depths[vi] <= -0.5f) { visible = false; break; }
            tri.p[k] = ndc[vi];
            tri.uv[k] = mesh.vertices[vi].uv;
            tri.n[k] = mesh.vertices[vi].normal;
            avgDepth += depths[vi];
        }
        if (!visible) continue;
        tri.tangent = mesh.vertices[mesh.indices[t]].tangent;
        tri.depth = avgDepth / 3.0f;
        tris.push_back(tri);
    }
    if (tris.empty()) return 0;

    // Back to front so overlapping cards composite in the right order.
    std::sort(tris.begin(), tris.end(), [](const Tri& a, const Tri& b) { return a.depth > b.depth; });

    const float W = static_cast<float>(target.width);
    const float H = static_cast<float>(target.height);
    const Vec3 lightDir = normalize(params.lightDirection);
    int shadedPixels = 0;

    for (const Tri& tri : tris) {
        const float x0 = std::min({tri.p[0].x, tri.p[1].x, tri.p[2].x});
        const float x1 = std::max({tri.p[0].x, tri.p[1].x, tri.p[2].x});
        const float y0 = std::min({tri.p[0].y, tri.p[1].y, tri.p[2].y});
        const float y1 = std::max({tri.p[0].y, tri.p[1].y, tri.p[2].y});
        // Engine screen convention: row 0 is NDC -1 (world-up lands on the top row),
        // identical to VfxSpritesAndSunFlare's world->screen mapping.
        const int px0 = std::max(0, static_cast<int>((x0 * 0.5f + 0.5f) * W));
        const int px1 = std::min(static_cast<int>(target.width) - 1, static_cast<int>((x1 * 0.5f + 0.5f) * W) + 1);
        const int py0 = std::max(0, static_cast<int>((y0 * 0.5f + 0.5f) * H));
        const int py1 = std::min(static_cast<int>(target.height) - 1, static_cast<int>((y1 * 0.5f + 0.5f) * H) + 1);
        if (px0 > px1 || py0 > py1) continue;

        const float denom = (tri.p[1].y - tri.p[2].y) * (tri.p[0].x - tri.p[2].x) +
                            (tri.p[2].x - tri.p[1].x) * (tri.p[0].y - tri.p[2].y);
        if (std::abs(denom) < 1.0e-9f) continue;

        for (int py = py0; py <= py1; ++py) {
            for (int px = px0; px <= px1; ++px) {
                const Vec3 p{
                    (static_cast<float>(px) + 0.5f) / W * 2.0f - 1.0f,
                    ((static_cast<float>(py) + 0.5f) / H - 0.5f) * 2.0f,
                    0.0f};
                const float w0 = ((tri.p[1].y - tri.p[2].y) * (p.x - tri.p[2].x) +
                                  (tri.p[2].x - tri.p[1].x) * (p.y - tri.p[2].y)) / denom;
                const float w1 = ((tri.p[2].y - tri.p[0].y) * (p.x - tri.p[2].x) +
                                  (tri.p[0].x - tri.p[2].x) * (p.y - tri.p[2].y)) / denom;
                const float w2 = 1.0f - w0 - w1;
                if (w0 < -0.002f || w1 < -0.002f || w2 < -0.002f) continue;

                const Vec2 uv{tri.uv[0].x * w0 + tri.uv[1].x * w1 + tri.uv[2].x * w2,
                              tri.uv[0].y * w0 + tri.uv[1].y * w1 + tri.uv[2].y * w2};

                // Procedural strand mask: alpha-clipped ribbons with gaps between clumps.
                const float warp = 0.40f * std::sin(uv.y * 6.1f + uv.x * 2.4f);
                const float strandPhase = uv.x * params.strandFrequency + warp;
                const float strands = 0.5f + 0.5f * std::sin(strandPhase * 2.0f * 3.14159265f);
                // Alpha clip only carves the deep valleys: the card stays a solid
                // ribbon (no blended transparency) while the strand pattern reads
                // through shading instead of holes.
                const float clump = smoothstep(0.02f, 0.30f, strands);
                const float strandShade = 0.72f + 0.28f * clump;
                const float alpha = (0.55f + 0.45f * clump) *
                                    smoothstep(1.02f, 0.55f, uv.y) *
                                    (1.0f - smoothstep(0.90f, 1.0f, uv.y));
                if (alpha < params.alphaClip) continue;

                const Vec3 strandTangent = normalize(tri.tangent);
                const Vec3 viewDir = normalize(Vec3{0.0f, 0.0f, -1.0f});

                // Interpolated card normal (author-facing), flipped for two-sided cards.
                Vec3 N = normalize(tri.n[0] * w0 + tri.n[1] * w1 + tri.n[2] * w2);
                if (params.twoSided && dot(N, viewDir) < 0.0f) N = -N;
                float ndl = dot(N, lightDir);
                if (ndl < 0.0f) ndl *= params.twoSided ? 0.25f : 0.0f;
                const float wrapDiff = saturate((ndl + params.wrapDiffuse) / (1.0f + params.wrapDiffuse));
                const float primary = hairAnisotropicSpecular(strandTangent, viewDir, lightDir, params.primaryExponent, 0.02f);
                const float secondary = hairAnisotropicSpecular(strandTangent, viewDir, lightDir, params.secondaryExponent, -0.18f);
                const float spec = (primary * 1.0f + secondary * 0.35f) * params.specularStrength;

                const Vec3 base = mix(params.rootColor, params.tipColor, clamp(uv.y, 0.0f, 1.0f)) * strandShade;
                Vec3 rgb = base * (params.ambient + wrapDiff * 0.85f) + params.lightColor * spec;
                const float rim = std::pow(1.0f - clamp(std::abs(uv.x * 2.0f - 1.0f), 0.0f, 1.0f), 3.0f);
                rgb += params.rimColor * (rim * params.rimStrength);

                const std::size_t idx = (static_cast<std::size_t>(py) * target.width + static_cast<std::size_t>(px)) * 4u;
                const float a = clamp(alpha, 0.0f, 1.0f);
                const float dr = static_cast<float>(target.pixels[idx + 0u]) / 255.0f;
                const float dg = static_cast<float>(target.pixels[idx + 1u]) / 255.0f;
                const float db = static_cast<float>(target.pixels[idx + 2u]) / 255.0f;
                target.pixels[idx + 0u] = static_cast<std::uint8_t>(clamp((lerp(dr, saturate(rgb.x), a)) * 255.0f, 0.0f, 255.0f));
                target.pixels[idx + 1u] = static_cast<std::uint8_t>(clamp((lerp(dg, saturate(rgb.y), a)) * 255.0f, 0.0f, 255.0f));
                target.pixels[idx + 2u] = static_cast<std::uint8_t>(clamp((lerp(db, saturate(rgb.z), a)) * 255.0f, 0.0f, 255.0f));
                ++shadedPixels;
            }
        }
    }
    (void)cameraPosition;
    return shadedPixels;
}

} // namespace sakura::anime
