#include "sakura/audio/audio.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "test_framework.hpp"

namespace {

using sakura::audio::AudioBackend;
using sakura::audio::AudioBuffer;
using sakura::audio::AudioDevice;
using sakura::audio::AudioError;
using sakura::audio::AudioMixer;
using sakura::audio::AudioStream;
using sakura::audio::DeviceConfig;
using sakura::audio::Listener;
using sakura::audio::SourceSettings;
using Bytes = std::vector<std::uint8_t>;

bool near(float actual, float expected, float tolerance = 0.0002F) {
  return std::abs(actual - expected) <= tolerance;
}

template <typename Function>
bool audio_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const AudioError&) {
    return true;
  }
  return false;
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

void set_u16(Bytes& bytes, std::size_t offset, std::uint16_t value) {
  bytes[offset] = static_cast<std::uint8_t>(value & 0xFFU);
  bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
}

void set_u32(Bytes& bytes, std::size_t offset, std::uint32_t value) {
  bytes[offset] = static_cast<std::uint8_t>(value & 0xFFU);
  bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
  bytes[offset + 2] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
  bytes[offset + 3] = static_cast<std::uint8_t>((value >> 24U) & 0xFFU);
}

void append_fourcc(Bytes& bytes, const char* value) {
  for (int index = 0; index < 4; ++index) {
    bytes.push_back(static_cast<std::uint8_t>(value[index]));
  }
}

Bytes make_chunk(const char* id, const Bytes& payload, bool add_padding = true) {
  Bytes result;
  append_fourcc(result, id);
  append_u32(result, static_cast<std::uint32_t>(payload.size()));
  result.insert(result.end(), payload.begin(), payload.end());
  if (add_padding && payload.size() % 2U != 0U) {
    result.push_back(0);
  }
  return result;
}

Bytes make_riff(std::initializer_list<Bytes> chunks) {
  Bytes result;
  append_fourcc(result, "RIFF");
  append_u32(result, 0);
  append_fourcc(result, "WAVE");
  for (const auto& chunk : chunks) {
    result.insert(result.end(), chunk.begin(), chunk.end());
  }
  set_u32(result, 4, static_cast<std::uint32_t>(result.size() - 8U));
  return result;
}

Bytes make_fmt(std::uint16_t format, std::uint16_t channels, std::uint32_t sample_rate,
               std::uint16_t bits) {
  Bytes result;
  append_u16(result, format);
  append_u16(result, channels);
  append_u32(result, sample_rate);
  const auto block_align = static_cast<std::uint16_t>(channels * (bits / 8U));
  append_u32(result, sample_rate * block_align);
  append_u16(result, block_align);
  append_u16(result, bits);
  return result;
}

Bytes float_samples(std::initializer_list<float> samples) {
  Bytes result;
  for (const float sample : samples) {
    append_u32(result, std::bit_cast<std::uint32_t>(sample));
  }
  return result;
}

std::filesystem::path fixture_path(const std::string& name) {
  return std::filesystem::current_path() / ("sakura_audio_" + name + ".wav");
}

void write_fixture(const std::filesystem::path& path, const Bytes& bytes) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  SAKURA_CHECK(static_cast<bool>(output));
  output.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
  SAKURA_CHECK(static_cast<bool>(output));
}

void expect_invalid_wav(const Bytes& bytes, const std::string& name) {
  const auto path = fixture_path(name);
  write_fixture(path, bytes);
  const bool rejected = audio_error_from([&] { (void)AudioBuffer::load_wav(path); });
  std::filesystem::remove(path);
  SAKURA_CHECK(rejected);
}

