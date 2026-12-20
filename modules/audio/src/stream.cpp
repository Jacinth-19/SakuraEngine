#include "sakura/audio/audio.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace sakura::audio {
namespace {

using Byte = std::uint8_t;

std::uint16_t read_u16(const Byte* bytes) {
  return static_cast<std::uint16_t>(bytes[0]) |
         static_cast<std::uint16_t>(bytes[1]) << 8U;
}

std::uint32_t read_u32(const Byte* bytes) {
  return static_cast<std::uint32_t>(bytes[0]) |
         static_cast<std::uint32_t>(bytes[1]) << 8U |
         static_cast<std::uint32_t>(bytes[2]) << 16U |
         static_cast<std::uint32_t>(bytes[3]) << 24U;
}

[[noreturn]] void malformed_stream(const std::string& reason) {
  throw AudioError("invalid WAV stream: " + reason);
}

struct NativeFrame {
  float left{0.0F};
  float right{0.0F};
};

}  // namespace

class AudioStream::Impl {
 public:
  Impl(const std::filesystem::path& path, std::size_t read_ahead_frames)
      : read_ahead_frames_(read_ahead_frames) {
    if (read_ahead_frames_ == 0U) {
      throw AudioError("audio stream read-ahead must be positive");
    }
    input_.open(path, std::ios::binary);
    if (!input_) {
      throw AudioError("cannot open WAV stream: " + path.string());
    }
    input_.seekg(0, std::ios::end);
    const std::streamoff end = input_.tellg();
    if (end < 0) {
      throw AudioError("cannot determine WAV stream size: " + path.string());
    }
    const auto size = static_cast<std::uintmax_t>(end);
    if (size > static_cast<std::uintmax_t>(std::numeric_limits<std::uint64_t>::max()) ||
        size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamoff>::max()) ||
        size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
      throw AudioError("WAV stream is too large: " + path.string());
    }
    file_size_ = static_cast<std::uint64_t>(size);
    parse_header();

