#include "sakura/engine/CombatAndCamera.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sakura {

// ============================================================================
// 1. CapsulePrimitive — Exact Segment-to-Segment Closest Points & Debug Mesh
// ============================================================================
float CapsulePrimitive::closestPointsOnSegments(
    Vec3 p1, Vec3 q1, Vec3 p2, Vec3 q2, Vec3& outC1, Vec3& outC2) noexcept {
    constexpr float kEps = 1.0e-6f;
    const Vec3 d1 = q1 - p1;
    const Vec3 d2 = q2 - p2;
    const Vec3 r  = p1 - p2;
    const float a = dot(d1, d1);
    const float e = dot(d2, d2);
    const float f = dot(d2, r);

    float s = 0.0f, t = 0.0f;
    if (a <= kEps && e <= kEps) {
        outC1 = p1;
        outC2 = p2;
        return dot(outC1 - outC2, outC1 - outC2);
    }
    if (a <= kEps) {
        s = 0.0f;
        t = std::clamp(f / e, 0.0f, 1.0f);
    } else {
        const float c = dot(d1, r);
        if (e <= kEps) {
            t = 0.0f;
            s = std::clamp(-c / a, 0.0f, 1.0f);
        } else {
            const float b = dot(d1, d2);
            const float denom = a * e - b * b;
            if (denom != 0.0f) {
                s = std::clamp((b * f - c * e) / denom, 0.0f, 1.0f);
            } else {
                s = 0.0f;
            }
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = std::clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = std::clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }
    outC1 = p1 + d1 * s;
    outC2 = p2 + d2 * t;
    const Vec3 diff = outC1 - outC2;
    return dot(diff, diff);
}

bool CapsulePrimitive::intersects(const CapsulePrimitive& other,
                                  Vec3* outContactPoint,
                                  Vec3* outContactNormal,
                                  float* outPenetration) const noexcept {
    Vec3 c1{}, c2{};
    const float dist2 = closestPointsOnSegments(base, tip, other.base, other.tip, c1, c2);
    const float rSum = radius + other.radius;
    if (dist2 > rSum * rSum) return false;

    const float dist = std::sqrt(std::max(0.0f, dist2));
    const Vec3 n = (dist > 1.0e-5f) ? ((c1 - c2) * (1.0f / dist)) : Vec3{0.0f, 1.0f, 0.0f};
    if (outContactNormal != nullptr) *outContactNormal = n;
    if (outPenetration != nullptr) *outPenetration = rSum - dist;
    if (outContactPoint != nullptr) *outContactPoint = (c1 + c2) * 0.5f;
    return true;
}

MeshData CapsulePrimitive::buildDebugCageMesh(Vec3 colorLinearRGB, int radialSlices) const {
    MeshData mesh{};
    const int segs = std::max(8, radialSlices);
    Vec3 axis = tip - base;
    const float axisLen = length(axis);
    const Vec3 up = (axisLen > 1.0e-4f) ? (axis * (1.0f / axisLen)) : Vec3{0.0f, 1.0f, 0.0f};
    const Vec3 ref = (std::abs(up.y) < 0.92f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 side = normalize(cross(ref, up));
    const Vec3 fwd  = normalize(cross(up, side));

    auto appendRibbonTube = [&](Vec3 p0, Vec3 p1, float halfThick) {
        const Vec3 dir = normalize(p1 - p0);
        const Vec3 perp1 = normalize(cross(std::abs(dir.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f}, dir));
        const auto vBase = static_cast<std::uint32_t>(mesh.vertices.size());
        const Vec3 offsets[3] = {
            perp1 * halfThick,
            normalize(cross(dir, perp1)) * halfThick,
            perp1 * (-halfThick),
        };
        for (int k = 0; k < 3; ++k) {
            Vertex v0{}, v1{};
            const Vec3 nrm = normalize(offsets[k]);
            const Vec3 a = p0 + offsets[k];
            const Vec3 b = p1 + offsets[k];
            v0.position[0] = a.x; v0.position[1] = a.y; v0.position[2] = a.z;
            v1.position[0] = b.x; v1.position[1] = b.y; v1.position[2] = b.z;
            v0.normal[0] = v1.normal[0] = nrm.x;
            v0.normal[1] = v1.normal[1] = nrm.y;
            v0.normal[2] = v1.normal[2] = nrm.z;
            v0.color[0] = v1.color[0] = colorLinearRGB.x;
            v0.color[1] = v1.color[1] = colorLinearRGB.y;
            v0.color[2] = v1.color[2] = colorLinearRGB.z;
            v0.color[3] = v1.color[3] = 1.0f;
            mesh.vertices.push_back(v0);
            mesh.vertices.push_back(v1);
        }
        for (std::uint32_t k = 0u; k < 3u; ++k) {
            const std::uint32_t kn = (k + 1u) % 3u;
            const std::uint32_t i0 = vBase + k * 2u;
            const std::uint32_t i1 = vBase + k * 2u + 1u;
            const std::uint32_t i2 = vBase + kn * 2u;
            const std::uint32_t i3 = vBase + kn * 2u + 1u;
            mesh.indices.insert(mesh.indices.end(), {i0, i1, i2, i2, i1, i3});
        }
    };

    const float wireR = 0.013f;
    // Base ring + Tip ring + 4 longitudinal ribs
    for (int i = 0; i < segs; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(segs)) * 2.0f * std::numbers::pi_v<float>;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segs)) * 2.0f * std::numbers::pi_v<float>;
        const Vec3 r0 = (side * std::cos(a0) + fwd * std::sin(a0)) * radius;
        const Vec3 r1 = (side * std::cos(a1) + fwd * std::sin(a1)) * radius;
        appendRibbonTube(base + r0, base + r1, wireR);
        appendRibbonTube(tip + r0, tip + r1, wireR);
        if (i % (segs / 4) == 0) {
            appendRibbonTube(base + r0, tip + r0, wireR);
        }
    }
    return mesh;
}