void buffer_generation_and_wav_roundtrip() {
  const auto generated = AudioBuffer::sine(440.0F, 0.01F, 8000, 1, 0.25F);
  SAKURA_CHECK(generated.frame_count() == 80U);
  SAKURA_CHECK(near(generated.samples.front(), 0.0F));
  SAKURA_CHECK(near(generated.duration(), 0.01, 0.0001));

  AudioBuffer stereo;
  stereo.sample_rate = 8000;
  stereo.channels = 2;
  stereo.samples = {0.0F, 0.5F, -0.5F, 1.0F, -1.0F, 0.25F};
  const auto path = fixture_path("roundtrip");
  stereo.save_wav(path);
  const auto loaded = AudioBuffer::load_wav(path);
  std::filesystem::remove(path);
  SAKURA_CHECK(loaded.sample_rate == 8000U);
  SAKURA_CHECK(loaded.channels == 2U);
  SAKURA_CHECK(loaded.frame_count() == 3U);
  SAKURA_CHECK(loaded.samples.size() == stereo.samples.size());
  for (std::size_t i = 0; i < loaded.samples.size(); ++i) {
    SAKURA_CHECK(near(loaded.samples[i], stereo.samples[i], 0.0001F));
  }

  const auto malformed_path = fixture_path("malformed");
  {
    std::ofstream output(malformed_path, std::ios::binary);
    output << "not a wave";
  }
  SAKURA_CHECK(audio_error_from([&] { (void)AudioBuffer::load_wav(malformed_path); }));
  std::filesystem::remove(malformed_path);

  AudioBuffer invalid;
  invalid.channels = 3;
  invalid.samples = {0.0F};
  SAKURA_CHECK(audio_error_from([&] { invalid.validate(); }));
  invalid = AudioBuffer{};
  invalid.sample_rate = 0;
  invalid.samples = {0.0F};
  SAKURA_CHECK(audio_error_from([&] { invalid.validate(); }));
  invalid = AudioBuffer{};
  invalid.channels = 2;
  invalid.samples = {0.0F};
  SAKURA_CHECK(audio_error_from([&] { invalid.validate(); }));
  invalid = AudioBuffer{};
  invalid.samples = {std::numeric_limits<float>::quiet_NaN()};
  SAKURA_CHECK(audio_error_from([&] { invalid.validate(); }));
  SAKURA_CHECK(audio_error_from([] { (void)AudioBuffer::sine(-1.0F); }));
  SAKURA_CHECK(audio_error_from([] { (void)AudioBuffer::sine(440.0F, 0.0F); }));
}

void wav_validation_and_float32() {
  const Bytes pcm_fmt = make_fmt(1, 1, 8000, 16);
  const Bytes pcm_data = {0, 0};
  const Bytes valid_pcm = make_riff({make_chunk("fmt ", pcm_fmt), make_chunk("data ", pcm_data)});

  const Bytes float_fmt = make_fmt(3, 1, 8000, 32);
  const Bytes float_data = float_samples({0.0F, 0.25F, -0.5F, 1.0F});
  const Bytes valid_float =
      make_riff({make_chunk("fmt ", float_fmt), make_chunk("data ", float_data)});
  const auto float_path = fixture_path("float32");
  write_fixture(float_path, valid_float);
  const auto loaded_float = AudioBuffer::load_wav(float_path);
  std::filesystem::remove(float_path);
  SAKURA_CHECK(loaded_float.sample_rate == 8000U);
  SAKURA_CHECK(loaded_float.channels == 1U);
  SAKURA_CHECK(loaded_float.samples.size() == 4U);
  SAKURA_CHECK(near(loaded_float.samples[0], 0.0F));
  SAKURA_CHECK(near(loaded_float.samples[1], 0.25F));
  SAKURA_CHECK(near(loaded_float.samples[2], -0.5F));
  SAKURA_CHECK(near(loaded_float.samples[3], 1.0F));

  // Unknown chunks are allowed, including their required word-alignment byte.
  const Bytes odd_chunk = make_riff({make_chunk("JUNK", Bytes{1, 2, 3}),
                                     make_chunk("fmt ", pcm_fmt),
                                     make_chunk("data ", pcm_data)});
  const auto odd_path = fixture_path("odd_chunk");
  write_fixture(odd_path, odd_chunk);
  SAKURA_CHECK(AudioBuffer::load_wav(odd_path).frame_count() == 1U);
  std::filesystem::remove(odd_path);

  expect_invalid_wav(make_riff({make_chunk("fmt ", pcm_fmt), make_chunk("data ", pcm_data),
                                make_chunk("JUNK", Bytes{1, 2, 3}, false)}),
                     "missing_padding");
  Bytes trailing = valid_pcm;
  trailing.push_back(0);
  set_u32(trailing, 4, static_cast<std::uint32_t>(trailing.size() - 8U));
  expect_invalid_wav(trailing, "trailing_bytes");

  Bytes oversized_data = make_chunk("data ", pcm_data);
  set_u32(oversized_data, 4, 1000);
  expect_invalid_wav(make_riff({make_chunk("fmt ", pcm_fmt), oversized_data}), "oversized_chunk");

  Bytes bad_byte_rate = pcm_fmt;
  set_u32(bad_byte_rate, 8, 1);
  expect_invalid_wav(make_riff({make_chunk("fmt ", bad_byte_rate), make_chunk("data ", pcm_data)}),
                     "byte_rate");
  Bytes bad_align = pcm_fmt;
  set_u16(bad_align, 12, 1);
  expect_invalid_wav(make_riff({make_chunk("fmt ", bad_align), make_chunk("data ", pcm_data)}),
                     "block_align");
  expect_invalid_wav(make_riff({make_chunk("fmt ", pcm_fmt), make_chunk("data ", Bytes{0})}),
                     "partial_frame");

  Bytes short_fmt = pcm_fmt;
  short_fmt.push_back(0);
  expect_invalid_wav(make_riff({make_chunk("fmt ", short_fmt), make_chunk("data ", pcm_data)}),
                     "short_fmt_extension");
  expect_invalid_wav(make_riff({make_chunk("fmt ", float_fmt),
                                make_chunk("data ", float_samples(
                                    {std::numeric_limits<float>::quiet_NaN()}))}),
                     "non_finite_float");
}

