#include "sakura/engine/VFXSystem.hpp"

#include <algorithm>
#include <cmath>

namespace sakura {

namespace {

float nextRand01(std::uint32_t& state) noexcept {
    state ^= state << 13u;
    state ^= state >> 17u;
    state ^= state << 5u;
    return static_cast<float>(state & 0x00FFFFFFu) * (1.0f / 16777215.0f);
}

float nextRandSigned(std::uint32_t& state) noexcept {
    return nextRand01(state) * 2.0f - 1.0f;
}

} // namespace

Vec3 WeatherComponent::sampleWindAt(Vec3 worldPos, float timeSec) const noexcept {
    const Vec3 dir = normalize(windDirection);
    const float phase = (worldPos.x * 0.75f + worldPos.z * 0.55f) * windWaveSize + timeSec * (1.8f + windSpeed * 0.65f);
    const float gust = 1.0f + windRandomness * (0.65f * std::sin(phase) + 0.35f * std::cos(phase * 2.17f));
    return dir * (windSpeed * gust) + Vec3{0.0f, 0.12f * std::sin(phase * 1.4f) * windRandomness, 0.0f};
}

Vec3 ForceFieldComponent::evaluateAcceleration(Vec3 samplePos) const noexcept {
    if (!enabled || range <= 1.0e-4f || std::abs(gravity) <= 1.0e-5f) {
        return {};
    }
    if (type == Type::Plane) {
        const Vec3 n = normalize(direction);
        const float dist = std::abs(dot(samplePos - position, n));
        if (dist > range) {
            return {};
        }
        const float falloff = 1.0f - (dist / range);
        return n * (-gravity * falloff);
    }

    const Vec3 toCenter = position - samplePos;
    const float dist = length(toCenter);
    if (dist <= 1.0e-4f || dist > range) {
        return {};
    }
    const float falloff = (1.0f - dist / range);
    return (toCenter * (1.0f / dist)) * (gravity * falloff * falloff);
}

EmittedParticleSystem EmittedParticleSystem::makeSakuraPetalPreset() {
    EmittedParticleSystem sys;
    sys.name = "SakuraPetalCanopy";
    sys.shaderType = ParticleShaderType::SakuraPetal;
    sys.maxParticles = 384u;
    sys.emitterPosition = {0.25f, 3.35f, -0.35f};
    sys.emitVolumeExtents = {2.85f, 0.55f, 2.45f};
    sys.initialVelocity = {-0.32f, -0.62f, 0.18f};
    sys.velocityRandomness = 0.45f;
    sys.emitRatePerSec = 32.0f;
    sys.lifeMin = 2.6f;
    sys.lifeMax = 4.6f;
    sys.size = 0.046f;
    sys.scaleEndFactor = 0.72f;
    sys.drag = 0.65f;
    sys.gravityFactor = -0.22f;
    sys.swirlTurbulence = 0.75f;
    sys.baseColor = {1.0f, 0.76f, 0.88f, 0.96f};
    sys.tipColor = {1.0f, 0.48f, 0.72f, 0.0f};
    return sys;
}

EmittedParticleSystem EmittedParticleSystem::makeSpiritSlashSparkPreset() {
    EmittedParticleSystem sys;
    sys.name = "SpiritSlashSparks";
    sys.shaderType = ParticleShaderType::AnimeSpark;
    sys.flags = FLAG_SORTING | FLAG_VELOCITY_STRETCH;
    sys.maxParticles = 256u;
    sys.emitterPosition = {0.28f, 1.28f, 0.42f};
    sys.emitVolumeExtents = {0.22f, 0.22f, 0.22f};
    sys.initialVelocity = {0.55f, 0.85f, 0.45f};
    sys.velocityRandomness = 1.65f;
    sys.emitRatePerSec = 18.0f;
    sys.lifeMin = 0.45f;
    sys.lifeMax = 1.10f;
    sys.size = 0.032f;
    sys.scaleEndFactor = 0.15f;
    sys.drag = 1.4f;
    sys.gravityFactor = -0.55f;
    sys.swirlTurbulence = 0.95f;
    sys.baseColor = {1.0f, 0.88f, 0.98f, 1.0f};
    sys.tipColor = {0.48f, 0.86f, 1.0f, 0.0f};
    return sys;
}

EmittedParticleSystem EmittedParticleSystem::makeCelestialAuraPreset() {
    EmittedParticleSystem sys;
    sys.name = "CelestialMagicCircleWisps";
    sys.shaderType = ParticleShaderType::SoftLighting;
    sys.maxParticles = 192u;
    sys.emitterPosition = {0.0f, 0.10f, 0.0f};
    sys.emitVolumeExtents = {0.95f, 0.08f, 0.95f};
    sys.initialVelocity = {0.0f, 0.78f, 0.0f};
    sys.velocityRandomness = 0.28f;
    sys.emitRatePerSec = 20.0f;
    sys.lifeMin = 1.4f;
    sys.lifeMax = 2.6f;
    sys.size = 0.036f;
    sys.scaleEndFactor = 0.20f;
    sys.drag = 0.35f;
    sys.gravityFactor = 0.18f;
    sys.swirlTurbulence = 0.65f;
    sys.baseColor = {0.52f, 0.92f, 1.0f, 0.92f};
    sys.tipColor = {0.95f, 0.56f, 0.92f, 0.0f};
    return sys;
}

void EmittedParticleSystem::restart() {
    particles_.clear();
    emitAccumulator_ = 0.0f;
    stats_ = {};
}

void EmittedParticleSystem::spawnOne(Vec3 pos, Vec4 colorOverride) {
    if (particles_.size() >= maxParticles) {
        return;
    }
    EmittedParticle p;
    p.position = pos + Vec3{
        nextRandSigned(rngState_) * emitVolumeExtents.x,
        nextRandSigned(rngState_) * emitVolumeExtents.y,
        nextRandSigned(rngState_) * emitVolumeExtents.z};
    p.velocity = initialVelocity + Vec3{
        nextRandSigned(rngState_) * velocityRandomness,
        nextRandSigned(rngState_) * velocityRandomness * 0.7f,
        nextRandSigned(rngState_) * velocityRandomness};
    p.life = lerp(lifeMin, lifeMax, nextRand01(rngState_));
    p.sizeStart = size * lerp(0.75f, 1.30f, nextRand01(rngState_));
    p.sizeEnd = p.sizeStart * scaleEndFactor;
    p.rotation = nextRand01(rngState_) * 6.2831853f;
    p.angularVelocity = nextRandSigned(rngState_) * 3.4f;
    p.colorStart = (colorOverride.w > 0.001f) ? colorOverride : baseColor;
    p.colorEnd = tipColor;
    p.velocityStretch = (flags & FLAG_VELOCITY_STRETCH) != 0u;
    particles_.push_back(p);
    ++stats_.spawnedThisFrame;
}

void EmittedParticleSystem::burst(int count, Vec3 worldPos, Vec4 colorOverride) {
    for (int i = 0; i < count; ++i) {
        spawnOne(worldPos, colorOverride);
    }
}

void EmittedParticleSystem::updateCPU(
    float dt,
    float timeSec,
    const WeatherComponent& weather,
    const std::vector<ForceFieldComponent>& forceFields,
    Vec3 cameraPos) {
    stats_.spawnedThisFrame = 0u;
    if ((flags & FLAG_PAUSED) == 0u && dt > 0.0f) {
        emitAccumulator_ += emitRatePerSec * dt;
        while (emitAccumulator_ >= 1.0f) {
            emitAccumulator_ -= 1.0f;
            spawnOne(emitterPosition, {0.0f, 0.0f, 0.0f, 0.0f});
        }

        for (std::size_t i = 0; i < particles_.size();) {
            EmittedParticle& p = particles_[i];
            p.age += dt;
            if (p.age >= p.life) {
                particles_[i] = particles_.back();
                particles_.pop_back();
                continue;
            }

            Vec3 accel{0.0f, gravityFactor * 9.81f * 0.25f, 0.0f};
            accel += weather.sampleWindAt(p.position, timeSec) * 0.35f;
            // Curl-like anime swirl
            accel += Vec3{
                std::sin(timeSec * 2.3f + p.position.y * 3.1f),
                std::cos(timeSec * 1.9f + p.position.x * 2.7f) * 0.45f,
                std::cos(timeSec * 2.1f + p.position.z * 2.9f)} * swirlTurbulence;

            for (const ForceFieldComponent& ff : forceFields) {
                accel += ff.evaluateAcceleration(p.position);
            }

            p.velocity += accel * dt;
            p.velocity *= std::max(0.0f, 1.0f - drag * dt);
            p.position += p.velocity * dt;
            p.rotation += p.angularVelocity * dt;

            // Soft ground bounce / collision if above shrine floor
            if ((flags & FLAG_DEPTHCOLLISION) != 0u && p.position.y < 0.03f) {
                p.position.y = 0.03f;
                p.velocity.y = std::abs(p.velocity.y) * 0.35f;
            }
            ++i;
        }
    }

    if ((flags & FLAG_SORTING) != 0u && particles_.size() > 1u) {
        std::sort(particles_.begin(), particles_.end(), [&](const EmittedParticle& a, const EmittedParticle& b) {
            const Vec3 da = a.position - cameraPos;
            const Vec3 db = b.position - cameraPos;
            return dot(da, da) > dot(db, db);
        });
    }

    stats_.aliveCount = static_cast<std::uint32_t>(particles_.size());
    stats_.deadCount = (maxParticles > stats_.aliveCount) ? (maxParticles - stats_.aliveCount) : 0u;
}

MeshData EmittedParticleSystem::buildBillboardMesh(Vec3 cameraPos, Vec3 cameraUp) const {
    MeshData mesh;
    mesh.name = name + "_Billboards";
    mesh.vertices.reserve(particles_.size() * 4u);
    mesh.indices.reserve(particles_.size() * 6u);

    for (const EmittedParticle& p : particles_) {
        const float t = saturate(p.age / std::max(p.life, 1.0e-4f));
        const float halfSize = lerp(p.sizeStart, p.sizeEnd, t);
        if (halfSize <= 1.0e-4f) {
            continue;
        }

        const Vec3 toCam = normalize(cameraPos - p.position);
        Vec3 right = normalize(cross(cameraUp, toCam));
        Vec3 up = normalize(cross(toCam, right));

        if (p.velocityStretch && dot(p.velocity, p.velocity) > 1.0e-4f) {
            const Vec3 velDir = normalize(p.velocity);
            up = velDir * (1.0f + std::min(length(p.velocity) * 0.72f, 1.85f));
            right = normalize(cross(velDir, toCam)) * 0.78f;
        } else {
            const float c = std::cos(p.rotation);
            const float s = std::sin(p.rotation);
            const Vec3 rRot = right * c + up * s;
            const Vec3 uRot = up * c - right * s;
            right = rRot;
            up = uRot;
            if (shaderType == ParticleShaderType::SakuraPetal) {
                // Elongated notched petal silhouette proportion
                up *= 1.38f;
                right *= 0.82f;
            }
        }

        const float fadeIn = smoothstep(0.0f, 0.12f, t);
        const float fadeOut = 1.0f - smoothstep(0.68f, 1.0f, t);
        const Vec4 col{
            lerp(p.colorStart.x, p.colorEnd.x, t),
            lerp(p.colorStart.y, p.colorEnd.y, t),
            lerp(p.colorStart.z, p.colorEnd.z, t),
            lerp(p.colorStart.w, p.colorEnd.w, t) * fadeIn * fadeOut};

        const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
        const Vec3 corners[4] = {
            p.position - right * halfSize - up * halfSize,
            p.position + right * halfSize - up * halfSize,
            p.position + right * halfSize + up * halfSize,
            p.position - right * halfSize + up * halfSize};
        const float uvs[4][2] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}};