// ============================================================================
// 2. MeleeCombatSystem
// ============================================================================
AttackWindowPhase ActiveHitboxInstance::phase() const noexcept {
    if (elapsedSec < spec.startupSec) return AttackWindowPhase::Startup;
    if (elapsedSec < spec.startupSec + spec.activeSec) return AttackWindowPhase::Active;
    if (elapsedSec < spec.startupSec + spec.activeSec + spec.recoverySec) return AttackWindowPhase::Recovery;
    return AttackWindowPhase::Idle;
}

void MeleeCombatSystem::clear() {
    combatants_.clear();
    activeSwings_.clear();
    popups_.clear();
    hitStopRemaining_ = 0.0f;
    shakeTrauma_ = 0.0f;
    currentShakeOffset_ = {0.0f, 0.0f, 0.0f};
    impactFlashFrames_ = 0;
}

std::uint32_t MeleeCombatSystem::registerOrUpdateCombatant(const HurtboxCombatant& combatant) {
    for (auto& c : combatants_) {
        if (c.entityId == combatant.entityId) {
            c = combatant;
            return c.entityId;
        }
    }
    combatants_.push_back(combatant);
    return combatant.entityId;
}

HurtboxCombatant* MeleeCombatSystem::findCombatant(std::uint32_t entityId) noexcept {
    for (auto& c : combatants_) {
        if (c.entityId == entityId) return &c;
    }
    return nullptr;
}

const HurtboxCombatant* MeleeCombatSystem::findCombatant(std::uint32_t entityId) const noexcept {
    for (const auto& c : combatants_) {
        if (c.entityId == entityId) return &c;
    }
    return nullptr;
}

std::uint32_t MeleeCombatSystem::beginMeleeSwing(
    std::uint32_t ownerEntity,
    CombatFaction faction,
    const MeleeAttackSpec& spec,
    const CapsulePrimitive& initialCapsule,
    Vec3 forwardDir) {
    ActiveHitboxInstance inst{};
    inst.swingId = nextSwingId_++;
    inst.ownerEntity = ownerEntity;
    inst.attackerFaction = faction;
    inst.spec = spec;
    inst.elapsedSec = 0.0f;
    inst.worldCapsule = initialCapsule;
    inst.worldCapsule.radius = spec.capsuleRadius;
    inst.attackForward = length(forwardDir) > 1.0e-4f ? normalize(forwardDir) : Vec3{0.0f, 0.0f, 1.0f};
    activeSwings_.push_back(std::move(inst));
    return activeSwings_.back().swingId;
}

void MeleeCombatSystem::updateSwingSocket(std::uint32_t swingId,
                                          const CapsulePrimitive& currentWorldCapsule,
                                          Vec3 forwardDir) {
    for (auto& sw : activeSwings_) {
        if (sw.swingId == swingId) {
            sw.worldCapsule.base = currentWorldCapsule.base;
            sw.worldCapsule.tip  = currentWorldCapsule.tip;
            if (length(forwardDir) > 1.0e-4f) sw.attackForward = normalize(forwardDir);
            return;
        }
    }
}

