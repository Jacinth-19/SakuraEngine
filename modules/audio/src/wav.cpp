#include "sakura/audio/audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>

namespace sakura::audio {
namespace {

using Bytes = std::vector<std::uint8_t>;

std::uint16_t read_u16(const Bytes& bytes, std::size_t offset) {
  return static_cast<std::uint16_t>(bytes[offset]) |
         static_cast<std::uint16_t>(bytes[offset + 1]) << 8U;
}

std::uint32_t read_u32(const Bytes& bytes, std::size_t offset) {
  return static_cast<std::uint32_t>(bytes[offset]) |
         static_cast<std::uint32_t>(bytes[offset + 1]) << 8U |
         static_cast<std::uint32_t>(bytes[offset + 2]) << 16U |
         static_cast<std::uint32_t>(bytes[offset + 3]) << 24U;
}

void append_u16(Bytes& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
  bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u32(Bytes& bytes, std::uint32_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
  bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
  bytes.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
  bytes.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void append_fourcc(Bytes& bytes, const char* value) {
  for (int index = 0; index < 4; ++index) {
    bytes.push_back(static_cast<std::uint8_t>(value[index]));
  }
}

bool fourcc_equals(const Bytes& bytes, std::size_t offset, const char* value) {
  return std::memcmp(bytes.data() + offset, value, 4) == 0;
}

Bytes read_file(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  if (!input) {
    throw AudioError("cannot open WAV file: " + path.string());
  }
  const std::streamoff end = input.tellg();
  if (end < 0) {
    throw AudioError("cannot determine WAV file size: " + path.string());
  }
  const auto size = static_cast<std::uintmax_t>(end);
  if (size > static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
      size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
    throw AudioError("WAV file is too large: " + path.string());
  }
  Bytes bytes(static_cast<std::size_t>(size));
  input.seekg(0, std::ios::beg);
  if (!bytes.empty()) {
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  if (!input) {
    throw AudioError("cannot read WAV file: " + path.string());
  }
  return bytes;
}

[[noreturn]] void malformed(const std::string& reason) {
  throw AudioError("invalid WAV data: " + reason);
}

}  // namespace

std::size_t AudioBuffer::frame_count() const noexcept {
  return channels == 0 ? 0U : samples.size() / channels;
}

double AudioBuffer::duration() const noexcept {
  return sample_rate == 0 ? 0.0 : static_cast<double>(frame_count()) / sample_rate;
}

void AudioBuffer::validate() const {
  if (sample_rate == 0) {
    throw AudioError("audio sample rate must be positive");
  }
  if (channels != 1 && channels != 2) {
    throw AudioError("audio buffers currently support mono or stereo channels");
  }
  if (samples.empty()) {
    throw AudioError("audio buffer cannot be empty");
  }
  if (samples.size() % channels != 0U) {
    throw AudioError("audio samples must contain complete interleaved frames");
  }
  for (const float sample : samples) {
    if (!std::isfinite(sample)) {
      throw AudioError("audio samples must be finite");
    }
  }
}

AudioBuffer AudioBuffer::sine(float frequency, float duration_seconds,
                              std::uint32_t sample_rate, std::uint32_t channels,
                              float amplitude) {
  if (!std::isfinite(frequency) || frequency < 0.0F) {
    throw AudioError("sine frequency must be finite and non-negative");
  }
  if (!std::isfinite(duration_seconds) || duration_seconds <= 0.0F) {
    throw AudioError("sine duration must be finite and positive");
  }
  if (sample_rate == 0 || (channels != 1 && channels != 2)) {
    throw AudioError("sine sample rate must be positive and channels mono/stereo");
  }
  if (!std::isfinite(amplitude) || amplitude < 0.0F) {
    throw AudioError("sine amplitude must be finite and non-negative");
  }
  const long double frame_count = static_cast<long double>(duration_seconds) * sample_rate;
  const long double max_frames =
      static_cast<long double>(std::numeric_limits<std::size_t>::max() / channels);
  if (!std::isfinite(frame_count) || frame_count > max_frames) {
    throw AudioError("sine buffer size is too large");
  }
  const long double rounded_frames = std::round(frame_count);
  // The second check also protects platforms where long double has the same
  // precision as double and size_t::max() rounds up during conversion.
  if (rounded_frames > max_frames ||
      rounded_frames >= static_cast<long double>(std::numeric_limits<std::size_t>::max())) {
    throw AudioError("sine buffer size is too large");
  }
  const auto frames = std::max<std::size_t>(1U, static_cast<std::size_t>(rounded_frames));
  AudioBuffer result;
  result.sample_rate = sample_rate;
  result.channels = channels;
  result.samples.resize(frames * channels);
  constexpr double pi = 3.14159265358979323846;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const double value = static_cast<double>(amplitude) *
                         std::sin(2.0 * pi * frequency * static_cast<double>(frame) / sample_rate);
    if (!std::isfinite(value) || value > std::numeric_limits<float>::max() ||
        value < -std::numeric_limits<float>::max()) {
      throw AudioError("sine generation produced a non-finite sample");
    }
    for (std::uint32_t channel = 0; channel < channels; ++channel) {
      result.samples[frame * channels + channel] = static_cast<float>(value);
    }
  }
  return result;
}

AudioBuffer AudioBuffer::load_wav(const std::filesystem::path& path) {
  const Bytes bytes = read_file(path);
  if (bytes.size() < 12U || !fourcc_equals(bytes, 0, "RIFF") ||
      !fourcc_equals(bytes, 8, "WAVE")) {
    malformed("missing RIFF/WAVE header");
  }
  const std::uint64_t riff_end = static_cast<std::uint64_t>(read_u32(bytes, 4)) + 8U;
  if (riff_end < 12U || riff_end > bytes.size()) {
    malformed("RIFF chunk exceeds the file or is too small");
  }

  bool have_format = false;
  bool have_data = false;
  std::uint16_t format = 0;
  std::uint16_t channels = 0;
  std::uint32_t sample_rate = 0;
  std::uint32_t byte_rate = 0;
  std::uint16_t bits = 0;
  std::uint16_t block_align = 0;
  std::size_t data_offset = 0;
  std::size_t data_size = 0;

  std::size_t offset = 12;
  while (offset < riff_end) {
    if (riff_end - offset < 8U) {
      malformed("truncated chunk header");
    }
    const std::uint32_t chunk_size = read_u32(bytes, offset + 4U);
    const std::uint64_t data_start = static_cast<std::uint64_t>(offset) + 8U;
    const std::uint64_t data_end = data_start + chunk_size;
    if (data_end > riff_end) {
      malformed("chunk exceeds RIFF bounds");
    }
    if (fourcc_equals(bytes, offset, "fmt ")) {
      if (have_format || chunk_size < 16U || chunk_size == 17U) {
        malformed("invalid or duplicate fmt chunk");
      }
      if (chunk_size >= 18U) {
        const std::uint16_t extension_size =
            read_u16(bytes, static_cast<std::size_t>(data_start) + 16U);
        if (static_cast<std::uint64_t>(extension_size) + 18U > chunk_size) {
          malformed("fmt extension exceeds its chunk");
        }
      }
      have_format = true;
      format = read_u16(bytes, static_cast<std::size_t>(data_start));
      channels = read_u16(bytes, static_cast<std::size_t>(data_start) + 2U);
      sample_rate = read_u32(bytes, static_cast<std::size_t>(data_start) + 4U);
      byte_rate = read_u32(bytes, static_cast<std::size_t>(data_start) + 8U);
      block_align = read_u16(bytes, static_cast<std::size_t>(data_start) + 12U);
      bits = read_u16(bytes, static_cast<std::size_t>(data_start) + 14U);
    } else if (fourcc_equals(bytes, offset, "data")) {
      if (have_data) {
        malformed("duplicate data chunk");
      }
      have_data = true;
      data_offset = static_cast<std::size_t>(data_start);
      data_size = chunk_size;
    }
    const std::uint64_t next = data_end + (chunk_size & 1U);
    if (next <= offset || next > riff_end) {
      malformed("invalid chunk advance or missing padding");
    }
    offset = static_cast<std::size_t>(next);
  }
  if (offset != riff_end) {
    malformed("trailing bytes in RIFF chunk");
  }
  if (!have_format || !have_data) {
    malformed("missing fmt or data chunk");
  }
  if (channels != 1 && channels != 2) {
    malformed("only mono and stereo are supported");
  }
  if (sample_rate == 0) {
    malformed("sample rate must be positive");
  }
  const bool pcm16 = format == 1 && bits == 16;
  const bool float32 = format == 3 && bits == 32;
  if (!pcm16 && !float32) {
    malformed("only PCM16 and IEEE-float32 are supported");
  }
  const std::uint16_t expected_align = static_cast<std::uint16_t>(channels * (bits / 8U));
  const std::uint64_t expected_byte_rate =
      static_cast<std::uint64_t>(sample_rate) * expected_align;
  if (block_align != expected_align || byte_rate != expected_byte_rate ||
      data_size % expected_align != 0U || data_size == 0U) {
    malformed("invalid byte rate, block alignment, or data size");
  }

  AudioBuffer result;
  result.sample_rate = sample_rate;
  result.channels = channels;
  result.samples.resize(data_size / (bits / 8U));
  for (std::size_t index = 0; index < result.samples.size(); ++index) {
    const std::size_t sample_offset = data_offset + index * (bits / 8U);
    if (pcm16) {
      const auto raw = static_cast<std::int16_t>(read_u16(bytes, sample_offset));
      result.samples[index] = static_cast<float>(raw) / 32768.0F;
    } else {
      const std::uint32_t raw = read_u32(bytes, sample_offset);
      float value = 0.0F;
      std::memcpy(&value, &raw, sizeof(value));
      if (!std::isfinite(value)) {
        malformed("non-finite float sample");
      }
      result.samples[index] = value;
    }
  }
  result.validate();
  return result;
}

void AudioBuffer::save_wav(const std::filesystem::path& path) const {
  validate();
  if (samples.size() > (std::numeric_limits<std::uint32_t>::max() - 36U) / 2U) {
    throw AudioError("WAV output is too large");
  }
  const auto data_size = static_cast<std::uint32_t>(samples.size() * 2U);
  const std::uint64_t file_size = std::uint64_t{44} + data_size;
  if (file_size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()) ||
      file_size > static_cast<std::uint64_t>(std::numeric_limits<std::streamsize>::max())) {
    throw AudioError("WAV output is too large for this platform");
  }
  Bytes bytes;
  bytes.reserve(static_cast<std::size_t>(file_size));
  append_fourcc(bytes, "RIFF");
  append_u32(bytes, 36U + data_size);
  append_fourcc(bytes, "WAVE");
  append_fourcc(bytes, "fmt ");
  append_u32(bytes, 16U);
  append_u16(bytes, 1U);
  append_u16(bytes, static_cast<std::uint16_t>(channels));
  append_u32(bytes, sample_rate);
  const auto block_align = static_cast<std::uint16_t>(channels * 2U);
  if (sample_rate > std::numeric_limits<std::uint32_t>::max() / block_align) {
    throw AudioError("WAV byte rate exceeds the RIFF field range");
  }
  append_u32(bytes, sample_rate * block_align);
  append_u16(bytes, block_align);
  append_u16(bytes, 16U);
  append_fourcc(bytes, "data");
  append_u32(bytes, data_size);
  for (const float sample : samples) {
    const float clamped = std::clamp(sample, -1.0F, 1.0F);
    const auto scaled = clamped >= 0.0F ? std::lround(clamped * 32767.0F)
                                        : std::lround(clamped * 32768.0F);
    append_u16(bytes, static_cast<std::uint16_t>(static_cast<std::int16_t>(scaled)));
  }

  auto temporary = path;
  temporary += ".tmp";
  try {
    {
      std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
      if (!output) {
        throw AudioError("cannot open temporary WAV file: " + temporary.string());
      }
      output.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
      output.flush();
      if (!output) {
        throw AudioError("cannot write temporary WAV file: " + temporary.string());
      }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
      throw AudioError("cannot replace WAV file '" + path.string() + "': " + error.message());
    }
  } catch (...) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    throw;
  }
}

}  // namespace sakura::audio
