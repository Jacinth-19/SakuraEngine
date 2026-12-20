#include "sakura/vfx/vfx.hpp"

#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "test_framework.hpp"

namespace {

using sakura::vfx::EmitterSettings;
using sakura::vfx::Particle;
using sakura::vfx::ParticleSystem;
using sakura::vfx::VfxError;

bool near(float actual, float expected, float tolerance = 0.0002F) {
  return std::abs(actual - expected) <= tolerance;
}

bool near(const glm::vec3& actual, const glm::vec3& expected, float tolerance = 0.0002F) {
  return near(actual.x, expected.x, tolerance) && near(actual.y, expected.y, tolerance) &&
         near(actual.z, expected.z, tolerance);
}

bool same_vec3(const glm::vec3& a, const glm::vec3& b) {
  return a.x == b.x && a.y == b.y && a.z == b.z;
}

bool same_particle(const Particle& a, const Particle& b) {
  return same_vec3(a.position, b.position) && same_vec3(a.velocity, b.velocity) &&
         same_vec3(a.color, b.color) && a.age == b.age && a.lifetime == b.lifetime &&
         a.alive == b.alive;
}

bool same_particles(const std::vector<Particle>& a, const std::vector<Particle>& b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t index = 0; index < a.size(); ++index) {
    if (!same_particle(a[index], b[index])) {
      return false;
    }
  }
  return true;
}

template <typename Function>
bool vfx_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const VfxError&) {
    return true;
  }
  return false;
}

EmitterSettings basic_settings() {
  EmitterSettings settings;
  settings.position = {1.0F, 2.0F, 3.0F};
  settings.direction = {1.0F, 0.0F, 0.0F};
  settings.color = {0.2F, 0.4F, 0.6F};
  settings.acceleration = {0.0F, -1.0F, 0.0F};
  settings.spawn_rate = 1.0F;
  settings.speed = 2.0F;
  settings.lifetime = 10.0F;
  settings.spread = 0.0F;
  settings.drag = 0.0F;
  settings.max_particles = 8;
  settings.seed = 7;
  return settings;
}

void expect_invalid_settings(EmitterSettings settings) {
  SAKURA_CHECK(vfx_error_from([&] { ParticleSystem invalid(settings); }));
}

void vfx_spawn_motion_and_lifetime() {
  ParticleSystem system(basic_settings());
  SAKURA_CHECK(system.update(1.0F) == 1U);
  SAKURA_CHECK(system.particle_count() == 1U);
  SAKURA_CHECK(system.alive_count() == 1U);
  const auto& initial = system.particles()[0];
  SAKURA_CHECK(near(initial.position, glm::vec3(1.0F, 2.0F, 3.0F)));
  SAKURA_CHECK(near(initial.velocity, glm::vec3(2.0F, 0.0F, 0.0F)));
  SAKURA_CHECK(near(initial.age, 0.0F));
  SAKURA_CHECK(near(initial.color, glm::vec3(0.2F, 0.4F, 0.6F)));

  system.set_emitting(false);
  SAKURA_CHECK(system.update(0.5F) == 1U);
  const auto& moved = system.particles()[0];
  SAKURA_CHECK(near(moved.position, glm::vec3(2.0F, 1.75F, 3.0F)));
  SAKURA_CHECK(near(moved.velocity, glm::vec3(2.0F, -0.5F, 0.0F)));
  SAKURA_CHECK(near(moved.age, 0.5F));

  SAKURA_CHECK(system.update(10.0F) == 0U);
  SAKURA_CHECK(system.alive_count() == 0U);
  SAKURA_CHECK(system.particle_count() == 1U);
  system.set_emitting(true);
  SAKURA_CHECK(system.update(1.0F) == 1U);
  SAKURA_CHECK(system.particle_count() == 1U);
  SAKURA_CHECK(near(system.particles()[0].age, 0.0F));
  SAKURA_CHECK(near(system.particles()[0].position, glm::vec3(1.0F, 2.0F, 3.0F)));
}

