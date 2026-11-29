#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "sakura/anime/WickedAnimeSystems.hpp"
#include "sakura/core/Math.hpp"

namespace sakura {

using Entity = std::uint32_t;
inline constexpr Entity INVALID_ENTITY = 0u;

// Sparse-set ECS storage modeled after Wicked Engine's wi::ecs::ComponentManager<T>
template <typename Component>
class ComponentManager {
public:
    Component& create(Entity entity) {
        const auto it = lookup_.find(entity);
        if (it != lookup_.end()) {
            return components_[it->second];
        }
        const std::size_t idx = components_.size();
        entities_.push_back(entity);
        components_.emplace_back();
        lookup_[entity] = idx;
        return components_.back();
    }

    bool contains(Entity entity) const noexcept {
        return lookup_.find(entity) != lookup_.end();
    }

    Component* get(Entity entity) noexcept {
        const auto it = lookup_.find(entity);
        return (it != lookup_.end()) ? &components_[it->second] : nullptr;
    }

    const Component* get(Entity entity) const noexcept {
        const auto it = lookup_.find(entity);
        return (it != lookup_.end()) ? &components_[it->second] : nullptr;
    }

    void remove(Entity entity) {
        const auto it = lookup_.find(entity);
        if (it == lookup_.end()) {
            return;
        }
        const std::size_t idx = it->second;
        const std::size_t last = components_.size() - 1u;
        if (idx != last) {
            components_[idx] = std::move(components_[last]);
            const Entity movedEntity = entities_[last];
            entities_[idx] = movedEntity;
            lookup_[movedEntity] = idx;
        }
        components_.pop_back();
        entities_.pop_back();
        lookup_.erase(it);
    }

    std::size_t getCount() const noexcept { return components_.size(); }
    Entity getEntity(std::size_t index) const noexcept { return entities_[index]; }
    Component& operator[](std::size_t index) noexcept { return components_[index]; }
    const Component& operator[](std::size_t index) const noexcept { return components_[index]; }
    void clear() {
        components_.clear();
        entities_.clear();
        lookup_.clear();
    }

private:
    std::vector<Component> components_;
    std::vector<Entity> entities_;
    std::unordered_map<Entity, std::size_t> lookup_;
};

struct NameComponent {
    std::string name = "Entity";
    std::string tag = "Default";
};

struct LayerComponent {
    std::uint32_t layerMask = 0xFFFFFFFFu;
    bool visible = true;
};

struct TransformComponent {
    enum Flags : std::uint32_t {
        EMPTY = 0u,
        DIRTY = 1u << 0u,
    };
    std::uint32_t flags = DIRTY;
    Vec3 translationLocal{0.0f, 0.0f, 0.0f};
    Quat rotationLocal = Quat::identity();
    Vec3 scaleLocal{1.0f, 1.0f, 1.0f};
    Mat4 world = Mat4::identity();

    void setDirty(bool dirty = true) noexcept {
        if (dirty) flags |= DIRTY;
        else flags &= ~DIRTY;
    }
    Mat4 getLocalMatrix() const noexcept;
    void updateTransform() noexcept;
    void updateTransformParented(const TransformComponent& parent) noexcept;
    Vec3 getWorldPosition() const noexcept {
        return {world.elements[12], world.elements[13], world.elements[14]};
    }
};

struct HierarchyComponent {
    Entity parentID = INVALID_ENTITY;
    std::uint32_t layerMaskBind = 0xFFFFFFFFu;
};

// Port of Wicked Engine's wi::scene::ArmatureComponent
struct ArmatureComponent {
    std::vector<Entity> boneCollection;
    std::vector<Mat4> inverseBindMatrices;
    Vec3 skinningRebase{0.0f, 0.0f, 0.0f};
    std::vector<Mat4> boneMatrices;

    void updateBonePalette(const ComponentManager<TransformComponent>& transforms);
};

// Port of Wicked Engine's wi::scene::AnimationDataComponent
enum class AnimationInterpolation : std::uint32_t {
    Step = 0,
    Linear = 1,
    CubicSpline = 2, // glTF / VRM Hermite spline (in-tangent, value, out-tangent)
};

struct AnimationDataComponent {
    std::vector<float> keyframeTimes;
    std::vector<float> keyframeData; // stride 1, 3, 4, or 3x for CubicSpline
    std::uint32_t stride = 3u;
};

struct AnimationSampler {
    AnimationInterpolation mode = AnimationInterpolation::Linear;
    int dataIndex = -1; // index into ECSWorld::animationData

    Vec4 evaluateVec4(const AnimationDataComponent& data, float time, bool asQuaternion = false) const noexcept;
    float evaluateScalar(const AnimationDataComponent& data, float time) const noexcept;
};

// Port of Wicked Engine's wi::scene::AnimationComponent & multi-path AnimationChannel
struct AnimationChannel {
    enum class Path : std::uint32_t {
        Translation = 0,
        Rotation,
        Scale,
        Weights,
        LightColor,
        LightIntensity,
        SoundPlay,
        SoundStop,
        SoundVolume,
        EmitterEmitCount,
        CameraFov,
        ScriptPlay,
        MaterialColor,
        MaterialEmissive,
        ExpressionWeight,
    };

