#pragma once

#include <cstddef>
#include <memory>

#include <glm/glm.hpp>

#include "sakura/renderer/renderer.hpp"
#include "sakura/scene/scene.hpp"

namespace sakura::renderer {

// Explicit consumer bridge between in-memory Scene render components and a
// real SoftwareRenderer. The renderer must outlive this object. The bridge and
// Scene are not thread-safe. Static material PBR/toon/advanced values are
// converted explicitly; skeletal Scene JSON/prefab codecs and GPU backends
// remain separate milestones. This class does not claim editor or hardware
// presentation integration.
class SceneRenderer {
 public:
  explicit SceneRenderer(SoftwareRenderer& renderer);
  ~SceneRenderer();

  SceneRenderer(const SceneRenderer&) = delete;
  SceneRenderer& operator=(const SceneRenderer&) = delete;
  SceneRenderer(SceneRenderer&&) = delete;
  SceneRenderer& operator=(SceneRenderer&&) = delete;

  // Reconciles visible static MeshComponent and animation::SkeletalMeshComponent
  // entities, their optional MaterialComponent/AdvancedMaterialComponent data,
  // active LightComponent data, and the active CameraComponent. Skeletal vertices
  // are evaluated into renderer meshes on every update. Mesh entities and active
  // cameras require a Transform.
  // Full EnTT identifiers are used for bindings. An entity cannot have both mesh
  // component types.
  void update(scene::Scene& scene);

  // Updates bindings and renders into target. A zero CameraComponent::aspect_ratio
  // uses target.width / target.height; otherwise the component value is used.
  // Active Scene lights use the explicit multi-light path; without them, render()
  // retains the legacy single directional light.
  void render(scene::Scene& scene, RenderTarget& target,
              const glm::vec4& clear_color = glm::vec4(0.0F));
  // Explicit options configure ambient/post-processing and additional lights.
  // Active Scene lights are appended after the supplied light list.
  void render_with_options(scene::Scene& scene, RenderTarget& target,
                           const RenderOptions& options,
                           const glm::vec4& clear_color = glm::vec4(0.0F));

  // Path-tracing counterpart of render_with_options. The active Scene camera,
  // meshes, and lights are resolved through the same bridge as rasterization.
  void path_trace(scene::Scene& scene, RenderTarget& target,
                  const PathTracingOptions& path_options, const RenderOptions& options,
                  const glm::vec4& clear_color = glm::vec4(0.0F));
  void path_trace(scene::Scene& scene, RenderTarget& target,
                  const PathTracingOptions& path_options,
                  const glm::vec4& clear_color = glm::vec4(0.0F));

  // Removes only renderer resources owned by this bridge.
  void clear() noexcept;
  std::size_t draw_count() const noexcept;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sakura::renderer