void vfx_determinism_and_clear() {
  EmitterSettings settings = basic_settings();
  settings.direction = {0.0F, 1.0F, 0.0F};
  settings.acceleration = {0.0F, 0.0F, 0.0F};
  settings.spawn_rate = 20.0F;
  settings.speed = 3.0F;
  settings.spread = 0.8F;
  settings.max_particles = 3;
  settings.seed = 42;
  ParticleSystem first(settings);
  ParticleSystem second(settings);
  for (int update = 0; update < 8; ++update) {
    SAKURA_CHECK(first.update(0.1F) == second.update(0.1F));
    SAKURA_CHECK(first.particle_count() == second.particle_count());
    SAKURA_CHECK(first.particle_count() <= 3U);
    SAKURA_CHECK(first.alive_count() <= 3U);
    SAKURA_CHECK(same_particles(first.particles(), second.particles()));
  }
  SAKURA_CHECK(first.alive_count() == 3U);

  first.clear();
  SAKURA_CHECK(first.particle_count() == 0U);
  SAKURA_CHECK(first.alive_count() == 0U);
  ParticleSystem fresh(settings);
  first.update(0.1F);
  fresh.update(0.1F);
  SAKURA_CHECK(same_particles(first.particles(), fresh.particles()));

  settings.seed = 43;
  ParticleSystem different_seed(settings);
  different_seed.update(0.1F);
  SAKURA_CHECK(!same_particles(first.particles(), different_seed.particles()));
}

void vfx_drag_and_emitter_controls() {
  EmitterSettings settings = basic_settings();
  settings.position = glm::vec3(0.0F);
  settings.acceleration = glm::vec3(0.0F);
  settings.drag = 1.0F;
  settings.max_particles = 4;
  ParticleSystem system(settings);
  system.update(1.0F);
  system.set_emitting(false);
  system.update(0.5F);
  const float expected_velocity = 2.0F * std::exp(-0.5F);
  SAKURA_CHECK(near(system.particles()[0].velocity.x, expected_velocity));
  SAKURA_CHECK(near(system.particles()[0].position.x, expected_velocity * 0.5F));

  system.clear();
  system.set_emitting(false);
  SAKURA_CHECK(system.update(1.0F) == 0U);
  SAKURA_CHECK(system.particle_count() == 0U);
  system.set_emitting(true);
  SAKURA_CHECK(system.update(1.0F) == 1U);
}

void vfx_fractional_spawning_and_zero_delta() {
  EmitterSettings settings = basic_settings();
  settings.position = glm::vec3(0.0F);
  settings.acceleration = glm::vec3(0.0F);
  settings.spawn_rate = 1.5F;
  ParticleSystem system(settings);
  SAKURA_CHECK(system.update(0.5F) == 0U);
  SAKURA_CHECK(system.update(0.5F) == 1U);
  SAKURA_CHECK(system.update(0.5F) == 2U);
  SAKURA_CHECK(system.particle_count() == 2U);
  SAKURA_CHECK(near(system.particles()[0].age, 0.5F));
  SAKURA_CHECK(near(system.particles()[1].age, 0.0F));

  const auto before_zero = system.particles();
  SAKURA_CHECK(system.update(0.0F) == 2U);
  SAKURA_CHECK(same_particles(system.particles(), before_zero));
}

void vfx_bounded_spawning_and_slot_reuse() {
  EmitterSettings settings = basic_settings();
  settings.spawn_rate = 1000.0F;
  settings.max_particles = 2;
  ParticleSystem system(settings);
  SAKURA_CHECK(system.update(1.0F) == 2U);
  SAKURA_CHECK(system.particle_count() == 2U);
  SAKURA_CHECK(system.update(1.0F) == 2U);
  SAKURA_CHECK(system.particle_count() == 2U);

  system.set_emitting(false);
  SAKURA_CHECK(system.update(10.0F) == 0U);
  SAKURA_CHECK(system.particle_count() == 2U);
  system.set_emitting(true);
  SAKURA_CHECK(system.update(0.001F) == 1U);
  SAKURA_CHECK(system.particle_count() == 2U);
  SAKURA_CHECK(system.alive_count() == 1U);
}