void wav_pcm16_extremes_and_clamping() {
  const std::uint16_t pcm_values[] = {0x8000U, 0xFFFFU, 0x7FFFU, 0x0000U};
  Bytes pcm_data;
  for (const std::uint16_t value : pcm_values) {
    append_u16(pcm_data, value);
  }
  const Bytes pcm_wav = make_riff(
      {make_chunk("fmt ", make_fmt(1, 1, 8000, 16)), make_chunk("data ", pcm_data)});
  const auto pcm_path = fixture_path("pcm16_extremes");
  write_fixture(pcm_path, pcm_wav);
  const auto loaded_pcm = AudioBuffer::load_wav(pcm_path);
  std::filesystem::remove(pcm_path);
  SAKURA_CHECK(loaded_pcm.samples.size() == 4U);
  SAKURA_CHECK(near(loaded_pcm.samples[0], -1.0F));
  SAKURA_CHECK(near(loaded_pcm.samples[1], -1.0F / 32768.0F));
  SAKURA_CHECK(near(loaded_pcm.samples[2], 32767.0F / 32768.0F));
  SAKURA_CHECK(near(loaded_pcm.samples[3], 0.0F));

  AudioBuffer clipped;
  clipped.sample_rate = 8000;
  clipped.channels = 1;
  clipped.samples = {-2.0F, -1.0F, -0.5F, 0.0F, 0.5F, 1.0F, 2.0F};
  const auto clipped_path = fixture_path("pcm16_clipping");
  clipped.save_wav(clipped_path);
  const auto loaded_clipped = AudioBuffer::load_wav(clipped_path);
  std::filesystem::remove(clipped_path);
  SAKURA_CHECK(loaded_clipped.samples.size() == clipped.samples.size());
  SAKURA_CHECK(near(loaded_clipped.samples[0], -1.0F));
  SAKURA_CHECK(near(loaded_clipped.samples[1], -1.0F));
  SAKURA_CHECK(near(loaded_clipped.samples[2], -0.5F));
  SAKURA_CHECK(near(loaded_clipped.samples[3], 0.0F));
  SAKURA_CHECK(near(loaded_clipped.samples[4], 0.5F));
  SAKURA_CHECK(near(loaded_clipped.samples[5], 32767.0F / 32768.0F));
  SAKURA_CHECK(near(loaded_clipped.samples[6], 32767.0F / 32768.0F));
}

void mixer_resampling_looping_and_spatialization() {
  AudioMixer resampling(4, 1);
  AudioBuffer ramp;
  ramp.sample_rate = 2;
  ramp.channels = 1;
  ramp.samples = {0.0F, 1.0F};
  const auto ramp_source = resampling.add_source(ramp);
  const auto rendered = resampling.render(4);
  SAKURA_CHECK(rendered.size() == 4U);
  SAKURA_CHECK(near(rendered[0], 0.0F));
  SAKURA_CHECK(near(rendered[1], 0.5F));
  SAKURA_CHECK(near(rendered[2], 1.0F));
  SAKURA_CHECK(near(rendered[3], 1.0F));
  SAKURA_CHECK(!resampling.source_playing(ramp_source));
  SAKURA_CHECK(near(resampling.source_time(ramp_source), 1.0, 0.0001));

  AudioMixer looping(4, 1);
  AudioBuffer loop_buffer;
  loop_buffer.sample_rate = 4;
  loop_buffer.channels = 1;
  loop_buffer.samples = {1.0F, 2.0F};
  SourceSettings loop_settings;
  loop_settings.looping = true;
  const auto loop_source = looping.add_source(loop_buffer, loop_settings);
  const auto looped = looping.render(4);
  SAKURA_CHECK(near(looped[0], 1.0F));
  SAKURA_CHECK(near(looped[1], 2.0F));
  SAKURA_CHECK(near(looped[2], 1.0F));
  SAKURA_CHECK(near(looped[3], 2.0F));
  SAKURA_CHECK(near(looping.source_time(loop_source), 0.0, 0.0001));

  AudioMixer loop_resampling(8, 1);
  const auto loop_resampling_source = loop_resampling.add_source(loop_buffer, loop_settings);
  const auto wrapped = loop_resampling.render(4);
  SAKURA_CHECK(near(wrapped[0], 1.0F));
  SAKURA_CHECK(near(wrapped[1], 1.5F));
  SAKURA_CHECK(near(wrapped[2], 2.0F));
  SAKURA_CHECK(near(wrapped[3], 1.5F));
  SAKURA_CHECK(near(loop_resampling.source_time(loop_resampling_source), 0.0, 0.0001));

  AudioMixer spatial(4, 2);
  AudioBuffer constant;
  constant.sample_rate = 4;
  constant.channels = 1;
  constant.samples = {1.0F, 1.0F, 1.0F, 1.0F};
  SourceSettings spatial_settings;
  spatial_settings.position = glm::vec3(1.0F, 0.0F, 0.0F);
  spatial_settings.rolloff = 0.0F;
  const auto spatial_source = spatial.add_source(constant, spatial_settings);
  const auto right = spatial.render(1);
  SAKURA_CHECK(near(right[0], 0.0F));
  SAKURA_CHECK(near(right[1], 1.0F));
  spatial.set_source_position(spatial_source, glm::vec3(0.0F));
  spatial.set_master_volume(0.5F);
  const auto centered = spatial.render(1);
  SAKURA_CHECK(near(centered[0], 0.353553F, 0.001F));
  SAKURA_CHECK(near(centered[1], 0.353553F, 0.001F));
  spatial.set_master_volume(1.0F);
  SAKURA_CHECK(spatial.remove_source(spatial_source));
  spatial_settings.position = glm::vec3(2.0F, 0.0F, 0.0F);
  spatial_settings.rolloff = 1.0F;
  const auto distance_source = spatial.add_source(constant, spatial_settings);
  const auto distant = spatial.render(1);
  SAKURA_CHECK(near(distant[0], 0.0F));
  SAKURA_CHECK(near(distant[1], 0.5F, 0.001F));
  SAKURA_CHECK(spatial.source_playing(distance_source));
}

