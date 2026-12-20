#include "sakura/renderer_scene/scene_renderer.hpp"

#include "sakura/animation/skinning.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace sakura::renderer {
namespace {

bool finite(const glm::vec3& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite(const glm::quat& value) {
  return std::isfinite(value.w) && std::isfinite(value.x) && std::isfinite(value.y) &&
         std::isfinite(value.z);
}

const scene::Transform& require_transform(scene::Scene& scene, scene::Entity entity) {
  if (!scene.valid(entity)) {
    throw RendererError("scene render entity is not valid");
  }
  if (!scene.has_component<scene::Transform>(entity)) {
    throw RendererError("scene render entities require a Transform component");
  }
  return scene.get_component<scene::Transform>(entity);
}

glm::quat normalized_rotation(const glm::quat& rotation) {
  if (!finite(rotation)) {
    throw RendererError("scene render rotation must be finite");
  }
  const float length = glm::length(rotation);
  if (!std::isfinite(length) || length <= 1.0e-6F) {
    throw RendererError("scene render rotation must be non-zero");
  }
  return glm::normalize(rotation);
}

glm::mat4 transform_matrix(const scene::Transform& transform) {
  if (!finite(transform.position) || !finite(transform.scale)) {
    throw RendererError("scene render transform must be finite");
  }
  const glm::quat rotation = normalized_rotation(transform.rotation);
  glm::mat4 result(1.0F);
  result = glm::translate(result, transform.position);
  result = result * glm::mat4_cast(rotation);
  result = glm::scale(result, transform.scale);
  return result;
}

glm::vec3 rotate_vector(const glm::quat& rotation, const glm::vec3& value) {
  const glm::vec3 imaginary(rotation.x, rotation.y, rotation.z);
  return value + 2.0F * glm::cross(imaginary,
                                   glm::cross(imaginary, value) + rotation.w * value);
}

Mesh convert_mesh(const scene::MeshComponent& component) {
  Mesh result;
  result.vertices.reserve(component.vertices.size());
  for (const scene::RenderVertex& vertex : component.vertices) {
    result.vertices.push_back(Vertex{vertex.position, vertex.normal, vertex.uv});
  }
  result.indices = component.indices;
  result.validate();
  return result;
}

Mesh convert_skinned_mesh(const animation::SkeletalMeshComponent& component) {
  Mesh result;
  const auto& vertices = component.mesh.skinned_vertices();
  result.vertices.reserve(vertices.size());
  for (const auto& vertex : vertices) {
    result.vertices.push_back(Vertex{vertex.position, vertex.normal, vertex.uv});
  }
  result.indices = component.indices;
  result.validate();
  return result;
}

ToonSettings convert_toon(const scene::ToonSettings& source) {
  ToonSettings result;
  result.enabled = source.enabled;
  switch (source.ramp) {
    case scene::ToonRamp::TwoStep:
      result.ramp = ToonRamp::TwoStep;
      break;
    case scene::ToonRamp::ThreeStep:
      result.ramp = ToonRamp::ThreeStep;
      break;
    case scene::ToonRamp::FourStep:
      result.ramp = ToonRamp::FourStep;
      break;
    default:
      throw RendererError("scene toon ramp mode is invalid");
  }
  result.shadow_color = source.shadow_color;
  result.highlight_color = source.highlight_color;
  result.specular_strength = source.specular_strength;
  result.specular_color = source.specular_color;
  result.rim_strength = source.rim_strength;
  result.rim_color = source.rim_color;
  result.rim_power = source.rim_power;
  result.validate();
  return result;
}

AdvancedMaterialSettings convert_advanced(const scene::AdvancedMaterialComponent& source) {
  AdvancedMaterialSettings result;
  result.enabled = true;
  switch (source.model) {
    case scene::AdvancedSurfaceModel::Standard:
      result.model = SurfaceModel::Standard;
      break;
    case scene::AdvancedSurfaceModel::Skin:
      result.model = SurfaceModel::Skin;
      break;
    case scene::AdvancedSurfaceModel::Hair:
      result.model = SurfaceModel::Hair;
      break;
    case scene::AdvancedSurfaceModel::Fabric:
      result.model = SurfaceModel::Fabric;
      break;
    default:
      throw RendererError("scene advanced surface model is invalid");
  }
  result.tangent = source.tangent;
  result.subsurface_strength = source.subsurface_strength;
  result.subsurface_color = source.subsurface_color;
  result.subsurface_radius = source.subsurface_radius;
  result.anisotropy = source.anisotropy;
  result.sheen_strength = source.sheen_strength;
  result.sheen_color = source.sheen_color;
  result.sheen_roughness = source.sheen_roughness;
  result.hair_specular_strength = source.hair_specular_strength;
  result.hair_specular_power = source.hair_specular_power;
  result.validate();
  return result;
}

Light convert_light(const scene::LightComponent& source) {
  Light result;
  switch (source.type) {
    case scene::LightType::Directional:
      result.type = LightType::Directional;
      break;
    case scene::LightType::Point:
      result.type = LightType::Point;
      break;
    default:
      throw RendererError("scene light type is invalid");
  }
  result.direction = source.direction;
  result.position = source.position;
  result.color = source.color;
  result.intensity = source.intensity;
  result.range = source.range;
  result.validate();
  return result;
}

Material convert_material(const scene::MaterialComponent& component) {
  Material result;
  result.base_color = component.base_color;
  result.emissive = component.emissive;
  result.roughness = component.roughness;
  result.metallic = component.metallic;
  result.double_sided = component.double_sided;
  result.unlit = component.unlit;
  result.toon = convert_toon(component.toon);
  result.validate();
  return result;
}

struct CameraRequest {
  Camera camera;
  bool automatic_aspect{false};
};

CameraRequest convert_camera(const scene::CameraComponent& component,
                             const scene::Transform& transform) {
  if (!finite(transform.position) || !std::isfinite(component.field_of_view_y) ||
      !std::isfinite(component.aspect_ratio) || !std::isfinite(component.near_plane) ||
      !std::isfinite(component.far_plane) || component.aspect_ratio < 0.0F) {
    throw RendererError("scene camera values must be finite and aspect_ratio non-negative");
  }
  CameraRequest result;
  result.automatic_aspect = component.aspect_ratio == 0.0F;
  const glm::quat rotation = normalized_rotation(transform.rotation);
  result.camera.position = transform.position;
  result.camera.forward = rotate_vector(rotation, glm::vec3(0.0F, 0.0F, -1.0F));
  result.camera.up = rotate_vector(rotation, glm::vec3(0.0F, 1.0F, 0.0F));
  result.camera.field_of_view_y = component.field_of_view_y;
  // A temporary valid aspect lets Camera::validate check all other values.
  result.camera.aspect_ratio = result.automatic_aspect ? 1.0F : component.aspect_ratio;
  result.camera.near_plane = component.near_plane;
  result.camera.far_plane = component.far_plane;
  result.camera.validate();
  return result;
}

struct RenderRequest {
  scene::Entity entity;
  Mesh mesh;
  Material material;
  glm::mat4 transform{1.0F};
};

}  // namespace

class SceneRenderer::Impl {
 public:
  explicit Impl(SoftwareRenderer& renderer) : renderer_(renderer) {}