void MeleeCombatSystem::spawnFloatingPopup(Vec3 worldPos, int amount, bool isCrit, bool isHeal, const std::string& label) {
    FloatingDamagePopup p{};
    p.worldPos = worldPos;
    p.damage = amount;
    p.isCritical = isCrit;
    p.isHeal = isHeal;
    p.prefixLabel = label;
    p.ageSec = 0.0f;
    p.lifetimeSec = isCrit ? 1.35f : 1.05f;
    popups_.push_back(std::move(p));
}

float MeleeCombatSystem::stepCombat(float rawDtSeconds,
                                    const std::function<void(const CombatHitEvent&)>& onHitCallback) {
    if (rawDtSeconds <= 0.0f) return 1.0f;

    if (impactFlashFrames_ > 0) --impactFlashFrames_;

    // Camera shake trauma always ticks in real time so screen vibrates intensely DURING hit-stop!
    shakePhase_ += rawDtSeconds * 54.0f;
    if (shakeTrauma_ > 0.0f) {
        const float mag = shakeTrauma_ * shakeTrauma_ * 0.14f;
        currentShakeOffset_ = {
            std::sin(shakePhase_ * 1.13f) * mag,
            std::cos(shakePhase_ * 1.71f) * mag * 0.78f,
            std::sin(shakePhase_ * 0.89f) * mag * 0.35f,
        };
        shakeTrauma_ = std::max(0.0f, shakeTrauma_ - rawDtSeconds * 2.15f);
    } else {
        currentShakeOffset_ = {0.0f, 0.0f, 0.0f};
    }

    // Floating popups also drift upward smoothly during hit-stop
    for (auto& p : popups_) {
        p.ageSec += rawDtSeconds;
        p.worldPos.y += rawDtSeconds * (p.isCritical ? 0.72f : 0.52f);
    }
    popups_.erase(
        std::remove_if(popups_.begin(), popups_.end(),
                       [](const FloatingDamagePopup& p) { return p.ageSec >= p.lifetimeSec; }),
        popups_.end());

    // Hit-stop freeze pauses character/swing clocks for authentic ArcSys / DMC impact feel!
    if (hitStopRemaining_ > 0.0f) {
        hitStopRemaining_ = std::max(0.0f, hitStopRemaining_ - rawDtSeconds);
        return 0.0f;
    }

    for (auto& c : combatants_) {
        if (c.invulnerabilityTimer > 0.0f) c.invulnerabilityTimer = std::max(0.0f, c.invulnerabilityTimer - rawDtSeconds);
        if (c.hitFlashTimer > 0.0f) c.hitFlashTimer = std::max(0.0f, c.hitFlashTimer - rawDtSeconds);
    }

    // Advance swings & evaluate Capsule-vs-Capsule intersections during Active window!
    for (auto& sw : activeSwings_) {
        sw.elapsedSec += rawDtSeconds;
        if (sw.phase() != AttackWindowPhase::Active) continue;

        for (auto& target : combatants_) {
            if (!target.alive || target.entityId == sw.ownerEntity) continue;
            if (target.faction == sw.attackerFaction) continue;
            if (target.invulnerabilityTimer > 0.0f) continue;
            if (sw.alreadyHitEntities.count(target.entityId) > 0u) continue;

            Vec3 contactPt{}, contactNrm{};
            if (sw.worldCapsule.intersects(target.hurtCapsule, &contactPt, &contactNrm, nullptr)) {
                sw.alreadyHitEntities.insert(target.entityId);

                // Deterministic XorShift RNG for critical hits
                rngState_ ^= rngState_ << 13u;
                rngState_ ^= rngState_ >> 17u;
                rngState_ ^= rngState_ << 5u;
                const float rand01 = static_cast<float>(rngState_ & 0xFFFFu) / 65535.0f;
                const bool isCrit = (rand01 < sw.spec.critChance);
                const int dmg = isCrit
                                    ? static_cast<int>(std::round(static_cast<float>(sw.spec.baseDamage) * 1.55f))
                                    : sw.spec.baseDamage;

                target.hp = std::max(0, target.hp - dmg);
                target.hitFlashTimer = 0.16f;
                if (target.hp == 0) {
                    target.alive = false;
                }

                hitStopRemaining_ = std::max(hitStopRemaining_, sw.spec.hitStopSeconds * (isCrit ? 1.35f : 1.0f));
                shakeTrauma_ = std::min(1.0f, shakeTrauma_ + sw.spec.cameraShakeTrauma * (isCrit ? 1.25f : 1.0f));
                if (sw.spec.triggerTwoFrameImpactFlash || (isCrit && target.hp == 0)) {
                    impactFlashFrames_ = 2;
                }

                spawnFloatingPopup(
                    contactPt + Vec3{0.0f, 0.22f, 0.0f},
                    dmg,
                    isCrit,
                    false,
                    sw.spec.triggerTwoFrameImpactFlash ? "FINISHER!" : (isCrit ? "CRIT!" : ""));

                CombatHitEvent ev{};
                ev.swingId = sw.swingId;
                ev.attackerEntity = sw.ownerEntity;
                ev.victimEntity = target.entityId;
                ev.victimName = target.displayName;
                ev.moveName = sw.spec.moveName;
                ev.damageDealt = dmg;
                ev.isCritical = isCrit;
                ev.defeatedVictim = !target.alive;
                ev.contactWorldPos = contactPt;
                ev.knockbackVelocity = normalize(sw.attackForward + Vec3{0.0f, 0.25f, 0.0f}) * sw.spec.knockbackSpeed;
                if (onHitCallback) onHitCallback(ev);
            }
        }
    }

    activeSwings_.erase(
        std::remove_if(activeSwings_.begin(), activeSwings_.end(),
                       [](const ActiveHitboxInstance& s) { return s.isFinished(); }),
        activeSwings_.end());

    return 1.0f;
}

