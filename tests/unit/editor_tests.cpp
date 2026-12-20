#include "sakura/editor/editor.hpp"

#include <cmath>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <system_error>

#include "sakura/core/platform.hpp"
#include "test_framework.hpp"

namespace {

using sakura::editor::EditorController;
using sakura::editor::EditorError;
using sakura::scene::CameraComponent;
using sakura::scene::Entity;
using sakura::scene::MaterialComponent;
using sakura::scene::MeshComponent;
using sakura::scene::Name;
using sakura::scene::Scene;
using sakura::scene::Transform;

class TestDirectory {
 public:
  TestDirectory() {
    path_ = std::filesystem::current_path() /
            ("sakura-editor-tests-" + std::to_string(sakura::core::process_id()));
    std::error_code error;
    std::filesystem::remove_all(path_, error);
    std::filesystem::create_directories(path_, error);
    if (error) {
      throw std::runtime_error("cannot create editor test directory: " + error.message());
    }
  }
  ~TestDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }
  const std::filesystem::path& path() const noexcept { return path_; }

 private:
  std::filesystem::path path_;
};

template <typename Function>
bool editor_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const EditorError&) {
    return true;
  }
  return false;
}

void add_transform(Scene& scene, Entity entity) {
  scene.add_component<Transform>(entity);
}

void command_history_edits_real_scene() {
  Scene scene("Editor scene");
  const Entity root = scene.create_entity("Root");
  const Entity child = scene.create_entity();
  add_transform(scene, root);
  add_transform(scene, child);
  scene.add_component<MeshComponent>(child);
  scene.add_component<MaterialComponent>(child);
  scene.add_component<CameraComponent>(child);

  EditorController editor(scene);
  SAKURA_CHECK(!editor.has_selection());
  editor.select(child);
  SAKURA_CHECK(editor.selected_entity() == child);
  editor.clear_selection();
  SAKURA_CHECK(!editor.has_selection());
  SAKURA_CHECK(editor_error_from([&] { editor.select(static_cast<Entity>(9999U)); }));

  editor.set_position(child, {3.0F, 4.0F, 5.0F});
  SAKURA_CHECK(scene.get_component<Transform>(child).position.x == 3.0F);
  SAKURA_CHECK(editor.undo_count() == 1U);
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(scene.get_component<Transform>(child).position.x == 0.0F);
  SAKURA_CHECK(editor.redo_count() == 1U);
  SAKURA_CHECK(editor.redo());
  SAKURA_CHECK(scene.get_component<Transform>(child).position.z == 5.0F);

  editor.set_name(child, "Renamed");
  SAKURA_CHECK(scene.get_component<Name>(child).value == "Renamed");
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(!scene.has_component<Name>(child));
  SAKURA_CHECK(editor.redo());
  SAKURA_CHECK(scene.get_component<Name>(child).value == "Renamed");

  editor.set_parent(child, root);
  SAKURA_CHECK(scene.parent_of(child) == root);
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(scene.parent_of(child) == sakura::scene::null_entity);
  SAKURA_CHECK(editor.redo());
  SAKURA_CHECK(scene.parent_of(child) == root);

  editor.set_mesh_visibility(child, false);
  SAKURA_CHECK(!scene.get_component<MeshComponent>(child).visible);
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(scene.get_component<MeshComponent>(child).visible);

  MaterialComponent material;
  material.base_color = {0.1F, 0.2F, 0.3F, 1.0F};
  material.unlit = true;
  editor.set_material(child, material);
  SAKURA_CHECK(scene.get_component<MaterialComponent>(child).unlit);
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(!scene.get_component<MaterialComponent>(child).unlit);

  CameraComponent camera;
  camera.field_of_view_y = 1.2F;
  editor.set_camera(child, camera);
  SAKURA_CHECK(scene.get_component<CameraComponent>(child).field_of_view_y == 1.2F);
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(scene.get_component<CameraComponent>(child).field_of_view_y != 1.2F);

  const auto history_before_error = editor.undo_count();
  SAKURA_CHECK(editor_error_from([&] { editor.set_parent(root, child); }));
  SAKURA_CHECK(editor.undo_count() == history_before_error);
  SAKURA_CHECK(editor_error_from([&] {
    editor.set_position(child, {std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F});
  }));
  SAKURA_CHECK(editor_error_from([&] { editor.set_grid_size(0.0F); }));
  SAKURA_CHECK(editor_error_from([&] { editor.set_viewport_size(0, 10); }));
}

