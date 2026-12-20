#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "sakura/core/configuration.hpp"
#include "sakura/scene/scene.hpp"

namespace sakura::editor {

class EditorError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Headless editor data/command foundation. It edits a caller-owned Scene and
// never maintains a parallel scene model. This is not an ImGui application,
// docking layout, gizmo system, asset browser, or windowed viewport yet.
// The Scene must outlive the controller. The controller is not thread-safe.
class EditorController {
 public:
  explicit EditorController(scene::Scene& scene,
                            core::Configuration settings = core::Configuration{});
  ~EditorController();

  EditorController(const EditorController&) = delete;
  EditorController& operator=(const EditorController&) = delete;
  EditorController(EditorController&&) = delete;
  EditorController& operator=(EditorController&&) = delete;

  scene::Scene& scene() noexcept;
  const scene::Scene& scene() const noexcept;

  scene::Entity selected_entity() const noexcept;
  bool has_selection() const noexcept;
  void select(scene::Entity entity);
  void clear_selection() noexcept;

  // Existing entities are edited through Scene APIs. Entity creation and
  // destruction remain Scene operations until their editor commands are added.
  void set_name(scene::Entity entity, const std::string& name);
  void set_transform(scene::Entity entity, const scene::Transform& transform);
  void set_position(scene::Entity entity, const glm::vec3& position);
  void set_rotation(scene::Entity entity, const glm::quat& rotation);
  void set_scale(scene::Entity entity, const glm::vec3& scale);
  void set_parent(scene::Entity child, scene::Entity parent);
  void set_mesh_visibility(scene::Entity entity, bool visible);
  void set_material(scene::Entity entity, const scene::MaterialComponent& material);
  void set_camera(scene::Entity entity, const scene::CameraComponent& camera);

  // Undo/redo applies and reverts real Scene mutations. Selection and settings
  // are UI state, not scene-history entries. Returns false when a stack is empty.
  bool undo();
  bool redo();
  void clear_history() noexcept;
  std::size_t undo_count() const noexcept;
  std::size_t redo_count() const noexcept;

  core::Configuration& settings() noexcept;
  const core::Configuration& settings() const noexcept;
  std::uint32_t viewport_width() const noexcept;
  std::uint32_t viewport_height() const noexcept;
  void set_viewport_size(std::uint32_t width, std::uint32_t height);
  bool grid_enabled() const noexcept;
  void set_grid_enabled(bool enabled);
  float grid_size() const noexcept;
  void set_grid_size(float size);
  void save_settings(const std::filesystem::path& path) const;

  // Uses the Scene's versioned JSON format. Render components currently cause
  // an explicit SceneError rather than being silently omitted.
  void save_scene(const std::filesystem::path& path) const;

 private:
  class Command {
   public:
    Command(std::function<void(scene::Scene&)> apply,
            std::function<void(scene::Scene&)> revert);
    void apply(scene::Scene& scene) const;
    void revert(scene::Scene& scene) const;

   private:
    std::function<void(scene::Scene&)> apply_;
    std::function<void(scene::Scene&)> revert_;
  };

  template <typename T>
  void edit_component(scene::Entity entity, const T& value);
  void commit(std::unique_ptr<Command> command);
  static void validate_transform(const scene::Transform& transform);
  static void validate_material(const scene::MaterialComponent& material);
  static void validate_camera(const scene::CameraComponent& camera);

  scene::Scene& scene_;
  core::Configuration settings_;
  scene::Entity selected_{scene::null_entity};
  std::vector<std::unique_ptr<Command>> undo_stack_;
  std::vector<std::unique_ptr<Command>> redo_stack_;
};

}  // namespace sakura::editor