void MeleeCombatSystem::appendDebugCapsuleMeshes(std::vector<MeshData>& outOpaqueMeshes) const {
    for (const auto& c : combatants_) {
        if (!c.alive) continue;
        const Vec3 col = (c.faction == CombatFaction::PlayerParty)
                             ? Vec3{0.22f, 0.95f, 0.62f}
                             : (c.hitFlashTimer > 0.0f ? Vec3{1.0f, 0.95f, 0.35f} : Vec3{0.28f, 0.78f, 1.0f});
        outOpaqueMeshes.push_back(c.hurtCapsule.buildDebugCageMesh(col, 12));
    }
    for (const auto& sw : activeSwings_) {
        const AttackWindowPhase ph = sw.phase();
        if (ph == AttackWindowPhase::Idle) continue;
        const Vec3 col = (ph == AttackWindowPhase::Active)
                             ? Vec3{1.0f, 0.18f, 0.38f}
                             : (ph == AttackWindowPhase::Startup ? Vec3{1.0f, 0.78f, 0.18f} : Vec3{0.55f, 0.32f, 0.85f});
        outOpaqueMeshes.push_back(sw.worldCapsule.buildDebugCageMesh(col, 12));
    }
}

namespace {
// Crisp 5x7 pixel glyph table for floating anime damage numbers & CRIT! / FINISHER! badges
const std::uint8_t* glyph5x7(char ch) noexcept {
    static constexpr std::uint8_t kDigits[10][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, // 0
        {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, // 1
        {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, // 2
        {0x1F,0x02,0x04,0x06,0x01,0x11,0x0E}, // 3
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, // 4
        {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, // 5
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, // 6
        {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, // 7
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, // 8
        {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, // 9
    };
    static constexpr std::uint8_t kC[7]    = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E};
    static constexpr std::uint8_t kR[7]    = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11};
    static constexpr std::uint8_t kI[7]    = {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E};
    static constexpr std::uint8_t kT[7]    = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04};
    static constexpr std::uint8_t kF[7]    = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10};
    static constexpr std::uint8_t kN[7]    = {0x11,0x19,0x15,0x13,0x11,0x11,0x11};
    static constexpr std::uint8_t kS[7]    = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E};
    static constexpr std::uint8_t kH[7]    = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11};
    static constexpr std::uint8_t kE[7]    = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F};
    static constexpr std::uint8_t kP[7]    = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10};
    static constexpr std::uint8_t kPlus[7] = {0x00,0x04,0x04,0x1F,0x04,0x04,0x00};
    static constexpr std::uint8_t kBang[7] = {0x04,0x04,0x04,0x04,0x04,0x00,0x04};
    static constexpr std::uint8_t kSpc[7]  = {0,0,0,0,0,0,0};

    if (ch >= '0' && ch <= '9') return kDigits[ch - '0'];
    switch (ch) {
    case 'C': return kC; case 'R': return kR; case 'I': return kI; case 'T': return kT;
    case 'F': return kF; case 'N': return kN; case 'S': return kS; case 'H': return kH;
    case 'E': return kE; case 'P': return kP; case '+': return kPlus; case '!': return kBang;
    default:  return kSpc;
    }
}