        for (int k = 0; k < 4; ++k) {
            Vertex v{};
            v.position[0] = corners[k].x;
            v.position[1] = corners[k].y;
            v.position[2] = corners[k].z;
            v.normal[0] = toCam.x;
            v.normal[1] = toCam.y;
            v.normal[2] = toCam.z;
            v.uv[0] = uvs[k][0];
            v.uv[1] = uvs[k][1];
            v.color[0] = col.x;
            v.color[1] = col.y;
            v.color[2] = col.z;
            v.color[3] = col.w;
            v.weights[0] = 1.0f;
            mesh.vertices.push_back(v);
        }
        mesh.indices.insert(mesh.indices.end(), {base + 0u, base + 1u, base + 2u, base + 0u, base + 2u, base + 3u});
    }
    return mesh;
}

void HairParticleSystem::regenerateRing(std::uint32_t seed) {
    strands_.clear();
    strands_.reserve(strandCount);
    std::uint32_t rng = seed;
    for (std::uint32_t i = 0; i < strandCount; ++i) {
        const float angle = nextRand01(rng) * 6.2831853f;
        const float radius = lerp(radiusInner, radiusOuter, std::sqrt(nextRand01(rng)));
        HairStrandBlade b;
        b.rootPos = {std::cos(angle) * radius, 0.0f, std::sin(angle) * radius - 0.5f};
        b.length = lerp(0.14f, 0.28f, nextRand01(rng));
        b.width = lerp(0.018f, 0.030f, nextRand01(rng));
        b.tipPos = b.rootPos + Vec3{0.0f, b.length, 0.0f};
        // Alternate lush anime meadow teal-jade blades and fallen sakura blossoms
        if ((i % 5u) == 0u) {
            b.color = {0.96f, 0.58f, 0.76f};
        } else {
            b.color = {0.26f, lerp(0.52f, 0.72f, nextRand01(rng)), 0.48f};
        }
        strands_.push_back(b);
    }
}

