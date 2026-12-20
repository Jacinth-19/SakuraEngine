#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "sakura/scene/scene.hpp"

namespace sakura::scene {

class PrefabError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct NestedPrefab {
  std::string prefab_id;
  Entity parent{null_entity};
};

class Prefab {
 public:
  Prefab(Scene&& scene, Entity root);
  Prefab(Prefab&&) noexcept = default;
  Prefab& operator=(Prefab&&) noexcept = default;
  Prefab(const Prefab&) = delete;
  Prefab& operator=(const Prefab&) = delete;

  const Scene& scene() const noexcept;
  Entity root() const noexcept;
  void add_nested(std::string prefab_id, Entity parent);
  const std::vector<NestedPrefab>& nested() const noexcept;

 private:
  Scene scene_;
  Entity root_;
  std::vector<NestedPrefab> nested_;
};

class PrefabLibrary {
 public:
  void add(std::string id, Prefab prefab);
  bool contains(const std::string& id) const;
  const Prefab& get(const std::string& id) const;

  // Instantiates a deep copy into target and returns the copied prefab root.
  // If instantiation fails, entities created by this call are rolled back.
  Entity instantiate(Scene& target, const std::string& id, Entity parent = null_entity) const;

 private:
  Entity instantiate_impl(Scene& target,
                          const std::string& id,
                          Entity parent,
                          std::vector<std::string>& stack) const;

  std::unordered_map<std::string, std::shared_ptr<const Prefab>> prefabs_;
};

}  // namespace sakura::scene
