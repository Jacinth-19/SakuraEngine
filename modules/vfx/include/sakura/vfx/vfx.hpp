#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include <glm/glm.hpp>

namespace sakura::vfx {

class VfxError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct EmitterSettings {
  glm::vec3 position{0.0F};
  glm::vec3 direction{0.0F, 1.0F, 0.0F};
  glm::vec3 color{1.0F};
  glm::vec3 acceleration{0.0F, -9.81F, 0.0F};
  float spawn_rate{10.0F};
  float speed{1.0F};
  float lifetime{1.0F};
  // Maximum cone angle in radians around direction. Zero emits along direction.
  float spread{0.0F};
  float drag{0.0F};
  std::uint32_t max_particles{128};
  std::uint32_t seed{1};
};

struct Particle {
  glm::vec3 position{0.0F};
  glm::vec3 velocity{0.0F};
  glm::vec3 color{1.0F};
  float age{0.0F};
  float lifetime{1.0F};
  bool alive{false};
};

// Deterministic CPU particle runtime. Updating advances existing particles,
// then spawns new particles at age zero. Spawning is capped by max_particles;
// excess whole spawns in a large update are discarded while the fractional
// spawn accumulator is retained. The system is not thread-safe and does not
// own renderer resources or a Scene.
class ParticleSystem {
 public:
  explicit ParticleSystem(EmitterSettings settings);

  // Replaces emitter settings, preserves existing particles, and resets the
  // spawn accumulator and random sequence. The new capacity cannot be smaller
  // than the current particle storage.
  void set_settings(EmitterSettings settings);
  const EmitterSettings& settings() const noexcept;

  void set_emitting(bool emitting) noexcept;
  bool emitting() const noexcept;

  // Returns the live count after the update. A rejected update leaves state unchanged.
  std::size_t update(float delta_seconds);
  const std::vector<Particle>& particles() const noexcept;
  // Storage size includes dead slots available for reuse; alive_count excludes them.
  std::size_t particle_count() const noexcept;
  std::size_t alive_count() const noexcept;

  // Removes all particles and resets spawn/random state without changing the
  // emitter settings or emitting flag.
  void clear() noexcept;

 private:
  EmitterSettings settings_;
  std::vector<Particle> particles_;
  double spawn_accumulator_{0.0};
  bool emitting_{true};
  std::uint32_t random_state_{1};
};

}  // namespace sakura::vfx
