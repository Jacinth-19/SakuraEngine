#include "sakura/audio/audio.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace sakura::audio {
namespace {

bool finite(const glm::vec3& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

void validate_gain(float value, const char* name) {
  if (!std::isfinite(value) || value < 0.0F || value > 1.0F) {
    throw AudioError(std::string(name) + " must be finite and in [0, 1]");
  }
}

void validate_settings(const SourceSettings& settings) {
  validate_gain(settings.volume, "source volume");
  if (!finite(settings.position)) {
    throw AudioError("source position must contain finite values");
  }
  if (!std::isfinite(settings.reference_distance) || settings.reference_distance <= 0.0F ||
      !std::isfinite(settings.max_distance) || settings.max_distance < settings.reference_distance ||
      !std::isfinite(settings.rolloff) || settings.rolloff < 0.0F) {
    throw AudioError("invalid source distance/rolloff settings");
  }
}

Listener normalized_listener(const Listener& input) {
  if (!finite(input.position) || !finite(input.forward) || !finite(input.up)) {
    throw AudioError("listener vectors must contain finite values");
  }
  const float forward_length = glm::length(input.forward);
  const float up_length = glm::length(input.up);
  if (!std::isfinite(forward_length) || !std::isfinite(up_length) ||
      forward_length <= 1.0e-6F || up_length <= 1.0e-6F) {
    throw AudioError("listener forward/up vectors must be non-zero");
  }
  Listener result = input;
  result.forward = glm::normalize(input.forward);
  result.up = glm::normalize(input.up);
  // Make the basis orthonormal even if a caller supplied a slight skew.
  result.up = result.up - result.forward * glm::dot(result.up, result.forward);
  if (glm::length(result.up) <= 1.0e-6F) {
    throw AudioError("listener forward and up vectors cannot be parallel");
  }
  result.up = glm::normalize(result.up);
  return result;
}

struct SpatialGain {
  float center{1.0F};
  float left{1.0F};
  float right{1.0F};
};

SpatialGain spatial_gain(const SourceSettings& source, const Listener& listener,
                         float master_volume) {
  const double dx = static_cast<double>(source.position.x) - listener.position.x;
  const double dy = static_cast<double>(source.position.y) - listener.position.y;
  const double dz = static_cast<double>(source.position.z) - listener.position.z;
  const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
  double attenuation = 1.0;
  if (distance >= static_cast<double>(source.max_distance)) {
    attenuation = 0.0;
  } else if (source.rolloff > 0.0F && distance > source.reference_distance) {
    const double ratio = static_cast<double>(source.reference_distance) /
                         std::max(distance, static_cast<double>(source.reference_distance));
    attenuation = std::pow(ratio, static_cast<double>(source.rolloff));
  }

  glm::vec3 right = glm::cross(listener.forward, listener.up);
  if (glm::length(right) <= 1.0e-6F) {
    right = glm::vec3(1.0F, 0.0F, 0.0F);
  } else {
    right = glm::normalize(right);
  }
  double pan = 0.0;
  if (distance > 1.0e-6) {
    pan = (dx * right.x + dy * right.y + dz * right.z) / distance;
    pan = std::clamp(pan, -1.0, 1.0);
  }
  const float base = static_cast<float>(static_cast<double>(source.volume) * master_volume *
                                        attenuation);
  return SpatialGain{base, base * static_cast<float>(std::sqrt((1.0 - pan) * 0.5)),
                     base * static_cast<float>(std::sqrt((1.0 + pan) * 0.5))};
}

}  // namespace

class AudioMixer::Impl {
 public:
  Impl(std::uint32_t rate, std::uint32_t channel_count)
      : sample_rate(rate), channels(channel_count) {
    if (rate == 0 || (channel_count != 1 && channel_count != 2)) {
      throw AudioError("mixer requires a positive sample rate and mono/stereo output");
    }
  }

  struct SourceState {
    AudioBuffer buffer;
    std::shared_ptr<AudioStream> stream;
    SourceSettings settings;
    double time{0.0};
    bool playing{true};
    std::vector<float> stream_samples;

