#include "sakura/scene/prefab.hpp"

#include <unordered_set>
#include <utility>

namespace sakura::scene {
namespace {

class InstantiationScope {
 public:
  InstantiationScope(Scene& target, std::vector<std::string>& stack, const std::string& id)
      : target_(target), stack_(stack) {
    for (const auto entity : target_.entities()) {
      existing_.insert(entt::to_integral(entity));
    }
    stack_.push_back(id);
  }

  ~InstantiationScope() {
    stack_.pop_back();
    if (committed_) {
      return;
    }
    try {
      for (const auto entity : target_.entities()) {
        if (existing_.contains(entt::to_integral(entity))) {
          continue;
        }
        try {
          (void)target_.destroy_entity(entity);
        } catch (...) {
          // Preserve the original instantiation exception during rollback.
        }
      }
    } catch (...) {
      // The target remains best-effort rollback on an exceptional cleanup path.
    }
  }

  InstantiationScope(const InstantiationScope&) = delete;
  InstantiationScope& operator=(const InstantiationScope&) = delete;

  void commit() noexcept {
    committed_ = true;
  }

 private:
  Scene& target_;
  std::vector<std::string>& stack_;
  std::unordered_set<EntityId> existing_;
  bool committed_{false};
};

}  // namespace

Prefab::Prefab(Scene&& scene, Entity root) : scene_(std::move(scene)), root_(root) {
  if (!scene_.valid(root_)) {
    throw PrefabError("prefab root is not a valid entity in the prefab scene");
  }
  if (scene_.parent_of(root_) != null_entity) {
    throw PrefabError("prefab root must not have a parent");
  }
}

const Scene& Prefab::scene() const noexcept {
  return scene_;
}

Entity Prefab::root() const noexcept {
  return root_;
}

void Prefab::add_nested(std::string prefab_id, Entity parent) {
  if (prefab_id.empty()) {
    throw PrefabError("nested prefab ID cannot be empty");
  }
  if (!scene_.valid(parent)) {
    throw PrefabError("nested prefab parent is not valid in the containing prefab");
  }
  nested_.push_back({std::move(prefab_id), parent});
}

const std::vector<NestedPrefab>& Prefab::nested() const noexcept {
  return nested_;
}

void PrefabLibrary::add(std::string id, Prefab prefab) {
  if (id.empty()) {
    throw PrefabError("prefab ID cannot be empty");
  }
  if (prefabs_.contains(id)) {
    throw PrefabError("prefab ID already exists: " + id);
  }
  prefabs_.emplace(std::move(id), std::make_shared<const Prefab>(std::move(prefab)));
}

bool PrefabLibrary::contains(const std::string& id) const {
  return prefabs_.contains(id);
}

const Prefab& PrefabLibrary::get(const std::string& id) const {
  const auto it = prefabs_.find(id);
  if (it == prefabs_.end()) {
    throw PrefabError("unknown prefab ID: " + id);
  }
  return *it->second;
}

Entity PrefabLibrary::instantiate(Scene& target, const std::string& id, Entity parent) const {
  if (parent != null_entity && !target.valid(parent)) {
    throw PrefabError("instantiation parent is not valid in the target scene");
  }
  std::vector<std::string> stack;
  try {
    return instantiate_impl(target, id, parent, stack);
  } catch (const PrefabError&) {
    throw;
  } catch (const std::exception& error) {
    throw PrefabError("prefab instantiation failed: " + std::string(error.what()));
  }
}

Entity PrefabLibrary::instantiate_impl(Scene& target,
                                       const std::string& id,
                                       Entity parent,
                                       std::vector<std::string>& stack) const {
  for (const auto& active : stack) {
    if (active == id) {
      throw PrefabError("nested prefab cycle detected at: " + id);
    }
  }

  const auto& prefab = get(id);
  InstantiationScope scope(target, stack, id);
  const auto& source = prefab.scene();
  // Reuse scene validation so unsupported components or broken source
  // hierarchies cannot be silently omitted from a prefab instance.
  (void)source.to_json();

  std::unordered_map<EntityId, Entity> mapping;
  for (const auto source_entity : source.entities()) {
    const auto destination = target.create_entity();
    mapping.emplace(entt::to_integral(source_entity), destination);
    if (source.has_component<Name>(source_entity)) {
      target.add_component<Name>(destination, source.get_component<Name>(source_entity));
    }
    if (source.has_component<Transform>(source_entity)) {
      target.add_component<Transform>(destination, source.get_component<Transform>(source_entity));
    }
    if (source.has_component<AudioSource>(source_entity)) {
      target.add_component<AudioSource>(destination, source.get_component<AudioSource>(source_entity));
    }
    if (source.has_component<AudioListener>(source_entity)) {
      target.add_component<AudioListener>(destination, source.get_component<AudioListener>(source_entity));
    }
    if (source.has_component<MeshComponent>(source_entity)) {
      target.add_component<MeshComponent>(destination, source.get_component<MeshComponent>(source_entity));
    }
    if (source.has_component<MaterialComponent>(source_entity)) {
      target.add_component<MaterialComponent>(destination,
                                               source.get_component<MaterialComponent>(source_entity));
    }
    if (source.has_component<AdvancedMaterialComponent>(source_entity)) {
      target.add_component<AdvancedMaterialComponent>(
          destination, source.get_component<AdvancedMaterialComponent>(source_entity));
    }
    if (source.has_component<CameraComponent>(source_entity)) {
      target.add_component<CameraComponent>(destination,
                                             source.get_component<CameraComponent>(source_entity));
    }
    if (source.has_component<LightComponent>(source_entity)) {
      target.add_component<LightComponent>(destination,
                                            source.get_component<LightComponent>(source_entity));
    }
    if (source.has_component<RigidBodyComponent>(source_entity)) {
      target.add_component<RigidBodyComponent>(
          destination, source.get_component<RigidBodyComponent>(source_entity));
    }
    if (source.has_component<PhysicsConstraintComponent>(source_entity)) {
      target.add_component<PhysicsConstraintComponent>(
          destination, source.get_component<PhysicsConstraintComponent>(source_entity));
    }
  }

  for (const auto source_entity : source.entities()) {
    const auto destination = mapping.at(entt::to_integral(source_entity));
    if (target.has_component<PhysicsConstraintComponent>(destination)) {
      auto& constraint = target.get_component<PhysicsConstraintComponent>(destination);
      const auto remap = [&](Entity source_id) {
        const auto found = mapping.find(entt::to_integral(source_id));
        if (found == mapping.end()) {
          throw PrefabError("physics constraint references an entity outside the prefab");
        }
        return found->second;
      };
      constraint.body1 = remap(constraint.body1);
      constraint.body2 = remap(constraint.body2);
    }
    const auto source_parent = source.parent_of(source_entity);
    if (source_parent == null_entity) {
      continue;
    }
    const auto destination_parent = mapping.at(entt::to_integral(source_parent));
    target.set_parent(destination, destination_parent);
  }

  for (const auto& nested : prefab.nested()) {
    const auto destination_parent = mapping.at(entt::to_integral(nested.parent));
    (void)instantiate_impl(target, nested.prefab_id, destination_parent, stack);
  }

  const auto root = mapping.at(entt::to_integral(prefab.root()));
  if (parent != null_entity) {
    target.set_parent(root, parent);
  }
  scope.commit();
  return root;
}

}  // namespace sakura::scene