    Entity target = INVALID_ENTITY;
    int samplerIndex = -1;
    int retargetIndex = -1;
    Path path = Path::Translation;
    anime::ExpressionPreset expressionPreset = anime::ExpressionPreset::Happy;
    std::string targetName;
};

struct AnimationRetargetSource {
    anime::HumanoidBone humanoidBone = anime::HumanoidBone::Hips;
    Quat sourceBindRotation = Quat::identity();
    Quat destBindRotation = Quat::identity();
    Vec3 sourceBindPos{0.0f, 0.0f, 0.0f};
    Vec3 destBindPos{0.0f, 0.0f, 0.0f};
    float hipHeightScale = 1.0f;
};

struct AnimationComponent {
    enum Flags : std::uint32_t {
        EMPTY       = 0u,
        PLAYING     = 1u << 0u,
        LOOPED      = 1u << 1u,
        ROOT_MOTION = 1u << 2u,
        PING_PONG   = 1u << 3u,
    };

    std::string name = "Clip";
    std::uint32_t flags = PLAYING | LOOPED;
    float start = 0.0f;
    float end = 1.0f;
    float timer = 0.0f;
    float amount = 1.0f; // layer blend weight [0..1]
    float speed = 1.0f;
    bool pingPongReverse = false;
    Vec3 rootMotionDelta{0.0f, 0.0f, 0.0f};

    std::vector<AnimationSampler> samplers;
    std::vector<AnimationChannel> channels;
    std::vector<AnimationRetargetSource> retargets;

    bool isPlaying() const noexcept { return (flags & PLAYING) != 0u; }
    bool isLooped() const noexcept { return (flags & LOOPED) != 0u; }
    bool isRootMotion() const noexcept { return (flags & ROOT_MOTION) != 0u; }
    bool isPingPong() const noexcept { return (flags & PING_PONG) != 0u; }

    void play() noexcept { flags |= PLAYING; }
    void pause() noexcept { flags &= ~PLAYING; }
    void stop() noexcept {
        flags &= ~PLAYING;
        timer = start;
    }
    void setLooped(bool v) noexcept {
        if (v) flags |= LOOPED;
        else flags &= ~LOOPED;
    }
};

// Event hooks triggered by AnimationChannel::Path::SoundPlay / EmitterEmitCount / ScriptPlay
struct AnimationEventCallbacks {
    std::function<void(Entity, float)> onSoundPlay;
    std::function<void(Entity)> onSoundStop;
    std::function<void(Entity, int)> onEmitterBurst;
    std::function<void(Entity)> onScriptPlay;
    std::function<void(anime::ExpressionPreset, float)> onExpressionTrack;
};

// Editor Undo/Redo Command Stack (modeled after Wicked Editor's Archive/Action history)
struct EditorAction {
    std::string description;
    std::function<void()> undo;
    std::function<void()> redo;
};

class UndoHistory {
public:
    void record(EditorAction action);
    bool canUndo() const noexcept { return cursor_ > 0; }
    bool canRedo() const noexcept { return cursor_ < actions_.size(); }
    std::string undo();
    std::string redo();
    std::size_t count() const noexcept { return actions_.size(); }
    std::size_t cursor() const noexcept { return cursor_; }
    void clear() {
        actions_.clear();
        cursor_ = 0;
    }

private:
    std::vector<EditorAction> actions_;
    std::size_t cursor_ = 0;
};

// Unified Wicked-style ECS World managing hierarchy, animation, retargeting & armatures
class ECSWorld {
public:
    Entity createEntity(const std::string& name, Entity parent = INVALID_ENTITY);
    void destroyEntity(Entity entity);
    Entity findByName(const std::string& name) const;
    std::vector<Entity> getChildren(Entity parent) const;

    void attach(Entity child, Entity parent);
    void updateHierarchy();
    void runAnimationUpdateSystem(float dt, const AnimationEventCallbacks& callbacks = {});

    // Retarget a VRM/Humanoid AnimationComponent onto a target skeleton with a different hip height
    static AnimationComponent retargetHumanoidAnimation(
        const AnimationComponent& sourceClip,
        const std::vector<AnimationDataComponent>& animDataPool,
        float sourceHipHeight,
        float targetHipHeight,
        const std::unordered_map<anime::HumanoidBone, Entity>& targetBones);

    // Built-in procedural anime clips (Katana Spirit Slash, Idol Wave, Breathing Idle)
    Entity buildDefaultAnimeClipLibrary(Entity rootChar, Entity katanaEntity, Entity emitterEntity, Entity voiceEntity);

    ComponentManager<NameComponent> names;
    ComponentManager<LayerComponent> layers;
    ComponentManager<TransformComponent> transforms;
    ComponentManager<HierarchyComponent> hierarchy;
    ComponentManager<ArmatureComponent> armatures;
    ComponentManager<AnimationComponent> animations;
    std::vector<AnimationDataComponent> animationData;

private:
    Entity nextEntity_ = 1u;
};

} // namespace sakura