void stereo_channels_and_source_lifetime() {
  AudioBuffer stereo;
  stereo.sample_rate = 4;
  stereo.channels = 2;
  stereo.samples = {1.0F, -1.0F, 0.5F, 0.25F, -1.0F, 1.0F, 0.0F, 0.0F};
  const AudioBuffer original = stereo;
  SourceSettings settings;
  settings.looping = true;
  settings.rolloff = 0.0F;

  AudioMixer mono(4, 1);
  const auto mono_source = mono.add_source(stereo, settings);
  stereo.samples[0] = 99.0F;  // The mixer must own a copy of the source buffer.
  const auto mono_rendered = mono.render(4);
  SAKURA_CHECK(mono_rendered.size() == 4U);
  SAKURA_CHECK(near(mono_rendered[0], 0.0F));
  SAKURA_CHECK(near(mono_rendered[1], 0.375F));
  SAKURA_CHECK(near(mono_rendered[2], 0.0F));
  SAKURA_CHECK(near(mono_rendered[3], 0.0F));
  SAKURA_CHECK(mono.source_count() == 1U);
  mono.clear();
  SAKURA_CHECK(mono.source_count() == 0U);
  SAKURA_CHECK(!mono.remove_source(mono_source));

  AudioMixer stereo_output(4, 2);
  SourceSettings right_settings = settings;
  right_settings.position = glm::vec3(1.0F, 0.0F, 0.0F);
  (void)stereo_output.add_source(original, right_settings);
  const auto stereo_rendered = stereo_output.render(4);
  SAKURA_CHECK(stereo_rendered.size() == 8U);
  const float expected_right[] = {-1.0F, 0.25F, 1.0F, 0.0F};
  for (std::size_t frame = 0; frame < 4; ++frame) {
    SAKURA_CHECK(near(stereo_rendered[frame * 2U], 0.0F));
    SAKURA_CHECK(near(stereo_rendered[frame * 2U + 1U], expected_right[frame]));
  }
}