    chunk_frames_ = std::min(read_ahead_frames_, native_frames_);
    if (chunk_frames_ == 0U ||
        chunk_frames_ > std::numeric_limits<std::size_t>::max() / block_align_ ||
        chunk_frames_ > std::numeric_limits<std::size_t>::max() /
                            (static_cast<std::size_t>(channels_) * sizeof(float))) {
      throw AudioError("audio stream cache size is invalid");
    }
    byte_cache_.resize(chunk_frames_ * block_align_);
    sample_cache_.resize(chunk_frames_ * channels_);
    cache_start_ = std::numeric_limits<std::size_t>::max();
  }

  std::size_t read(float* output, std::size_t frame_count, std::uint32_t output_sample_rate,
                   std::uint32_t output_channels) {
    if (output_sample_rate == 0U) {
      throw AudioError("audio stream output sample rate must be positive");
    }
    if (output_channels != 1 && output_channels != 2) {
      throw AudioError("audio stream output must be mono or stereo");
    }
    if (frame_count > 0 && output == nullptr) {
      throw AudioError("audio stream output pointer cannot be null");
    }
    if (frame_count > std::numeric_limits<std::size_t>::max() / output_channels) {
      throw AudioError("audio stream output buffer size overflow");
    }
    const std::size_t sample_count = frame_count * output_channels;
    if (sample_count > 0) {
      std::fill_n(output, sample_count, 0.0F);
    }
    if (frame_count == 0) {
      return 0U;
    }

    const double initial_time = time_;
    const bool initial_finished = finished_;
    try {
      std::size_t written = 0;
      while (written < frame_count) {
        if (finished_) {
          break;
        }
        if (time_ >= duration_) {
          if (looping_) {
            time_ = std::fmod(time_, duration_);
          } else {
            time_ = duration_;
            finished_ = true;
            break;
          }
        }

        const double source_position = time_ * sample_rate_;
        const auto index = static_cast<std::size_t>(source_position);
        const std::size_t first = looping_ ? index % native_frames_
                                           : std::min(index, native_frames_ - 1U);
        const std::size_t second = looping_ ? (first + 1U) % native_frames_
                                            : std::min(first + 1U, native_frames_ - 1U);
        const float fraction = static_cast<float>(source_position - std::floor(source_position));
        // Copy the first frame before loading the second one: they can reside
        // in different cache chunks.
        const NativeFrame first_frame = native_frame(first);
        const NativeFrame second_frame = native_frame(second);
        const float left = first_frame.left + (second_frame.left - first_frame.left) * fraction;
        const float right = first_frame.right + (second_frame.right - first_frame.right) * fraction;
        const float mono = (left + right) * 0.5F;

        float* destination = output + written * output_channels;
        if (output_channels == 1) {
          destination[0] = mono;
        } else {
          destination[0] = left;
          destination[1] = right;
        }
        ++written;
        time_ += 1.0 / output_sample_rate;
        if (time_ >= duration_) {
          if (looping_) {
            time_ = std::fmod(time_, duration_);
          } else {
            time_ = duration_;
            finished_ = true;
          }
        }
      }
      return written;
    } catch (...) {
      time_ = initial_time;
      finished_ = initial_finished;
      if (sample_count > 0) {
        std::fill_n(output, sample_count, 0.0F);
      }
      throw;
    }
  }

  void seek(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0.0) {
      throw AudioError("audio stream seek time must be finite and non-negative");
    }
    if (seconds > duration_) {
      throw AudioError("audio stream seek time is outside the buffer");
    }
    if (looping_ && seconds == duration_) {
      seconds = 0.0;
    }
    time_ = seconds;
    finished_ = !looping_ && seconds >= duration_;
  }

  void set_looping(bool looping) {
    looping_ = looping;
    if (looping_ && time_ >= duration_) {
      time_ = 0.0;
    }
    if (!looping_ && time_ >= duration_) {
      time_ = duration_;
      finished_ = true;
    } else if (time_ < duration_) {
      finished_ = false;
    }
  }

  void rewind() {
    time_ = 0.0;
    finished_ = false;
  }

  void read_at(std::uint64_t offset, void* destination, std::size_t size) {
    if (offset > file_size_ || size > file_size_ - offset) {
      throw AudioError("WAV stream read is outside the file");
    }
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
        size > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max())) {
      throw AudioError("WAV stream read is too large for this platform");
    }
    input_.clear();
    input_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!input_) {
      throw AudioError("cannot seek WAV stream data");
    }
    input_.read(static_cast<char*>(destination), static_cast<std::streamsize>(size));
    if (!input_) {
      throw AudioError("cannot read WAV stream data");
    }
  }

  void parse_header() {
    std::array<Byte, 12> riff{};
    read_at(0, riff.data(), riff.size());
    if (std::memcmp(riff.data(), "RIFF", 4) != 0 ||
        std::memcmp(riff.data() + 8, "WAVE", 4) != 0) {
      malformed_stream("missing RIFF/WAVE header");
    }
    const std::uint64_t riff_end = static_cast<std::uint64_t>(read_u32(riff.data() + 4)) + 8U;
    if (riff_end < 12U || riff_end > file_size_) {
      malformed_stream("RIFF chunk exceeds the file or is too small");
    }

    bool have_format = false;
    bool have_data = false;
    std::uint32_t byte_rate = 0;
    std::uint64_t offset = 12;
    while (offset < riff_end) {
      if (riff_end - offset < 8U) {
        malformed_stream("truncated chunk header");
      }
      std::array<Byte, 8> chunk{};
      read_at(offset, chunk.data(), chunk.size());
      const std::uint32_t chunk_size = read_u32(chunk.data() + 4);
      const std::uint64_t data_start = offset + 8U;
      const std::uint64_t data_end = data_start + chunk_size;
      if (data_end > riff_end) {
        malformed_stream("chunk exceeds RIFF bounds");
      }

      if (std::memcmp(chunk.data(), "fmt ", 4) == 0) {
        if (have_format || chunk_size < 16U || chunk_size == 17U) {
          malformed_stream("invalid or duplicate fmt chunk");
        }
        std::array<Byte, 16> format{};
        read_at(data_start, format.data(), format.size());
        if (chunk_size >= 18U) {
          std::array<Byte, 2> extension{};
          read_at(data_start + 16U, extension.data(), extension.size());
          if (static_cast<std::uint64_t>(read_u16(extension.data())) + 18U > chunk_size) {
            malformed_stream("fmt extension exceeds its chunk");
          }
        }
        format_ = read_u16(format.data());
        channels_ = read_u16(format.data() + 2);
        sample_rate_ = read_u32(format.data() + 4);
        byte_rate = read_u32(format.data() + 8);
        block_align_ = read_u16(format.data() + 12);
        bits_ = read_u16(format.data() + 14);
        have_format = true;
      } else if (std::memcmp(chunk.data(), "data", 4) == 0) {
        if (have_data) {
          malformed_stream("duplicate data chunk");
        }
        data_offset_ = data_start;
        data_size_ = chunk_size;
        have_data = true;
      }

      const std::uint64_t next = data_end + (chunk_size & 1U);
      if (next <= offset || next > riff_end) {
        malformed_stream("invalid chunk advance or missing padding");
      }
      offset = next;
    }
    if (offset != riff_end) {
      malformed_stream("trailing bytes in RIFF chunk");
    }
    if (!have_format || !have_data) {
      malformed_stream("missing fmt or data chunk");
    }
    if (channels_ != 1 && channels_ != 2) {
      malformed_stream("only mono and stereo are supported");
    }
    if (sample_rate_ == 0U) {
      malformed_stream("sample rate must be positive");
    }
    const bool pcm16 = format_ == 1 && bits_ == 16;
    const bool float32 = format_ == 3 && bits_ == 32;
    if (!pcm16 && !float32) {
      malformed_stream("only PCM16 and IEEE-float32 are supported");
    }
    const std::uint16_t expected_align = static_cast<std::uint16_t>(channels_ * (bits_ / 8U));
    const std::uint64_t expected_byte_rate =
        static_cast<std::uint64_t>(sample_rate_) * expected_align;
    if (block_align_ != expected_align || byte_rate != expected_byte_rate ||
        data_size_ % expected_align != 0U || data_size_ == 0U) {
      malformed_stream("invalid byte rate, block alignment, or data size");
    }
    native_frames_ = static_cast<std::size_t>(data_size_ / expected_align);
    duration_ = static_cast<double>(native_frames_) / sample_rate_;
  }

  void load_chunk(std::size_t index) {
    const std::size_t start = (index / chunk_frames_) * chunk_frames_;
    if (start == cache_start_) {
      return;
    }
    const std::size_t count = std::min(chunk_frames_, native_frames_ - start);
    const std::uint64_t offset = data_offset_ + static_cast<std::uint64_t>(start) * block_align_;
    read_at(offset, byte_cache_.data(), count * block_align_);
    const std::size_t sample_count = count * channels_;
    for (std::size_t sample = 0; sample < sample_count; ++sample) {
      const std::size_t sample_offset = sample * (bits_ / 8U);
      if (format_ == 1) {
        const auto raw = static_cast<std::int16_t>(read_u16(byte_cache_.data() + sample_offset));
        sample_cache_[sample] = static_cast<float>(raw) / 32768.0F;
      } else {
        const std::uint32_t raw = read_u32(byte_cache_.data() + sample_offset);
        float value = 0.0F;
        std::memcpy(&value, &raw, sizeof(value));
        if (!std::isfinite(value)) {
          throw AudioError("non-finite float sample in WAV stream");
        }
        sample_cache_[sample] = value;
      }
    }
    cache_start_ = start;
  }

  NativeFrame native_frame(std::size_t index) {
    load_chunk(index);
    const float* samples = sample_cache_.data() + (index - cache_start_) * channels_;
    if (channels_ == 1) {
      return {samples[0], samples[0]};
    }
    return {samples[0], samples[1]};
  }

  std::ifstream input_;
  std::uint64_t file_size_{0};
  std::uint32_t sample_rate_{0};
  std::uint16_t channels_{0};
  std::uint16_t format_{0};
  std::uint16_t bits_{0};
  std::uint16_t block_align_{0};
  std::uint64_t data_offset_{0};
  std::uint64_t data_size_{0};
  std::size_t native_frames_{0};
  std::size_t read_ahead_frames_{0};
  std::size_t chunk_frames_{0};
  std::size_t cache_start_{0};
  double duration_{0.0};
  double time_{0.0};
  bool looping_{false};
  bool finished_{false};
  std::vector<Byte> byte_cache_;
  std::vector<float> sample_cache_;
};