void drawOutlinedText5x7(renderer::ImageRGBA8& img, int cx, int cy, const std::string& text,
                         int scale, std::uint8_t r, std::uint8_t g, std::uint8_t b, float alpha) {
    const int charAdv = 6 * scale;
    const int totalW = static_cast<int>(text.size()) * charAdv;
    const int startX = cx - totalW / 2;
    const int startY = cy - (7 * scale) / 2;

    auto blendPx = [&](int px, int py, std::uint8_t cr, std::uint8_t cg, std::uint8_t cb, float a) {
        if (px < 0 || py < 0 || px >= static_cast<int>(img.width) || py >= static_cast<int>(img.height)) return;
        const std::size_t idx = (static_cast<std::size_t>(py) * img.width + static_cast<std::size_t>(px)) * 4u;
        const float ia = 1.0f - a;
        img.pixels[idx + 0u] = static_cast<std::uint8_t>(std::clamp(cr * a + img.pixels[idx + 0u] * ia, 0.0f, 255.0f));
        img.pixels[idx + 1u] = static_cast<std::uint8_t>(std::clamp(cg * a + img.pixels[idx + 1u] * ia, 0.0f, 255.0f));
        img.pixels[idx + 2u] = static_cast<std::uint8_t>(std::clamp(cb * a + img.pixels[idx + 2u] * ia, 0.0f, 255.0f));
    };

    // Pass 1: crisp dark ink drop-outline; Pass 2: vibrant anime fill
    for (int pass = 0; pass < 2; ++pass) {
        for (std::size_t ci = 0u; ci < text.size(); ++ci) {
            const std::uint8_t* rows = glyph5x7(text[ci]);
            const int gx0 = startX + static_cast<int>(ci) * charAdv;
            for (int ry = 0; ry < 7; ++ry) {
                for (int rx = 0; rx < 5; ++rx) {
                    if ((rows[ry] & (1u << (4 - rx))) == 0u) continue;
                    for (int sy = 0; sy < scale; ++sy) {
                        for (int sx = 0; sx < scale; ++sx) {
                            const int px = gx0 + rx * scale + sx;
                            const int py = startY + ry * scale + sy;
                            if (pass == 0) {
                                for (int oy = -2; oy <= 2; ++oy) {
                                    for (int ox = -2; ox <= 2; ++ox) {
                                        blendPx(px + ox, py + oy, 18u, 10u, 28u, alpha * 0.85f);
                                    }
                                }
                            } else {
                                blendPx(px, py, r, g, b, alpha);
                            }
                        }
                    }
                }
            }
        }
    }
}
} // namespace

