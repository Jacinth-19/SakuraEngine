#include "sakura/scripting/scripting.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

#include "sakura/core/platform.hpp"
#include "test_framework.hpp"

namespace {

using sakura::scene::Entity;
using sakura::scene::Scene;
using sakura::scene::Transform;
using sakura::scripting::ScriptRuntime;
using sakura::scripting::ScriptingError;

class TestDirectory {
 public:
  TestDirectory() {
    path_ = std::filesystem::current_path() /
            ("sakura-scripting-tests-" + std::to_string(sakura::core::process_id()));
    std::error_code error;
    std::filesystem::remove_all(path_, error);
    std::filesystem::create_directories(path_, error);
    if (error) {
      throw std::runtime_error("cannot create scripting test directory");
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
bool scripting_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const ScriptingError&) {
    return true;
  }
  return false;
}

std::string id_string(Entity entity) {
  return std::to_string(entt::to_integral(entity));
}

void lua_execution_and_safe_libraries() {
  ScriptRuntime runtime;
  runtime.execute("value = 40; function add_two() value = value + 2 end");
  runtime.call_void("add_two");
  runtime.execute("assert(value == 42); assert(os == nil); assert(io == nil); assert(package == nil); "
                  "assert(debug == nil); assert(dofile == nil); assert(loadfile == nil)");
  SAKURA_CHECK(scripting_error_from([&] { runtime.execute("this is not valid Lua"); }));
  SAKURA_CHECK(scripting_error_from([&] { runtime.call_void("missing_function"); }));
  // Errors restore the Lua stack, so the same runtime remains usable.
  runtime.execute("assert(value == 42)");
}

void scene_bindings_and_files() {
  TestDirectory directory;
  Scene scene("Scripting");
  const Entity entity = scene.create_entity("Player");
  scene.add_component<Transform>(entity);
  ScriptRuntime runtime;
  runtime.bind_scene(scene);
  SAKURA_CHECK(runtime.scene_bound());
  const std::string id = id_string(entity);
  runtime.execute("sakura_set_position(" + id + ", 3, 4, 5)");
  SAKURA_CHECK(scene.get_component<Transform>(entity).position.x == 3.0F);
  SAKURA_CHECK(scene.get_component<Transform>(entity).position.y == 4.0F);
  runtime.execute("local x, y, z = sakura_get_position(" + id +
                  "); assert(x == 3 and y == 4 and z == 5)");
  runtime.execute("assert(sakura_entity_exists(" + id +
                  ")); assert(sakura_get_entity_count() == 1)");
  runtime.execute("function move_player() sakura_set_position(" + id + ", 7, 8, 9) end");
  runtime.call_void("move_player");
  SAKURA_CHECK(scene.get_component<Transform>(entity).position.z == 9.0F);

  const auto script = directory.path() / "move.lua";
  {
    std::ofstream output(script);
    output << "sakura_set_position(" << id << ", 10, 11, 12)\n";
  }
  runtime.execute_file(script);
  SAKURA_CHECK(scene.get_component<Transform>(entity).position.x == 10.0F);

  const auto host_script = directory.path() / "host_side_effect.lua";
  {
    std::ofstream output(host_script);
    output << "host_file_loaded = true\n";
  }
  const std::string host_path = "'" + host_script.string() + "'";
  SAKURA_CHECK(scripting_error_from([&] { runtime.execute("dofile(" + host_path + ")"); }));
  SAKURA_CHECK(scripting_error_from([&] {
    runtime.execute("local loader = loadfile(" + host_path + "); loader()");
  }));
  runtime.execute("assert(host_file_loaded == nil)");
  SAKURA_CHECK(scripting_error_from([&] { runtime.execute_file(directory.path() / "missing.lua"); }));
  SAKURA_CHECK(scripting_error_from([&] {
    runtime.execute("sakura_set_position(" + id + ", math.huge, 0, 0)");
  }));
  SAKURA_CHECK(scene.get_component<Transform>(entity).position.x == 10.0F);

  runtime.unbind_scene();
  SAKURA_CHECK(!runtime.scene_bound());
  SAKURA_CHECK(scripting_error_from([&] { runtime.execute("sakura_get_entity_count()"); }));
}

void scripting_validation_and_recycled_ids() {
  Scene scene("Scripting validation");
  const Entity original = scene.create_entity("Original");
  scene.add_component<Transform>(original);
  const Entity without_transform = scene.create_entity("NoTransform");
  ScriptRuntime runtime;
  runtime.bind_scene(scene);
  const std::string original_id = id_string(original);
  SAKURA_CHECK(scripting_error_from([&] {
    runtime.execute("sakura_set_position(999999, 1, 2, 3)");
  }));
  SAKURA_CHECK(scripting_error_from([&] {
    runtime.execute("sakura_get_position(" + id_string(without_transform) + ")");
  }));
  runtime.execute("sakura_set_position(" + original_id + ", 1, 2, 3)");
  SAKURA_CHECK(scene.destroy_entity(original));
  const Entity recycled = scene.create_entity("Recycled");
  scene.add_component<Transform>(recycled);
  SAKURA_CHECK(entt::to_entity(recycled) == entt::to_entity(original));
  SAKURA_CHECK(entt::to_integral(recycled) != entt::to_integral(original));
  SAKURA_CHECK(scripting_error_from([&] {
    runtime.execute("sakura_set_position(" + original_id + ", 9, 9, 9)");
  }));
  SAKURA_CHECK(scene.get_component<Transform>(recycled).position.x == 0.0F);
  runtime.execute("sakura_set_position(" + id_string(recycled) + ", 4, 5, 6)");
  SAKURA_CHECK(scene.get_component<Transform>(recycled).position.x == 4.0F);
}

void runtime_lifetime_does_not_own_scene() {
  Scene scene("Lifetime");
  const Entity entity = scene.create_entity("Entity");
  scene.add_component<Transform>(entity);
  {
    ScriptRuntime runtime;
    runtime.bind_scene(scene);
    runtime.execute("sakura_set_position(" + id_string(entity) + ", 6, 7, 8)");
  }
  SAKURA_CHECK(scene.valid(entity));
  SAKURA_CHECK(scene.get_component<Transform>(entity).position.y == 7.0F);
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("scripting Lua execution and safe libraries",
                            lua_execution_and_safe_libraries, failures);
  sakura::testing::run_test("scripting Scene bindings and files", scene_bindings_and_files,
                            failures);
  sakura::testing::run_test("scripting validation and recycled IDs",
                            scripting_validation_and_recycled_ids, failures);
  sakura::testing::run_test("scripting runtime lifetime", runtime_lifetime_does_not_own_scene,
                            failures);
  return failures == 0 ? 0 : 1;
}