void HairParticleSystem::updateCPU(float dt, float timeSec, const WeatherComponent& weather, Vec3 characterFeetPos) {
    if (!enabled) {
        return;
    }
    const float alpha = saturate(dt * stiffness);
    for (HairStrandBlade& b : strands_) {
        const Vec3 wind = weather.sampleWindAt(b.rootPos, timeSec) * windBendScale;
        Vec3 push{};
        const Vec3 away = b.rootPos - characterFeetPos;
        const float d = length(Vec3{away.x, 0.0f, away.z});
        if (d < 0.65f && d > 1.0e-4f) {
            push = normalize(Vec3{away.x, 0.0f, away.z}) * ((0.65f - d) * 0.25f);
        }
        Vec3 targetTip = b.rootPos + normalize(Vec3{wind.x + push.x, 1.0f, wind.z + push.z}) * b.length;
        b.tipPos = mix(b.tipPos, targetTip, alpha);
    }
}

MeshData HairParticleSystem::buildMesh() const {
    MeshData mesh;
    mesh.name = name;
    if (!enabled) {
        return mesh;
    }
    mesh.vertices.reserve(strands_.size() * 3u);
    mesh.indices.reserve(strands_.size() * 3u);
    for (const HairStrandBlade& b : strands_) {
        const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
        const Vec3 side{b.width, 0.0f, 0.0f};
        const Vec3 pts[3] = {b.rootPos - side, b.rootPos + side, b.tipPos};
        for (int k = 0; k < 3; ++k) {
            Vertex v{};
            v.position[0] = pts[k].x;
            v.position[1] = pts[k].y;
            v.position[2] = pts[k].z;
            v.normal[0] = 0.0f;
            v.normal[1] = 0.85f;
            v.normal[2] = 0.52f;
            v.uv[0] = (k == 1) ? 1.0f : 0.5f;
            v.uv[1] = (k == 2) ? 0.0f : 1.0f;
            const float tipBright = (k == 2) ? 1.22f : 0.78f;
            v.color[0] = b.color.x * tipBright;
            v.color[1] = b.color.y * tipBright;
            v.color[2] = b.color.z * tipBright;
            v.color[3] = 1.0f;
            v.weights[0] = 1.0f;
            mesh.vertices.push_back(v);
        }
        mesh.indices.insert(mesh.indices.end(), {base + 0u, base + 1u, base + 2u});
    }
    return mesh;
}

