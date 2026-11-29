#include "sakura/engine/AnimStateMachine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace sakura {

namespace {
constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;

float clipDurationSeconds(AnimStateId s) noexcept {
    switch (s) {
        case AnimStateId::Idle:          return 2.40f;
        case AnimStateId::Walk:          return 0.92f;
        case AnimStateId::Run:           return 0.62f;
        case AnimStateId::Jump:          return 0.78f;
        case AnimStateId::LightSlash1:   return 0.48f;
        case AnimStateId::LightSlash2:   return 0.50f;
        case AnimStateId::HeavyFinisher: return 0.68f;
        case AnimStateId::HitStagger:    return 0.45f;
        default:                         return 1.0f;
    }
}
} // namespace

const char* animStateName(AnimStateId s) noexcept {
    switch (s) {
        case AnimStateId::Idle:          return "Idle";
        case AnimStateId::Walk:          return "Walk (BlendSpace)";
        case AnimStateId::Run:           return "Run (BlendSpace)";
        case AnimStateId::Jump:          return "Jump";
        case AnimStateId::LightSlash1:   return "LightSlash_1";
        case AnimStateId::LightSlash2:   return "LightSlash_2";
        case AnimStateId::HeavyFinisher: return "HeavyFinisher_Smear";
        case AnimStateId::HitStagger:    return "HitStagger";
        default:                         return "Unknown";
    }
}

HumanoidPoseSample HumanoidPoseSample::blend(const HumanoidPoseSample& a, const HumanoidPoseSample& b, float t) noexcept {
    const float u = saturate(t);
    HumanoidPoseSample r{};
    r.hipsOffset          = mix(a.hipsOffset, b.hipsOffset, u);
    r.spineEuler          = mix(a.spineEuler, b.spineEuler, u);
    r.chestEuler          = mix(a.chestEuler, b.chestEuler, u);
    r.leftUpperArmEuler   = mix(a.leftUpperArmEuler, b.leftUpperArmEuler, u);
    r.leftLowerArmEuler   = mix(a.leftLowerArmEuler, b.leftLowerArmEuler, u);
    r.leftHandEuler       = mix(a.leftHandEuler, b.leftHandEuler, u);
    r.rightUpperArmEuler  = mix(a.rightUpperArmEuler, b.rightUpperArmEuler, u);
    r.rightLowerArmEuler  = mix(a.rightLowerArmEuler, b.rightLowerArmEuler, u);
    r.rightHandEuler      = mix(a.rightHandEuler, b.rightHandEuler, u);
    r.leftUpperLegEuler   = mix(a.leftUpperLegEuler, b.leftUpperLegEuler, u);
    r.leftLowerLegEuler   = mix(a.leftLowerLegEuler, b.leftLowerLegEuler, u);
    r.leftFootEuler       = mix(a.leftFootEuler, b.leftFootEuler, u);
    r.rightUpperLegEuler  = mix(a.rightUpperLegEuler, b.rightUpperLegEuler, u);
    r.rightLowerLegEuler  = mix(a.rightLowerLegEuler, b.rightLowerLegEuler, u);
    r.rightFootEuler      = mix(a.rightFootEuler, b.rightFootEuler, u);
    r.rootMotionVel       = mix(a.rootMotionVel, b.rootMotionVel, u);
    r.smearActive         = (u >= 0.5f) ? b.smearActive : a.smearActive;
    r.foreshortenActive   = (u >= 0.5f) ? b.foreshortenActive : a.foreshortenActive;
    return r;
}

HumanoidPoseSample HumanoidPoseSample::maskUpperBody(const HumanoidPoseSample& baseLegsAndHips,
                                                     const HumanoidPoseSample& upperBodyOverlay,
                                                     float upperWeight) noexcept {
    const float w = saturate(upperWeight);
    if (w <= 1.0e-4f) return baseLegsAndHips;
    HumanoidPoseSample r = baseLegsAndHips;
    r.spineEuler         = mix(baseLegsAndHips.spineEuler, upperBodyOverlay.spineEuler, w * 0.65f);
    r.chestEuler         = mix(baseLegsAndHips.chestEuler, upperBodyOverlay.chestEuler, w * 0.90f);
    r.leftUpperArmEuler  = mix(baseLegsAndHips.leftUpperArmEuler, upperBodyOverlay.leftUpperArmEuler, w);
    r.leftLowerArmEuler  = mix(baseLegsAndHips.leftLowerArmEuler, upperBodyOverlay.leftLowerArmEuler, w);
    r.leftHandEuler      = mix(baseLegsAndHips.leftHandEuler, upperBodyOverlay.leftHandEuler, w);
    r.rightUpperArmEuler = mix(baseLegsAndHips.rightUpperArmEuler, upperBodyOverlay.rightUpperArmEuler, w);
    r.rightLowerArmEuler = mix(baseLegsAndHips.rightLowerArmEuler, upperBodyOverlay.rightLowerArmEuler, w);
    r.rightHandEuler     = mix(baseLegsAndHips.rightHandEuler, upperBodyOverlay.rightHandEuler, w);
    r.rootMotionVel     += upperBodyOverlay.rootMotionVel * w;
    if (w > 0.35f) {
        r.smearActive       = upperBodyOverlay.smearActive;
        r.foreshortenActive = upperBodyOverlay.foreshortenActive;
    }
    return r;
}

