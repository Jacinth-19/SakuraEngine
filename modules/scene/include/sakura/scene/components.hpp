#pragma once

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace sakura::scene {

using Entity = entt::entity;
using EntityId = std::underlying_type_t<Entity>;
inline constexpr Entity null_entity = entt::null;

struct Name {
  std::string value;
};

struct Parent {
  Entity value{null_entity};
};

struct Transform {
  glm::vec3 position{0.0F};
  // GLM quaternion constructor order is w, x, y, z.
  glm::quat rotation{1.0F, 0.0F, 0.0F, 0.0F};
  glm::vec3 scale{1.0F};
};

// Declarative audio data. Runtime AudioStream and mixer source handles belong
// to the audio/scene bridge and are deliberately not part of this component.
// clip_path is a string asset reference until the asset pipeline assigns GUIDs.
struct AudioSource {
  std::string clip_path;
  bool looping{false};
  bool playing{true};
  float volume{1.0F};
  float reference_distance{1.0F};
  float max_distance{100.0F};
  float rolloff{1.0F};
};

// The listener pose is read from this entity's Transform. Inactive listeners
// are ignored by the audio/scene synchronization bridge.
struct AudioListener {
  bool active{true};
};

// In-memory rendering data. Scene JSON/prefab codecs preserve these components;
// the renderer/scene bridge converts them to renderer resources. Skeletal mesh
// components remain a separate unsupported Scene serialization boundary.
struct RenderVertex {
  glm::vec3 position{0.0F};
  glm::vec3 normal{0.0F, 0.0F, 1.0F};
  glm::vec2 uv{0.0F};

  bool operator==(const RenderVertex&) const = default;
};

struct MeshComponent {
  std::vector<RenderVertex> vertices;
  std::vector<std::uint32_t> indices;
  bool visible{true};

  bool operator==(const MeshComponent&) const = default;
};

enum class ToonRamp { TwoStep, ThreeStep, FourStep };

// Declarative counterpart of renderer::ToonSettings. Kept in Scene rather than
// importing the renderer so Scene remains a lower-level module.
struct ToonSettings {
  bool enabled{false};
  ToonRamp ramp{ToonRamp::ThreeStep};
  glm::vec3 shadow_color{0.35F, 0.35F, 0.45F};
  glm::vec3 highlight_color{1.0F};
  float specular_strength{0.25F};
  glm::vec3 specular_color{1.0F};
  float rim_strength{0.0F};
  glm::vec3 rim_color{1.0F};
  float rim_power{2.0F};

  bool operator==(const ToonSettings&) const = default;
};

struct MaterialComponent {
  glm::vec4 base_color{0.8F, 0.8F, 0.8F, 1.0F};
  glm::vec3 emissive{0.0F};
  float roughness{0.5F};
  float metallic{0.0F};
  // Texture asset references/resolution are a later asset-pipeline milestone.
  bool double_sided{false};
  bool unlit{false};
  ToonSettings toon{};

  bool operator==(const MaterialComponent&) const = default;
};

enum class AdvancedSurfaceModel { Standard, Skin, Hair, Fabric };

// Optional Scene counterpart of renderer::AdvancedMaterialSettings. Presence of
// this component enables the advanced response; omitting it preserves the
// original material path. The component is declarative and has no renderer
// dependency, so Scene JSON and prefab copying remain backend-independent.
struct AdvancedMaterialComponent {
  AdvancedSurfaceModel model{AdvancedSurfaceModel::Standard};
  glm::vec3 tangent{1.0F, 0.0F, 0.0F};
  float subsurface_strength{0.25F};
  glm::vec3 subsurface_color{1.0F};
  glm::vec3 subsurface_radius{1.0F};
  float anisotropy{0.0F};
  float sheen_strength{0.0F};
  glm::vec3 sheen_color{1.0F};
  float sheen_roughness{0.5F};
  float hair_specular_strength{0.5F};
  float hair_specular_power{32.0F};

  bool operator==(const AdvancedMaterialComponent&) const = default;
};

struct CameraComponent {
  float field_of_view_y{1.0471975512F};
  // Zero selects the render target's aspect ratio automatically.
  float aspect_ratio{0.0F};
  float near_plane{0.1F};
  float far_plane{100.0F};
  bool active{true};

  bool operator==(const CameraComponent&) const = default;
};

enum class LightType { Directional, Point };

// Declarative, world-space light data. The renderer/scene bridge converts this
// component to renderer::Light; runtime light handles are not Scene state.
struct LightComponent {
  LightType type{LightType::Directional};
  // Directional lights point toward the light. Point lights use position and
  // range with linear attenuation, matching the CPU renderer contract.
  glm::vec3 direction{0.0F, 1.0F, 0.0F};
  glm::vec3 position{0.0F};
  glm::vec3 color{1.0F};
  float intensity{1.0F};
  float range{10.0F};
  bool active{true};

  bool operator==(const LightComponent&) const = default;
};

// Declarative physics data. Position and rotation come from the entity's
// Transform; runtime Jolt bodies and constraint handles remain in SakuraPhysics.
enum class PhysicsBodyType { Static, Dynamic, Kinematic };
enum class PhysicsShapeType { Box, Sphere, Capsule };

struct PhysicsShape {
  PhysicsShapeType type{PhysicsShapeType::Box};
  glm::vec3 half_extents{0.5F};
  float radius{0.5F};
  float half_height{0.5F};

  bool operator==(const PhysicsShape&) const = default;
};

struct RigidBodyComponent {
  PhysicsShape shape{};
  PhysicsBodyType type{PhysicsBodyType::Dynamic};
  glm::vec3 linear_velocity{0.0F};
  glm::vec3 angular_velocity{0.0F};
  float mass{1.0F};
  float friction{0.5F};
  float restitution{0.0F};
  bool sensor{false};
  std::uint32_t collision_group{1};
  std::uint32_t collision_mask{0xFFFFFFFFU};

  bool operator==(const RigidBodyComponent&) const = default;
};

// A constraint component may be attached to a dedicated entity or to one of
// its bodies. body1/body2 are full Scene entity IDs, not runtime physics IDs.
// Point values are world-space bind-time anchors; fixed constraints ignore them.
struct PhysicsConstraintComponent {
  enum class Type { Fixed, Point };

  Type type{Type::Fixed};
  Entity body1{null_entity};
  Entity body2{null_entity};
  bool enabled{true};
  bool shared_point{true};
  glm::vec3 point1{0.0F};
  glm::vec3 point2{0.0F};

  bool operator==(const PhysicsConstraintComponent&) const = default;
};

}  // namespace sakura::scene