void listener_transforms_and_deterministic_volume() {
  AudioMixer mixer(4, 2);
  AudioBuffer constant;
  constant.sample_rate = 4;
  constant.channels = 1;
  constant.samples = {1.0F, 1.0F, 1.0F, 1.0F};
  SourceSettings settings;
  settings.looping = true;
  settings.position = glm::vec3(1.0F, 0.0F, 0.0F);
  settings.reference_distance = 1.0F;
  settings.max_distance = 100.0F;
  settings.rolloff = 1.0F;
  const auto source = mixer.add_source(constant, settings);

  Listener listener;
  listener.forward = glm::vec3(0.0F, 0.0F, -1.0F);
  listener.up = glm::vec3(0.0F, 1.0F, 0.0F);
  mixer.set_listener(listener);
  const auto right = mixer.render(1);
  SAKURA_CHECK(near(right[0], 0.0F));
  SAKURA_CHECK(near(right[1], 1.0F));

  listener.forward = glm::vec3(2.0F, 0.0F, 0.0F);
  listener.up = glm::vec3(0.0F, 2.0F, 0.0F);
  mixer.set_listener(listener);
  const auto normalized = mixer.listener();
  SAKURA_CHECK(near(normalized.forward.x, 1.0F));
  SAKURA_CHECK(near(normalized.up.y, 1.0F));
  const auto centered = mixer.render(1);
  SAKURA_CHECK(near(centered[0], 0.707107F, 0.001F));
  SAKURA_CHECK(near(centered[1], 0.707107F, 0.001F));

  mixer.set_source_position(source, glm::vec3(2.0F, 0.0F, 0.0F));
  const auto attenuated = mixer.render(1);
  SAKURA_CHECK(near(attenuated[0], 0.353553F, 0.001F));
  SAKURA_CHECK(near(attenuated[1], 0.353553F, 0.001F));
  listener.position = glm::vec3(1.0F, 0.0F, 0.0F);
  mixer.set_listener(listener);
  const auto near_listener = mixer.render(1);
  SAKURA_CHECK(near(near_listener[0], 0.707107F, 0.001F));
  SAKURA_CHECK(near(near_listener[1], 0.707107F, 0.001F));

  mixer.set_source_volume(source, 0.5F);
  mixer.set_master_volume(0.5F);
  const auto gained = mixer.render(1);
  SAKURA_CHECK(near(gained[0], 0.176777F, 0.001F));
  SAKURA_CHECK(near(gained[1], 0.176777F, 0.001F));

  Listener parallel;
  parallel.forward = glm::vec3(0.0F, 0.0F, -1.0F);
  parallel.up = glm::vec3(0.0F, 0.0F, 1.0F);
  SAKURA_CHECK(audio_error_from([&] { mixer.set_listener(parallel); }));

  AudioMixer mix(4, 1);
  SourceSettings first_settings;
  first_settings.volume = 0.5F;
  SourceSettings second_settings;
  second_settings.volume = 0.25F;
  (void)mix.add_source(constant, first_settings);
  (void)mix.add_source(constant, second_settings);
  const auto sum = mix.render(1);
  SAKURA_CHECK(near(sum[0], 0.75F));
  mix.set_master_volume(0.5F);
  const auto scaled_sum = mix.render(1);
  SAKURA_CHECK(near(scaled_sum[0], 0.375F));
}

void mixer_controls_and_validation() {
  SAKURA_CHECK(audio_error_from([] { AudioMixer invalid(0, 1); }));
  SAKURA_CHECK(audio_error_from([] { AudioMixer invalid(4, 3); }));

  AudioMixer mixer(4, 1);
  SAKURA_CHECK(audio_error_from([&] { (void)mixer.add_stream_source(nullptr); }));
  AudioBuffer buffer;
  buffer.sample_rate = 4;
  buffer.channels = 1;
  buffer.samples = {1.0F, 1.0F, 1.0F, 1.0F};
  const auto source = mixer.add_source(buffer);
  mixer.set_source_playing(source, false);
  const auto paused = mixer.render(2);
  SAKURA_CHECK(near(paused[0], 0.0F));
  SAKURA_CHECK(near(paused[1], 0.0F));
  SAKURA_CHECK(near(mixer.source_time(source), 0.0, 0.0001));
  mixer.seek(source, 0.5);
  mixer.set_source_playing(source, true);
  SAKURA_CHECK(near(mixer.source_time(source), 0.5, 0.0001));
  SAKURA_CHECK(audio_error_from([&] { mixer.seek(source, -1.0); }));
  SAKURA_CHECK(audio_error_from([&] { mixer.set_master_volume(2.0F); }));
  SAKURA_CHECK(audio_error_from([&] { mixer.set_source_volume(source, -0.1F); }));
  SAKURA_CHECK(audio_error_from([&] { (void)mixer.render(nullptr, 1, 1); }));
  float output = 0.0F;
  SAKURA_CHECK(audio_error_from([&] { mixer.render(&output, 1, 3); }));
  mixer.render(&output, 0, 1);
  SAKURA_CHECK(near(output, 0.0F));
  SAKURA_CHECK(mixer.remove_source(source));
  SAKURA_CHECK(!mixer.remove_source(source));
  SAKURA_CHECK(audio_error_from([&] { (void)mixer.source_time(source); }));
}