  ~Impl() {
    clear();
  }

  void update(scene::Scene& scene) {
    std::vector<RenderRequest> requests;
    std::vector<std::pair<scene::EntityId, Light>> light_requests;
    std::unordered_set<scene::EntityId> current_meshes;
    std::optional<CameraRequest> active_camera;
    for (const auto entity : scene.entities()) {
      if (scene.has_component<scene::LightComponent>(entity)) {
        const auto& light = scene.get_component<scene::LightComponent>(entity);
        if (light.active) {
          light_requests.emplace_back(entt::to_integral(entity), convert_light(light));
        }
      }
      if (scene.has_component<scene::CameraComponent>(entity) &&
          scene.get_component<scene::CameraComponent>(entity).active) {
        if (active_camera.has_value()) {
          throw RendererError("scene rendering supports one active camera");
        }
        active_camera = convert_camera(scene.get_component<scene::CameraComponent>(entity),
                                       require_transform(scene, entity));
      }
      const bool has_mesh = scene.has_component<scene::MeshComponent>(entity);
      const bool has_skeletal_mesh =
          scene.has_component<animation::SkeletalMeshComponent>(entity);
      if (!has_mesh && !has_skeletal_mesh) {
        continue;
      }
      if (has_mesh && has_skeletal_mesh) {
        throw RendererError("an entity cannot have both static and skeletal mesh components");
      }
      const bool visible = has_mesh
                               ? scene.get_component<scene::MeshComponent>(entity).visible
                               : scene.get_component<animation::SkeletalMeshComponent>(entity).visible;
      if (!visible) {
        continue;
      }
      const auto& transform = require_transform(scene, entity);
      const scene::MaterialComponent default_material;
      const auto& material_component =
          scene.has_component<scene::MaterialComponent>(entity)
              ? scene.get_component<scene::MaterialComponent>(entity)
              : default_material;
      Mesh mesh = has_mesh
                      ? convert_mesh(scene.get_component<scene::MeshComponent>(entity))
                      : convert_skinned_mesh(
                            scene.get_component<animation::SkeletalMeshComponent>(entity));
      Material material = convert_material(material_component);
      if (scene.has_component<scene::AdvancedMaterialComponent>(entity)) {
        material.advanced =
            convert_advanced(scene.get_component<scene::AdvancedMaterialComponent>(entity));
      }
      requests.push_back(RenderRequest{entity, std::move(mesh), std::move(material),
                                       transform_matrix(transform)});
      current_meshes.insert(entt::to_integral(entity));
    }
    std::sort(light_requests.begin(), light_requests.end(),
              [](const auto& lhs, const auto& rhs) { return lhs.first < rhs.first; });
    scene_lights_.clear();
    scene_lights_.reserve(light_requests.size());
    for (auto& [entity_id, light] : light_requests) {
      (void)entity_id;
      scene_lights_.push_back(std::move(light));
    }
    active_camera_ = std::move(active_camera);

    for (auto it = bindings_.begin(); it != bindings_.end();) {
      if (!current_meshes.contains(it->first)) {
        remove_resources(it->second);
        it = bindings_.erase(it);
      } else {
        ++it;
      }
    }

    commands_.clear();
    for (const auto& request : requests) {
      const auto entity_id = entt::to_integral(request.entity);
      auto it = bindings_.find(entity_id);
      if (it == bindings_.end() || it->second.mesh != request.mesh ||
          it->second.material != request.material) {
        const MeshId new_mesh = renderer_.add_mesh(request.mesh);
        MaterialId new_material = invalid_material;
        try {
          new_material = renderer_.add_material(request.material);
        } catch (...) {
          (void)renderer_.remove_mesh(new_mesh);
          throw;
        }
        Binding replacement{new_mesh, new_material, request.mesh, request.material};
        if (it == bindings_.end()) {
          try {
            const auto [inserted, inserted_flag] = bindings_.emplace(entity_id, std::move(replacement));
            if (!inserted_flag) {
              throw RendererError("scene render binding already exists");
            }
            it = inserted;
          } catch (...) {
            (void)renderer_.remove_mesh(new_mesh);
            (void)renderer_.remove_material(new_material);
            throw;
          }
        } else {
          const MeshId old_mesh = it->second.mesh_id;
          const MaterialId old_material = it->second.material_id;
          try {
            it->second = std::move(replacement);
          } catch (...) {
            (void)renderer_.remove_mesh(new_mesh);
            (void)renderer_.remove_material(new_material);
            throw;
          }
          (void)renderer_.remove_mesh(old_mesh);
          (void)renderer_.remove_material(old_material);
        }
      }
      commands_.push_back(DrawCommand{it->second.mesh_id, it->second.material_id,
                                      request.transform});
    }
  }