HumanoidPoseSample AnimStateMachine::sampleClipProcedural(AnimStateId state, float u,
                                                          float moveSpeed, float strafeAngle) noexcept {
    HumanoidPoseSample p{};
    const float ph = u * kTwoPi;

    // Base graceful idle values (in VRM 0.0 local space where character faces -Z)
    p.leftUpperArmEuler  = {0.08f, -0.14f, 1.16f};
    p.leftLowerArmEuler  = {0.10f, -0.42f, 0.14f};
    p.leftHandEuler      = {0.0f, -0.15f, -0.18f};
    p.rightUpperArmEuler = {-0.18f, 0.28f, -1.02f};
    p.rightLowerArmEuler = {-0.16f, 0.62f, -0.14f};
    p.rightHandEuler     = {0.12f, 0.15f, 0.08f};
    p.leftUpperLegEuler  = {0.02f, 0.03f, -0.035f};
    p.rightUpperLegEuler = {-0.02f, -0.04f, 0.042f};
    p.leftLowerLegEuler  = {-0.04f, 0.0f, 0.0f};
    p.rightLowerLegEuler = {-0.05f, 0.0f, 0.0f};

    switch (state) {
        case AnimStateId::Idle: {
            const float b = std::sin(ph);
            p.hipsOffset = {0.0f, 0.008f * b, 0.0f};
            p.spineEuler = {0.025f * b, -0.06f, 0.015f};
            p.chestEuler = {-0.03f, -0.05f, 0.0f};
            p.leftUpperArmEuler.z += 0.03f * b;
            p.rightUpperArmEuler.y += 0.06f * b;
            break;
        }
        case AnimStateId::Walk:
        case AnimStateId::Run: {
            const float runFactor = clamp((moveSpeed - 1.2f) / 3.4f, 0.0f, 1.0f);
            const float stride = lerp(0.42f, 0.78f, runFactor);
            const float knee   = lerp(0.48f, 0.96f, runFactor);
            const float s = std::sin(ph);
            const float c = std::cos(ph);
            p.hipsOffset = {0.018f * s, std::abs(c) * lerp(0.022f, 0.052f, runFactor) - 0.02f, 0.0f};
            p.spineEuler = {-lerp(0.06f, 0.20f, runFactor), -0.10f * s + strafeAngle * 0.25f, 0.03f * c};
            p.chestEuler = {-0.05f, -0.08f * s, 0.0f};
            // In VRM -Z facing space: +X Euler swings leg forward (-Z), -X Euler swings leg back (+Z) & bends knee!
            p.leftUpperLegEuler  = { s * stride, 0.0f, -0.03f};
            p.rightUpperLegEuler = {-s * stride, 0.0f,  0.03f};
            p.leftLowerLegEuler  = {-std::max(0.0f, -c) * knee - 0.08f, 0.0f, 0.0f};
            p.rightLowerLegEuler = {-std::max(0.0f,  c) * knee - 0.08f, 0.0f, 0.0f};
            p.leftUpperArmEuler  = {-s * 0.35f, -0.15f, 1.08f};
            p.rightUpperArmEuler = { s * 0.24f - 0.16f, 0.32f, -0.96f};
            p.rootMotionVel = {std::sin(strafeAngle) * moveSpeed, 0.0f, std::cos(strafeAngle) * moveSpeed};
            break;
        }
        case AnimStateId::Jump: {
            const float arc = std::sin(u * std::numbers::pi_v<float>);
            p.hipsOffset = {0.0f, 0.06f * arc, 0.0f};
            p.spineEuler = {-0.12f, 0.0f, 0.0f};
            p.leftUpperLegEuler  = {0.42f * arc, 0.0f, -0.05f};
            p.leftLowerLegEuler  = {-0.68f * arc, 0.0f, 0.0f};
            p.rightUpperLegEuler = {0.26f * arc, 0.0f,  0.05f};
            p.rightLowerLegEuler = {-0.48f * arc, 0.0f, 0.0f};
            p.leftUpperArmEuler  = {0.18f, -0.25f, 0.85f};
            p.rightUpperArmEuler = {-0.32f, 0.38f, -0.78f};
            break;
        }
        case AnimStateId::LightSlash1: {
            const float swing = smoothstep(0.12f, 0.65f, u);
            p.chestEuler = {-0.08f, 0.38f - 0.82f * swing, 0.0f};
            p.rightUpperArmEuler = {-0.42f, 0.15f + 0.92f * swing, -0.58f};
            p.rightLowerArmEuler = {-0.18f, 0.78f - 0.32f * swing, -0.10f};
            p.rightHandEuler     = {0.16f, 0.28f, 0.12f};
            p.rootMotionVel      = {0.0f, 0.0f, (u > 0.15f && u < 0.55f) ? 1.8f : 0.0f};
            p.smearActive        = (u >= 0.22f && u <= 0.62f);
            p.foreshortenActive  = (u >= 0.25f && u <= 0.70f);
            break;
        }
        case AnimStateId::LightSlash2: {
            const float swing = smoothstep(0.10f, 0.62f, u);
            p.chestEuler = {-0.06f, -0.44f + 0.92f * swing, 0.05f};
            p.rightUpperArmEuler = {-0.28f - 0.30f * swing, 0.95f - 0.75f * swing, -0.52f};
            p.rightLowerArmEuler = {-0.14f, 0.45f + 0.40f * swing, -0.08f};
            p.rightHandEuler     = {-0.12f, -0.22f, 0.18f};
            p.rootMotionVel      = {0.0f, 0.0f, (u > 0.12f && u < 0.52f) ? 2.1f : 0.0f};
            p.smearActive        = (u >= 0.20f && u <= 0.60f);
            p.foreshortenActive  = true;
            break;
        }
        case AnimStateId::HeavyFinisher: {
            const float windup = smoothstep(0.0f, 0.32f, u);
            const float cleave = smoothstep(0.32f, 0.68f, u);
            p.hipsOffset = {0.0f, 0.08f * std::sin(u * std::numbers::pi_v<float>), 0.0f};
            p.spineEuler = {0.14f * windup - 0.28f * cleave, -0.35f + 0.85f * cleave, 0.0f};
            p.chestEuler = {0.10f * windup - 0.22f * cleave, -0.25f + 0.65f * cleave, 0.0f};
            p.rightUpperArmEuler = {-0.85f * windup + 0.35f * cleave, 0.32f + 0.64f * cleave, -0.45f};
            p.rightLowerArmEuler = {-0.22f, 0.85f - 0.35f * cleave, -0.12f};
            p.rightHandEuler     = {0.22f, 0.25f, 0.12f};
            p.rootMotionVel      = {0.0f, 0.0f, (u > 0.28f && u < 0.65f) ? 3.6f : 0.0f};
            p.smearActive        = (u >= 0.30f && u <= 0.74f);
            p.foreshortenActive  = (u >= 0.28f && u <= 0.85f);
            break;
        }
        case AnimStateId::HitStagger: {
            const float rec = std::sin(u * std::numbers::pi_v<float>);
            p.spineEuler = {0.26f * rec, 0.12f * rec, 0.0f};
            p.chestEuler = {0.18f * rec, 0.0f, 0.0f};
            p.rootMotionVel = {0.0f, 0.0f, -1.5f * rec};
            break;
        }
        default: break;
    }
    return p;
}