    bool streaming() const noexcept {
      return stream != nullptr;
    }

    double duration() const noexcept {
      return streaming() ? stream->duration() : buffer.duration();
    }
  };

  SourceState& require_source(SourceId id) {
    const auto it = sources.find(id);
    if (it == sources.end()) {
      throw AudioError("unknown or removed audio source");
    }
    return it->second;
  }

  const SourceState& require_source(SourceId id) const {
    const auto it = sources.find(id);
    if (it == sources.end()) {
      throw AudioError("unknown or removed audio source");
    }
    return it->second;
  }

  SourceId add_source(const AudioBuffer& buffer, const SourceSettings& settings) {
    buffer.validate();
    validate_settings(settings);
    SourceState state;
    state.buffer = buffer;
    state.settings = settings;
    return insert_source(std::move(state));
  }

  SourceId add_stream_source(const std::shared_ptr<AudioStream>& stream,
                             const SourceSettings& settings) {
    if (stream == nullptr) {
      throw AudioError("stream source cannot be null");
    }
    validate_settings(settings);
    SourceState state;
    state.stream = stream;
    state.settings = settings;
    return insert_source(std::move(state));
  }

  SourceId insert_source(SourceState state) {
    std::lock_guard<std::mutex> lock(mutex);
    if (next_source == invalid_source) {
      throw AudioError("audio source ID space exhausted");
    }
    const SourceId id = next_source;
    auto [it, inserted] = sources.emplace(id, std::move(state));
    if (!inserted) {
      throw AudioError("audio source ID is already in use");
    }
    if (it->second.streaming()) {
      // The source settings are authoritative when a stream is attached.
      it->second.stream->set_looping(it->second.settings.looping);
      if (it->second.stream->finished()) {
        it->second.playing = false;
      }
    }
    ++next_source;
    return id;
  }

  void set_source_volume(SourceId id, float volume) {
    validate_gain(volume, "source volume");
    std::lock_guard<std::mutex> lock(mutex);
    require_source(id).settings.volume = volume;
  }

  void set_source_position(SourceId id, const glm::vec3& position) {
    if (!finite(position)) {
      throw AudioError("source position must contain finite values");
    }
    std::lock_guard<std::mutex> lock(mutex);
    require_source(id).settings.position = position;
  }

  void set_source_settings(SourceId id, const SourceSettings& settings) {
    validate_settings(settings);
    std::lock_guard<std::mutex> lock(mutex);
    auto& state = require_source(id);
    state.settings = settings;
    if (state.streaming()) {
      state.stream->set_looping(settings.looping);
      if (state.stream->finished()) {
        state.playing = false;
      }
    }
  }

  void set_source_looping(SourceId id, bool looping) {
    std::lock_guard<std::mutex> lock(mutex);
    auto& state = require_source(id);
    state.settings.looping = looping;
    if (state.streaming()) {
      state.stream->set_looping(looping);
      if (state.stream->finished()) {
        state.playing = false;
      }
    }
  }

  void set_source_playing(SourceId id, bool playing) {
    std::lock_guard<std::mutex> lock(mutex);
    auto& state = require_source(id);
    if (state.streaming()) {
      if (playing && state.stream->finished()) {
        if (state.settings.looping) {
          state.stream->set_looping(true);
        } else {
          state.stream->rewind();
        }
      }
    } else if (playing && !state.settings.looping && state.time >= state.buffer.duration()) {
      state.time = 0.0;
    }
    state.playing = playing;
  }

  void seek(SourceId id, double seconds) {
    if (!std::isfinite(seconds) || seconds < 0.0) {
      throw AudioError("audio seek time must be finite and non-negative");
    }
    std::lock_guard<std::mutex> lock(mutex);
    auto& state = require_source(id);
    const double duration = state.duration();
    if (seconds > duration) {
      throw AudioError("audio seek time is outside the buffer");
    }
    if (state.settings.looping && seconds == duration) {
      seconds = 0.0;
    }
    if (state.streaming()) {
      state.stream->seek(seconds);
      if (!state.settings.looping && seconds >= duration) {
        state.playing = false;
      }
    } else {
      state.time = seconds;
      if (!state.settings.looping && seconds >= duration) {
        state.playing = false;
      }
    }
  }