  void render(RenderTarget& target, const glm::vec4& clear_color,
              const RenderOptions* options) {
    if (target.width == 0 || target.height == 0) {
      throw RendererError("render target dimensions must be positive");
    }
    Camera camera;
    if (active_camera_.has_value()) {
      camera = active_camera_->camera;
      if (active_camera_->automatic_aspect) {
        camera.aspect_ratio = static_cast<float>(target.width) / static_cast<float>(target.height);
      }
    } else {
      camera.aspect_ratio = static_cast<float>(target.width) / static_cast<float>(target.height);
    }
    if (options == nullptr && scene_lights_.empty()) {
      renderer_.render(camera, commands_, target, clear_color);
    } else {
      RenderOptions resolved;
      if (options != nullptr) {
        resolved = *options;
      }
      resolved.lights.insert(resolved.lights.end(), scene_lights_.begin(), scene_lights_.end());
      resolved.validate();
      renderer_.render_with_options(camera, commands_, target, resolved, clear_color);
    }
  }

  void path_trace(RenderTarget& target, const PathTracingOptions& path_options,
                  const RenderOptions* options, const glm::vec4& clear_color) {
    if (target.width == 0 || target.height == 0) {
      throw RendererError("render target dimensions must be positive");
    }
    Camera camera;
    if (active_camera_.has_value()) {
      camera = active_camera_->camera;
      if (active_camera_->automatic_aspect) {
        camera.aspect_ratio = static_cast<float>(target.width) / static_cast<float>(target.height);
      }
    } else {
      camera.aspect_ratio = static_cast<float>(target.width) / static_cast<float>(target.height);
    }
    RenderOptions resolved;
    if (options != nullptr) {
      resolved = *options;
    }
    resolved.lights.insert(resolved.lights.end(), scene_lights_.begin(), scene_lights_.end());
    resolved.validate();
    renderer_.path_trace(camera, commands_, target, path_options, resolved, clear_color);
  }