AnimStateMachine::AnimStateMachine() {
    finalPose_ = sampleClipProcedural(AnimStateId::Idle, 0.0f, 0.0f, 0.0f);
}

void AnimStateMachine::forceState(AnimStateId state) {
    previous_ = current_;
    current_ = state;
    currentNormTime_ = 0.0f;
    fadeElapsed_ = fadeDuration_;
    fadeAlpha_ = 1.0f;
}

void AnimStateMachine::update(float dtSeconds, AnimParameters& params,
                              const std::function<void(AnimNotifyKind)>& onNotify) {
    if (dtSeconds <= 0.0f) return;

    auto transitionBaseTo = [&](AnimStateId target, float fadeSec) {
        if (current_ == target) return;
        previous_ = current_;
        prevNormTime_ = currentNormTime_;
        current_ = target;
        currentNormTime_ = 0.0f;
        fadeDuration_ = std::max(0.02f, fadeSec);
        fadeElapsed_ = 0.0f;
        fadeAlpha_ = 0.0f;
    };

    // 1. Evaluate State Transition Rules on Base Locomotion Layer
    if (params.triggerHitStagger) {
        params.triggerHitStagger = false;
        transitionBaseTo(AnimStateId::HitStagger, 0.08f);
    } else if (params.triggerJump || !params.onGround) {
        params.triggerJump = false;
        transitionBaseTo(AnimStateId::Jump, 0.12f);
    } else if (current_ == AnimStateId::Jump && params.onGround && currentNormTime_ > 0.35f) {
        transitionBaseTo(params.moveSpeed > 0.25f ? AnimStateId::Run : AnimStateId::Idle, 0.14f);
    } else if (current_ == AnimStateId::HitStagger && currentNormTime_ >= 0.95f) {
        transitionBaseTo(AnimStateId::Idle, 0.16f);
    } else if (current_ != AnimStateId::Jump && current_ != AnimStateId::HitStagger) {
        if (params.moveSpeed > 2.4f) {
            transitionBaseTo(AnimStateId::Run, 0.16f);
        } else if (params.moveSpeed > 0.20f) {
            transitionBaseTo(AnimStateId::Walk, 0.16f);
        } else {
            transitionBaseTo(AnimStateId::Idle, 0.18f);
        }
    }

    // 2. Evaluate Masked Upper-Body Katana Combo Layer (LightSlash1 -> LightSlash2 -> HeavyFinisher!)
    if (params.triggerAttack) {
        params.triggerAttack = false;
        if (upperLayerWeight_ > 0.25f && upperNormTime_ > 0.28f) {
            comboIndex_ = (comboIndex_ + 1) % 3;
        } else {
            comboIndex_ = 0;
        }
        upperState_ = (comboIndex_ == 0) ? AnimStateId::LightSlash1
                    : (comboIndex_ == 1 ? AnimStateId::LightSlash2 : AnimStateId::HeavyFinisher);
        upperNormTime_ = 0.0f;
        upperLayerWeight_ = 1.0f;
    }

    // 3. Advance Normalized Timers + Fire Frame-Accurate Notify Events!
    const float prevBaseU = currentNormTime_;
    currentNormTime_ += dtSeconds / clipDurationSeconds(current_);
    if (current_ == AnimStateId::Idle || current_ == AnimStateId::Walk || current_ == AnimStateId::Run) {
        if ((current_ == AnimStateId::Walk || current_ == AnimStateId::Run) && onNotify) {
            if ((prevBaseU < 0.25f && currentNormTime_ >= 0.25f) ||
                (prevBaseU < 0.75f && currentNormTime_ >= 0.75f)) {
                onNotify(AnimNotifyKind::Footstep);
            }
        }
        currentNormTime_ = std::fmod(currentNormTime_, 1.0f);
    } else {
        currentNormTime_ = std::min(1.0f, currentNormTime_);
    }

    prevNormTime_ = std::fmod(prevNormTime_ + dtSeconds / clipDurationSeconds(previous_), 1.0f);
    if (fadeElapsed_ < fadeDuration_) {
        fadeElapsed_ = std::min(fadeDuration_, fadeElapsed_ + dtSeconds);
        fadeAlpha_ = smoothstep(0.0f, 1.0f, fadeElapsed_ / fadeDuration_);
    } else {
        fadeAlpha_ = 1.0f;
    }

    // Blend Space 1D/2D for Walk <-> Run
    HumanoidPoseSample curSample{};
    if (current_ == AnimStateId::Walk || current_ == AnimStateId::Run) {
        const HumanoidPoseSample wPose = sampleClipProcedural(AnimStateId::Walk, currentNormTime_, params.moveSpeed, params.strafeAngleRad);
        const HumanoidPoseSample rPose = sampleClipProcedural(AnimStateId::Run,  currentNormTime_, params.moveSpeed, params.strafeAngleRad);
        const float runBlend = clamp((params.moveSpeed - 1.4f) / 3.0f, 0.0f, 1.0f);
        curSample = HumanoidPoseSample::blend(wPose, rPose, runBlend);
    } else {
        curSample = sampleClipProcedural(current_, currentNormTime_, params.moveSpeed, params.strafeAngleRad);
    }

    HumanoidPoseSample basePose = curSample;
    if (fadeAlpha_ < 0.999f) {
        const HumanoidPoseSample prevSample = sampleClipProcedural(previous_, prevNormTime_, params.moveSpeed, params.strafeAngleRad);
        basePose = HumanoidPoseSample::blend(prevSample, curSample, fadeAlpha_);
    }

    // Advance Upper-Body Action Layer + Combat Hitbox / Shockwave Notifies
    if (upperLayerWeight_ > 1.0e-3f) {
        const float prevU = upperNormTime_;
        upperNormTime_ += dtSeconds / clipDurationSeconds(upperState_);
        if (onNotify) {
            if (prevU < 0.36f && upperNormTime_ >= 0.36f) onNotify(AnimNotifyKind::HitboxActive);
            if (prevU < 0.44f && upperNormTime_ >= 0.44f) onNotify(AnimNotifyKind::SmearPeak);
            if (upperState_ == AnimStateId::HeavyFinisher && prevU < 0.56f && upperNormTime_ >= 0.56f) {
                onNotify(AnimNotifyKind::KatanaShockwave);
            }
        }
        if (upperNormTime_ >= 1.0f) {
            upperNormTime_ = 1.0f;
            upperLayerWeight_ = std::max(0.0f, upperLayerWeight_ - dtSeconds * 6.5f);
        } else if (upperNormTime_ > 0.80f) {
            upperLayerWeight_ = clamp((1.0f - upperNormTime_) / 0.20f, 0.0f, 1.0f);
        }
        const HumanoidPoseSample upperSample = sampleClipProcedural(upperState_, upperNormTime_, params.moveSpeed, params.strafeAngleRad);
        finalPose_ = HumanoidPoseSample::maskUpperBody(basePose, upperSample, upperLayerWeight_);
    } else {
        finalPose_ = basePose;
    }

    rootMotionDelta_ += finalPose_.rootMotionVel * dtSeconds;
}

