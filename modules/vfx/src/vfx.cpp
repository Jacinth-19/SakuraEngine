#include "sakura/vfx/vfx.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

namespace sakura::vfx {
namespace {

constexpr float pi = 3.14159265358979323846F;

bool finite(float value) {
  return std::isfinite(value);
}

bool finite(const glm::vec3& value) {
  return finite(value.x) && finite(value.y) && finite(value.z);
}

void validate_settings(const EmitterSettings& settings) {
  if (!finite(settings.position) || !finite(settings.color) ||
      !finite(settings.acceleration) || !finite(settings.direction)) {
    throw VfxError("emitter vectors must be finite");
  }
  const float direction_length = glm::length(settings.direction);
  if (!finite(direction_length) || direction_length <= 1.0e-12F) {
    throw VfxError("emitter direction must be finite and non-zero");
  }
  if (!finite(settings.spawn_rate) || settings.spawn_rate < 0.0F ||
      !finite(settings.speed) || settings.speed < 0.0F ||
      !finite(settings.lifetime) || settings.lifetime <= 0.0F ||
      !finite(settings.spread) || settings.spread < 0.0F || settings.spread > pi ||
      !finite(settings.drag) || settings.drag < 0.0F) {
    throw VfxError("emitter rates, lifetime, spread, speed, or drag are invalid");
  }
  if (settings.max_particles == 0) {
    throw VfxError("emitter max_particles must be positive");
  }
}

std::size_t count_alive(const std::vector<Particle>& particles) {
  return static_cast<std::size_t>(std::count_if(
      particles.begin(), particles.end(), [](const Particle& particle) {
        return particle.alive;
      }));
}

float next_random(std::uint32_t& state) {
  state = state * 1664525U + 1013904223U;
  return static_cast<float>(state) / 4294967296.0F;
}

glm::vec3 spawn_direction(const EmitterSettings& settings, std::uint32_t& random_state) {
  const glm::vec3 base = glm::normalize(settings.direction);
  if (settings.spread == 0.0F) {
    return base;
  }
  const glm::vec3 helper = std::abs(base.y) < 0.99F ? glm::vec3(0.0F, 1.0F, 0.0F)
                                                     : glm::vec3(1.0F, 0.0F, 0.0F);
  const glm::vec3 tangent = glm::normalize(glm::cross(base, helper));
  const glm::vec3 bitangent = glm::normalize(glm::cross(base, tangent));
  const float angle = settings.spread * (2.0F * next_random(random_state) - 1.0F);
  const float roll = 2.0F * pi * next_random(random_state);
  const glm::vec3 radial = tangent * std::cos(roll) + bitangent * std::sin(roll);
  return glm::normalize(base * std::cos(angle) + radial * std::sin(angle));
}

bool spawn_particle(const EmitterSettings& settings, std::uint32_t& random_state,
                    std::vector<Particle>& particles) {
  auto slot = std::find_if(particles.begin(), particles.end(), [](const Particle& particle) {
    return !particle.alive;
  });
  if (slot == particles.end()) {
    if (particles.size() >= settings.max_particles) {
      return false;
    }
    particles.push_back(Particle{});
    slot = std::prev(particles.end());
  }

  const glm::vec3 direction = spawn_direction(settings, random_state);
  Particle particle;
  particle.position = settings.position;
  particle.velocity = direction * settings.speed;
  particle.color = settings.color;
  particle.age = 0.0F;
  particle.lifetime = settings.lifetime;
  particle.alive = true;
  if (!finite(particle.position) || !finite(particle.velocity) || !finite(particle.color)) {
    throw VfxError("spawned particle values must be finite");
  }
  *slot = particle;
  return true;
}

}  // namespace

ParticleSystem::ParticleSystem(EmitterSettings settings)
    : settings_(std::move(settings)), random_state_(settings_.seed) {
  validate_settings(settings_);
  particles_.reserve(settings_.max_particles);
}

void ParticleSystem::set_settings(EmitterSettings settings) {
  validate_settings(settings);
  if (settings.max_particles < particles_.size()) {
    throw VfxError("new max_particles cannot be smaller than current particle storage");
  }
  settings_ = std::move(settings);
  spawn_accumulator_ = 0.0;
  random_state_ = settings_.seed;
}

const EmitterSettings& ParticleSystem::settings() const noexcept {
  return settings_;
}

void ParticleSystem::set_emitting(bool emitting) noexcept {
  emitting_ = emitting;
  if (!emitting_) {
    spawn_accumulator_ = 0.0;
  }
}

bool ParticleSystem::emitting() const noexcept {
  return emitting_;
}

std::size_t ParticleSystem::update(float delta_seconds) {
  if (!finite(delta_seconds) || delta_seconds < 0.0F) {
    throw VfxError("particle update delta must be finite and non-negative");
  }

  std::vector<Particle> next = particles_;
  std::uint32_t next_random_state = random_state_;
  for (auto& particle : next) {
    if (!particle.alive) {
      continue;
    }
    const float next_age = particle.age + delta_seconds;
    if (!finite(next_age)) {
      throw VfxError("particle age overflowed");
    }
    if (next_age >= particle.lifetime) {
      particle.age = next_age;
      particle.alive = false;
      continue;
    }

    const float drag_amount = settings_.drag * delta_seconds;
    if (!finite(drag_amount)) {
      throw VfxError("particle drag produced a non-finite value");
    }
    const float damping = std::exp(-drag_amount);
    glm::vec3 velocity = particle.velocity + settings_.acceleration * delta_seconds;
    velocity *= damping;
    const glm::vec3 position = particle.position + velocity * delta_seconds;
    if (!finite(velocity) || !finite(position) || !finite(damping)) {
      throw VfxError("particle motion produced non-finite values");
    }
    particle.age = next_age;
    particle.velocity = velocity;
    particle.position = position;
  }

  double next_accumulator = spawn_accumulator_;
  if (emitting_ && settings_.spawn_rate > 0.0F) {
    const double amount = static_cast<double>(settings_.spawn_rate) *
                          static_cast<double>(delta_seconds);
    next_accumulator += amount;
    if (!std::isfinite(next_accumulator)) {
      throw VfxError("particle spawn accumulator overflowed");
    }
  }

  const double whole = std::floor(next_accumulator);
  std::size_t requested = 0;
  if (whole > 0.0) {
    requested = whole >= static_cast<double>(settings_.max_particles)
                    ? settings_.max_particles
                    : static_cast<std::size_t>(whole);
  }
  const std::size_t available = settings_.max_particles - count_alive(next);
  requested = std::min(requested, available);
  for (std::size_t index = 0; index < requested; ++index) {
    if (!spawn_particle(settings_, next_random_state, next)) {
      break;
    }
  }
  // Whole spawns are bounded per update; retain only the fractional remainder.
  next_accumulator -= std::floor(next_accumulator);

  particles_ = std::move(next);
  spawn_accumulator_ = next_accumulator;
  random_state_ = next_random_state;
  return count_alive(particles_);
}

const std::vector<Particle>& ParticleSystem::particles() const noexcept {
  return particles_;
}

std::size_t ParticleSystem::particle_count() const noexcept {
  return particles_.size();
}

std::size_t ParticleSystem::alive_count() const noexcept {
  return count_alive(particles_);
}

void ParticleSystem::clear() noexcept {
  particles_.clear();
  spawn_accumulator_ = 0.0;
  random_state_ = settings_.seed;
}

}  // namespace sakura::vfx