float evaluateAnimeSdfFaceShadow(Vec3 worldPos, const AnimeAdvancedRenderFeatures& features, Vec3 lightDir) noexcept {
    // Map world position onto head-local UV coordinates [-1..1]
    const Vec3 rel = worldPos - features.headCenter;
    const Vec3 headUp = normalize(cross(features.headRight, features.headForward));
    const float u = clamp(dot(rel, features.headRight) / 0.245f, -1.0f, 1.0f);
    const float v = clamp(dot(rel, headUp) / 0.275f, -1.0f, 1.0f);

    // Horizontal light angle relative to headForward / headRight
    const Vec3 horizLight = normalize(Vec3{
        dot(lightDir, features.headRight),
        0.0f,
        dot(lightDir, features.headForward)});
    const float forwardDot = horizLight.z; // +1 = front-lit, -1 = back-lit
    const float rightSide = horizLight.x;  // +1 = lit from right, -1 = lit from left

    // Analytical anime cheek/jaw/nose SDF threshold (mirrors right/left symmetry like Genshin SDF maps)
    const float mirroredU = (rightSide >= 0.0f) ? u : -u;
    // Cheek crescent + delicate nose triangle threshold field in [0..1]
    const float cheekWave = 0.52f + 0.36f * mirroredU + 0.14f * std::cos(v * 2.4f);
    const float noseShadow = ( std::abs(u) < 0.14f && v > -0.22f && v < 0.12f )
                                 ? (-0.12f * ((mirroredU >= 0.0f) ? 1.0f : -1.0f))
                                 : 0.0f;
    const float sdfField = saturate(cheekWave + noseShadow);

    // Threshold driven by horizontal light angle [0 = full back shadow, 1 = full front lit]
    const float threshold = 1.0f - saturate(forwardDot * 0.5f + 0.5f);
    const float softness = std::max(features.sdfFaceSoftness, 0.008f);
    return smoothstep(threshold - softness, threshold + softness, sdfField);
}

} // namespace sakura