void stream_pcm16_cache_eof_and_controls() {
  const auto path = fixture_path("stream_pcm16");
  AudioBuffer pcm;
  pcm.sample_rate = 4;
  pcm.channels = 1;
  pcm.samples = {-1.0F, -0.5F, 0.0F, 0.5F, 1.0F};
  pcm.save_wav(path);

  {
    AudioStream stream(path, 2);
    SAKURA_CHECK(stream.sample_rate() == 4U);
    SAKURA_CHECK(stream.channels() == 1U);
    SAKURA_CHECK(near(static_cast<float>(stream.duration()), 1.25F));
    SAKURA_CHECK(stream.read_ahead_frames() == 2U);
    SAKURA_CHECK(stream.buffered_frames() == 2U);
    SAKURA_CHECK(!stream.finished());

    float output[8];
    std::fill_n(output, 8, 42.0F);
    const std::size_t count = stream.read(output, 8, 4, 1);
    SAKURA_CHECK(count == 5U);
    const float expected[] = {-1.0F, -0.5F, 0.0F, 0.5F, 1.0F};
    for (std::size_t index = 0; index < 5; ++index) {
      SAKURA_CHECK(near(output[index], expected[index], 0.0001F));
    }
    for (std::size_t index = 5; index < 8; ++index) {
      SAKURA_CHECK(near(output[index], 0.0F));
    }
    SAKURA_CHECK(stream.finished());
    SAKURA_CHECK(near(static_cast<float>(stream.time()), 1.25F));

    std::fill_n(output, 8, 42.0F);
    SAKURA_CHECK(stream.read(output, 8, 4, 1) == 0U);
    for (const float sample : output) {
      SAKURA_CHECK(near(sample, 0.0F));
    }

    stream.seek(0.5);
    SAKURA_CHECK(!stream.finished());
    float two[2] = {};
    SAKURA_CHECK(stream.read(two, 2, 4, 1) == 2U);
    SAKURA_CHECK(near(two[0], 0.0F));
    SAKURA_CHECK(near(two[1], 0.5F, 0.0001F));
    stream.rewind();
    SAKURA_CHECK(near(static_cast<float>(stream.time()), 0.0F));
    SAKURA_CHECK(!stream.finished());
    SAKURA_CHECK(audio_error_from([&] { stream.seek(-1.0); }));
    SAKURA_CHECK(audio_error_from([&] { stream.seek(2.0); }));
    SAKURA_CHECK(audio_error_from([&] { stream.seek(std::numeric_limits<double>::quiet_NaN()); }));
    SAKURA_CHECK(audio_error_from([&] { (void)stream.read(nullptr, 1, 4, 1); }));
    SAKURA_CHECK(audio_error_from([&] { (void)stream.read(output, 1, 0, 1); }));
    SAKURA_CHECK(audio_error_from([&] { (void)stream.read(output, 1, 4, 3); }));
    SAKURA_CHECK(stream.read(nullptr, 0, 4, 1) == 0U);

    stream.set_looping(true);
    stream.seek(stream.duration());
    SAKURA_CHECK(near(static_cast<float>(stream.time()), 0.0F));
    float looped[6] = {};
    SAKURA_CHECK(stream.read(looped, 6, 4, 1) == 6U);
    for (std::size_t index = 0; index < 5; ++index) {
      SAKURA_CHECK(near(looped[index], expected[index], 0.0001F));
    }
    SAKURA_CHECK(near(looped[5], expected[0], 0.0001F));
    SAKURA_CHECK(!stream.finished());
    stream.set_looping(false);
    stream.seek(stream.duration());
    SAKURA_CHECK(stream.finished());
    stream.set_looping(true);
    SAKURA_CHECK(!stream.finished());
    SAKURA_CHECK(near(static_cast<float>(stream.time()), 0.0F));
  }
  std::filesystem::remove(path);

  const auto missing = fixture_path("stream_missing");
  SAKURA_CHECK(audio_error_from([&] { AudioStream stream(missing); }));
  const auto invalid = fixture_path("stream_zero_cache");
  pcm.save_wav(invalid);
  SAKURA_CHECK(audio_error_from([&] { AudioStream stream(invalid, 0); }));
  std::filesystem::remove(invalid);
}