AudioStream::AudioStream(const std::filesystem::path& path, std::size_t read_ahead_frames)
    : impl_(std::make_unique<Impl>(path, read_ahead_frames)) {}

AudioStream::~AudioStream() = default;

std::uint32_t AudioStream::sample_rate() const noexcept {
  return impl_->sample_rate_;
}

std::uint32_t AudioStream::channels() const noexcept {
  return impl_->channels_;
}

double AudioStream::duration() const noexcept {
  return impl_->duration_;
}

double AudioStream::time() const noexcept {
  return impl_->time_;
}

bool AudioStream::finished() const noexcept {
  return impl_->finished_;
}

bool AudioStream::looping() const noexcept {
  return impl_->looping_;
}

void AudioStream::set_looping(bool looping) {
  impl_->set_looping(looping);
}

void AudioStream::seek(double seconds) {
  impl_->seek(seconds);
}

void AudioStream::rewind() {
  impl_->rewind();
}

std::size_t AudioStream::read(float* output, std::size_t frame_count,
                              std::uint32_t output_sample_rate, std::uint32_t output_channels) {
  return impl_->read(output, frame_count, output_sample_rate, output_channels);
}

std::size_t AudioStream::read_ahead_frames() const noexcept {
  return impl_->read_ahead_frames_;
}

std::size_t AudioStream::buffered_frames() const noexcept {
  return impl_->chunk_frames_;
}

}  // namespace sakura::audio
