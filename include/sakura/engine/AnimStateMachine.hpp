#pragma once

#include "sakura/anime/VrmCharacterAsset.hpp"
#include "sakura/core/Math.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace sakura {

enum class AnimStateId : std::uint8_t {
    Idle = 0,
    Walk = 1,
    Run = 2,
    Jump = 3,
    LightSlash1 = 4,
    LightSlash2 = 5,
    HeavyFinisher = 6,
    HitStagger = 7,
    Count
};

const char* animStateName(AnimStateId state) noexcept;

enum class AnimNotifyKind : std::uint8_t {
    Footstep = 0,
    HitboxActive = 1,
    SmearPeak = 2,
    KatanaShockwave = 3
};

struct AnimNotifyEvent {
    float normalizedTime{0.5f}; // [0..1] along state clip
    AnimNotifyKind kind{AnimNotifyKind::Footstep};
};

// Evaluated humanoid bone Euler pose for blending locomotion + upper-body action layers
struct HumanoidPoseSample {
    Vec3 hipsOffset{0.0f, 0.0f, 0.0f};
    Vec3 spineEuler{}, chestEuler{};
    Vec3 leftUpperArmEuler{}, leftLowerArmEuler{}, leftHandEuler{};
    Vec3 rightUpperArmEuler{}, rightLowerArmEuler{}, rightHandEuler{};
    Vec3 leftUpperLegEuler{}, leftLowerLegEuler{}, leftFootEuler{};
    Vec3 rightUpperLegEuler{}, rightLowerLegEuler{}, rightFootEuler{};
    Vec3 rootMotionVel{0.0f, 0.0f, 0.0f};
    bool smearActive{false};
    bool foreshortenActive{false};

    static HumanoidPoseSample blend(const HumanoidPoseSample& a, const HumanoidPoseSample& b, float t) noexcept;
    static HumanoidPoseSample maskUpperBody(const HumanoidPoseSample& baseLegsAndHips,
                                            const HumanoidPoseSample& upperBodyOverlay,
                                            float upperWeight) noexcept;
};

struct AnimParameters {
    float moveSpeed{0.0f};        // 0 = idle, 1.8 = walk, 4.8 = run
    float strafeAngleRad{0.0f};   // 2D locomotion blend-space angle
    bool onGround{true};
    bool triggerJump{false};
    bool triggerAttack{false};    // advances combo LightSlash1 -> LightSlash2 -> HeavyFinisher!
    bool triggerHitStagger{false};
};

class AnimStateMachine {
public:
    AnimStateMachine();

    void forceState(AnimStateId state);
    void update(float dtSeconds, AnimParameters& params,
                const std::function<void(AnimNotifyKind)>& onNotify = {});

    HumanoidPoseSample evaluatedPose() const noexcept { return finalPose_; }
    Vec3 consumeRootMotionDelta() noexcept {
        const Vec3 d = rootMotionDelta_;
        rootMotionDelta_ = {0.0f, 0.0f, 0.0f};
        return d;
    }

    AnimStateId currentState() const noexcept { return current_; }
    AnimStateId previousState() const noexcept { return previous_; }
    float crossFadeAlpha() const noexcept { return fadeAlpha_; }
    float upperBodyActionWeight() const noexcept { return upperLayerWeight_; }
    AnimStateId upperBodyActionState() const noexcept { return upperState_; }
    float upperBodyNormalizedTime() const noexcept { return upperNormTime_; }
    bool inComboCancelWindow() const noexcept {
        return upperLayerWeight_ <= 0.25f || (upperNormTime_ >= 0.28f && upperNormTime_ <= 0.92f);
    }
    void forceHeavyFinisher() noexcept {
        comboIndex_ = 2;
        upperState_ = AnimStateId::HeavyFinisher;
        upperNormTime_ = 0.0f;
        upperLayerWeight_ = 1.0f;
    }
    void cancelUpperBodyAction() noexcept {
        upperLayerWeight_ = 0.0f;
        upperNormTime_ = 0.0f;
    }

    // Applies the evaluated blended pose + parallel JobSystem compute skinning onto a VrmCharacterAsset!
    void applyPoseAndComputeSkinVrm(anime::VrmCharacterAsset& vrm,
                                    DemoScene& scene,
                                    const Mat4& characterRootWorld,
                                    const anime::ExpressionComponent& expressions,
                                    const anime::HumanoidComponent& humanoid,
                                    const anime::WeatherWind& wind,
                                    float dtSeconds,
                                    float elapsedSeconds,
                                    Vec3 cameraWorldPos,
                                    JobSystem* optionalGpuStyleWorkerPool = nullptr) const;

    static HumanoidPoseSample sampleClipProcedural(AnimStateId state, float normalizedTime,
                                                   float moveSpeed, float strafeAngle) noexcept;

private:
    AnimStateId current_{AnimStateId::Idle};
    AnimStateId previous_{AnimStateId::Idle};
    float currentNormTime_{0.0f};
    float prevNormTime_{0.0f};
    float fadeDuration_{0.16f};
    float fadeElapsed_{0.16f};
    float fadeAlpha_{1.0f};

    // Upper-body masked combat action layer (can slash while running!)
    AnimStateId upperState_{AnimStateId::Idle};
    float upperNormTime_{0.0f};
    float upperLayerWeight_{0.0f};
    int comboIndex_{0};

    HumanoidPoseSample finalPose_{};
    Vec3 rootMotionDelta_{};
};

} // namespace sakura
