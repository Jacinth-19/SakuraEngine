#include "sakura/scene/scene.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "sakura/core/platform.hpp"
#include "test_framework.hpp"

namespace {

class TestDirectory {
 public:
  TestDirectory() {
    path_ = std::filesystem::current_path() / ("sakura-scene-integration-" + std::to_string(sakura::core::process_id()));
    std::error_code error;
    std::filesystem::remove_all(path_, error);
    std::filesystem::create_directories(path_, error);
    if (error) {
      throw std::runtime_error("cannot create scene test directory: " + error.message());
    }
  }

  ~TestDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }

  const std::filesystem::path& path() const noexcept {
    return path_;
  }

 private:
  std::filesystem::path path_;
};

void scene_file_roundtrip() {
  TestDirectory directory;
  const auto path = directory.path() / "scenes" / "test-world.sakura.json";

  sakura::scene::Scene scene("Test World");
  const auto root = scene.create_entity("Root");
  const auto child = scene.create_entity("Child");
  sakura::scene::Transform transform;
  transform.position = {8.0F, 9.0F, 10.0F};
  scene.add_component<sakura::scene::Transform>(child, transform);
  scene.save(path);
  SAKURA_CHECK(std::filesystem::exists(path));

  auto loaded = sakura::scene::Scene::load(path);
  SAKURA_CHECK(loaded.name() == "Test World");
  SAKURA_CHECK(loaded.entity_count() == 2U);
  const auto restored_child = static_cast<sakura::scene::Entity>(entt::to_integral(child));
  SAKURA_CHECK(loaded.valid(restored_child));
  SAKURA_CHECK(loaded.get_component<sakura::scene::Name>(restored_child).value == "Child");
  SAKURA_CHECK(loaded.get_component<sakura::scene::Transform>(restored_child).position.z == 10.0F);
  SAKURA_CHECK(loaded.valid(static_cast<sakura::scene::Entity>(entt::to_integral(root))));

  loaded.get_component<sakura::scene::Transform>(restored_child).position.x = 11.0F;
  loaded.save(path);
  const auto reloaded = sakura::scene::Scene::load(path);
  SAKURA_CHECK(reloaded.get_component<sakura::scene::Transform>(restored_child).position.x == 11.0F);
}

void scene_file_errors() {
  TestDirectory directory;
  bool missing_threw = false;
  try {
    (void)sakura::scene::Scene::load(directory.path() / "missing.json");
  } catch (const sakura::scene::SceneError&) {
    missing_threw = true;
  }
  SAKURA_CHECK(missing_threw);

  const auto invalid_path = directory.path() / "invalid.json";
  {
    std::ofstream output(invalid_path);
    output << "not json";
  }
  bool parse_threw = false;
  try {
    (void)sakura::scene::Scene::load(invalid_path);
  } catch (const sakura::scene::SceneError&) {
    parse_threw = true;
  }
  SAKURA_CHECK(parse_threw);
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("scene file roundtrip", scene_file_roundtrip, failures);
  sakura::testing::run_test("scene file errors", scene_file_errors, failures);
  return failures == 0 ? 0 : 1;
}
