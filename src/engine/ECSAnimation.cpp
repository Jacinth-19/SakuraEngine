#include "sakura/engine/ECSAnimation.hpp"

#include <algorithm>
#include <cmath>

namespace sakura {

namespace {

Mat4 composeTRS(Vec3 t, Quat r, Vec3 s) noexcept {
    Mat4 m = quatToMat4(r);
    // Column 0 * sx, Column 1 * sy, Column 2 * sz
    m.elements[0] *= s.x; m.elements[1] *= s.x; m.elements[2] *= s.x;
    m.elements[4] *= s.y; m.elements[5] *= s.y; m.elements[6] *= s.y;
    m.elements[8] *= s.z; m.elements[9] *= s.z; m.elements[10] *= s.z;
    m.elements[12] = t.x;
    m.elements[13] = t.y;
    m.elements[14] = t.z;
    m.elements[15] = 1.0f;
    return m;
}

} // namespace

Mat4 TransformComponent::getLocalMatrix() const noexcept {
    return composeTRS(translationLocal, normalize(rotationLocal), scaleLocal);
}

void TransformComponent::updateTransform() noexcept {
    world = getLocalMatrix();
    setDirty(false);
}

void TransformComponent::updateTransformParented(const TransformComponent& parent) noexcept {
    world = parent.world * getLocalMatrix();
    setDirty(false);
}

void ArmatureComponent::updateBonePalette(const ComponentManager<TransformComponent>& transforms) {
    boneMatrices.resize(boneCollection.size(), Mat4::identity());
    const Mat4 rebase = translation(skinningRebase * -1.0f);
    for (std::size_t i = 0; i < boneCollection.size(); ++i) {
        const TransformComponent* tr = transforms.get(boneCollection[i]);
        const Mat4 ibm = (i < inverseBindMatrices.size()) ? inverseBindMatrices[i] : Mat4::identity();
        if (tr != nullptr) {
            boneMatrices[i] = rebase * tr->world * ibm;
        } else {
            boneMatrices[i] = ibm;
        }
    }
}

Vec4 AnimationSampler::evaluateVec4(const AnimationDataComponent& data, float time, bool asQuaternion) const noexcept {
    if (data.keyframeTimes.empty() || data.keyframeData.empty() || data.stride == 0u) {
        return asQuaternion ? Vec4{0.0f, 0.0f, 0.0f, 1.0f} : Vec4{0.0f, 0.0f, 0.0f, 0.0f};
    }

    const std::size_t count = data.keyframeTimes.size();
    const bool isSpline = (mode == AnimationInterpolation::CubicSpline);
    const std::size_t elemPerKey = isSpline ? (data.stride * 3u) : data.stride;

    auto readValue = [&](std::size_t keyIdx, std::size_t subComponent) noexcept -> Vec4 {
        const std::size_t base = keyIdx * elemPerKey + subComponent * data.stride;
        Vec4 out{0.0f, 0.0f, 0.0f, asQuaternion ? 1.0f : 0.0f};
        if (base < data.keyframeData.size()) out.x = data.keyframeData[base + 0u];
        if (data.stride > 1u && base + 1u < data.keyframeData.size()) out.y = data.keyframeData[base + 1u];
        if (data.stride > 2u && base + 2u < data.keyframeData.size()) out.z = data.keyframeData[base + 2u];
        if (data.stride > 3u && base + 3u < data.keyframeData.size()) out.w = data.keyframeData[base + 3u];
        return out;
    };

    if (count == 1u || time <= data.keyframeTimes.front()) {
        return readValue(0u, isSpline ? 1u : 0u);
    }
    if (time >= data.keyframeTimes.back()) {
        return readValue(count - 1u, isSpline ? 1u : 0u);
    }

    const auto upper = std::upper_bound(data.keyframeTimes.begin(), data.keyframeTimes.end(), time);
    const std::size_t k1 = static_cast<std::size_t>(std::distance(data.keyframeTimes.begin(), upper));
    const std::size_t k0 = (k1 > 0u) ? (k1 - 1u) : 0u;

    const float t0 = data.keyframeTimes[k0];
    const float t1 = data.keyframeTimes[k1];
    const float span = std::max(t1 - t0, 1.0e-6f);
    const float u = clamp((time - t0) / span, 0.0f, 1.0f);

    if (mode == AnimationInterpolation::Step) {
        return readValue(k0, 0u);
    }

    if (mode == AnimationInterpolation::CubicSpline) {
        // Hermite spline: p(u) = (2u^3 - 3u^2 + 1)p0 + (u^3 - 2u^2 + u)*span*m0 + (-2u^3 + 3u^2)p1 + (u^3 - u^2)*span*m1
        const Vec4 p0 = readValue(k0, 1u);
        const Vec4 outTan0 = readValue(k0, 2u);
        const Vec4 inTan1 = readValue(k1, 0u);
        const Vec4 p1 = readValue(k1, 1u);

        const float u2 = u * u;
        const float u3 = u2 * u;
        const float h00 = 2.0f * u3 - 3.0f * u2 + 1.0f;
        const float h10 = (u3 - 2.0f * u2 + u) * span;
        const float h01 = -2.0f * u3 + 3.0f * u2;
        const float h11 = (u3 - u2) * span;

        Vec4 res{
            h00 * p0.x + h10 * outTan0.x + h01 * p1.x + h11 * inTan1.x,
            h00 * p0.y + h10 * outTan0.y + h01 * p1.y + h11 * inTan1.y,
            h00 * p0.z + h10 * outTan0.z + h01 * p1.z + h11 * inTan1.z,
            h00 * p0.w + h10 * outTan0.w + h01 * p1.w + h11 * inTan1.w};
        if (asQuaternion) {
            const Quat q = normalize(Quat{res.x, res.y, res.z, res.w});
            return {q.x, q.y, q.z, q.w};
        }
        return res;
    }

    const Vec4 v0 = readValue(k0, 0u);
    const Vec4 v1 = readValue(k1, 0u);
    if (asQuaternion) {
        const Quat q = slerp(Quat{v0.x, v0.y, v0.z, v0.w}, Quat{v1.x, v1.y, v1.z, v1.w}, u);
        return {q.x, q.y, q.z, q.w};
    }
    return {
        lerp(v0.x, v1.x, u),
        lerp(v0.y, v1.y, u),
        lerp(v0.z, v1.z, u),
        lerp(v0.w, v1.w, u)};
}

float AnimationSampler::evaluateScalar(const AnimationDataComponent& data, float time) const noexcept {
    return evaluateVec4(data, time, false).x;
}

void UndoHistory::record(EditorAction action) {
    if (cursor_ < actions_.size()) {
        actions_.erase(actions_.begin() + static_cast<std::ptrdiff_t>(cursor_), actions_.end());
    }
    if (action.redo) {
        action.redo();
    }
    actions_.push_back(std::move(action));
    cursor_ = actions_.size();
}

std::string UndoHistory::undo() {
    if (!canUndo()) {
        return {};
    }
    --cursor_;
    if (actions_[cursor_].undo) {
        actions_[cursor_].undo();
    }
    return actions_[cursor_].description;
}

std::string UndoHistory::redo() {
    if (!canRedo()) {
        return {};
    }
    const std::string desc = actions_[cursor_].description;
    if (actions_[cursor_].redo) {
        actions_[cursor_].redo();
    }
    ++cursor_;
    return desc;
}

Entity ECSWorld::createEntity(const std::string& name, Entity parent) {
    const Entity e = nextEntity_++;
    names.create(e).name = name;
    layers.create(e);
    transforms.create(e);
    if (parent != INVALID_ENTITY) {
        attach(e, parent);
    }
    return e;
}

void ECSWorld::destroyEntity(Entity entity) {
    const auto kids = getChildren(entity);
    for (Entity k : kids) {
        hierarchy.remove(k);
    }
    names.remove(entity);
    layers.remove(entity);
    transforms.remove(entity);
    hierarchy.remove(entity);
    armatures.remove(entity);
    animations.remove(entity);
}

Entity ECSWorld::findByName(const std::string& name) const {
    for (std::size_t i = 0; i < names.getCount(); ++i) {
        if (names[i].name == name) {
            return names.getEntity(i);
        }
    }
    return INVALID_ENTITY;
}

std::vector<Entity> ECSWorld::getChildren(Entity parent) const {
    std::vector<Entity> out;
    for (std::size_t i = 0; i < hierarchy.getCount(); ++i) {
        if (hierarchy[i].parentID == parent) {
            out.push_back(hierarchy.getEntity(i));
        }
    }
    return out;
}

void ECSWorld::attach(Entity child, Entity parent) {
    if (child == INVALID_ENTITY || child == parent) {
        return;
    }
    hierarchy.create(child).parentID = parent;
    if (auto* tr = transforms.get(child)) {
        tr->setDirty(true);
    }
}

void ECSWorld::updateHierarchy() {
    // 1. Update root transforms first
    for (std::size_t i = 0; i < transforms.getCount(); ++i) {
        const Entity e = transforms.getEntity(i);
        if (!hierarchy.contains(e) || hierarchy.get(e)->parentID == INVALID_ENTITY) {
            transforms[i].updateTransform();
        }
    }

    // 2. Multi-pass topological propagation for arbitrarily nested hierarchies
    auto resolveEntity = [&](auto& self, Entity e, int depth) -> void {
        if (depth > 32) return;
        TransformComponent* tr = transforms.get(e);
        if (tr == nullptr) return;
        const HierarchyComponent* hc = hierarchy.get(e);
        if (hc == nullptr || hc->parentID == INVALID_ENTITY) {
            if (tr->flags & TransformComponent::DIRTY) {
                tr->updateTransform();
            }
            return;
        }
        TransformComponent* parentTr = transforms.get(hc->parentID);
        if (parentTr == nullptr) {
            tr->updateTransform();
            return;
        }
        if (parentTr->flags & TransformComponent::DIRTY) {
            self(self, hc->parentID, depth + 1);
        }
        tr->updateTransformParented(*parentTr);
    };

    for (std::size_t i = 0; i < hierarchy.getCount(); ++i) {
        if (TransformComponent* tr = transforms.get(hierarchy.getEntity(i))) {
            tr->setDirty(true);
        }
    }
    for (std::size_t i = 0; i < hierarchy.getCount(); ++i) {
        resolveEntity(resolveEntity, hierarchy.getEntity(i), 0);
    }

    // 3. Update Armature skinning palettes
    for (std::size_t i = 0; i < armatures.getCount(); ++i) {
        armatures[i].updateBonePalette(transforms);
    }
}

void ECSWorld::runAnimationUpdateSystem(float dt, const AnimationEventCallbacks& callbacks) {
    for (std::size_t idx = 0; idx < animations.getCount(); ++idx) {
        AnimationComponent& anim = animations[idx];
        if (!anim.isPlaying() || anim.amount <= 1.0e-4f) {
            continue;
        }

        const float prevTimer = anim.timer;
        const float duration = std::max(anim.end - anim.start, 1.0e-4f);
        const float dir = anim.pingPongReverse ? -1.0f : 1.0f;
        anim.timer += dt * anim.speed * dir;

        if (anim.isPingPong()) {
            if (anim.timer > anim.end) {
                anim.timer = anim.end - (anim.timer - anim.end);
                anim.pingPongReverse = true;
            } else if (anim.timer < anim.start) {
                anim.timer = anim.start + (anim.start - anim.timer);
                anim.pingPongReverse = false;
            }
        } else if (anim.isLooped()) {
            while (anim.timer > anim.end) anim.timer -= duration;
            while (anim.timer < anim.start) anim.timer += duration;
        } else {
            if (anim.timer >= anim.end) {
                anim.timer = anim.end;
                anim.pause();
            }
        }

        const float blend = saturate(anim.amount);
        for (const AnimationChannel& ch : anim.channels) {
            if (ch.samplerIndex < 0 || static_cast<std::size_t>(ch.samplerIndex) >= anim.samplers.size()) {
                continue;
            }
            const AnimationSampler& sampler = anim.samplers[static_cast<std::size_t>(ch.samplerIndex)];
            if (sampler.dataIndex < 0 || static_cast<std::size_t>(sampler.dataIndex) >= animationData.size()) {
                continue;
            }
            const AnimationDataComponent& data = animationData[static_cast<std::size_t>(sampler.dataIndex)];

            switch (ch.path) {
            case AnimationChannel::Path::Translation: {
                if (TransformComponent* tr = transforms.get(ch.target)) {
                    const Vec4 v = sampler.evaluateVec4(data, anim.timer, false);
                    Vec3 pos{v.x, v.y, v.z};
                    if (ch.retargetIndex >= 0 && static_cast<std::size_t>(ch.retargetIndex) < anim.retargets.size()) {
                        const auto& rt = anim.retargets[static_cast<std::size_t>(ch.retargetIndex)];
                        pos = rt.destBindPos + (pos - rt.sourceBindPos) * rt.hipHeightScale;
                    }
                    const Vec3 nextPos = mix(tr->translationLocal, pos, blend);
                    if (anim.isRootMotion() && ch.retargetIndex == 0) {
                        anim.rootMotionDelta = nextPos - tr->translationLocal;
                    }
                    tr->translationLocal = nextPos;
                    tr->setDirty(true);
                }
                break;
            }
            case AnimationChannel::Path::Rotation: {
                if (TransformComponent* tr = transforms.get(ch.target)) {
                    const Vec4 v = sampler.evaluateVec4(data, anim.timer, true);
                    Quat rot{v.x, v.y, v.z, v.w};
                    if (ch.retargetIndex >= 0 && static_cast<std::size_t>(ch.retargetIndex) < anim.retargets.size()) {
                        const auto& rt = anim.retargets[static_cast<std::size_t>(ch.retargetIndex)];
                        const Quat srcConj{-rt.sourceBindRotation.x, -rt.sourceBindRotation.y, -rt.sourceBindRotation.z, rt.sourceBindRotation.w};
                        rot = normalize(rt.destBindRotation * (srcConj * rot));
                    }
                    tr->rotationLocal = slerp(tr->rotationLocal, rot, blend);
                    tr->setDirty(true);
                }
                break;
            }
            case AnimationChannel::Path::Scale: {
                if (TransformComponent* tr = transforms.get(ch.target)) {
                    const Vec4 v = sampler.evaluateVec4(data, anim.timer, false);
                    tr->scaleLocal = mix(tr->scaleLocal, Vec3{v.x, v.y, v.z}, blend);
                    tr->setDirty(true);
                }
                break;
            }
            case AnimationChannel::Path::ExpressionWeight: {
                if (callbacks.onExpressionTrack) {
                    const float w = sampler.evaluateScalar(data, anim.timer) * blend;
                    callbacks.onExpressionTrack(ch.expressionPreset, saturate(w));
                }
                break;
            }
            case AnimationChannel::Path::SoundPlay: {
                // Trigger when crossing a keyframe timestamp
                for (std::size_t k = 0; k < data.keyframeTimes.size(); ++k) {
                    const float kt = data.keyframeTimes[k];
                    if ((prevTimer <= kt && anim.timer > kt) || (anim.timer < prevTimer && kt <= anim.timer)) {
                        const float vol = (k < data.keyframeData.size()) ? data.keyframeData[k] : 1.0f;
                        if (callbacks.onSoundPlay) callbacks.onSoundPlay(ch.target, vol);
                    }
                }
                break;
            }
            case AnimationChannel::Path::EmitterEmitCount: {
                for (std::size_t k = 0; k < data.keyframeTimes.size(); ++k) {
                    const float kt = data.keyframeTimes[k];
                    if ((prevTimer <= kt && anim.timer > kt) || (anim.timer < prevTimer && kt <= anim.timer)) {
                        const int burst = (k < data.keyframeData.size()) ? static_cast<int>(data.keyframeData[k]) : 24;
                        if (callbacks.onEmitterBurst) callbacks.onEmitterBurst(ch.target, burst);
                    }
                }
                break;
            }
            case AnimationChannel::Path::ScriptPlay: {
                for (float kt : data.keyframeTimes) {
                    if (prevTimer <= kt && anim.timer > kt && callbacks.onScriptPlay) {
                        callbacks.onScriptPlay(ch.target);
                    }
                }
                break;
            }
            default:
                break;
            }
        }
    }
}

AnimationComponent ECSWorld::retargetHumanoidAnimation(
    const AnimationComponent& sourceClip,
    const std::vector<AnimationDataComponent>& /*animDataPool*/,
    float sourceHipHeight,
    float targetHipHeight,
    const std::unordered_map<anime::HumanoidBone, Entity>& targetBones) {
    AnimationComponent retargeted = sourceClip;
    retargeted.name = sourceClip.name + " (Retargeted VRM)";
    const float scaleRatio = targetHipHeight / std::max(sourceHipHeight, 1.0e-3f);

    for (auto& rt : retargeted.retargets) {
        rt.hipHeightScale = scaleRatio;
    }
    for (std::size_t c = 0; c < retargeted.channels.size(); ++c) {
        auto& ch = retargeted.channels[c];
        if (ch.retargetIndex >= 0 && static_cast<std::size_t>(ch.retargetIndex) < retargeted.retargets.size()) {
            const anime::HumanoidBone bone = retargeted.retargets[static_cast<std::size_t>(ch.retargetIndex)].humanoidBone;
            const auto it = targetBones.find(bone);
            if (it != targetBones.end()) {
                ch.target = it->second;
            }
        }
    }
    return retargeted;
}

Entity ECSWorld::buildDefaultAnimeClipLibrary(Entity rootChar, Entity katanaEntity, Entity emitterEntity, Entity voiceEntity) {
    const Entity clipEntity = createEntity("AnimClip_KatanaSpiritSlash", rootChar);
    AnimationComponent& clip = animations.create(clipEntity);
    clip.name = "Katana Spirit SlashCombo";
    clip.start = 0.0f;
    clip.end = 2.4f;
    clip.speed = 1.0f;
    clip.amount = 1.0f;
    clip.flags = AnimationComponent::PLAYING | AnimationComponent::LOOPED;

    // 0: Root gentle breathing + lunge translation (CubicSpline)
    AnimationDataComponent rootPosData;
    rootPosData.stride = 3u;
    rootPosData.keyframeTimes = {0.0f, 0.8f, 1.4f, 2.4f};
    rootPosData.keyframeData = {
        0.0f, 0.00f, 0.00f,
        0.0f, 0.03f, 0.14f,
        0.0f, -0.01f, -0.04f,
        0.0f, 0.00f, 0.00f};
    const int dRootPos = static_cast<int>(animationData.size());
    animationData.push_back(std::move(rootPosData));

    // 1: Katana slash arc rotation (Quaternion Slerp)
    AnimationDataComponent katanaRotData;
    katanaRotData.stride = 4u;
    katanaRotData.keyframeTimes = {0.0f, 0.65f, 1.15f, 2.4f};
    const Quat q0 = quatFromEulerXYZ({0.15f, 0.0f, -0.45f});
    const Quat q1 = quatFromEulerXYZ({-0.65f, 0.85f, 0.95f});
    const Quat q2 = quatFromEulerXYZ({0.55f, -0.70f, -1.10f});
    katanaRotData.keyframeData = {
        q0.x, q0.y, q0.z, q0.w,
        q1.x, q1.y, q1.z, q1.w,
        q2.x, q2.y, q2.z, q2.w,
        q0.x, q0.y, q0.z, q0.w};
    const int dKatanaRot = static_cast<int>(animationData.size());
    animationData.push_back(std::move(katanaRotData));

    // 2: Facial Expression Happy curve
    AnimationDataComponent exprData;
    exprData.stride = 1u;
    exprData.keyframeTimes = {0.0f, 0.7f, 1.4f, 2.4f};
    exprData.keyframeData = {0.55f, 0.92f, 0.75f, 0.55f};
    const int dExpr = static_cast<int>(animationData.size());
    animationData.push_back(std::move(exprData));

    // 3: Emitter Burst trigger at slash apex t = 0.85s
    AnimationDataComponent burstData;
    burstData.stride = 1u;
    burstData.keyframeTimes = {0.85f};
    burstData.keyframeData = {36.0f};
    const int dBurst = static_cast<int>(animationData.size());
    animationData.push_back(std::move(burstData));

    // 4: Voice / Slash SFX cue at t = 0.60s
    AnimationDataComponent sfxData;
    sfxData.stride = 1u;
    sfxData.keyframeTimes = {0.60f};
    sfxData.keyframeData = {0.90f};
    const int dSfx = static_cast<int>(animationData.size());
    animationData.push_back(std::move(sfxData));

    clip.samplers.push_back({AnimationInterpolation::Linear, dRootPos});
    clip.samplers.push_back({AnimationInterpolation::Linear, dKatanaRot});
    clip.samplers.push_back({AnimationInterpolation::Linear, dExpr});
    clip.samplers.push_back({AnimationInterpolation::Step, dBurst});
    clip.samplers.push_back({AnimationInterpolation::Step, dSfx});

    AnimationRetargetSource hipRt{};
    hipRt.humanoidBone = anime::HumanoidBone::Hips;
    hipRt.hipHeightScale = 1.0f;
    clip.retargets.push_back(hipRt);

    clip.channels.push_back({rootChar, 0, 0, AnimationChannel::Path::Translation, anime::ExpressionPreset::Happy, "SakuraHeroine"});
    clip.channels.push_back({katanaEntity, 1, -1, AnimationChannel::Path::Rotation, anime::ExpressionPreset::Happy, "SpiritKatana"});
    clip.channels.push_back({rootChar, 2, -1, AnimationChannel::Path::ExpressionWeight, anime::ExpressionPreset::Happy, "HappyPreset"});
    clip.channels.push_back({emitterEntity, 3, -1, AnimationChannel::Path::EmitterEmitCount, anime::ExpressionPreset::Happy, "SpiritSlashSparks"});
    clip.channels.push_back({voiceEntity, 4, -1, AnimationChannel::Path::SoundPlay, anime::ExpressionPreset::Happy, "SlashVoiceCue"});

    return clipEntity;
}

} // namespace sakura