void stream_float_resampling_matches_buffer() {
  const auto path = fixture_path("stream_float32");
  const Bytes wav = make_riff(
      {make_chunk("fmt ", make_fmt(3, 2, 4, 32)),
       make_chunk("data ", float_samples({0.0F, 1.0F, 1.0F, 0.0F, -1.0F, -1.0F}))});
  write_fixture(path, wav);
  const AudioBuffer loaded = AudioBuffer::load_wav(path);

  {
    AudioStream direct(path, 1);  // One native frame per cache chunk.
    direct.set_looping(true);
    float output[12] = {};
    SAKURA_CHECK(direct.read(output, 6, 8, 2) == 6U);
    const float expected[] = {0.0F, 1.0F, 0.5F, 0.5F, 1.0F, 0.0F,
                              0.0F, -0.5F, -1.0F, -1.0F, -0.5F, 0.0F};
    for (std::size_t index = 0; index < 12; ++index) {
      SAKURA_CHECK(near(output[index], expected[index], 0.0002F));
    }

    direct.rewind();
    float mono[3] = {};
    SAKURA_CHECK(direct.read(mono, 3, 4, 1) == 3U);
    SAKURA_CHECK(near(mono[0], 0.5F));
    SAKURA_CHECK(near(mono[1], 0.5F));
    SAKURA_CHECK(near(mono[2], -1.0F));
  }

  {
    SourceSettings looping;
    looping.looping = true;
    AudioMixer buffered_mixer(8, 2);
    (void)buffered_mixer.add_source(loaded, looping);
    const auto expected = buffered_mixer.render(8);
    AudioMixer streamed_mixer(8, 2);
    auto stream = std::make_shared<AudioStream>(path, 1);
    const auto source = streamed_mixer.add_stream_source(stream, looping);
    const auto actual = streamed_mixer.render(8);
    SAKURA_CHECK(actual.size() == expected.size());
    for (std::size_t index = 0; index < actual.size(); ++index) {
      SAKURA_CHECK(near(actual[index], expected[index], 0.0002F));
    }
    SAKURA_CHECK(near(static_cast<float>(streamed_mixer.source_time(source)), 0.25F, 0.0001F));
    SAKURA_CHECK(streamed_mixer.source_playing(source));
  }
  std::filesystem::remove(path);
}

void stream_mixer_null_device_and_errors() {
  const auto path = fixture_path("stream_mixer");
  AudioBuffer pcm;
  pcm.sample_rate = 4;
  pcm.channels = 1;
  pcm.samples = {0.25F, 0.25F, 0.25F, 0.25F};
  pcm.save_wav(path);

  {
    auto stream = std::make_shared<AudioStream>(path, 2);
    AudioMixer mixer(4, 1);
    SourceSettings looping;
    looping.looping = true;
    const auto source = mixer.add_stream_source(stream, looping);
    SAKURA_CHECK(mixer.source_count() == 1U);
    SAKURA_CHECK(stream.use_count() == 2U);

    mixer.set_source_playing(source, false);
    const auto paused = mixer.render(2);
    SAKURA_CHECK(near(paused[0], 0.0F));
    SAKURA_CHECK(near(paused[1], 0.0F));
    SAKURA_CHECK(near(static_cast<float>(mixer.source_time(source)), 0.0F));
    mixer.set_source_playing(source, true);
    const auto rendered = mixer.render(2);
    SAKURA_CHECK(near(rendered[0], 0.25F, 0.0001F));
    SAKURA_CHECK(near(rendered[1], 0.25F, 0.0001F));
    mixer.set_source_looping(source, false);
    mixer.seek(source, 0.25);
    SAKURA_CHECK(near(static_cast<float>(mixer.source_time(source)), 0.25F));

    DeviceConfig config;
    config.backend = AudioBackend::Null;
    config.sample_rate = 4;
    config.channels = 1;
    config.frames_per_buffer = 2;
    AudioDevice device(mixer, config);
    device.start();
    SAKURA_CHECK(device.running());
    for (int attempt = 0;
         attempt < 200 && std::abs(mixer.source_time(source) - 0.25) < 0.000001; ++attempt) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    device.stop();
    SAKURA_CHECK(!device.running());
    SAKURA_CHECK(std::abs(mixer.source_time(source) - 0.25) >= 0.000001);
    SAKURA_CHECK(mixer.remove_source(source));
    SAKURA_CHECK(stream.use_count() == 1U);
  }

  {
    auto stream = std::make_shared<AudioStream>(path, 2);
    AudioMixer mixer(4, 1);
    const auto source = mixer.add_stream_source(stream);
    const auto output = mixer.render(8);
    SAKURA_CHECK(output.size() == 8U);
    for (std::size_t index = 0; index < 4; ++index) {
      SAKURA_CHECK(near(output[index], 0.25F, 0.0001F));
    }
    for (std::size_t index = 4; index < 8; ++index) {
      SAKURA_CHECK(near(output[index], 0.0F));
    }
    SAKURA_CHECK(!mixer.source_playing(source));
    SAKURA_CHECK(near(static_cast<float>(mixer.source_time(source)), 1.0F));
    mixer.set_source_playing(source, true);
    const auto restarted = mixer.render(1);
    SAKURA_CHECK(near(restarted[0], 0.25F, 0.0001F));
    SAKURA_CHECK(mixer.source_playing(source));
  }
  std::filesystem::remove(path);

  const auto truncated_path = fixture_path("stream_truncated");
  const Bytes truncated_wav = make_riff(
      {make_chunk("fmt ", make_fmt(3, 1, 4, 32)),
       make_chunk("data ", float_samples({0.0F, 0.25F, 0.5F, 0.75F}))});
  write_fixture(truncated_path, truncated_wav);
  {
    AudioStream stream(truncated_path, 2);
    std::filesystem::resize_file(truncated_path, 46U);
    float output[2] = {7.0F, 7.0F};
    const double before = stream.time();
    SAKURA_CHECK(audio_error_from([&] { (void)stream.read(output, 2, 4, 1); }));
    SAKURA_CHECK(near(output[0], 0.0F));
    SAKURA_CHECK(near(output[1], 0.0F));
    SAKURA_CHECK(stream.time() == before);
  }
  std::filesystem::remove(truncated_path);

  const auto nonfinite_path = fixture_path("stream_nonfinite");
  const Bytes nonfinite_wav = make_riff(
      {make_chunk("fmt ", make_fmt(3, 1, 4, 32)),
       make_chunk("data ", float_samples({std::numeric_limits<float>::quiet_NaN()}))});
  write_fixture(nonfinite_path, nonfinite_wav);
  {
    AudioStream stream(nonfinite_path, 1);
    float output = 7.0F;
    SAKURA_CHECK(audio_error_from([&] { (void)stream.read(&output, 1, 4, 1); }));
    SAKURA_CHECK(near(output, 0.0F));
    SAKURA_CHECK(near(static_cast<float>(stream.time()), 0.0F));
  }
  std::filesystem::remove(nonfinite_path);
}

