#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <entt/entity/registry.hpp>

#include "sakura/scene/components.hpp"

namespace sakura::scene {

class SceneError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class Scene {
 public:
  using Registry = entt::registry;
  using Json = nlohmann::json;
  static constexpr std::uint32_t serialization_version = 1;

  Scene();
  explicit Scene(std::string name);
  Scene(Scene&&) noexcept = default;
  Scene& operator=(Scene&&) noexcept = default;
  Scene(const Scene&) = delete;
  Scene& operator=(const Scene&) = delete;

  Entity create_entity(std::string name = {});
  bool destroy_entity(Entity entity);
  void clear();
  bool valid(Entity entity) const;
  std::size_t entity_count() const;
  std::vector<Entity> entities() const;

  void set_parent(Entity child, Entity parent);
  Entity parent_of(Entity entity) const;
  std::vector<Entity> children_of(Entity entity) const;
  std::vector<Entity> descendants_of(Entity entity) const;

  template <typename T, typename... Args>
  T& add_component(Entity entity, Args&&... args) {
    static_assert(std::is_object_v<T> && !std::is_const_v<T>, "components must be mutable object types");
    require_valid(entity);
    track_component<T>();
    if (registry_.all_of<T>(entity)) {
      throw SceneError("entity already has the requested component");
    }
    return registry_.emplace<T>(entity, std::forward<Args>(args)...);
  }

  template <typename T>
  bool remove_component(Entity entity) {
    static_assert(std::is_object_v<T> && !std::is_const_v<T>, "components must be mutable object types");
    if (!valid(entity)) {
      return false;
    }
    track_component<T>();
    return registry_.remove<T>(entity) != 0U;
  }

  template <typename T>
  bool has_component(Entity entity) const {
    return valid(entity) && registry_.all_of<T>(entity);
  }

  template <typename T>
  T& get_component(Entity entity) {
    require_valid(entity);
    if (!registry_.all_of<T>(entity)) {
      throw SceneError("entity does not have the requested component");
    }
    return registry_.get<T>(entity);
  }

  template <typename T>
  const T& get_component(Entity entity) const {
    require_valid(entity);
    if (!registry_.all_of<T>(entity)) {
      throw SceneError("entity does not have the requested component");
    }
    return registry_.get<T>(entity);
  }

  template <typename... Components>
  auto view() {
    return registry_.view<Components...>();
  }

  template <typename... Components>
  auto view() const {
    return registry_.view<Components...>();
  }

  const std::string& name() const noexcept;
  void set_name(std::string name);

  // Current JSON format serializes Name, Transform, Parent references,
  // declarative AudioSource/AudioListener, render/advanced-material/light, and
  // physics components.
  // If another component type is present, serialization fails instead of
  // dropping it. Asset GUID references and prefab asset files are separate.
  Json to_json() const;
  static Scene from_json(const Json& root);
  void save(const std::filesystem::path& path) const;
  static Scene load(const std::filesystem::path& path);

 private:
  void require_valid(Entity entity) const;
  Entity create_entity_with_id(Entity requested);
  bool would_create_cycle(Entity child, Entity parent) const;

  template <typename T>
  void track_component() {
    if constexpr (std::is_same_v<T, Name> || std::is_same_v<T, Transform> ||
                  std::is_same_v<T, Parent> || std::is_same_v<T, AudioSource> ||
                  std::is_same_v<T, AudioListener> || std::is_same_v<T, MeshComponent> ||
                  std::is_same_v<T, MaterialComponent> ||
                  std::is_same_v<T, AdvancedMaterialComponent> ||
                  std::is_same_v<T, CameraComponent> || std::is_same_v<T, LightComponent> ||
                  std::is_same_v<T, RigidBodyComponent> ||
                  std::is_same_v<T, PhysicsConstraintComponent>) {
      return;
    } else {
      component_presence_.try_emplace(
          std::type_index(typeid(T)),
          [](const Registry& registry) {
            const auto* storage = registry.template storage<T>();
            return storage != nullptr && storage->size() != 0U;
          });
    }
  }

  void ensure_serializable() const;

  Registry registry_;
  std::string name_;
  std::unordered_map<std::type_index, std::function<bool(const Registry&)>> component_presence_;
};

}  // namespace sakura::scene