  void clear() noexcept {
    for (const auto& [entity, binding] : bindings_) {
      (void)entity;
      remove_resources(binding);
    }
    bindings_.clear();
    commands_.clear();
    scene_lights_.clear();
    active_camera_.reset();
  }

  std::size_t draw_count() const noexcept {
    return commands_.size();
  }

 private:
  struct Binding {
    MeshId mesh_id{invalid_mesh};
    MaterialId material_id{invalid_material};
    Mesh mesh;
    Material material;
  };

  void remove_resources(const Binding& binding) noexcept {
    (void)renderer_.remove_mesh(binding.mesh_id);
    (void)renderer_.remove_material(binding.material_id);
  }

  SoftwareRenderer& renderer_;
  std::unordered_map<scene::EntityId, Binding> bindings_;
  std::vector<DrawCommand> commands_;
  std::vector<Light> scene_lights_;
  std::optional<CameraRequest> active_camera_;
};

SceneRenderer::SceneRenderer(SoftwareRenderer& renderer)
    : impl_(std::make_unique<Impl>(renderer)) {}

SceneRenderer::~SceneRenderer() = default;

void SceneRenderer::update(scene::Scene& scene) {
  impl_->update(scene);
}

void SceneRenderer::render(scene::Scene& scene, RenderTarget& target,
                           const glm::vec4& clear_color) {
  impl_->update(scene);
  impl_->render(target, clear_color, nullptr);
}

void SceneRenderer::render_with_options(scene::Scene& scene, RenderTarget& target,
                                        const RenderOptions& options,
                                        const glm::vec4& clear_color) {
  impl_->update(scene);
  impl_->render(target, clear_color, &options);
}

void SceneRenderer::path_trace(scene::Scene& scene, RenderTarget& target,
                               const PathTracingOptions& path_options,
                               const RenderOptions& options,
                               const glm::vec4& clear_color) {
  impl_->update(scene);
  impl_->path_trace(target, path_options, &options, clear_color);
}

void SceneRenderer::path_trace(scene::Scene& scene, RenderTarget& target,
                               const PathTracingOptions& path_options,
                               const glm::vec4& clear_color) {
  impl_->update(scene);
  impl_->path_trace(target, path_options, nullptr, clear_color);
}

void SceneRenderer::clear() noexcept {
  impl_->clear();
}

std::size_t SceneRenderer::draw_count() const noexcept {
  return impl_->draw_count();
}

}  // namespace sakura::renderer
