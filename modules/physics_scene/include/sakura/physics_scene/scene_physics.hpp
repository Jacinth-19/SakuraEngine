#pragma once

#include <cstddef>
#include <memory>

#include "sakura/physics/physics.hpp"
#include "sakura/scene/scene.hpp"

namespace sakura::physics {

// Explicit consumer bridge between declarative Scene physics components and a
// real World. The World must outlive this object. The bridge and Scene are not
// thread-safe. It does not step the World or automatically synchronize a Scene.
class ScenePhysicsSync {
 public:
  explicit ScenePhysicsSync(World& world);
  ~ScenePhysicsSync();

  ScenePhysicsSync(const ScenePhysicsSync&) = delete;
  ScenePhysicsSync& operator=(const ScenePhysicsSync&) = delete;
  ScenePhysicsSync(ScenePhysicsSync&&) = delete;
  ScenePhysicsSync& operator=(ScenePhysicsSync&&) = delete;

  // Validates the complete Scene batch before changing bindings, then reconciles
  // RigidBodyComponent and PhysicsConstraintComponent entities. Scene Transform
  // position/rotation are applied to bodies; scale is intentionally ignored by
  // physics. Existing bodies are updated without recreation when only pose or
  // velocity changes. Constraint components use full Scene entity references.
  void update(scene::Scene& scene);

  // Validates all bound Scene entities and runtime bodies before copying current
  // physics transforms and linear/angular velocities into Scene components,
  // preserving Transform scale. Constraint point fields remain bind-time
  // configuration rather than solver state.
  void write_back(scene::Scene& scene);

  // Removes only bodies and constraints owned by this bridge. World body removal
  // also applies its normal attached-constraint cleanup.
  // May throw if the World is being mutated from a contact callback; the
  // destructor performs best-effort cleanup and never throws.
  void clear();
  std::size_t body_count() const noexcept;
  std::size_t constraint_count() const noexcept;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sakura::physics
