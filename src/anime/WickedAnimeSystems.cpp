#include "sakura/anime/WickedAnimeSystems.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>

namespace sakura::anime {

namespace {

float nextRandom01(std::uint32_t& state) noexcept {
    // xorshift32
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(state & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

float nextRandomRange(std::uint32_t& state, float lo, float hi) noexcept {
    return lerp(lo, hi, nextRandom01(state));
}

std::string toUpperAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return s;
}

Vec3 catmullRom(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, float t) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) +
                   (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

std::size_t countSubstringOccurrences(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return 0;
    std::size_t count = 0;
    std::size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

std::string extractJsonStringField(const std::string& json, const std::string& key) {
    const std::string pattern = "\"" + key + "\"";
    const std::size_t keyPos = json.find(pattern);
    if (keyPos == std::string::npos) return {};
    const std::size_t colonPos = json.find(':', keyPos + pattern.size());
    if (colonPos == std::string::npos) return {};
    const std::size_t firstQuote = json.find('"', colonPos + 1);
    if (firstQuote == std::string::npos) return {};
    const std::size_t secondQuote = json.find('"', firstQuote + 1);
    if (secondQuote == std::string::npos) return {};
    return json.substr(firstQuote + 1, secondQuote - firstQuote - 1);
}

} // namespace

const char* expressionPresetName(ExpressionPreset preset) noexcept {
    switch (preset) {
        case ExpressionPreset::Happy: return "Happy";
        case ExpressionPreset::Angry: return "Angry";
        case ExpressionPreset::Sad: return "Sad";
        case ExpressionPreset::Relaxed: return "Relaxed";
        case ExpressionPreset::Surprised: return "Surprised";
        case ExpressionPreset::Aa: return "Aa";
        case ExpressionPreset::Ih: return "Ih";
        case ExpressionPreset::Ou: return "Ou";
        case ExpressionPreset::Ee: return "Ee";
        case ExpressionPreset::Oh: return "Oh";
        case ExpressionPreset::Blink: return "Blink";
        case ExpressionPreset::BlinkLeft: return "BlinkLeft";
        case ExpressionPreset::BlinkRight: return "BlinkRight";
        case ExpressionPreset::LookUp: return "LookUp";
        case ExpressionPreset::LookDown: return "LookDown";
        case ExpressionPreset::LookLeft: return "LookLeft";
        case ExpressionPreset::LookRight: return "LookRight";
        case ExpressionPreset::Neutral:
        case ExpressionPreset::Count:
        default: return "Neutral";
    }
}

const char* wickedShaderTypeName(WickedShaderType type) noexcept {
    switch (type) {
        case WickedShaderType::PBR: return "PBR";
        case WickedShaderType::MToon: return "VRM MToon";
        case WickedShaderType::WickedCartoon: return "Wicked Cartoon (2-Stage SSS)";
        case WickedShaderType::AnisotropicHair: return "Anisotropic Hair + Angel Ring";
        case WickedShaderType::ClothSheen: return "Charlie Cloth Sheen";
        case WickedShaderType::ClearcoatEye: return "Clearcoat Cornea Eye";
        case WickedShaderType::Unlit:
        default: return "Unlit";
    }
}

ExpressionComponent ExpressionComponent::makeDefaultVrmSet() {
    ExpressionComponent comp;
    comp.presetIndices.fill(-1);
    const std::size_t count = static_cast<std::size_t>(ExpressionPreset::Count);
    comp.expressions.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto preset = static_cast<ExpressionPreset>(i);
        ExpressionEntry entry;
        entry.name = expressionPresetName(preset);
        entry.preset = preset;
        // Just like VRM models imported in Wicked Engine: Happy closes eyes slightly or blends mouth,
        // Angry/Surprised can blend blink when weighted strongly.
        if (preset == ExpressionPreset::Happy) {
            entry.overrideMouth = ExpressionOverride::Blend;
        }
        comp.presetIndices[i] = static_cast<int>(comp.expressions.size());
        comp.expressions.push_back(entry);
    }
    return comp;
}

void ExpressionComponent::setPresetWeight(ExpressionPreset preset, float weight, bool binary) {
    const auto idx = static_cast<std::size_t>(preset);
    if (idx >= presetIndices.size()) return;
    const int entryIdx = presetIndices[idx];
    if (entryIdx < 0 || static_cast<std::size_t>(entryIdx) >= expressions.size()) return;
    expressions[static_cast<std::size_t>(entryIdx)].weight = saturate(weight);
    expressions[static_cast<std::size_t>(entryIdx)].isBinary = binary;
}

float ExpressionComponent::getPresetWeight(ExpressionPreset preset) const noexcept {
    const auto idx = static_cast<std::size_t>(preset);
    if (idx >= presetIndices.size()) return 0.0f;
    const int entryIdx = presetIndices[idx];
    if (entryIdx < 0 || static_cast<std::size_t>(entryIdx) >= expressions.size()) return 0.0f;
    return expressions[static_cast<std::size_t>(entryIdx)].effectiveWeight();
}

void ExpressionComponent::update(float dtSeconds) noexcept {
    if (dtSeconds <= 0.0f) return;

    // 1. Procedural blink (ported from Wicked Engine Scene::RunExpressionUpdateSystem)
    if (blinkFrequency > 0.0f) {
        blinkTimer += blinkFrequency * dtSeconds;
        const int blinkIdx = presetIndices[static_cast<std::size_t>(ExpressionPreset::Blink)];
        if (blinkIdx >= 0 && static_cast<std::size_t>(blinkIdx) < expressions.size() && blinkTimer >= 1.0f) {
            ExpressionEntry& blinkExpr = expressions[static_cast<std::size_t>(blinkIdx)];
            const int safeBlinkCount = std::max(1, blinkCount);
            const float oneBlinkLen = std::max(0.02f, blinkLength * blinkFrequency);
            const float allBlinkLen = oneBlinkLen * static_cast<float>(safeBlinkCount);
            const float tNorm = (blinkTimer - 1.0f) / allBlinkLen;
            const float currentIndex = std::floor(lerp(0.0f, static_cast<float>(safeBlinkCount), saturate(tNorm)));
            const float blinkTrim = 1.0f + oneBlinkLen * currentIndex;
            const float blinkState = (blinkTimer - blinkTrim) / oneBlinkLen;
            if (blinkState < 0.5f) {
                blinkExpr.weight = saturate(blinkState * 2.0f);
            } else {
                blinkExpr.weight = saturate(1.0f - (blinkState - 0.5f) * 2.0f);
            }
            if (blinkTimer >= 1.0f + allBlinkLen) {
                blinkExpr.weight = 0.0f;
                blinkTimer = -nextRandomRange(rngState, 0.0f, 0.85f);
            }
        }
    }

    // 2. Procedural look-away saccades (ported from Wicked Engine Scene::RunExpressionUpdateSystem)
    if (lookFrequency > 0.0f) {
        if (lookTimer == 0.0f) {
            const float vertical = nextRandomRange(rngState, -1.0f, 1.0f);
            const float horizontal = nextRandomRange(rngState, -1.0f, 1.0f);
            lookWeights[0] = saturate(-vertical); // LookDown
            lookWeights[1] = saturate(vertical);  // LookUp
            lookWeights[2] = saturate(-horizontal); // LookLeft
            lookWeights[3] = saturate(horizontal);  // LookRight
        }
        lookTimer += lookFrequency * dtSeconds;
        if (lookTimer >= 1.0f) {
            const std::array<ExpressionPreset, 4> lookPresets{
                ExpressionPreset::LookDown,
                ExpressionPreset::LookUp,
                ExpressionPreset::LookLeft,
                ExpressionPreset::LookRight,
            };
            const float duration = std::max(0.05f, lookLength * lookFrequency);
            const float lookState = (lookTimer - 1.0f) / duration;
            for (std::size_t k = 0; k < 4; ++k) {
                const int idx = presetIndices[static_cast<std::size_t>(lookPresets[k])];
                if (idx >= 0 && static_cast<std::size_t>(idx) < expressions.size()) {
                    float w = 0.0f;
                    if (lookState < 0.25f) {
                        w = lerp(0.0f, lookWeights[k], saturate(lookState * 4.0f));
                    } else if (lookState < 0.75f) {
                        w = lookWeights[k];
                    } else {
                        w = lerp(lookWeights[k], 0.0f, saturate((lookState - 0.75f) * 4.0f));
                    }
                    expressions[static_cast<std::size_t>(idx)].weight = w;
                }
            }
            if (lookTimer >= 1.0f + duration) {
                lookTimer = -nextRandomRange(rngState, 0.0f, 0.9f);
                const float vertical = nextRandomRange(rngState, -1.0f, 1.0f);
                const float horizontal = nextRandomRange(rngState, -1.0f, 1.0f);
                lookWeights[0] = saturate(-vertical);
                lookWeights[1] = saturate(vertical);
                lookWeights[2] = saturate(-horizontal);
                lookWeights[3] = saturate(horizontal);
            }
        }
    }

    // 3. Deterministic Japanese vowel articulation envelope when standalone `forceTalking` is active
    //    (Real-time voice audio uses AudioEngine::analyzeFormantLipSync 512-pt Radix-2 FFT + 13-coeff MFCC + F1/F2 formants!)
    const std::array<ExpressionPreset, 5> phonemes{
        ExpressionPreset::Aa, ExpressionPreset::Ih, ExpressionPreset::Ou,
        ExpressionPreset::Ee, ExpressionPreset::Oh};
    if (forceTalking) {
        static constexpr std::array<ExpressionPreset, 6> phraseVowels{
            ExpressionPreset::Aa, ExpressionPreset::Ou, ExpressionPreset::Aa,
            ExpressionPreset::Ee, ExpressionPreset::Ih, ExpressionPreset::Oh};
        talkingTimer += dtSeconds * 5.2f;
        const std::size_t sylIdx = static_cast<std::size_t>(std::floor(talkingTimer)) % phraseVowels.size();
        const float sylPhase = talkingTimer - std::floor(talkingTimer);
        currentTalkingPhoneme = phraseVowels[sylIdx];
        const float wave = std::sin(sylPhase * std::numbers::pi_v<float>);
        for (ExpressionPreset p : phonemes) {
            const int idx = presetIndices[static_cast<std::size_t>(p)];
            if (idx >= 0 && static_cast<std::size_t>(idx) < expressions.size()) {
                const float target = (p == currentTalkingPhoneme) ? (0.85f * wave) : 0.0f;
                expressions[static_cast<std::size_t>(idx)].weight =
                    lerp(expressions[static_cast<std::size_t>(idx)].weight, target, saturate(dtSeconds * 18.0f));
            }
        }
    }
}

EvaluatedFacialPose ExpressionComponent::evaluatePose() const noexcept {
    float mouthBlock = 0.0f;
    float blinkBlock = 0.0f;
    float lookBlock = 0.0f;
    for (const ExpressionEntry& expr : expressions) {
        const float w = expr.effectiveWeight();
        if (w <= 0.001f) continue;
        if (expr.overrideMouth == ExpressionOverride::Block) mouthBlock = 1.0f;
        else if (expr.overrideMouth == ExpressionOverride::Blend) mouthBlock = std::max(mouthBlock, w * 0.55f);

        if (expr.overrideBlink == ExpressionOverride::Block) blinkBlock = 1.0f;
        else if (expr.overrideBlink == ExpressionOverride::Blend) blinkBlock = std::max(blinkBlock, w);

        if (expr.overrideLook == ExpressionOverride::Block) lookBlock = 1.0f;
        else if (expr.overrideLook == ExpressionOverride::Blend) lookBlock = std::max(lookBlock, w);
    }

    const float mouthScale = 1.0f - saturate(mouthBlock);
    const float blinkScale = 1.0f - saturate(blinkBlock);
    const float lookScale = 1.0f - saturate(lookBlock);

    EvaluatedFacialPose pose{};
    pose.happy = getPresetWeight(ExpressionPreset::Happy);
    pose.angry = getPresetWeight(ExpressionPreset::Angry);
    pose.sad = getPresetWeight(ExpressionPreset::Sad);
    pose.relaxed = getPresetWeight(ExpressionPreset::Relaxed);
    pose.surprised = getPresetWeight(ExpressionPreset::Surprised);

    const float blinkBoth = getPresetWeight(ExpressionPreset::Blink) * blinkScale;
    const float blinkL = getPresetWeight(ExpressionPreset::BlinkLeft) * blinkScale;
    const float blinkR = getPresetWeight(ExpressionPreset::BlinkRight) * blinkScale;
    // Anime happy squint gently narrows the eyes too
    pose.blinkLeft = saturate(std::max(blinkBoth, blinkL) + pose.happy * 0.32f + pose.relaxed * 0.45f);
    pose.blinkRight = saturate(std::max(blinkBoth, blinkR) + pose.happy * 0.32f + pose.relaxed * 0.45f);

    const float aa = getPresetWeight(ExpressionPreset::Aa) * mouthScale;
    const float ih = getPresetWeight(ExpressionPreset::Ih) * mouthScale;
    const float ou = getPresetWeight(ExpressionPreset::Ou) * mouthScale;
    const float ee = getPresetWeight(ExpressionPreset::Ee) * mouthScale;
    const float oh = getPresetWeight(ExpressionPreset::Oh) * mouthScale;

    pose.mouthOpen = saturate(aa * 1.0f + oh * 0.78f + ee * 0.42f + ou * 0.35f +
                              pose.happy * 0.36f + pose.surprised * 0.82f);
    pose.mouthWide = clamp(ih * 0.75f + ee * 0.85f + pose.happy * 0.72f - ou * 0.55f - oh * 0.35f, -0.75f, 1.0f);
    pose.mouthRound = saturate(ou * 0.95f + oh * 0.80f + pose.surprised * 0.65f);

    pose.lookHorizontal = clamp((getPresetWeight(ExpressionPreset::LookRight) -
                                 getPresetWeight(ExpressionPreset::LookLeft)) * lookScale,
                                -1.0f, 1.0f);
    pose.lookVertical = clamp((getPresetWeight(ExpressionPreset::LookUp) -
                               getPresetWeight(ExpressionPreset::LookDown)) * lookScale,
                              -1.0f, 1.0f);
    return pose;
}

HumanoidComponent::HumanoidComponent() {
    boneInstances.fill(-1);
}

void HumanoidComponent::updateLookAt(Vec3 headWorldPos, Quat characterRootRot, float dtSeconds) noexcept {
    Quat desiredHead = Quat::identity();
    Quat desiredEye = Quat::identity();

    if (lookAtEnabled) {
        const Quat invRoot = {
            -characterRootRot.x, -characterRootRot.y, -characterRootRot.z, characterRootRot.w};
        const Vec3 toTargetWorld = lookAtTarget - headWorldPos;
        if (length(toTargetWorld) > 1.0e-4f) {
            const Vec3 localDir = normalize(rotateVec3(invRoot, toTargetWorld));
            const float yaw = clamp(std::atan2(localDir.x, localDir.z * defaultFacing),
                                    -headRotationMax.x, headRotationMax.x);
            const float pitch = clamp(-std::asin(clamp(localDir.y, -1.0f, 1.0f)),
                                      -headRotationMax.y, headRotationMax.y);
            desiredHead = quatFromEulerXYZ({pitch, yaw, 0.0f});

            const float eyeYaw = clamp(std::atan2(localDir.x, localDir.z * defaultFacing) * 0.55f,
                                       -eyeRotationMax.x, eyeRotationMax.x);
            const float eyePitch = clamp(-std::asin(clamp(localDir.y, -1.0f, 1.0f)) * 0.55f,
                                         -eyeRotationMax.y, eyeRotationMax.y);
            desiredEye = quatFromEulerXYZ({eyePitch, eyeYaw, 0.0f});
        }
    }

    const float headBlend = dtSeconds <= 0.0f ? 1.0f : saturate(headRotationSpeed * dtSeconds * 12.0f);
    const float eyeBlend = dtSeconds <= 0.0f ? 1.0f : saturate(eyeRotationSpeed * dtSeconds * 14.0f);

    headDeltaRotation = slerp(headDeltaRotation, desiredHead, headBlend);
    leftEyeDeltaRotation = slerp(leftEyeDeltaRotation, desiredEye, eyeBlend);
    rightEyeDeltaRotation = slerp(rightEyeDeltaRotation, desiredEye, eyeBlend);
}

Vec3 SpringCollider::resolveSphereCollision(Vec3 point, float hitRadius) const noexcept {
    const float combined = worldRadius + hitRadius;
    if (shape == ColliderShape::Sphere) {
        const Vec3 delta = point - worldCenter;
        const float dist = length(delta);
        if (dist < combined) {
            const Vec3 n = dist > 1.0e-5f ? (delta / dist) : Vec3{0.0f, 1.0f, 0.0f};
            return worldCenter + n * combined;
        }
        return point;
    }
    if (shape == ColliderShape::Capsule) {
        const Vec3 seg = worldTail - worldCenter;
        const float segLen2 = dot(seg, seg);
        float t = 0.0f;
        if (segLen2 > 1.0e-6f) {
            t = saturate(dot(point - worldCenter, seg) / segLen2);
        }
        const Vec3 closest = worldCenter + seg * t;
        const Vec3 delta = point - closest;
        const float dist = length(delta);
        if (dist < combined) {
            const Vec3 n = dist > 1.0e-5f ? (delta / dist) : Vec3{0.0f, 0.0f, -1.0f};
            return closest + n * combined;
        }
        return point;
    }
    // Plane collider (VRMC_springBone_extended_collider)
    const Vec3 planeNormal = normalize(worldTail);
    if (length(planeNormal) < 1.0e-5f) return point;
    const float signedDist = dot(point - worldCenter, planeNormal);
    if (signedDist < hitRadius) {
        return point + planeNormal * (hitRadius - signedDist);
    }
    return point;
}

void SpringPhysicsSystem::resetAll(const Mat4& rootTransform, const Mat4& headTransform) noexcept {
    for (SpringCollider& col : colliders) {
        const Mat4& space = (col.parentBoneInstance == 0) ? headTransform : rootTransform;
        col.worldCenter = transformPoint(space, col.offset);
        col.worldTail = (col.shape == ColliderShape::Plane)
                            ? normalize(transformDirection(space, col.tail))
                            : transformPoint(space, col.tail);
        col.worldRadius = col.radius;
    }

    for (std::size_t i = 0; i < nodes.size(); ++i) {
        SpringNode& node = nodes[i];
        const Mat4& anchorSpace = (node.parentSpringIndex == -2) ? headTransform : rootTransform;
        if (node.parentSpringIndex >= 0 && static_cast<std::size_t>(node.parentSpringIndex) < i) {
            node.worldRoot = nodes[static_cast<std::size_t>(node.parentSpringIndex)].currentTail;
        } else {
            node.worldRoot = transformPoint(anchorSpace, node.localAnchor);
        }
        const Vec3 worldAxis = normalize(transformDirection(anchorSpace, node.restBoneAxis));
        const float len = std::max(node.boneLength, 0.02f);
        node.currentTail = node.worldRoot + worldAxis * len;
        node.prevTail = node.currentTail;
        node.currentRotation = Quat::identity();
        node.initialized = true;
    }
}

void SpringPhysicsSystem::step(float dtSeconds, float elapsedSeconds,
                               const Mat4& rootTransform, const Mat4& headTransform) noexcept {
    const float safeDt = clamp(dtSeconds, 0.0f, 0.05f);

    // Update colliders in world space
    for (SpringCollider& col : colliders) {
        const Mat4& space = (col.parentBoneInstance == 0) ? headTransform : rootTransform;
        col.worldCenter = transformPoint(space, col.offset);
        col.worldTail = (col.shape == ColliderShape::Plane)
                            ? normalize(transformDirection(space, col.tail))
                            : transformPoint(space, col.tail);
        col.worldRadius = col.radius;
    }

    const Vec3 windUnit = normalize(wind.direction);

    // Top-down Verlet update matching Wicked Engine's UpdateSpringsTopDownRecursive
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        SpringNode& node = nodes[i];
        const Mat4& anchorSpace = (node.parentSpringIndex == -2) ? headTransform : rootTransform;
        if (!node.initialized) {
            resetAll(rootTransform, headTransform);
        }

        if (node.parentSpringIndex >= 0 && static_cast<std::size_t>(node.parentSpringIndex) < i) {
            node.worldRoot = nodes[static_cast<std::size_t>(node.parentSpringIndex)].currentTail;
        } else {
            node.worldRoot = transformPoint(anchorSpace, node.localAnchor);
        }

        Vec3 restAxis = normalize(transformDirection(anchorSpace, node.restBoneAxis));
        if (length(restAxis) < 1.0e-5f) restAxis = {0.0f, -1.0f, 0.0f};
        const float len = std::max(node.boneLength, 0.02f);

        if (node.disabled || safeDt <= 1.0e-6f) {
            node.currentTail = node.worldRoot + restAxis * len;
            node.prevTail = node.currentTail;
            node.currentRotation = Quat::identity();
            continue;
        }

        const Vec3 inertia = (node.currentTail - node.prevTail) * (1.0f - saturate(node.dragForce));
        const Vec3 stiffness = restAxis * (node.stiffnessForce * 4.5f);

        Vec3 external{0.0f, 0.0f, 0.0f};
        if (node.windForce > 0.0f && length(windUnit) > 1.0e-5f) {
            const float phase = elapsedSeconds * wind.speed + dot(node.currentTail, windUnit) * wind.waveSize;
            const float gust = 0.62f + 0.38f * std::sin(phase) +
                               wind.turbulence * std::sin(phase * 2.37f + static_cast<float>(i) * 0.7f);
            external += windUnit * (gust * node.windForce * 2.2f);
        }
        if (node.gravityEnabled) {
            external += normalize(node.gravityDir) * (node.gravityPower * 2.4f);
        }

        Vec3 nextTail = node.currentTail + inertia + safeDt * (stiffness + external);
        Vec3 dir = normalize(nextTail - node.worldRoot);
        if (length(dir) < 1.0e-5f) dir = restAxis;
        nextTail = node.worldRoot + dir * len;

        // Resolve against Sphere, Capsule, and Plane colliders, then re-project bone length
        for (const SpringCollider& col : colliders) {
            nextTail = col.resolveSphereCollision(nextTail, node.hitRadius);
            Vec3 constrainedDir = normalize(nextTail - node.worldRoot);
            if (length(constrainedDir) < 1.0e-5f) constrainedDir = restAxis;
            nextTail = node.worldRoot + constrainedDir * len;
        }

        node.prevTail = node.currentTail;
        node.currentTail = nextTail;
        const Vec3 finalDir = normalize(nextTail - node.worldRoot);
        node.currentRotation = quatFromToRotation(restAxis, finalDir);
    }
}

TwoBoneIkResult solveTwoBoneIk(Vec3 rootPosition, Vec3 targetPosition, float upperLength,
                               float lowerLength, Vec3 poleTarget, float softnessMeters) {
    TwoBoneIkResult result{};
    const float l1 = std::max(upperLength, 1.0e-4f);
    const float l2 = std::max(lowerLength, 1.0e-4f);
    const Vec3 toTarget = targetPosition - rootPosition;
    const float rawDistance = length(toTarget);
    // Softness keeps the chain just short of full extension so the limb never locks rigid.
    const float maxReach = std::max(l1 + l2 - std::max(0.0f, softnessMeters), std::abs(l1 - l2) + 1.0e-3f);
    const float distance = clamp(rawDistance, std::abs(l1 - l2) + 1.0e-3f, maxReach);
    result.reachable = rawDistance <= maxReach;

    const Vec3 dir = (rawDistance > 1.0e-5f) ? normalize(toTarget) : Vec3{0.0f, -1.0f, 0.0f};
    const float cosRoot = clamp((l1 * l1 + distance * distance - l2 * l2) / std::max(2.0f * l1 * distance, 1.0e-5f),
                                -1.0f, 1.0f);
    const float sinRoot = std::sqrt(std::max(0.0f, 1.0f - cosRoot * cosRoot));

    // Project the pole onto the plane perpendicular to the chain, falling back to a stable axis
    // when the pole is degenerate or parallel to the chain.
    Vec3 bendDir = poleTarget - rootPosition;
    bendDir = bendDir - dir * dot(bendDir, dir);
    if (length(bendDir) < 1.0e-5f) {
        const Vec3 axis = (std::abs(dir.y) < 0.98f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
        bendDir = axis - dir * dot(axis, dir);
    }
    bendDir = normalize(bendDir);
    result.poleDirection = bendDir;

    result.jointPosition = rootPosition + (dir * cosRoot + bendDir * sinRoot) * l1;
    result.endPosition = rootPosition + dir * distance;
    result.extension = clamp(distance / (l1 + l2), 0.0f, 1.0f);
    return result;
}

void TwoBoneIKChain::solve() noexcept {
    if (!enabled) return;
    // Delegates to the shared analytic solver: `poleVector` is authored as a direction, so the
    // solver receives it as a point offset from the root.
    const TwoBoneIkResult solved =
        solveTwoBoneIk(rootPos, targetPos, upperLength, lowerLength, rootPos + poleVector);
    midPos = solved.jointPosition;
    endPos = solved.endPosition;
}

void RibbonTrail::clear() noexcept {
    points.clear();
    cutIndices.clear();
}

void RibbonTrail::addPoint(Vec3 position, float width, Vec4 color) {
    points.push_back({position, width, color});
}

void RibbonTrail::cut() {
    if (!points.empty()) {
        cutIndices.push_back(points.size());
    }
}

void RibbonTrail::fade(float amount) noexcept {
    for (TrailPoint& pt : points) {
        pt.color.w = std::max(0.0f, pt.color.w - amount);
        pt.width = std::max(0.0f, pt.width * (1.0f - amount * 0.35f));
    }
    points.erase(std::remove_if(points.begin(), points.end(),
                                [](const TrailPoint& p) { return p.color.w <= 0.01f || p.width <= 1.0e-4f; }),
                 points.end());
}

MeshData RibbonTrail::buildCameraFacingMesh(Vec3 cameraPosition) const {
    MeshData mesh;
    mesh.name = "Wicked Ribbon Trail";
    if (points.size() < 2) return mesh;

    const std::uint32_t sub = std::max(subdivision, 1u);
    std::vector<TrailPoint> samples;
    samples.reserve((points.size() - 1) * sub + 1);

    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const TrailPoint& p0 = points[i > 0 ? i - 1 : i];
        const TrailPoint& p1 = points[i];
        const TrailPoint& p2 = points[i + 1];
        const TrailPoint& p3 = points[i + 2 < points.size() ? i + 2 : i + 1];

        const std::uint32_t steps = (i + 2 == points.size()) ? (sub + 1) : sub;
        for (std::uint32_t s = 0; s < steps; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(sub);
            TrailPoint sample{};
            sample.position = catmullRom(p0.position, p1.position, p2.position, p3.position, t);
            sample.width = lerp(p1.width, p2.width, t);
            sample.color = mix(p1.color, p2.color, t);
            samples.push_back(sample);
        }
    }

    if (samples.size() < 2) return mesh;

    mesh.vertices.reserve(samples.size() * 2);
    mesh.indices.reserve((samples.size() - 1) * 6);

    for (std::size_t i = 0; i < samples.size(); ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(samples.size() - 1);
        const Vec3 tangent = (i == 0)
                                 ? normalize(samples[1].position - samples[0].position)
                                 : (i + 1 == samples.size()
                                        ? normalize(samples[i].position - samples[i - 1].position)
                                        : normalize(samples[i + 1].position - samples[i - 1].position));
        const Vec3 toCam = normalize(cameraPosition - samples[i].position);
        Vec3 side = cross(tangent, toCam);
        if (length(side) < 1.0e-5f) side = {0.0f, 1.0f, 0.0f};
        side = normalize(side);
        const Vec3 normal = normalize(cross(side, tangent));

        // Taper smoothly at head and tail just like anime sword/magic arcs
        const float taper = std::sin(u * std::numbers::pi_v<float>);
        const float halfWidth = samples[i].width * 0.5f * (0.20f + 0.80f * taper);
        const Vec4 col = samples[i].color * baseTint;

        for (int s = 0; s < 2; ++s) {
            const float sign = (s == 0) ? -1.0f : 1.0f;
            const Vec3 pos = samples[i].position + side * (sign * halfWidth);
            Vertex v{};
            v.position[0] = pos.x;
            v.position[1] = pos.y;
            v.position[2] = pos.z;
            v.normal[0] = normal.x;
            v.normal[1] = normal.y;
            v.normal[2] = normal.z;
            v.uv[0] = u;
            v.uv[1] = (s == 0) ? 0.0f : 1.0f;
            v.color[0] = col.x;
            v.color[1] = col.y;
            v.color[2] = col.z;
            v.color[3] = col.w * taper;
            v.weights[0] = 1.0f;
            mesh.vertices.push_back(v);
        }

        if (i + 1 < samples.size()) {
            const auto base = static_cast<std::uint32_t>(i * 2);
            mesh.indices.insert(mesh.indices.end(),
                                {base, base + 2, base + 1, base + 1, base + 2, base + 3});
        }
    }
    return mesh;
}

// Ported directly from Wicked Engine's WickedEngine/shaders/capsuleShadowHF.hlsli
// (Oat & Sander 2007 "Ambient Aperture Lighting" / Jimenez et al. 2016)
float sphericalCapsIntersection(float cosCap1, float cosCap2, float cap2Radians, float cosDistance) noexcept {
    const float r1 = std::acos(clamp(cosCap1, 0.0f, 1.0f));
    const float r2 = cap2Radians;
    const float d = std::acos(clamp(cosDistance, -1.0f, 1.0f));

    if (std::min(r1, r2) <= std::max(r1, r2) - d) {
        return 1.0f - std::max(cosCap1, cosCap2);
    }
    if (r1 + r2 <= d) {
        return 0.0f;
    }

    const float delta = std::abs(r1 - r2);
    const float x = 1.0f - saturate((d - delta) / std::max(r1 + r2 - delta, 0.0001f));
    const float area = x * x * (-2.0f * x + 3.0f);
    return area * (1.0f - std::max(cosCap1, cosCap2));
}

float directionalOcclusionSphere(Vec3 pos, Vec3 sphereCenter, float sphereRadius,
                                 Vec3 coneDirUnit, float coneAngleRadians) noexcept {
    const Vec3 occluder = sphereCenter - pos;
    const float occluderLen2 = dot(occluder, occluder);
    if (occluderLen2 < 1.0e-7f) return 0.0f;
    const float invLen = 1.0f / std::sqrt(occluderLen2);
    const Vec3 occluderDir = occluder * invLen;

    const float cosPhi = dot(occluderDir, coneDirUnit);
    const float r2 = sphereRadius * sphereRadius;
    const float cosTheta = std::sqrt(occluderLen2 / (r2 + occluderLen2));
    const float cosCone = std::cos(coneAngleRadians);
    const float denom = std::max(1.0f - cosCone, 1.0e-5f);

    return saturate(1.0f - sphericalCapsIntersection(cosTheta, cosCone, coneAngleRadians, cosPhi) / denom);
}

float directionalOcclusionCapsule(Vec3 pos, const CapsuleOccluder& capsule,
                                  Vec3 coneDirUnit, float coneAngleRadians) noexcept {
    const Vec3 coneAxis = normalize(coneDirUnit);
    const Vec3 ld = capsule.pointB - capsule.pointA;
    const Vec3 l0 = capsule.pointA - pos;
    const float a = dot(coneAxis, ld);
    const float denom = dot(ld, ld) - a * a;
    float t = 0.0f;
    if (std::abs(denom) > 1.0e-6f) {
        t = saturate(dot(l0, coneAxis * a - ld) / denom);
    }
    const Vec3 posToRay = capsule.pointA + ld * t;
    return directionalOcclusionSphere(pos, posToRay, capsule.radius, coneAxis, coneAngleRadians);
}

// Ported from Wicked Engine's VRM_ToonMaterialCustomize (Editor/ModelImporter_GLTF.cpp)
void customizeVrmToonMaterial(const std::string& materialName, MaterialDefinition& material, bool& castsShadow) {
    const std::string upper = toUpperAscii(materialName);
    // Activate Wicked Cartoon / MToon 2-stage SSS mode (flags.x = 2u)
    material.uniform.flags.x = static_cast<unsigned int>(WickedShaderType::WickedCartoon);

    if (upper.find("SKIN") != std::string::npos || upper.find("FACE") != std::string::npos) {
        // Wicked Engine applies warm rose subsurface scattering rgb(255/255, 148/255, 142/255) on skin
        material.uniform.shadeColorFactor = {
            std::max(material.uniform.shadeColorFactor.x, 0.86f),
            material.uniform.shadeColorFactor.y * 0.92f + 0.06f,
            material.uniform.shadeColorFactor.z * 0.92f + 0.05f,
            0.90f};
        material.uniform.emissiveFactor.w = 0.06f; // soft wraparound shift
    }

    if (upper.find("EYE") != std::string::npos ||
        upper.find("FACEEYELINE") != std::string::npos ||
        upper.find("FACEEYELASH") != std::string::npos ||
        upper.find("FACEBROW") != std::string::npos ||
        upper.find("IRIS") != std::string::npos ||
        upper.find("CATCHLIGHT") != std::string::npos) {
        // Wicked Engine disables shadow casting on eye/eyeline/eyelash/brow meshes to prevent harsh face acne
        castsShadow = false;
    }

    if (upper.find("COAT") != std::string::npos ||
        upper.find("SKIRT") != std::string::npos ||
        upper.find("RIBBON") != std::string::npos ||
        upper.find("CLOTH") != std::string::npos) {
        // Enable Charlie cloth sheen bit (bit 1 of flags.z)
        material.uniform.flags.z |= 2u;
    }
}

VrmImportSummary parseVrmJsonMetadata(const std::string& jsonText,
                                      ExpressionComponent* outExpressions,
                                      SpringPhysicsSystem* outSprings) {
    VrmImportSummary summary{};
    summary.isVrm0 = jsonText.find("\"VRM\"") != std::string::npos;
    summary.isVrm1 = jsonText.find("\"VRMC_vrm\"") != std::string::npos;
    summary.title = extractJsonStringField(jsonText, "title");
    if (summary.title.empty()) summary.title = extractJsonStringField(jsonText, "name");
    summary.author = extractJsonStringField(jsonText, "author");
    if (summary.author.empty()) {
        summary.author = extractJsonStringField(jsonText, "authors");
    }

    summary.expressionCount = countSubstringOccurrences(jsonText, "\"binds\"") +
                              countSubstringOccurrences(jsonText, "\"morphTargetBinds\"");
    summary.springBoneCount = countSubstringOccurrences(jsonText, "\"stiffiness\"") +
                              countSubstringOccurrences(jsonText, "\"stiffness\"");
    summary.colliderCount = countSubstringOccurrences(jsonText, "\"hitRadius\"") +
                            countSubstringOccurrences(jsonText, "\"sphere\"") +
                            countSubstringOccurrences(jsonText, "\"capsule\"");
    summary.humanoidBoneCount = countSubstringOccurrences(jsonText, "\"humanBones\"") > 0
                                    ? std::max<std::size_t>(1u, countSubstringOccurrences(jsonText, "\"node\""))
                                    : 0u;
    summary.mtoonMaterialCount = countSubstringOccurrences(jsonText, "VRM/MToon") +
                                 countSubstringOccurrences(jsonText, "VRMC_materials_mtoon");

    if (outExpressions != nullptr && (summary.isVrm0 || summary.isVrm1)) {
        *outExpressions = ExpressionComponent::makeDefaultVrmSet();
        if (jsonText.find("\"isBinary\":true") != std::string::npos ||
            jsonText.find("\"isBinary\": true") != std::string::npos) {
            outExpressions->setPresetWeight(ExpressionPreset::Surprised, 0.0f, true);
        }
    }
    if (outSprings != nullptr && summary.springBoneCount > 0 && outSprings->nodes.empty()) {
        SpringNode sample{};
        sample.name = "Imported VRM Spring Chain";
        sample.stiffnessForce = 0.35f;
        sample.dragForce = 0.25f;
        sample.windForce = 0.45f;
        outSprings->nodes.push_back(sample);
    }
    return summary;
}

} // namespace sakura::anime
