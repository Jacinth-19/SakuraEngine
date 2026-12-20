#include "sakura/audio_scene/scene_audio.hpp"

#include <cmath>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace sakura::audio {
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
    throw AudioError("scene audio entity is not valid");
  }
  if (!scene.has_component<scene::Transform>(entity)) {
    throw AudioError("scene audio entities require a Transform component");
  }
  return scene.get_component<scene::Transform>(entity);
}

SourceSettings settings_for(const scene::AudioSource& source, const glm::vec3& position) {
  if (source.clip_path.empty()) {
    throw AudioError("scene audio source clip_path cannot be empty");
  }
  if (!finite(position) || !std::isfinite(source.volume) || source.volume < 0.0F ||
      source.volume > 1.0F || !std::isfinite(source.reference_distance) ||
      source.reference_distance <= 0.0F || !std::isfinite(source.max_distance) ||
      source.max_distance < source.reference_distance || !std::isfinite(source.rolloff) ||
      source.rolloff < 0.0F) {
    throw AudioError("scene audio source has invalid transform or playback settings");
  }
  SourceSettings settings;
  settings.looping = source.looping;
  settings.volume = source.volume;
  settings.position = position;
  settings.reference_distance = source.reference_distance;
  settings.max_distance = source.max_distance;
  settings.rolloff = source.rolloff;
  return settings;
}

glm::vec3 rotate_vector(const glm::quat& rotation, const glm::vec3& value) {
  const glm::vec3 imaginary(rotation.x, rotation.y, rotation.z);
  return value + 2.0F * glm::cross(imaginary,
                                   glm::cross(imaginary, value) + rotation.w * value);
}

Listener listener_for(const scene::Transform& transform) {
  if (!finite(transform.position) || !finite(transform.rotation)) {
    throw AudioError("scene audio listener transform must be finite");
  }
  const float rotation_length = glm::length(transform.rotation);
  if (!std::isfinite(rotation_length) || rotation_length <= 1.0e-6F) {
    throw AudioError("scene audio listener rotation must be non-zero");
  }
  const glm::quat rotation = glm::normalize(transform.rotation);
  Listener listener;
  listener.position = transform.position;
  listener.forward = rotate_vector(rotation, glm::vec3(0.0F, 0.0F, -1.0F));
  listener.up = rotate_vector(rotation, glm::vec3(0.0F, 1.0F, 0.0F));
  return listener;
}

struct SourceRequest {
  scene::Entity entity;
  scene::AudioSource source;
  glm::vec3 position;
};

}  // namespace

class SceneAudioSync::Impl {
 public:
  explicit Impl(AudioMixer& mixer) : mixer_(mixer) {}

  ~Impl() {
    clear();
  }

  void update(scene::Scene& scene) {
    // Validate component data for the scene batch before changing mixer
    // bindings. The requests own their component data so later playback
    // write-back cannot invalidate a request through a registry reference.
    std::vector<SourceRequest> requests;
    std::unordered_set<scene::EntityId> current_sources;
    scene::Entity listener_entity = scene::null_entity;
    for (const auto entity : scene.entities()) {
      if (scene.has_component<scene::AudioListener>(entity) &&
          scene.get_component<scene::AudioListener>(entity).active) {
        if (listener_entity != scene::null_entity) {
          throw AudioError("scene audio synchronization supports one active listener");
        }
        listener_entity = entity;
      }
      if (!scene.has_component<scene::AudioSource>(entity)) {
        continue;
      }
      const auto& source = scene.get_component<scene::AudioSource>(entity);
      const auto& transform = require_transform(scene, entity);
      (void)settings_for(source, transform.position);
      requests.push_back(SourceRequest{entity, source, transform.position});
      current_sources.insert(entt::to_integral(entity));
    }

    Listener listener;
    if (listener_entity != scene::null_entity) {
      listener = listener_for(require_transform(scene, listener_entity));
    }

    for (auto it = bindings_.begin(); it != bindings_.end();) {
      if (!current_sources.contains(it->first)) {
        (void)mixer_.remove_source(it->second.source);
        it = bindings_.erase(it);
      } else {
        ++it;
      }
    }

    for (const auto& request : requests) {
      const auto entity_id = entt::to_integral(request.entity);
      auto it = bindings_.find(entity_id);
      const bool replacing = it != bindings_.end() && it->second.clip_path != request.source.clip_path;
      std::shared_ptr<AudioStream> stream;
      if (it == bindings_.end() || replacing) {
        // Open a replacement before removing the old source. A missing or
        // malformed replacement therefore does not destroy working playback.
        stream = std::make_shared<AudioStream>(request.source.clip_path);
      }
      if (replacing) {
        (void)mixer_.remove_source(it->second.source);
        it = bindings_.erase(it);
      }
      if (it == bindings_.end()) {
        bind(scene, request, std::move(stream));
      } else {
        update_binding(scene, request, it->second);
      }
    }
    mixer_.set_listener(listener);
  }

  void clear() noexcept {
    for (const auto& [entity, binding] : bindings_) {
      (void)entity;
      (void)mixer_.remove_source(binding.source);
    }
    bindings_.clear();
  }

  std::size_t size() const noexcept {
    return bindings_.size();
  }

 private:
  struct Binding {
    SourceId source{invalid_source};
    std::string clip_path;
    bool last_playing{true};
  };

  void bind(scene::Scene& scene, const SourceRequest& request, std::shared_ptr<AudioStream> stream) {
    const auto entity_id = entt::to_integral(request.entity);
    SourceId source = invalid_source;
    bool binding_inserted = false;
    try {
      source = mixer_.add_stream_source(stream, settings_for(request.source, request.position));
      mixer_.set_source_playing(source, request.source.playing);
      const bool actual_playing = mixer_.source_playing(source);
      Binding binding{source, request.source.clip_path, actual_playing};
      const auto [it, inserted] = bindings_.emplace(entity_id, std::move(binding));
      if (!inserted) {
        throw AudioError("scene audio binding already exists");
      }
      binding_inserted = true;
      (void)it;
      scene.get_component<scene::AudioSource>(request.entity).playing = actual_playing;
    } catch (...) {
      if (binding_inserted) {
        bindings_.erase(entity_id);
      }
      if (source != invalid_source) {
        (void)mixer_.remove_source(source);
      }
      throw;
    }
  }

  void update_binding(scene::Scene& scene, const SourceRequest& request, Binding& binding) {
    mixer_.set_source_settings(binding.source, settings_for(request.source, request.position));
    // A component value different from the last observed mixer state is a
    // user request. Otherwise, copy mixer state (including EOF) back instead
    // of accidentally restarting a finished non-looping source every update.
    if (request.source.playing != binding.last_playing) {
      mixer_.set_source_playing(binding.source, request.source.playing);
    }
    const bool actual_playing = mixer_.source_playing(binding.source);
    scene.get_component<scene::AudioSource>(request.entity).playing = actual_playing;
    binding.last_playing = actual_playing;
  }

  AudioMixer& mixer_;
  std::unordered_map<scene::EntityId, Binding> bindings_;
};

SceneAudioSync::SceneAudioSync(AudioMixer& mixer) : impl_(std::make_unique<Impl>(mixer)) {}

SceneAudioSync::~SceneAudioSync() = default;

void SceneAudioSync::update(scene::Scene& scene) {
  impl_->update(scene);
}

void SceneAudioSync::clear() noexcept {
  impl_->clear();
}

std::size_t SceneAudioSync::size() const noexcept {
  return impl_->size();
}

}  // namespace sakura::audio