  void set_listener(const Listener& value) {
    const Listener normalized = normalized_listener(value);
    std::lock_guard<std::mutex> lock(mutex);
    listener = normalized;
  }

  void set_master_volume(float volume) {
    validate_gain(volume, "master volume");
    std::lock_guard<std::mutex> lock(mutex);
    master_volume = volume;
  }

  void render(float* output, std::size_t frame_count, std::uint32_t output_channels) {
    if (output_channels != 1 && output_channels != 2) {
      throw AudioError("render output must be mono or stereo");
    }
    if (frame_count > 0 && output == nullptr) {
      throw AudioError("render output pointer cannot be null");
    }
    if (output_channels != 0 && frame_count >
            std::numeric_limits<std::size_t>::max() / output_channels) {
      throw AudioError("render buffer size overflow");
    }
    std::lock_guard<std::mutex> lock(mutex);
    const std::size_t sample_count = frame_count * output_channels;
    if (sample_count > 0) {
      std::fill_n(output, sample_count, 0.0F);
    }

    const auto mix_frame = [&](std::size_t frame, std::uint32_t source_channels, float mono,
                               float left, float right, const SpatialGain& gain) {
      if (output_channels == 1) {
        output[frame] += mono * gain.center;
      } else if (source_channels == 1) {
        output[frame * 2U] += mono * gain.left;
        output[frame * 2U + 1U] += mono * gain.right;
      } else {
        output[frame * 2U] += left * gain.left;
        output[frame * 2U + 1U] += right * gain.right;
      }
    };

    try {
      // The ordered map makes floating-point accumulation deterministic and
      // avoids allocating a temporary source list in the device callback.
      for (auto& [id, state] : sources) {
        (void)id;
        if (!state.playing) {
          continue;
        }
        const double duration = state.duration();
        if (duration <= 0.0) {
          state.playing = false;
          continue;
        }
        const SpatialGain gain = spatial_gain(state.settings, listener, master_volume);

        if (state.streaming()) {
          if (state.stream->finished()) {
            state.playing = false;
            continue;
          }
          state.stream_samples.resize(sample_count);
          (void)state.stream->read(state.stream_samples.data(), frame_count, sample_rate, channels);
          for (std::size_t frame = 0; frame < frame_count; ++frame) {
            float mono = 0.0F;
            float left = 0.0F;
            float right = 0.0F;
            if (output_channels == 1) {
              mono = state.stream_samples[frame];
            } else if (state.stream->channels() == 1) {
              mono = state.stream_samples[frame * 2U];
            } else {
              left = state.stream_samples[frame * 2U];
              right = state.stream_samples[frame * 2U + 1U];
              mono = (left + right) * 0.5F;
            }
            mix_frame(frame, state.stream->channels(), mono, left, right, gain);
          }
          if (state.stream->finished()) {
            state.playing = false;
          }
          continue;
        }

        const std::size_t source_frames = state.buffer.frame_count();
        for (std::size_t frame = 0; frame < frame_count; ++frame) {
          if (state.time >= duration) {
            if (state.settings.looping) {
              state.time = std::fmod(state.time, duration);
            } else {
              state.time = duration;
              state.playing = false;
              break;
            }
          }
          const double source_position = state.time * state.buffer.sample_rate;
          const auto index = static_cast<std::size_t>(source_position);
          const std::size_t first = state.settings.looping
                                        ? index % source_frames
                                        : std::min(index, source_frames - 1U);
          const std::size_t second = state.settings.looping
                                         ? (first + 1U) % source_frames
                                         : std::min(first + 1U, source_frames - 1U);
          const float fraction = static_cast<float>(source_position - std::floor(source_position));

          float mono = 0.0F;
          float left = 0.0F;
          float right = 0.0F;
          if (state.buffer.channels == 1) {
            mono = state.buffer.samples[first] +
                   (state.buffer.samples[second] - state.buffer.samples[first]) * fraction;
          } else {
            const float first_left = state.buffer.samples[first * 2U];
            const float second_left = state.buffer.samples[second * 2U];
            const float first_right = state.buffer.samples[first * 2U + 1U];
            const float second_right = state.buffer.samples[second * 2U + 1U];
            left = first_left + (second_left - first_left) * fraction;
            right = first_right + (second_right - first_right) * fraction;
            mono = (left + right) * 0.5F;
          }
          mix_frame(frame, state.buffer.channels, mono, left, right, gain);

          state.time += 1.0 / sample_rate;
          if (state.time >= duration) {
            if (state.settings.looping) {
              state.time = std::fmod(state.time, duration);
            } else {
              state.time = duration;
              state.playing = false;
            }
          }
        }
      }
    } catch (...) {
      if (sample_count > 0) {
        std::fill_n(output, sample_count, 0.0F);
      }
      throw;
    }
  }

