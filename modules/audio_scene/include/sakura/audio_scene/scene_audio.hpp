#pragma once

#include <cstddef>
#include <memory>

#include "sakura/audio/audio.hpp"
#include "sakura/scene/scene.hpp"

namespace sakura::audio {

// Explicit consumer bridge between declarative Scene audio components and a
// real AudioMixer. The mixer must outlive this object; destroy any AudioDevice
// before the mixer and this bridge before the mixer. The bridge and Scene are
// not thread-safe. The mixer serializes its own operations, but callers must
// not mutate a Scene concurrently with update/clear.
//
// update does not render audio. Device callbacks or explicit mixer renders
// advance playback; subsequent updates copy the resulting playing state back
// to Scene::AudioSource::playing. No editor or hardware-playback integration
// is implied by this class.
class SceneAudioSync {
 public:
  explicit SceneAudioSync(AudioMixer& mixer);
  ~SceneAudioSync();

  SceneAudioSync(const SceneAudioSync&) = delete;
  SceneAudioSync& operator=(const SceneAudioSync&) = delete;
  SceneAudioSync(SceneAudioSync&&) = delete;
  SceneAudioSync& operator=(SceneAudioSync&&) = delete;

  // Binds new AudioSource components, removes stale bindings, and applies
  // Transform positions and the active AudioListener pose. Bound sources and
  // active listeners require a Transform; exactly one active listener is
  // supported. With no
  // active listener, the mixer listener is reset to its default pose.
  // clip_path is passed to AudioStream verbatim; relative paths use the
  // process working directory until an asset resolver is introduced.
  void update(scene::Scene& scene);

  // Removes only mixer sources owned by this bridge.
  void clear() noexcept;
  std::size_t size() const noexcept;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sakura::audio