void AnimStateMachine::applyPoseAndComputeSkinVrm(anime::VrmCharacterAsset& vrm,
                                                  DemoScene& scene,
                                                  const Mat4& characterRootWorld,
                                                  const anime::ExpressionComponent& expressions,
                                                  const anime::HumanoidComponent& humanoid,
                                                  const anime::WeatherWind& wind,
                                                  float dtSeconds,
                                                  float elapsedSeconds,
                                                  Vec3 cameraWorldPos,
                                                  JobSystem* optionalPool) const {
    if (!vrm.loaded) return;

    vrm.arcSysModifier.enablePerspectiveForeshortening = finalPose_.foreshortenActive;
    vrm.arcSysModifier.enableMotionSmearFrames = finalPose_.smearActive;

    // 1. Reset to rest pose, then apply AnimStateMachine blended bone rotations + Humanoid LookAt + katana grip!
    for (auto& nd : vrm.nodes) {
        nd.animTranslation = nd.restTranslation;
        nd.animRotation = nd.restRotation;
        nd.animScale = nd.restScale;
    }

    auto setBone = [&](const char* name, Vec3 euler) {
        const int idx = vrm.findHumanoidNode(name);
        if (idx >= 0 && static_cast<std::size_t>(idx) < vrm.nodes.size()) {
            vrm.nodes[static_cast<std::size_t>(idx)].animRotation =
                normalize(vrm.nodes[static_cast<std::size_t>(idx)].restRotation * quatFromEulerXYZ(euler));
        }
    };

    if (const int hipsIdx = vrm.findHumanoidNode("hips"); hipsIdx >= 0) {
        vrm.nodes[static_cast<std::size_t>(hipsIdx)].animTranslation =
            vrm.nodes[static_cast<std::size_t>(hipsIdx)].restTranslation + finalPose_.hipsOffset;
    }
    setBone("spine", finalPose_.spineEuler);
    setBone("chest", finalPose_.chestEuler);
    setBone("leftUpperArm",  finalPose_.leftUpperArmEuler);
    setBone("leftLowerArm",  finalPose_.leftLowerArmEuler);
    setBone("leftHand",      finalPose_.leftHandEuler);
    setBone("rightUpperArm", finalPose_.rightUpperArmEuler);
    setBone("rightLowerArm", finalPose_.rightLowerArmEuler);
    setBone("rightHand",     finalPose_.rightHandEuler);
    setBone("leftUpperLeg",  finalPose_.leftUpperLegEuler);
    setBone("leftLowerLeg",  finalPose_.leftLowerLegEuler);
    setBone("leftFoot",      finalPose_.leftFootEuler);
    setBone("rightUpperLeg", finalPose_.rightUpperLegEuler);
    setBone("rightLowerLeg", finalPose_.rightLowerLegEuler);
    setBone("rightFoot",     finalPose_.rightFootEuler);

    // Katana grip fingers
    for (const char* f : {"leftIndexProximal", "leftMiddleProximal", "leftRingProximal", "leftLittleProximal"}) {
        setBone(f, {0.0f, 0.0f, 0.32f});
    }
    for (const char* f : {"rightIndexProximal", "rightMiddleProximal", "rightRingProximal", "rightLittleProximal"}) {
        setBone(f, {0.0f, 0.0f, -1.28f});
    }
    for (const char* f : {"rightIndexIntermediate", "rightMiddleIntermediate", "rightRingIntermediate", "rightLittleIntermediate"}) {
        setBone(f, {0.0f, 0.0f, -1.35f});
    }
    for (const char* f : {"rightIndexDistal", "rightMiddleDistal", "rightRingDistal", "rightLittleDistal"}) {
        setBone(f, {0.0f, 0.0f, -1.10f});
    }
    setBone("rightThumbProximal", {0.25f, -0.55f, -0.45f});
    setBone("rightThumbIntermediate", {0.15f, -0.45f, -0.55f});

    // Humanoid LookAt delta
    const Quat hd = humanoid.headDeltaRotation;
    const Quat localLook{-hd.x, hd.y, -hd.z, hd.w};
    if (const int neckIdx = vrm.findHumanoidNode("neck"); neckIdx >= 0) {
        vrm.nodes[static_cast<std::size_t>(neckIdx)].animRotation =
            normalize(vrm.nodes[static_cast<std::size_t>(neckIdx)].animRotation * slerp(Quat::identity(), localLook, 0.35f));
    }
    if (const int headIdx = vrm.findHumanoidNode("head"); headIdx >= 0) {
        vrm.nodes[static_cast<std::size_t>(headIdx)].animRotation =
            normalize(vrm.nodes[static_cast<std::size_t>(headIdx)].animRotation * slerp(Quat::identity(), localLook, 0.65f));
    }

    auto evalHierarchy = [&](auto& self, int idx, const Mat4& parentWorld) -> void {
        auto& nd = vrm.nodes[static_cast<std::size_t>(idx)];
        nd.localMatrix = translation(nd.animTranslation) * quatToMat4(nd.animRotation) * scaling(nd.animScale);
        nd.worldMatrix = parentWorld * nd.localMatrix;
        for (int ch : nd.children) self(self, ch, nd.worldMatrix);
    };
    for (std::size_t i = 0u; i < vrm.nodes.size(); ++i) {
        if (vrm.nodes[i].parent == -1) evalHierarchy(evalHierarchy, static_cast<int>(i), Mat4::identity());
    }

    // Step VRM SpringBones
    const float safeDt = clamp(dtSeconds, 1.0f / 240.0f, 1.0f / 20.0f);
    for (auto& sp : vrm.springChains) {
        if (sp.nodeIndex < 0 || static_cast<std::size_t>(sp.nodeIndex) >= vrm.nodes.size()) continue;
        auto& nd = vrm.nodes[static_cast<std::size_t>(sp.nodeIndex)];
        const Mat4 parentW = (nd.parent >= 0) ? vrm.nodes[static_cast<std::size_t>(nd.parent)].worldMatrix : Mat4::identity();
        const Mat4 restLocal = translation(nd.animTranslation) * quatToMat4(nd.restRotation) * scaling(nd.animScale);
        const Mat4 restWorld = parentW * restLocal;
        const Vec3 headW = transformPoint(characterRootWorld, {restWorld(0, 3), restWorld(1, 3), restWorld(2, 3)});
        const Vec3 restTailLocal = transformPoint(restWorld, sp.localChildDir * sp.boneLength);
        const Vec3 restTailW = transformPoint(characterRootWorld, restTailLocal);
        if (!sp.initialized) {
            sp.currentTailWorld = restTailW;
            sp.prevTailWorld = restTailW;
            sp.initialized = true;
        }
        const Vec3 inertia = (sp.currentTailWorld - sp.prevTailWorld) * (1.0f - clamp(sp.dragForce, 0.02f, 0.95f));
        const Vec3 restPull = (restTailW - sp.currentTailWorld) * (sp.stiffness * 10.0f * safeDt);
        const float windWave = std::sin(elapsedSeconds * 3.4f + headW.y * 4.5f + headW.x * 3.0f);
        const Vec3 windPush = wind.direction * (wind.speed * 0.014f * (0.65f + 0.35f * windWave) * safeDt);
        const Vec3 grav = Vec3{0.0f, -1.0f, 0.0f} * (sp.gravityPower * 0.65f * safeDt);
        Vec3 nextTail = sp.currentTailWorld + inertia + restPull + windPush + grav;
        const Vec3 dirW = nextTail - headW;
        const float dLen = length(dirW);
        nextTail = (dLen > 1.0e-5f) ? (headW + dirW * (sp.boneLength / dLen)) : restTailW;
        sp.prevTailWorld = sp.currentTailWorld;
        sp.currentTailWorld = nextTail;

        const Mat4 invRoot = inverse(characterRootWorld);
        const Vec3 nextTailModel = transformPoint(invRoot, nextTail);
        const Vec3 restDirM = normalize(restTailLocal - Vec3{restWorld(0, 3), restWorld(1, 3), restWorld(2, 3)});
        const Vec3 curDirM  = normalize(nextTailModel - Vec3{restWorld(0, 3), restWorld(1, 3), restWorld(2, 3)});
        const float c = clamp(dot(restDirM, curDirM), -1.0f, 1.0f);
        if (c < 0.9998f) {
            const Vec3 axisW = cross(restDirM, curDirM);
            if (length(axisW) > 1.0e-5f) {
                const Vec3 rx{restWorld(0, 0), restWorld(1, 0), restWorld(2, 0)};
                const Vec3 ry{restWorld(0, 1), restWorld(1, 1), restWorld(2, 1)};
                const Vec3 rz{restWorld(0, 2), restWorld(1, 2), restWorld(2, 2)};
                const Vec3 localAxis = normalize(Vec3{dot(axisW, rx), dot(axisW, ry), dot(axisW, rz)});
                nd.animRotation = normalize(nd.restRotation * quatFromAxisAngle(localAxis, std::acos(c) * 0.65f));
            }
        }
    }

    for (std::size_t i = 0u; i < vrm.nodes.size(); ++i) {
        if (vrm.nodes[i].parent == -1) evalHierarchy(evalHierarchy, static_cast<int>(i), Mat4::identity());
    }

    if (vrm.arcSysModifier.enablePerspectiveForeshortening) {
        const Mat4 invRoot = inverse(characterRootWorld);
        const Vec3 camLocal = transformPoint(invRoot, cameraWorldPos);
        for (const char* limbBone : {"rightLowerArm", "rightHand"}) {
            const int bIdx = vrm.findHumanoidNode(limbBone);
            if (bIdx >= 0) {
                const Mat4& wm = vrm.nodes[static_cast<std::size_t>(bIdx)].worldMatrix;
                const bool isHand = (std::strcmp(limbBone, "rightHand") == 0);
                const float s = isHand ? vrm.arcSysModifier.foregroundLimbScale : lerp(1.0f, vrm.arcSysModifier.foregroundLimbScale, 0.55f);
                const float p = isHand ? vrm.arcSysModifier.perpendicularExpand : lerp(1.0f, vrm.arcSysModifier.perpendicularExpand, 0.55f);
                const Mat4 fs = anime::ArcSysBoneSmearModifier::computeCameraForeshorteningMatrix({wm(0, 3), wm(1, 3), wm(2, 3)}, camLocal, s, p);
                auto applySubtree = [&](auto& self, int idx) -> void {
                    vrm.nodes[static_cast<std::size_t>(idx)].worldMatrix = fs * vrm.nodes[static_cast<std::size_t>(idx)].worldMatrix;
                    for (int ch : vrm.nodes[static_cast<std::size_t>(idx)].children) self(self, ch);
                };
                applySubtree(applySubtree, bIdx);
            }
        }
    }

    std::vector<std::vector<Mat4>> palettes(vrm.skins.size());
    for (std::size_t s = 0u; s < vrm.skins.size(); ++s) {
        palettes[s].resize(vrm.skins[s].joints.size(), Mat4::identity());
        for (std::size_t j = 0u; j < vrm.skins[s].joints.size(); ++j) {
            const int nIdx = vrm.skins[s].joints[j];
            if (nIdx >= 0) palettes[s][j] = vrm.nodes[static_cast<std::size_t>(nIdx)].worldMatrix * vrm.skins[s].inverseBindMatrices[j];
        }
    }

    // Parallel Compute-Style Workgroup Dispatch (64 vertices per workgroup, matching shaders/skinning.comp!)
    for (std::size_t m = 0u; m < vrm.meshes.size(); ++m) {
        auto& src = vrm.meshes[m];
        const std::size_t nv = src.restVertices.size();
        if (nv == 0u || src.submeshes.empty()) continue;

        std::vector<Vertex> skinned(nv);
        std::vector<Vec3> skinnedSm(nv);

        auto skinVertexRange = [&](std::uint32_t vStart, std::uint32_t vEnd) {
            for (std::uint32_t v = vStart; v < vEnd; ++v) {
                Vertex mv = src.restVertices[v];
                for (const auto& mb : vrm.morphBindings) {
                    if (static_cast<std::size_t>(mb.meshIndex) != m) continue;
                    const float w = expressions.getPresetWeight(mb.preset) * mb.weightScale;
                    if (w <= 1.0e-3f || static_cast<std::size_t>(mb.targetIndex) >= src.morphTargets.size()) continue;
                    const auto& delta = src.morphTargets[static_cast<std::size_t>(mb.targetIndex)];
                    if (v < delta.positionDeltas.size()) {
                        mv.position[0] += delta.positionDeltas[v].x * w;
                        mv.position[1] += delta.positionDeltas[v].y * w;
                        mv.position[2] += delta.positionDeltas[v].z * w;
                    }
                    if (v < delta.normalDeltas.size()) {
                        mv.normal[0] += delta.normalDeltas[v].x * w;
                        mv.normal[1] += delta.normalDeltas[v].y * w;
                        mv.normal[2] += delta.normalDeltas[v].z * w;
                    }
                }

                const Vec3 p{mv.position[0], mv.position[1], mv.position[2]};
                const Vec3 n{mv.normal[0], mv.normal[1], mv.normal[2]};
                const Vec3 sn = (v < src.bakedSmoothNormals.size()) ? src.bakedSmoothNormals[v] : n;

                Vec3 outP = p, outN = n, outSN = sn;
                if (src.skinIndex >= 0 && static_cast<std::size_t>(src.skinIndex) < palettes.size()) {
                    const auto& pal = palettes[static_cast<std::size_t>(src.skinIndex)];
                    outP = {}; outN = {}; outSN = {};
                    float wSum = 0.0f;
                    for (int k = 0; k < 4; ++k) {
                        const float w = mv.weights[k];
                        if (w <= 1.0e-5f) continue;
                        const std::size_t j = std::min<std::size_t>(mv.joints[k], pal.size() - 1u);
                        outP  += transformPoint(pal[j], p) * w;
                        outN  += transformDirection(pal[j], n) * w;
                        outSN += transformDirection(pal[j], sn) * w;
                        wSum += w;
                    }
                    if (wSum > 1.0e-5f) { outN = normalize(outN); outSN = normalize(outSN); }
                    else { outP = p; outN = n; outSN = sn; }
                }

                if (vrm.arcSysModifier.enableMotionSmearFrames && src.hasPrevPositions && v < src.prevSkinnedPositions.size()) {
                    const Vec3 vel = outP - src.prevSkinnedPositions[v];
                    const float speed = length(vel);
                    if (speed > 0.015f) {
                        const Vec3 vHat = vel * (1.0f / speed);
                        const float trailDot = saturate(dot(outN, -vHat));
                        const float stretch = std::min(speed * vrm.arcSysModifier.smearVelocityScale,
                                                       vrm.arcSysModifier.smearMaxStretchMeters);
                        outP -= vHat * (trailDot * stretch);
                    }
                }

                Vertex sv = mv;
                sv.position[0] = outP.x; sv.position[1] = outP.y; sv.position[2] = outP.z;
                sv.normal[0] = outN.x;   sv.normal[1] = outN.y;   sv.normal[2] = outN.z;
                if (v < src.vertexOutlineMasks.size()) {
                    sv.color[0] = src.vertexOutlineMasks[v].x;
                    sv.color[1] = src.vertexOutlineMasks[v].y;
                    sv.color[2] = src.vertexOutlineMasks[v].z;
                    sv.color[3] = 1.0f;
                }
                skinned[v] = sv;
                skinnedSm[v] = outSN;
            }
        };

        if (optionalPool != nullptr && nv >= 256u) {
            JobContext jctx{};
            const std::uint32_t groups = static_cast<std::uint32_t>((nv + 63u) / 64u);
            optionalPool->dispatch(jctx, groups, 4u, [&](std::uint32_t g) {
                const std::uint32_t sIdx = g * 64u;
                const std::uint32_t eIdx = static_cast<std::uint32_t>(std::min<std::size_t>(nv, sIdx + 64u));
                skinVertexRange(sIdx, eIdx);
            });
            optionalPool->wait(jctx);
        } else {
            skinVertexRange(0u, static_cast<std::uint32_t>(nv));
        }

        src.prevSkinnedPositions.resize(nv);
        for (std::size_t v = 0u; v < nv; ++v) {
            src.prevSkinnedPositions[v] = {skinned[v].position[0], skinned[v].position[1], skinned[v].position[2]};
        }
        src.hasPrevPositions = true;

        for (const auto& sub : src.submeshes) {
            if (sub.sceneMeshSlot < scene.meshes.size()) {
                MeshData& dm = scene.meshes[sub.sceneMeshSlot];
                dm.vertices = skinned;
                dm.smoothNormals = skinnedSm;
                dm.outlineMasks = src.vertexOutlineMasks;
            }
        }
    }
}

} // namespace sakura