void MeleeCombatSystem::renderWorldOverlayOnto(renderer::ImageRGBA8& targetImage,
                                               const Mat4& viewProjMatrix,
                                               bool drawEnemyHealthBars,
                                               std::uint32_t lockedTargetEntityId) const {
    if (targetImage.width == 0u || targetImage.height == 0u) return;
    const float fW = static_cast<float>(targetImage.width);
    const float fH = static_cast<float>(targetImage.height);

    auto projectWorld = [&](Vec3 wp, int& outX, int& outY) -> bool {
        const Vec4 clip = viewProjMatrix * Vec4{wp.x, wp.y, wp.z, 1.0f};
        if (clip.w <= 0.1f) return false;
        const float ndcX = clip.x / clip.w;
        const float ndcY = clip.y / clip.w;
        if (ndcX < -1.15f || ndcX > 1.15f || ndcY < -1.15f || ndcY > 1.15f) return false;
        outX = static_cast<int>((ndcX * 0.5f + 0.5f) * fW);
        outY = static_cast<int>((ndcY * 0.5f + 0.5f) * fH); // match SoftwareRenderer world->screen mapping
        return true;
    };

    // 1. World-space Enemy HP Bars above alive ShrineEnemy combatants
    if (drawEnemyHealthBars) {
        for (const auto& c : combatants_) {
            if (!c.alive || c.faction != CombatFaction::ShrineEnemy) continue;
            int sx = 0, sy = 0;
            if (!projectWorld(c.hurtCapsule.tip + Vec3{0.0f, 0.32f, 0.0f}, sx, sy)) continue;
            const int barW = 92;
            const int barH = 8;
            const int x0 = std::clamp(sx - barW / 2, 2, static_cast<int>(targetImage.width) - barW - 2);
            const int y0 = std::clamp(sy, 2, static_cast<int>(targetImage.height) - barH - 2);
            const float pct = std::clamp(static_cast<float>(c.hp) / static_cast<float>(std::max(1, c.maxHp)), 0.0f, 1.0f);
            const int fillW = static_cast<int>(std::round(pct * static_cast<float>(barW)));

            for (int y = y0 - 2; y < y0 + barH + 2; ++y) {
                for (int x = x0 - 2; x < x0 + barW + 2; ++x) {
                    const std::size_t idx = (static_cast<std::size_t>(y) * targetImage.width + static_cast<std::size_t>(x)) * 4u;
                    const bool border = (x < x0 || x >= x0 + barW || y < y0 || y >= y0 + barH);
                    if (border) {
                        targetImage.pixels[idx + 0u] = 24u;
                        targetImage.pixels[idx + 1u] = 16u;
                        targetImage.pixels[idx + 2u] = 36u;
                    } else if (x - x0 < fillW) {
                        targetImage.pixels[idx + 0u] = 255u;
                        targetImage.pixels[idx + 1u] = (c.hitFlashTimer > 0.0f) ? 235u : 78u;
                        targetImage.pixels[idx + 2u] = 132u;
                    } else {
                        targetImage.pixels[idx + 0u] = 42u;
                        targetImage.pixels[idx + 1u] = 30u;
                        targetImage.pixels[idx + 2u] = 58u;
                    }
                }
            }
        }
    }

    // 2. Stylized Anime Floating Damage Popups
    for (const auto& p : popups_) {
        int sx = 0, sy = 0;
        if (!projectWorld(p.worldPos, sx, sy)) continue;
        // Keep top-left player HUD card clean from overlapping distant world popups
        if (sx < static_cast<int>(targetImage.width * 0.27f) &&
            sy < static_cast<int>(targetImage.height * 0.34f)) {
            continue;
        }
        const float t = saturate(p.ageSec / std::max(0.05f, p.lifetimeSec));
        const float alpha = 1.0f - smoothstep(0.68f, 1.0f, t);
        const int scale = p.isCritical ? 4 : 3;
        std::string txt = p.isHeal ? ("+" + std::to_string(p.damage) + " HP") : std::to_string(p.damage);
        if (!p.prefixLabel.empty()) {
            drawOutlinedText5x7(targetImage, sx, sy - scale * 8, p.prefixLabel, std::max(2, scale - 1),
                                255u, 224u, 92u, alpha);
        }
        if (p.isHeal) {
            drawOutlinedText5x7(targetImage, sx, sy, txt, scale, 96u, 255u, 178u, alpha);
        } else if (p.isCritical) {
            drawOutlinedText5x7(targetImage, sx, sy, txt, scale, 255u, 214u, 76u, alpha);
        } else {
            drawOutlinedText5x7(targetImage, sx, sy, txt, scale, 255u, 138u, 186u, alpha);
        }
    }

    // 3. Target Lock-On Diamond Reticle & Corner Brackets on Locked Enemy!
    if (lockedTargetEntityId != 0u) {
        if (const HurtboxCombatant* locked = findCombatant(lockedTargetEntityId); locked != nullptr && locked->alive) {
            const Vec3 center = (locked->hurtCapsule.base + locked->hurtCapsule.tip) * 0.5f;
            int lx = 0, ly = 0;
            if (projectWorld(center, lx, ly)) {
                const int rad = std::max(18, static_cast<int>(targetImage.height / 28u));
                auto putPx = [&](int px, int py, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
                    if (px < 0 || py < 0 || px >= static_cast<int>(targetImage.width) || py >= static_cast<int>(targetImage.height)) return;
                    const std::size_t idx = (static_cast<std::size_t>(py) * targetImage.width + static_cast<std::size_t>(px)) * 4u;
                    targetImage.pixels[idx + 0u] = r;
                    targetImage.pixels[idx + 1u] = g;
                    targetImage.pixels[idx + 2u] = b;
                };
                // Crisp outer dark border + luminous cyan/gold diamond reticle
                for (int t = -rad; t <= rad; ++t) {
                    const int rem = rad - std::abs(t);
                    for (int th = -1; th <= 1; ++th) {
                        putPx(lx + t, ly - rem + th, 56u, 242u, 255u);
                        putPx(lx + t, ly + rem + th, 56u, 242u, 255u);
                    }
                }
                drawOutlinedText5x7(targetImage, lx, ly - rad - 12, "LOCK-ON", 2, 72u, 245u, 255u, 0.96f);
            }
        }
    }
}

