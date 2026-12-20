#include "sakura/editor/editor.hpp"

#include <cmath>
#include <limits>
#include <typeinfo>
#include <utility>

namespace sakura::editor {
namespace {

constexpr float pi = 3.14159265358979323846F;

bool finite(const glm::vec3& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite(const glm::vec4& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) &&
         std::isfinite(value.w);
}

bool finite(const glm::quat& value) {
  return std::isfinite(value.w) && std::isfinite(value.x) && std::isfinite(value.y) &&
         std::isfinite(value.z);
}

void require_component(bool condition, scene::Entity entity, const char* type) {
  if (!condition) {
    throw EditorError("entity " + std::to_string(entt::to_integral(entity)) +
                      " does not have the required " + type + " component");
  }
}

}  // namespace

EditorController::Command::Command(std::function<void(scene::Scene&)> apply,
                                   std::function<void(scene::Scene&)> revert)
    : apply_(std::move(apply)), revert_(std::move(revert)) {}

void EditorController::Command::apply(scene::Scene& scene) const {
  apply_(scene);
}

void EditorController::Command::revert(scene::Scene& scene) const {
  revert_(scene);
}

EditorController::EditorController(scene::Scene& scene, core::Configuration settings)
    : scene_(scene), settings_(std::move(settings)) {
  if (viewport_width() == 0U || viewport_height() == 0U) {
    throw EditorError("editor viewport dimensions must be positive");
  }
  if (!std::isfinite(grid_size()) || grid_size() <= 0.0F) {
    throw EditorError("editor grid size must be finite and positive");
  }
}

EditorController::~EditorController() = default;

scene::Scene& EditorController::scene() noexcept {
  return scene_;
}

const scene::Scene& EditorController::scene() const noexcept {
  return scene_;
}

scene::Entity EditorController::selected_entity() const noexcept {
  return scene_.valid(selected_) ? selected_ : scene::null_entity;
}

bool EditorController::has_selection() const noexcept {
  return selected_entity() != scene::null_entity;
}

void EditorController::select(scene::Entity entity) {
  if (entity == scene::null_entity) {
    clear_selection();
    return;
  }
  if (!scene_.valid(entity)) {
    throw EditorError("cannot select an invalid Scene entity");
  }
  selected_ = entity;
}

void EditorController::clear_selection() noexcept {
  selected_ = scene::null_entity;
}

void EditorController::commit(std::unique_ptr<Command> command) {
  if (!command) {
    throw EditorError("cannot commit an empty editor command");
  }
  undo_stack_.push_back(std::move(command));
  try {
    undo_stack_.back()->apply(scene_);
  } catch (const scene::SceneError& error) {
    auto failed = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    try {
      failed->revert(scene_);
    } catch (...) {
      // Preserve the original error; cleanup is best effort on exceptional paths.
    }
    throw EditorError(std::string("editor command failed: ") + error.what());
  } catch (...) {
    auto failed = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    try {
      failed->revert(scene_);
    } catch (...) {
    }
    throw;
  }
  redo_stack_.clear();
}

template <typename T>
void EditorController::edit_component(scene::Entity entity, const T& value) {
  if (!scene_.valid(entity)) {
    throw EditorError("cannot edit an invalid Scene entity");
  }
  require_component(scene_.has_component<T>(entity), entity, typeid(T).name());
  const T previous = scene_.get_component<T>(entity);
  auto command = std::make_unique<Command>(
      [entity, value](scene::Scene& scene) { scene.get_component<T>(entity) = value; },
      [entity, previous](scene::Scene& scene) { scene.get_component<T>(entity) = previous; });
  commit(std::move(command));
}

void EditorController::set_name(scene::Entity entity, const std::string& name) {
  if (!scene_.valid(entity)) {
    throw EditorError("cannot rename an invalid Scene entity");
  }
  const bool had_name = scene_.has_component<scene::Name>(entity);
  const scene::Name previous = had_name ? scene_.get_component<scene::Name>(entity)
                                        : scene::Name{};
  auto command = std::make_unique<Command>(
      [entity, name](scene::Scene& scene) {
        if (scene.has_component<scene::Name>(entity)) {
          scene.get_component<scene::Name>(entity).value = name;
        } else {
          scene.add_component<scene::Name>(entity, scene::Name{name});
        }
      },
      [entity, previous, had_name](scene::Scene& scene) {
        if (had_name) {
          scene.get_component<scene::Name>(entity) = previous;
        } else {
          (void)scene.remove_component<scene::Name>(entity);
        }
      });
  commit(std::move(command));
}

void EditorController::validate_transform(const scene::Transform& transform) {
  if (!finite(transform.position) || !finite(transform.scale) || !finite(transform.rotation) ||
      glm::length(transform.rotation) <= 1.0e-6F) {
    throw EditorError("transform values must be finite and rotation must be non-zero");
  }
}

void EditorController::set_transform(scene::Entity entity, const scene::Transform& transform) {
  validate_transform(transform);
  edit_component<scene::Transform>(entity, transform);
}

void EditorController::set_position(scene::Entity entity, const glm::vec3& position) {
  if (!scene_.valid(entity) || !scene_.has_component<scene::Transform>(entity)) {
    throw EditorError("position editing requires a valid entity with a Transform");
  }
  scene::Transform transform = scene_.get_component<scene::Transform>(entity);
  transform.position = position;
  set_transform(entity, transform);
}

void EditorController::set_rotation(scene::Entity entity, const glm::quat& rotation) {
  if (!scene_.valid(entity) || !scene_.has_component<scene::Transform>(entity)) {
    throw EditorError("rotation editing requires a valid entity with a Transform");
  }
  scene::Transform transform = scene_.get_component<scene::Transform>(entity);
  transform.rotation = rotation;
  set_transform(entity, transform);
}

void EditorController::set_scale(scene::Entity entity, const glm::vec3& scale) {
  if (!scene_.valid(entity) || !scene_.has_component<scene::Transform>(entity)) {
    throw EditorError("scale editing requires a valid entity with a Transform");
  }
  scene::Transform transform = scene_.get_component<scene::Transform>(entity);
  transform.scale = scale;
  set_transform(entity, transform);
}

void EditorController::set_parent(scene::Entity child, scene::Entity parent) {
  if (!scene_.valid(child)) {
    throw EditorError("cannot reparent an invalid Scene entity");
  }
  if (parent != scene::null_entity && !scene_.valid(parent)) {
    throw EditorError("cannot assign an invalid Scene parent");
  }
  const scene::Entity previous = scene_.parent_of(child);
  if (previous == parent) {
    return;
  }
  auto command = std::make_unique<Command>(
      [child, parent](scene::Scene& scene) { scene.set_parent(child, parent); },
      [child, previous](scene::Scene& scene) { scene.set_parent(child, previous); });
  commit(std::move(command));
}

void EditorController::validate_material(const scene::MaterialComponent& material) {
  if (!finite(material.base_color) || !finite(material.emissive) ||
      !std::isfinite(material.roughness) || !std::isfinite(material.metallic) ||
      material.base_color.x < 0.0F || material.base_color.y < 0.0F ||
      material.base_color.z < 0.0F || material.base_color.a < 0.0F ||
      material.base_color.a > 1.0F || material.emissive.x < 0.0F ||
      material.emissive.y < 0.0F || material.emissive.z < 0.0F ||
      material.roughness < 0.0F || material.roughness > 1.0F || material.metallic < 0.0F ||
      material.metallic > 1.0F) {
    throw EditorError("material color/PBR values must be finite and in valid ranges");
  }
}

void EditorController::set_mesh_visibility(scene::Entity entity, bool visible) {
  if (!scene_.valid(entity) || !scene_.has_component<scene::MeshComponent>(entity)) {
    throw EditorError("visibility editing requires a valid entity with a MeshComponent");
  }
  scene::MeshComponent mesh = scene_.get_component<scene::MeshComponent>(entity);
  mesh.visible = visible;
  edit_component<scene::MeshComponent>(entity, mesh);
}

void EditorController::set_material(scene::Entity entity,
                                    const scene::MaterialComponent& material) {
  validate_material(material);
  edit_component<scene::MaterialComponent>(entity, material);
}

void EditorController::validate_camera(const scene::CameraComponent& camera) {
  if (!std::isfinite(camera.field_of_view_y) || !std::isfinite(camera.aspect_ratio) ||
      !std::isfinite(camera.near_plane) || !std::isfinite(camera.far_plane) ||
      camera.field_of_view_y <= 0.0F || camera.field_of_view_y >= pi ||
      camera.aspect_ratio < 0.0F || camera.near_plane <= 0.0F ||
      camera.far_plane <= camera.near_plane) {
    throw EditorError("camera projection values are invalid");
  }
}

void EditorController::set_camera(scene::Entity entity, const scene::CameraComponent& camera) {
  validate_camera(camera);
  edit_component<scene::CameraComponent>(entity, camera);
}

bool EditorController::undo() {
  if (undo_stack_.empty()) {
    return false;
  }
  // Reserve before touching Scene data so a stack allocation failure cannot
  // leave a reverted command without a history entry.
  redo_stack_.reserve(redo_stack_.size() + 1U);
  auto& command = undo_stack_.back();
  try {
    command->revert(scene_);
  } catch (const scene::SceneError& error) {
    try {
      command->apply(scene_);
    } catch (...) {
    }
    throw EditorError(std::string("editor undo failed: ") + error.what());
  } catch (...) {
    try {
      command->apply(scene_);
    } catch (...) {
    }
    throw;
  }
  redo_stack_.push_back(std::move(command));
  undo_stack_.pop_back();
  return true;
}

bool EditorController::redo() {
  if (redo_stack_.empty()) {
    return false;
  }
  undo_stack_.reserve(undo_stack_.size() + 1U);
  auto& command = redo_stack_.back();
  try {
    command->apply(scene_);
  } catch (const scene::SceneError& error) {
    try {
      command->revert(scene_);
    } catch (...) {
    }
    throw EditorError(std::string("editor redo failed: ") + error.what());
  } catch (...) {
    try {
      command->revert(scene_);
    } catch (...) {
    }
    throw;
  }
  undo_stack_.push_back(std::move(command));
  redo_stack_.pop_back();
  return true;
}

void EditorController::clear_history() noexcept {
  undo_stack_.clear();
  redo_stack_.clear();
}

std::size_t EditorController::undo_count() const noexcept {
  return undo_stack_.size();
}

std::size_t EditorController::redo_count() const noexcept {
  return redo_stack_.size();
}

core::Configuration& EditorController::settings() noexcept {
  return settings_;
}

const core::Configuration& EditorController::settings() const noexcept {
  return settings_;
}

std::uint32_t EditorController::viewport_width() const noexcept {
  return settings_.get<std::uint32_t>("/editor/viewport_width", 1280U);
}

std::uint32_t EditorController::viewport_height() const noexcept {
  return settings_.get<std::uint32_t>("/editor/viewport_height", 720U);
}

void EditorController::set_viewport_size(std::uint32_t width, std::uint32_t height) {
  if (width == 0U || height == 0U) {
    throw EditorError("editor viewport dimensions must be positive");
  }
  settings_.set("/editor/viewport_width", width);
  settings_.set("/editor/viewport_height", height);
}

bool EditorController::grid_enabled() const noexcept {
  return settings_.get<bool>("/editor/grid_enabled", true);
}

void EditorController::set_grid_enabled(bool enabled) {
  settings_.set("/editor/grid_enabled", enabled);
}

float EditorController::grid_size() const noexcept {
  return settings_.get<float>("/editor/grid_size", 1.0F);
}

void EditorController::set_grid_size(float size) {
  if (!std::isfinite(size) || size <= 0.0F) {
    throw EditorError("editor grid size must be finite and positive");
  }
  settings_.set("/editor/grid_size", size);
}

void EditorController::save_settings(const std::filesystem::path& path) const {
  if (viewport_width() == 0U || viewport_height() == 0U ||
      !std::isfinite(grid_size()) || grid_size() <= 0.0F) {
    throw EditorError("cannot save invalid editor settings");
  }
  try {
    settings_.save(path);
  } catch (const core::ConfigurationError& error) {
    throw EditorError(std::string("cannot save editor settings: ") + error.what());
  }
}

void EditorController::save_scene(const std::filesystem::path& path) const {
  try {
    scene_.save(path);
  } catch (const scene::SceneError& error) {
    throw EditorError(std::string("cannot save editor scene: ") + error.what());
  }
}

}  // namespace sakura::editor