  std::uint32_t sample_rate;
  std::uint32_t channels;
  mutable std::mutex mutex;
  std::map<SourceId, SourceState> sources;
  SourceId next_source{1};
  Listener listener{};
  float master_volume{1.0F};
};

AudioMixer::AudioMixer(std::uint32_t sample_rate, std::uint32_t channels)
    : impl_(std::make_unique<Impl>(sample_rate, channels)) {}

AudioMixer::~AudioMixer() = default;

SourceId AudioMixer::add_source(const AudioBuffer& buffer, const SourceSettings& settings) {
  return impl_->add_source(buffer, settings);
}

SourceId AudioMixer::add_stream_source(std::shared_ptr<AudioStream> stream,
                                       const SourceSettings& settings) {
  return impl_->add_stream_source(stream, settings);
}

bool AudioMixer::remove_source(SourceId source) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->sources.erase(source) != 0U;
}

void AudioMixer::clear() noexcept {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->sources.clear();
}

std::size_t AudioMixer::source_count() const noexcept {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->sources.size();
}

void AudioMixer::set_source_volume(SourceId source, float volume) {
  impl_->set_source_volume(source, volume);
}

void AudioMixer::set_source_position(SourceId source, const glm::vec3& position) {
  impl_->set_source_position(source, position);
}

void AudioMixer::set_source_settings(SourceId source, const SourceSettings& settings) {
  impl_->set_source_settings(source, settings);
}

void AudioMixer::set_source_looping(SourceId source, bool looping) {
  impl_->set_source_looping(source, looping);
}

void AudioMixer::set_source_playing(SourceId source, bool playing) {
  impl_->set_source_playing(source, playing);
}

void AudioMixer::seek(SourceId source, double seconds) {
  impl_->seek(source, seconds);
}

double AudioMixer::source_time(SourceId source) const {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  const auto& state = impl_->require_source(source);
  return state.streaming() ? state.stream->time() : state.time;
}

bool AudioMixer::source_playing(SourceId source) const {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->require_source(source).playing;
}

void AudioMixer::set_listener(const Listener& listener) {
  impl_->set_listener(listener);
}

Listener AudioMixer::listener() const {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->listener;
}

void AudioMixer::set_master_volume(float volume) {
  impl_->set_master_volume(volume);
}

float AudioMixer::master_volume() const {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->master_volume;
}

std::uint32_t AudioMixer::sample_rate() const noexcept {
  return impl_->sample_rate;
}

std::uint32_t AudioMixer::channels() const noexcept {
  return impl_->channels;
}

void AudioMixer::render(float* output, std::size_t frame_count, std::uint32_t output_channels) {
  impl_->render(output, frame_count, output_channels);
}

std::vector<float> AudioMixer::render(std::size_t frame_count) {
  if (frame_count > std::numeric_limits<std::size_t>::max() / channels()) {
    throw AudioError("render buffer size overflow");
  }
  std::vector<float> output(frame_count * channels());
  render(output.data(), frame_count, channels());
  return output;
}

}  // namespace sakura::audio