void MeleeCombatSystem::drawMeshSelectionSilhouetteOnto(
    renderer::ImageRGBA8& targetImage,
    const std::vector<MeshData>& selectedMeshes,
    const Mat4& modelMatrix,
    const Mat4& viewProjMatrix,
    Vec4 outlineColor,
    int thicknessPx) {
    if (targetImage.width == 0u || targetImage.height == 0u || selectedMeshes.empty()) return;

    const std::uint32_t w = targetImage.width;
    const std::uint32_t h = targetImage.height;
    std::vector<std::uint8_t> mask(static_cast<std::size_t>(w) * h, 0u);

    const Mat4 mvp = viewProjMatrix * modelMatrix;
    const float fw = static_cast<float>(w);
    const float fh = static_cast<float>(h);

    // Rasterize selected GameObject triangles into binary screen-space silhouette mask!
    for (const MeshData& mesh : selectedMeshes) {
        for (std::size_t i = 0; i + 2u < mesh.indices.size(); i += 3u) {
            const std::uint32_t i0 = mesh.indices[i + 0u];
            const std::uint32_t i1 = mesh.indices[i + 1u];
            const std::uint32_t i2 = mesh.indices[i + 2u];
            if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) continue;

            Vec2 s[3]{};
            bool valid = true;
            for (int k = 0; k < 3; ++k) {
                const Vertex& v = mesh.vertices[(k == 0) ? i0 : (k == 1) ? i1 : i2];
                const Vec4 clip = mvp * Vec4{v.position[0], v.position[1], v.position[2], 1.0f};
                if (clip.w <= 0.08f) { valid = false; break; }
                s[k].x = ((clip.x / clip.w) * 0.5f + 0.5f) * fw;
                s[k].y = ((clip.y / clip.w) * 0.5f + 0.5f) * fh; // SoftwareRenderer screen-Y convention
            }
            if (!valid) continue;

            const int minX = std::max(0, static_cast<int>(std::floor(std::min({s[0].x, s[1].x, s[2].x}))));
            const int maxX = std::min(static_cast<int>(w) - 1, static_cast<int>(std::ceil(std::max({s[0].x, s[1].x, s[2].x}))));
            const int minY = std::max(0, static_cast<int>(std::floor(std::min({s[0].y, s[1].y, s[2].y}))));
            const int maxY = std::min(static_cast<int>(h) - 1, static_cast<int>(std::ceil(std::max({s[0].y, s[1].y, s[2].y}))));

            const float area = (s[1].x - s[0].x) * (s[2].y - s[0].y) - (s[1].y - s[0].y) * (s[2].x - s[0].x);
            if (std::abs(area) < 0.25f) continue;

            for (int py = minY; py <= maxY; ++py) {
                const float fy = static_cast<float>(py) + 0.5f;
                for (int px = minX; px <= maxX; ++px) {
                    const float fx = static_cast<float>(px) + 0.5f;
                    const float w0 = ((s[2].x - s[1].x) * (fy - s[1].y) - (s[2].y - s[1].y) * (fx - s[1].x)) / area;
                    const float w1 = ((s[0].x - s[2].x) * (fy - s[2].y) - (s[0].y - s[2].y) * (fx - s[2].x)) / area;
                    const float w2 = 1.0f - w0 - w1;
                    if (w0 >= -0.001f && w1 >= -0.001f && w2 >= -0.001f) {
                        mask[static_cast<std::size_t>(py) * w + static_cast<std::size_t>(px)] = 1u;
                    }
                }
            }
        }
    }

    // Dilate exterior silhouette border by `thicknessPx` in crisp Unity Selection Orange (#FF8C1A)!
    const int rad = std::clamp(thicknessPx, 1, 5);
    const std::uint8_t outR = static_cast<std::uint8_t>(clamp(outlineColor.x * 255.0f, 0.0f, 255.0f));
    const std::uint8_t outG = static_cast<std::uint8_t>(clamp(outlineColor.y * 255.0f, 0.0f, 255.0f));
    const std::uint8_t outB = static_cast<std::uint8_t>(clamp(outlineColor.z * 255.0f, 0.0f, 255.0f));
    const float alpha = saturate(outlineColor.w);

    for (int py = rad; py < static_cast<int>(h) - rad; ++py) {
        for (int px = rad; px < static_cast<int>(w) - rad; ++px) {
            if (mask[static_cast<std::size_t>(py) * w + static_cast<std::size_t>(px)] != 0u) continue;
            bool touchesInside = false;
            for (int dy = -rad; dy <= rad && !touchesInside; ++dy) {
                for (int dx = -rad; dx <= rad; ++dx) {
                    if (dx * dx + dy * dy > rad * rad + 1) continue;
                    if (mask[static_cast<std::size_t>(py + dy) * w + static_cast<std::size_t>(px + dx)] != 0u) {
                        touchesInside = true;
                        break;
                    }
                }
            }
            if (touchesInside) {
                std::uint8_t* dst = &targetImage.pixels[(static_cast<std::size_t>(py) * w + static_cast<std::size_t>(px)) * 4u];
                dst[0] = static_cast<std::uint8_t>(lerp(static_cast<float>(dst[0]), static_cast<float>(outR), alpha));
                dst[1] = static_cast<std::uint8_t>(lerp(static_cast<float>(dst[1]), static_cast<float>(outG), alpha));
                dst[2] = static_cast<std::uint8_t>(lerp(static_cast<float>(dst[2]), static_cast<float>(outB), alpha));
            }
        }
    }
}