void null_device_runs_real_callback() {
  AudioMixer mixer(8000, 2);
  const auto buffer = AudioBuffer::sine(440.0F, 1.0F, 8000, 2, 0.1F);
  SourceSettings loop_settings;
  loop_settings.looping = true;
  const auto source = mixer.add_source(buffer, loop_settings);
  DeviceConfig config;
  config.backend = AudioBackend::Null;
  config.sample_rate = 8000;
  config.channels = 2;
  config.frames_per_buffer = 64;
  AudioDevice device(mixer, config);
  SAKURA_CHECK(device.sample_rate() == 8000U);
  SAKURA_CHECK(device.channels() == 2U);
  SAKURA_CHECK(!device.running());
  device.start();
  SAKURA_CHECK(device.running());
  for (int attempt = 0; attempt < 200 && mixer.source_time(source) <= 0.0; ++attempt) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  device.stop();
  SAKURA_CHECK(mixer.source_time(source) > 0.0);
  SAKURA_CHECK(!device.running());

  const double before_restart = mixer.source_time(source);
  device.start();
  SAKURA_CHECK(device.running());
  for (int attempt = 0; attempt < 200 && mixer.source_time(source) == before_restart; ++attempt) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  device.stop();
  SAKURA_CHECK(mixer.source_time(source) != before_restart);
  SAKURA_CHECK(!device.running());

  DeviceConfig mismatch = config;
  mismatch.sample_rate = 4000;
  SAKURA_CHECK(audio_error_from([&] {
    AudioDevice invalid{mixer, mismatch};
    (void)invalid;
  }));
  mismatch = config;
  mismatch.channels = 1;
  SAKURA_CHECK(audio_error_from([&] {
    AudioDevice invalid{mixer, mismatch};
    (void)invalid;
  }));

  DeviceConfig invalid_backend = config;
  invalid_backend.backend = static_cast<AudioBackend>(99);
  SAKURA_CHECK(audio_error_from([&] {
    AudioDevice invalid{mixer, invalid_backend};
    (void)invalid;
  }));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("audio buffer generation and WAV roundtrip",
                            buffer_generation_and_wav_roundtrip, failures);
  sakura::testing::run_test("audio WAV validation and float32", wav_validation_and_float32,
                            failures);
  sakura::testing::run_test("audio PCM16 extremes and clipping", wav_pcm16_extremes_and_clamping,
                            failures);
  sakura::testing::run_test("audio mixer resampling looping and spatialization",
                            mixer_resampling_looping_and_spatialization, failures);
  sakura::testing::run_test("audio stereo channels and source lifetime",
                            stereo_channels_and_source_lifetime, failures);
  sakura::testing::run_test("audio listener transforms and deterministic volume",
                            listener_transforms_and_deterministic_volume, failures);
  sakura::testing::run_test("audio mixer controls and validation", mixer_controls_and_validation,
                            failures);
  sakura::testing::run_test("audio stream PCM16 cache and EOF", stream_pcm16_cache_eof_and_controls,
                            failures);
  sakura::testing::run_test("audio stream float resampling and mixer parity",
                            stream_float_resampling_matches_buffer, failures);
  sakura::testing::run_test("audio stream mixer null device and errors",
                            stream_mixer_null_device_and_errors, failures);
  sakura::testing::run_test("audio null device callback", null_device_runs_real_callback, failures);
  return failures == 0 ? 0 : 1;
}
