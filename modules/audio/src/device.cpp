#include "sakura/audio/audio.hpp"

#include <miniaudio.h>

#include <algorithm>
#include <limits>
#include <string>

namespace sakura::audio {
namespace {

AudioError device_error(const char* operation, ma_result result) {
  return AudioError(std::string(operation) + " failed with miniaudio result " +
                    std::to_string(static_cast<int>(result)));
}

}  // namespace

class AudioDevice::Impl {
 public:
  Impl(AudioMixer& audio_mixer, const DeviceConfig& config)
      : mixer(audio_mixer), sample_rate(config.sample_rate), channels(config.channels) {
    if (config.sample_rate != mixer.sample_rate() || config.channels != mixer.channels()) {
      throw AudioError("device format must match the mixer sample rate and channel count");
    }
    if (config.channels != 1 && config.channels != 2) {
      throw AudioError("device channels must be mono or stereo");
    }
    if (config.backend != AudioBackend::Default && config.backend != AudioBackend::Null) {
      throw AudioError("unknown audio backend");
    }

    ma_result context_result = MA_SUCCESS;
    if (config.backend == AudioBackend::Null) {
      const ma_backend null_backend = ma_backend_null;
      context_result = ma_context_init(&null_backend, 1, nullptr, &context);
    } else {
      // miniaudio's automatic backend list includes Null as a final fallback.
      // Do not silently turn a missing hardware device into a running null
      // device; callers can request that deterministic backend explicitly.
      ma_backend backends[MA_BACKEND_COUNT] = {};
      std::size_t enabled_count = 0;
      context_result = ma_get_enabled_backends(backends, MA_BACKEND_COUNT, &enabled_count);
      if (context_result != MA_SUCCESS) {
        throw device_error("miniaudio backend enumeration", context_result);
      }
      std::size_t hardware_count = 0;
      for (std::size_t index = 0; index < enabled_count; ++index) {
        if (backends[index] != ma_backend_null && backends[index] != ma_backend_custom) {
          backends[hardware_count++] = backends[index];
        }
      }
      if (hardware_count == 0) {
        throw AudioError(
            "no hardware audio backend is available; use AudioBackend::Null explicitly");
      }
      context_result =
          ma_context_init(backends, static_cast<ma_uint32>(hardware_count), nullptr, &context);
    }
    if (context_result != MA_SUCCESS) {
      throw device_error("miniaudio context initialization", context_result);
    }
    context_ready = true;

    try {
      ma_device_config device_config = ma_device_config_init(ma_device_type_playback);
      device_config.playback.format = ma_format_f32;
      device_config.playback.channels = channels;
      device_config.sampleRate = sample_rate;
      device_config.periodSizeInFrames = config.frames_per_buffer;
      device_config.dataCallback = &Impl::data_callback;
      device_config.pUserData = this;
      const ma_result device_result = ma_device_init(&context, &device_config, &device);
      if (device_result != MA_SUCCESS) {
        throw device_error("miniaudio device initialization", device_result);
      }
      device_ready = true;
    } catch (...) {
      if (device_ready) {
        ma_device_uninit(&device);
        device_ready = false;
      }
      ma_context_uninit(&context);
      context_ready = false;
      throw;
    }
  }

  ~Impl() {
    if (device_ready) {
      (void)ma_device_stop(&device);
      ma_device_uninit(&device);
    }
    if (context_ready) {
      (void)ma_context_uninit(&context);
    }
  }

  static void data_callback(ma_device* device, void* output, const void*, ma_uint32 frame_count) {
    if (device == nullptr) {
      return;
    }
    auto* self = static_cast<Impl*>(device->pUserData);
    if (self == nullptr || output == nullptr || frame_count == 0 ||
        static_cast<std::size_t>(frame_count) >
            std::numeric_limits<std::size_t>::max() / self->channels) {
      return;
    }
    const std::size_t sample_count = static_cast<std::size_t>(frame_count) * self->channels;
    try {
      self->mixer.render(static_cast<float*>(output), frame_count, self->channels);
    } catch (...) {
      // Exceptions must never cross miniaudio's C callback boundary.
      std::fill_n(static_cast<float*>(output), sample_count, 0.0F);
    }
  }

  void start() {
    const ma_result result = ma_device_start(&device);
    if (result != MA_SUCCESS) {
      throw device_error("miniaudio device start", result);
    }
  }

  void stop() {
    const ma_result result = ma_device_stop(&device);
    if (result != MA_SUCCESS) {
      throw device_error("miniaudio device stop", result);
    }
  }

  bool running() const {
    return device_ready && ma_device_is_started(&device) != 0;
  }

  AudioMixer& mixer;
  std::uint32_t sample_rate;
  std::uint32_t channels;
  ma_context context{};
  ma_device device{};
  bool context_ready{false};
  bool device_ready{false};
};

AudioDevice::AudioDevice(AudioMixer& mixer, const DeviceConfig& config)
    : impl_(std::make_unique<Impl>(mixer, config)) {}

AudioDevice::~AudioDevice() = default;

void AudioDevice::start() {
  impl_->start();
}

void AudioDevice::stop() {
  impl_->stop();
}

bool AudioDevice::running() const {
  return impl_->running();
}

std::uint32_t AudioDevice::sample_rate() const noexcept {
  return impl_->sample_rate;
}

std::uint32_t AudioDevice::channels() const noexcept {
  return impl_->channels;
}

}  // namespace sakura::audio
