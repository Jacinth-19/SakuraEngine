# Audio guidelines

## Current scope

`SakuraAudio` provides interleaved floating-point PCM buffers, pull-based
incremental WAV streams, mono and stereo sources, linear resampling, looping,
source and master gain, distance attenuation, listener-oriented panning, strict
RIFF/WAV input, PCM16 WAV output, and a miniaudio callback playback device.
The public headers use standard C++ and GLM types; miniaudio types are private
to the implementation.

`SakuraAudioScene` is a separate explicit bridge for declarative Scene audio
components. It does not make `SakuraAudio` depend on Scene or miniaudio types
leak into Scene serialization.

The implementation does **not** provide audio editor integration, a playable
audio example, an asset resolver, or validation of audible hardware playback.
Automated device tests use miniaudio's explicit null backend and verify real
callbacks, not speakers or other physical output devices.

## Buffers and WAV I/O

`AudioBuffer` stores interleaved `float` samples. Buffers must have a positive
sample rate, one or two channels, complete frames, at least one frame, and only
finite samples. `AudioBuffer::sine` generates mono or stereo PCM and rounds the
requested duration to the nearest frame.

`AudioBuffer::load_wav` accepts:

- RIFF/WAVE format 1 (PCM), 16 bits per sample; and
- RIFF/WAVE format 3 (IEEE float), 32 bits per sample.

Only mono and stereo are accepted. The loader validates the declared RIFF
bounds, chunk headers and word-alignment padding, `fmt ` and `data` chunks,
sample rate, byte rate, block alignment, complete data frames, and finite float
samples. Unsupported formats and malformed or duplicate chunks produce
`AudioError` rather than being silently ignored.

`AudioBuffer::save_wav` always writes PCM16. Samples are clamped to `[-1, 1]`
before conversion. Saving uses a temporary file followed by a rename so a failed
write does not leave a partially written destination file.

## Incremental WAV streams

`AudioStream` opens a WAV without loading its complete sample data. Its native
frame cache is bounded by `min(read_ahead_frames, native_frame_count)`; the
byte cache and converted float cache hold only that chunk. `read_ahead_frames`
must be positive. `buffered_frames()` reports the cache capacity, not the
number of frames already read.

`AudioStream::read` writes interleaved float PCM at the requested output sample
rate and mono/stereo channel count. It accepts the same PCM16 and IEEE-float32
mono/stereo formats as `AudioBuffer::load_wav`, performs linear resampling and
loop-boundary interpolation, and zero-fills the output before reading. The
return value is the number of frames containing source samples; the remaining
frames stay zero at non-looping EOF. `seek` accepts finite times in
`[0, duration]` (a looping seek to duration wraps to zero), `rewind` returns to
the start, and `finished` reports non-looping completion. Calls sharing a
stream must be externally synchronized.

Malformed headers, unsupported formats, open/read failures, and non-finite
float samples produce `AudioError`. A failed read zeroes the requested output
and restores the stream clock; a file changed or truncated after construction
is not silently reloaded. Direct stream use does not require a playback device.

`AudioMixer::add_stream_source` accepts a `std::shared_ptr<AudioStream>` and
shares its ownership. The mixer serializes streamed reads with its own mutex;
callers must not concurrently call stream methods directly while the mixer is
using the stream. `set_source_settings` updates volume, looping, position, and
distance/rolloff settings for either buffered or streamed sources.

## Mixer and spatialization

`AudioMixer` copies each buffer when `add_source` is called. Source IDs remain
invalid after removal. Playback can be paused, resumed, seeked, looped, and
stopped at the end of a non-looping buffer. Resampling uses linear interpolation
in source time; looping interpolation wraps from the last frame to the first.
Rendered output is interleaved float PCM and is not clamped. Callers can apply a
limiter if their output path needs one.

Source and master volume are finite values in `[0, 1]`. Distance attenuation is
full inside `reference_distance`, follows the configured rolloff beyond it, and
reaches zero at `max_distance`. A zero rolloff disables distance falloff before
that cutoff. Listener forward/up vectors are normalized and made orthogonal;
panning uses the listener's right vector, `cross(forward, up)`.

Mixer state and playback clocks are protected by a mutex. Sources are mixed in
increasing source-ID order for deterministic floating-point accumulation. The
mutex and other mixer operations are not a lock-free real-time guarantee.

## Scene synchronization bridge

`scene::AudioSource` stores a `clip_path`, looping/playing flags, volume, and
reference/max distance and rolloff values. `scene::AudioListener` is an active
marker; its position, forward, and up vectors come from the entity's real
`Transform`. Bound sources and active listeners require a `Transform`, and the
bridge supports one active listener. With no active listener it resets the
mixer listener to the default pose.

`audio::SceneAudioSync::update` binds new sources as `AudioStream` instances,
removes stale bindings, applies Transform and settings changes, and preserves
full EnTT identifiers so recycled entities cannot collide with old bindings.
It writes the mixer's resulting playing state back to `AudioSource::playing`;
`update` itself does not render audio. The mixer must outlive the bridge, and
the bridge/Scene require external synchronization during concurrent mutation.

Scene JSON contains only declarative clip paths and settings, never stream
handles, mixer source IDs, or transient playback clocks. Relative clip paths
are passed to `AudioStream` verbatim and currently resolve against the process
working directory until an asset resolver is introduced. This bridge is not an
editor integration or a hardware-playback test.

## Playback devices

`DeviceConfig` must specify the same sample rate and channel count as the mixer.
`frames_per_buffer == 0` lets miniaudio choose the period size.

- `AudioBackend::Default` enumerates enabled platform miniaudio backends,
  excluding null and unconfigured custom backends, and attempts to initialize
  one. It throws if no hardware backend can be initialized; it does not silently
  substitute the null backend.
- `AudioBackend::Null` explicitly selects miniaudio's null backend. It is useful
  for deterministic headless callback tests, but it is not physical playback.

The device callback requests interleaved `float` PCM and converts callback
exceptions into silent output rather than allowing exceptions to cross the C
callback boundary. `AudioDevice` owns the miniaudio device. The mixer must
outlive the device: destroy the device before destroying its mixer.

See `tests/unit/audio_tests.cpp` for WAV fixtures, PCM16 extrema and clipping,
bounded stream reads, float conversion, resampling/loop/seek/EOF behavior,
stream error handling, buffered/streamed mixer parity, stereo/channel
conversion, mixer/spatialization checks, validation, device restart, and real
null-device callbacks for buffered and streamed sources. See
`tests/integration/audio_scene_integration_tests.cpp` for Scene binding,
Transform/listener synchronization, EOF write-back, serialization, and recycled
entity IDs. Hardware playback and platform-specific backend behavior still
require validation on a machine with audio hardware.

The README includes a static waveform preview generated from actual mixer
output. Its provenance and limitations are recorded in `docs/media/README.md`;
it is not a screenshot, playable example, or hardware-playback test.
