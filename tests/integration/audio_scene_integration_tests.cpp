#include "sakura/audio_scene/scene_audio.hpp"

#include <cmath>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

#include "sakura/core/platform.hpp"
#include "test_framework.hpp"

namespace {

using sakura::audio::AudioBuffer;
using sakura::audio::AudioError;
using sakura::audio::AudioMixer;
using sakura::audio::SceneAudioSync;
using sakura::scene::AudioListener;
using sakura::scene::AudioSource;
using sakura::scene::Entity;
using sakura::scene::Scene;
using sakura::scene::Transform;

class TestDirectory {
 public:
  TestDirectory() {
    path_ = std::filesystem::current_path() /
            ("sakura-audio-scene-" + std::to_string(sakura::core::process_id()));
    std::error_code error;
    std::filesystem::remove_all(path_, error);
    std::filesystem::create_directories(path_, error);
    if (error) {
      throw std::runtime_error("cannot create audio scene test directory: " + error.message());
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

bool near(float actual, float expected, float tolerance = 0.0002F) {
  return std::abs(actual - expected) <= tolerance;
}

template <typename Function>
bool audio_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const AudioError&) {
    return true;
  }
  return false;
}

void write_constant(const std::filesystem::path& path, float value) {
  AudioBuffer buffer;
  buffer.sample_rate = 4;
  buffer.channels = 1;
  buffer.samples = {value, value, value, value};
  buffer.save_wav(path);
}

void add_source(Scene& scene, Entity entity, const std::filesystem::path& path,
                bool looping = true) {
  scene.add_component<Transform>(entity);
  AudioSource source;
  source.clip_path = path.string();
  source.looping = looping;
  source.volume = 1.0F;
  source.rolloff = 0.0F;
  scene.add_component<AudioSource>(entity, source);
}

void scene_audio_binding_and_pose_sync() {
  TestDirectory directory;
  const auto path = directory.path() / "source.wav";
  write_constant(path, 0.25F);

  Scene scene("Audio sync");
  const auto source_entity = scene.create_entity("Source");
  add_source(scene, source_entity, path);
  scene.get_component<AudioSource>(source_entity).volume = 0.5F;
  auto& source_transform = scene.get_component<Transform>(source_entity);
  source_transform.position = {1.0F, 0.0F, 0.0F};
  const auto listener_entity = scene.create_entity("Listener");
  scene.add_component<Transform>(listener_entity);
  scene.add_component<AudioListener>(listener_entity);

  AudioMixer mixer(4, 2);
  SceneAudioSync sync(mixer);
  sync.update(scene);
  SAKURA_CHECK(sync.size() == 1U);
  SAKURA_CHECK(mixer.source_count() == 1U);
  const auto initial_listener = mixer.listener();
  SAKURA_CHECK(near(initial_listener.position.x, 0.0F));
  SAKURA_CHECK(near(initial_listener.forward.z, -1.0F));

  const auto right = mixer.render(1);
  SAKURA_CHECK(near(right[0], 0.0F));
  SAKURA_CHECK(near(right[1], 0.125F, 0.0001F));

  source_transform.position = {0.0F, 0.0F, 0.0F};
  sync.update(scene);
  const auto centered = mixer.render(1);
  SAKURA_CHECK(near(centered[0], 0.088388F, 0.001F));
  SAKURA_CHECK(near(centered[1], 0.088388F, 0.001F));

  auto& listener_transform = scene.get_component<Transform>(listener_entity);
  listener_transform.rotation = glm::angleAxis(1.57079632679F, glm::vec3(0.0F, 1.0F, 0.0F));
  sync.update(scene);
  const auto rotated_listener = mixer.listener();
  SAKURA_CHECK(near(rotated_listener.forward.x, -1.0F, 0.0001F));
  SAKURA_CHECK(near(rotated_listener.forward.z, 0.0F, 0.0001F));
  SAKURA_CHECK(near(rotated_listener.up.y, 1.0F, 0.0001F));

  scene.get_component<AudioSource>(source_entity).playing = false;
  sync.update(scene);
  SAKURA_CHECK(!scene.get_component<AudioSource>(source_entity).playing);
  const auto paused = mixer.render(1);
  SAKURA_CHECK(near(paused[0], 0.0F));
  SAKURA_CHECK(near(paused[1], 0.0F));
  scene.get_component<AudioSource>(source_entity).playing = true;
  sync.update(scene);
  SAKURA_CHECK(scene.get_component<AudioSource>(source_entity).playing);
  const auto resumed = mixer.render(1);
  SAKURA_CHECK(!near(resumed[0], 0.0F) || !near(resumed[1], 0.0F));

  SAKURA_CHECK(scene.remove_component<AudioSource>(source_entity));
  sync.update(scene);
  SAKURA_CHECK(sync.size() == 0U);
  SAKURA_CHECK(mixer.source_count() == 0U);
  scene.get_component<AudioListener>(listener_entity).active = false;
  sync.update(scene);
  SAKURA_CHECK(near(mixer.listener().forward.z, -1.0F));
  sync.clear();
  SAKURA_CHECK(sync.size() == 0U);
}

void scene_audio_eof_and_serialized_scene() {
  TestDirectory directory;
  const auto first_path = directory.path() / "first.wav";
  const auto second_path = directory.path() / "second.wav";
  write_constant(first_path, 0.25F);
  write_constant(second_path, 0.75F);

  Scene scene("Serialized audio");
  const auto entity = scene.create_entity("Source");
  add_source(scene, entity, first_path, false);
  const auto scene_path = directory.path() / "audio.sakura.json";
  scene.save(scene_path);
  Scene restored = Scene::load(scene_path);
  const auto restored_entity = static_cast<Entity>(entt::to_integral(entity));

  AudioMixer mixer(4, 1);
  SceneAudioSync sync(mixer);
  sync.update(restored);
  SAKURA_CHECK(sync.size() == 1U);
  const auto output = mixer.render(8);
  for (std::size_t index = 0; index < 4; ++index) {
    SAKURA_CHECK(near(output[index], 0.25F, 0.0001F));
  }
  for (std::size_t index = 4; index < output.size(); ++index) {
    SAKURA_CHECK(near(output[index], 0.0F));
  }
  sync.update(restored);
  SAKURA_CHECK(!restored.get_component<AudioSource>(restored_entity).playing);
  sync.update(restored);
  SAKURA_CHECK(!restored.get_component<AudioSource>(restored_entity).playing);

  restored.get_component<AudioSource>(restored_entity).playing = true;
  sync.update(restored);
  SAKURA_CHECK(restored.get_component<AudioSource>(restored_entity).playing);
  SAKURA_CHECK(near(mixer.render(1)[0], 0.25F, 0.0001F));

  restored.get_component<AudioSource>(restored_entity).clip_path = second_path.string();
  sync.update(restored);
  SAKURA_CHECK(sync.size() == 1U);
  SAKURA_CHECK(mixer.source_count() == 1U);
  SAKURA_CHECK(near(mixer.render(1)[0], 0.75F, 0.0001F));
  restored.get_component<AudioSource>(restored_entity).clip_path =
      (directory.path() / "missing-replacement.wav").string();
  SAKURA_CHECK(audio_error_from([&] { sync.update(restored); }));
  SAKURA_CHECK(sync.size() == 1U);
  SAKURA_CHECK(mixer.source_count() == 1U);
  SAKURA_CHECK(near(mixer.render(1)[0], 0.75F, 0.0001F));
  restored.get_component<AudioSource>(restored_entity).clip_path = second_path.string();
  sync.update(restored);
  sync.clear();
  SAKURA_CHECK(mixer.source_count() == 0U);
}

void scene_audio_validation_and_recycled_ids() {
  TestDirectory directory;
  const auto path = directory.path() / "source.wav";
  write_constant(path, 0.25F);

  {
    Scene scene("Missing transform");
    const auto entity = scene.create_entity();
    scene.add_component<AudioSource>(entity, AudioSource{path.string()});
    AudioMixer mixer(4, 1);
    SceneAudioSync sync(mixer);
    SAKURA_CHECK(audio_error_from([&] { sync.update(scene); }));
    SAKURA_CHECK(sync.size() == 0U);
    SAKURA_CHECK(mixer.source_count() == 0U);
  }

  {
    Scene scene("Multiple listeners");
    const auto first = scene.create_entity();
    const auto second = scene.create_entity();
    scene.add_component<Transform>(first);
    scene.add_component<Transform>(second);
    scene.add_component<AudioListener>(first);
    scene.add_component<AudioListener>(second);
    AudioMixer mixer(4, 1);
    SceneAudioSync sync(mixer);
    SAKURA_CHECK(audio_error_from([&] { sync.update(scene); }));
  }

  {
    Scene scene("Recycled audio entity");
    const auto original = scene.create_entity();
    add_source(scene, original, path);
    AudioMixer mixer(4, 1);
    SceneAudioSync sync(mixer);
    sync.update(scene);
    SAKURA_CHECK(sync.size() == 1U);
    SAKURA_CHECK(scene.destroy_entity(original));
    const auto recycled = scene.create_entity();
    SAKURA_CHECK(entt::to_entity(recycled) == entt::to_entity(original));
    SAKURA_CHECK(entt::to_integral(recycled) != entt::to_integral(original));
    add_source(scene, recycled, path);
    sync.update(scene);
    SAKURA_CHECK(sync.size() == 1U);
    SAKURA_CHECK(scene.destroy_entity(recycled));
    sync.update(scene);
    SAKURA_CHECK(sync.size() == 0U);
    SAKURA_CHECK(mixer.source_count() == 0U);
  }

  {
    Scene scene("Missing clip");
    const auto entity = scene.create_entity();
    scene.add_component<Transform>(entity);
    AudioSource source;
    source.clip_path = (directory.path() / "missing.wav").string();
    scene.add_component<AudioSource>(entity, source);
    AudioMixer mixer(4, 1);
    SceneAudioSync sync(mixer);
    SAKURA_CHECK(audio_error_from([&] { sync.update(scene); }));
    SAKURA_CHECK(sync.size() == 0U);
    SAKURA_CHECK(mixer.source_count() == 0U);
  }
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("audio scene binding and pose sync", scene_audio_binding_and_pose_sync,
                            failures);
  sakura::testing::run_test("audio scene EOF and serialized scene", scene_audio_eof_and_serialized_scene,
                            failures);
  sakura::testing::run_test("audio scene validation and recycled IDs",
                            scene_audio_validation_and_recycled_ids, failures);
  return failures == 0 ? 0 : 1;
}