void vfx_settings_validation_and_rollback() {
  EmitterSettings settings = basic_settings();
  settings.direction = glm::vec3(0.0F);
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.direction.x = std::numeric_limits<float>::infinity();
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.position.y = std::numeric_limits<float>::quiet_NaN();
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.acceleration.z = std::numeric_limits<float>::quiet_NaN();
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.color.x = std::numeric_limits<float>::quiet_NaN();
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.spawn_rate = -1.0F;
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.spawn_rate = std::numeric_limits<float>::infinity();
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.speed = -1.0F;
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.lifetime = 0.0F;
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.spread = -0.1F;
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.spread = 4.0F;
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.drag = -1.0F;
  expect_invalid_settings(settings);
  settings = basic_settings();
  settings.max_particles = 0;
  expect_invalid_settings(settings);

  ParticleSystem system(basic_settings());
  system.update(1.0F);
  const auto before_invalid_updates = system.particles();
  SAKURA_CHECK(vfx_error_from([&] { system.update(-0.1F); }));
  SAKURA_CHECK(vfx_error_from([&] {
    system.update(std::numeric_limits<float>::quiet_NaN());
  }));
  SAKURA_CHECK(vfx_error_from([&] {
    system.update(std::numeric_limits<float>::infinity());
  }));
  SAKURA_CHECK(same_particles(system.particles(), before_invalid_updates));

  settings = basic_settings();
  settings.direction = glm::vec3(0.0F);
  SAKURA_CHECK(vfx_error_from([&] { system.set_settings(settings); }));
  SAKURA_CHECK(same_particles(system.particles(), before_invalid_updates));
  SAKURA_CHECK(near(system.settings().direction, glm::vec3(1.0F, 0.0F, 0.0F)));

  settings = basic_settings();
  settings.max_particles = 2;
  settings.spawn_rate = 2.0F;
  system.set_settings(settings);
  SAKURA_CHECK(system.particle_count() == 1U);
  SAKURA_CHECK(system.update(1.0F) == 2U);
  const auto before_shrink = system.particles();
  settings.max_particles = 1;
  SAKURA_CHECK(vfx_error_from([&] { system.set_settings(settings); }));
  SAKURA_CHECK(system.settings().max_particles == 2U);
  SAKURA_CHECK(same_particles(system.particles(), before_shrink));
}

void vfx_settings_replacement_preserves_particles() {
  ParticleSystem system(basic_settings());
  system.update(1.0F);
  const auto before = system.particles();
  EmitterSettings replacement = basic_settings();
  replacement.speed = 9.0F;
  replacement.spawn_rate = 5.0F;
  replacement.seed = 99;
  system.set_settings(replacement);
  SAKURA_CHECK(same_particles(system.particles(), before));
  SAKURA_CHECK(near(system.settings().speed, 9.0F));
  SAKURA_CHECK(near(system.settings().spawn_rate, 5.0F));
  SAKURA_CHECK(system.settings().seed == 99U);
  SAKURA_CHECK(system.update(0.0F) == 1U);
  SAKURA_CHECK(same_particles(system.particles(), before));
}

void vfx_numeric_overflow_rolls_back() {
  const float large = std::numeric_limits<float>::max();
  EmitterSettings settings = basic_settings();
  settings.position = glm::vec3(0.0F);
  settings.speed = large;
  settings.acceleration = {large, 0.0F, 0.0F};
  settings.lifetime = large;
  ParticleSystem system(settings);
  system.update(1.0F);
  system.set_emitting(false);
  const auto before_velocity = system.particles();
  SAKURA_CHECK(vfx_error_from([&] { system.update(1.0F); }));
  SAKURA_CHECK(same_particles(system.particles(), before_velocity));

  settings = basic_settings();
  settings.drag = 1.0e20F;
  settings.lifetime = large;
  ParticleSystem drag_system(settings);
  drag_system.update(1.0F);
  drag_system.set_emitting(false);
  const auto before_drag = drag_system.particles();
  SAKURA_CHECK(vfx_error_from([&] { drag_system.update(1.0e20F); }));
  SAKURA_CHECK(same_particles(drag_system.particles(), before_drag));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("VFX spawn motion and lifetime", vfx_spawn_motion_and_lifetime,
                            failures);
  sakura::testing::run_test("VFX determinism and clear", vfx_determinism_and_clear, failures);
  sakura::testing::run_test("VFX drag and emitter controls", vfx_drag_and_emitter_controls,
                            failures);
  sakura::testing::run_test("VFX fractional spawning and zero delta",
                            vfx_fractional_spawning_and_zero_delta, failures);
  sakura::testing::run_test("VFX bounded spawning and slot reuse",
                            vfx_bounded_spawning_and_slot_reuse, failures);
  sakura::testing::run_test("VFX settings validation and rollback",
                            vfx_settings_validation_and_rollback, failures);
  sakura::testing::run_test("VFX settings replacement preserves particles",
                            vfx_settings_replacement_preserves_particles, failures);
  sakura::testing::run_test("VFX numeric overflow rolls back", vfx_numeric_overflow_rolls_back,
                            failures);
  return failures == 0 ? 0 : 1;
}