// ============================================================================
// 3. ThirdPersonSpringArmCamera — Anti-Clip Jolt & BVH Raycast
// ============================================================================
renderer::CameraSetup ThirdPersonSpringArmCamera::evaluateCamera(
    Vec3 characterFeetWorldPos,
    Vec2 lookDeltaRadians,
    float dtSeconds,
    const JoltPhysicsWorld* optionalJolt,
    const SceneBVH* optionalBvh,
    Vec3 shakeOffset) {

    yawRadians -= lookDeltaRadians.x;
    pitchRadians = std::clamp(pitchRadians + lookDeltaRadians.y, -0.18f, 1.12f);

    const Vec3 pivot = characterFeetWorldPos + pivotHeightOffset;
    if (lockOnActive_) {
        const Vec3 toTarget = lockOnWorldPos_ - pivot;
        const float horizDist = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
        if (horizDist > 0.25f) {
            const float desiredYaw = std::atan2(-toTarget.x, -toTarget.z) + 0.16f; // slight over-the-shoulder framing
            float diff = desiredYaw - yawRadians;
            while (diff > std::numbers::pi_v<float>)  diff -= 2.0f * std::numbers::pi_v<float>;
            while (diff < -std::numbers::pi_v<float>) diff += 2.0f * std::numbers::pi_v<float>;
            yawRadians += diff * std::min(1.0f, dtSeconds * 8.0f);
        }
    }

    const Vec3 armDir = normalize(Vec3{
        std::sin(yawRadians) * std::cos(pitchRadians),
        std::sin(pitchRadians),
        std::cos(yawRadians) * std::cos(pitchRadians),
    });

    float allowedDist = targetArmLength;
    clippedLastFrame_ = false;

    if (optionalJolt != nullptr) {
        const JoltRayHit hit = optionalJolt->castRay(pivot, armDir, targetArmLength + wallSafetyMargin);
        if (hit.hit) {
            allowedDist = std::min(allowedDist, std::max(minArmLength, hit.distance - wallSafetyMargin));
            clippedLastFrame_ = true;
        }
    }
    if (optionalBvh != nullptr && !optionalBvh->empty()) {
        Ray ray{};
        ray.origin = pivot;
        ray.direction = armDir;
        ray.tMin = 0.15f;
        ray.tMax = targetArmLength + wallSafetyMargin;
        const RayHit bHit = optionalBvh->raycastClosest(ray);
        if (bHit.hit) {
            allowedDist = std::min(allowedDist, std::max(minArmLength, bHit.t - wallSafetyMargin));
            clippedLastFrame_ = true;
        }
    }

    // Instant pull-in on obstacle collision; smooth spring recovery when clear!
    if (allowedDist < smoothedArmLength_) {
        smoothedArmLength_ = allowedDist;
    } else {
        smoothedArmLength_ = mix(smoothedArmLength_, allowedDist, std::min(1.0f, dtSeconds * 9.5f));
    }

    Vec3 eye = pivot + armDir * smoothedArmLength_ + shakeOffset;
    // Floor safety clamp
    eye.y = std::max(eye.y, characterFeetWorldPos.y + 0.30f);

    const Vec3 focusTarget = lockOnActive_
                                 ? mix(pivot, lockOnWorldPos_, 0.42f) + shakeOffset * 0.5f
                                 : (pivot - Vec3{0.0f, 0.14f, 0.0f} + shakeOffset * 0.5f);

    renderer::CameraSetup cam{};
    cam.position = eye;
    cam.target = focusTarget;
    cam.verticalFovDeg = verticalFovDeg;
    return cam;
}

} // namespace sakura