void settings_and_scene_files_are_real() {
  TestDirectory directory;
  Scene scene("Settings scene");
  const Entity entity = scene.create_entity("Entity");
  add_transform(scene, entity);
  EditorController editor(scene);
  editor.set_viewport_size(640, 360);
  editor.set_grid_enabled(false);
  editor.set_grid_size(0.5F);
  const auto settings_path = directory.path() / "settings" / "editor.json";
  editor.save_settings(settings_path);

  const auto loaded = sakura::core::Configuration::load(settings_path);
  SAKURA_CHECK(loaded.get<std::uint32_t>("/editor/viewport_width", 0U) == 640U);
  SAKURA_CHECK(loaded.get<std::uint32_t>("/editor/viewport_height", 0U) == 360U);
  SAKURA_CHECK(!loaded.get<bool>("/editor/grid_enabled", true));
  SAKURA_CHECK(loaded.get<float>("/editor/grid_size", 0.0F) == 0.5F);

  const auto scene_path = directory.path() / "scenes" / "editor.sakura.json";
  editor.save_scene(scene_path);
  const auto restored = Scene::load(scene_path);
  SAKURA_CHECK(restored.valid(entity));
  SAKURA_CHECK(restored.get_component<Name>(entity).value == "Entity");

  Scene render_scene("Render components roundtrip");
  const Entity render_entity = render_scene.create_entity("Mesh");
  render_scene.add_component<Transform>(render_entity);
  MeshComponent mesh;
  mesh.vertices = {
      {sakura::scene::RenderVertex{{-0.5F, -0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.0F, 0.0F}}},
      {sakura::scene::RenderVertex{{0.5F, -0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {1.0F, 0.0F}}},
      {sakura::scene::RenderVertex{{0.0F, 0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.5F, 1.0F}}},
  };
  mesh.indices = {0U, 1U, 2U};
  render_scene.add_component<MeshComponent>(render_entity, mesh);
  render_scene.add_component<MaterialComponent>(render_entity);
  render_scene.add_component<CameraComponent>(render_entity);
  EditorController render_editor(render_scene);
  const auto render_path = directory.path() / "scenes" / "render.sakura.json";
  render_editor.save_scene(render_path);
  const auto restored_render = Scene::load(render_path);
  SAKURA_CHECK(restored_render.get_component<MeshComponent>(render_entity).indices.size() == 3U);
  SAKURA_CHECK(restored_render.has_component<MaterialComponent>(render_entity));
  SAKURA_CHECK(restored_render.has_component<CameraComponent>(render_entity));
}

void stale_entity_history_is_rejected() {
  Scene scene("Stale history");
  const Entity original = scene.create_entity("Original");
  add_transform(scene, original);
  EditorController editor(scene);
  editor.set_position(original, {1.0F, 2.0F, 3.0F});
  SAKURA_CHECK(scene.destroy_entity(original));
  const Entity recycled = scene.create_entity("Recycled");
  add_transform(scene, recycled);
  SAKURA_CHECK(entt::to_entity(recycled) == entt::to_entity(original));
  SAKURA_CHECK(entt::to_integral(recycled) != entt::to_integral(original));

  SAKURA_CHECK(editor_error_from([&] { (void)editor.undo(); }));
  SAKURA_CHECK(editor.undo_count() == 1U);
  SAKURA_CHECK(editor.redo_count() == 0U);
  SAKURA_CHECK(scene.get_component<Transform>(recycled).position.x == 0.0F);
  SAKURA_CHECK(!editor.redo());
  editor.clear_history();
}

void selection_and_controller_lifetime() {
  Scene scene("Lifetime");
  const Entity entity = scene.create_entity("Entity");
  add_transform(scene, entity);
  {
    EditorController editor(scene);
    editor.select(entity);
    editor.set_position(entity, {7.0F, 8.0F, 9.0F});
    SAKURA_CHECK(editor.has_selection());
  }
  SAKURA_CHECK(scene.valid(entity));
  SAKURA_CHECK(scene.get_component<Transform>(entity).position.x == 7.0F);

  EditorController editor(scene);
  editor.select(entity);
  SAKURA_CHECK(scene.destroy_entity(entity));
  SAKURA_CHECK(!editor.has_selection());
  SAKURA_CHECK(editor.selected_entity() == sakura::scene::null_entity);
  editor.clear_history();
  SAKURA_CHECK(editor.undo_count() == 0U);
  SAKURA_CHECK(editor.redo_count() == 0U);
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("editor command history edits real Scene",
                            command_history_edits_real_scene, failures);
  sakura::testing::run_test("editor settings and scene files are real",
                            settings_and_scene_files_are_real, failures);
  sakura::testing::run_test("editor stale entity history is rejected",
                            stale_entity_history_is_rejected, failures);
  sakura::testing::run_test("editor selection and controller lifetime",
                            selection_and_controller_lifetime, failures);
  return failures == 0 ? 0 : 1;
}
