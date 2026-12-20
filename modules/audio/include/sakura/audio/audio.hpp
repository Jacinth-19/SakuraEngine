#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <vector>

#include <glm/glm.hpp>

namespace sakura::audio {

using SourceId = std::uint64_t;
inline constexpr SourceId invalid_source = 0;

class AudioError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Interleaved floating-point PCM. Channels are currently mono or stereo.
// Buffers are copied into a mixer when a source is added.
struct AudioBuffer {
  std::uint32_t sample_rate{48000};
  std::uint32_t channels{1};
  std::vector<float> samples;

  std::size_t frame_count() const noexcept;
  double duration() const noexcept;
  void validate() const;

  static AudioBuffer sine(float frequency, float duration_seconds = 1.0F,
                          std::uint32_t sample_rate = 48000,
                          std::uint32_t channels = 1, float amplitude = 0.5F);
  static AudioBuffer load_wav(const std::filesystem::path& path);
  void save_wav(const std::filesystem::path& path) const;
};

struct SourceSettings {
  bool looping{false};
  float volume{1.0F};
  glm::vec3 position{0.0F};
  float reference_distance{1.0F};
  float max_distance{100.0F};
  float rolloff{1.0F};
};

struct Listener {
  glm::vec3 position{0.0F};
  glm::vec3 forward{0.0F, 0.0F, -1.0F};
  glm::vec3 up{0.0F, 1.0F, 0.0F};
};

// Mixer state and playback clocks are synchronized with a mutex. Rendering is
// deterministic but is not a lock-free real-time API; callers should avoid
// destroying a mixer while another thread is using it.
class AudioMixer {
 public:
  explicit AudioMixer(std::uint32_t sample_rate = 48000, std::uint32_t channels = 2);
  ~AudioMixer();

  AudioMixer(const AudioMixer&) = delete;
  AudioMixer& operator=(const AudioMixer&) = delete;
  AudioMixer(AudioMixer&&) = delete;
  AudioMixer& operator=(AudioMixer&&) = delete;

  SourceId add_source(const AudioBuffer& buffer, const SourceSettings& settings = {});
  bool remove_source(SourceId source);
  void clear() noexcept;
  std::size_t source_count() const noexcept;

  void set_source_volume(SourceId source, float volume);
  void set_source_position(SourceId source, const glm::vec3& position);
  void set_source_looping(SourceId source, bool looping);
  void set_source_playing(SourceId source, bool playing);
  void seek(SourceId source, double seconds);
  double source_time(SourceId source) const;
  bool source_playing(SourceId source) const;

  void set_listener(const Listener& listener);
  Listener listener() const;
  void set_master_volume(float volume);
  float master_volume() const;
  std::uint32_t sample_rate() const noexcept;
  std::uint32_t channels() const noexcept;

  // Renders interleaved float PCM and advances source playback clocks. The
  // output is not clamped; callers can apply a limiter if their device needs one.
  void render(float* output, std::size_t frame_count, std::uint32_t output_channels);
  std::vector<float> render(std::size_t frame_count);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

enum class AudioBackend {
  Default,
  Null,
};

struct DeviceConfig {
  AudioBackend backend{AudioBackend::Default};
  std::uint32_t sample_rate{48000};
  std::uint32_t channels{2};
  // Zero lets miniaudio choose the period size.
  std::uint32_t frames_per_buffer{0};
};

// Owns a miniaudio playback device. The mixer must outlive the device, so
// destroy the device before the mixer. Default uses enabled hardware backends
// and does not silently fall back to Null; Null is an explicit deterministic
// backend for headless tests and does not represent audible hardware output.
class AudioDevice {
 public:
  explicit AudioDevice(AudioMixer& mixer, const DeviceConfig& config = {});
  ~AudioDevice();

  AudioDevice(const AudioDevice&) = delete;
  AudioDevice& operator=(const AudioDevice&) = delete;
  AudioDevice(AudioDevice&&) = delete;
  AudioDevice& operator=(AudioDevice&&) = delete;

  void start();
  void stop();
  bool running() const;
  std::uint32_t sample_rate() const noexcept;
  std::uint32_t channels() const noexcept;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sakura::audio
