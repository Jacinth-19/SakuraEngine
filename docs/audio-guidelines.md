# Audio guidelines

## Current scope

`SakuraAudio` is an initial, self-contained audio slice. It provides interleaved
floating-point PCM buffers, mono and stereo sources, linear resampling, looping,
source and master gain, distance attenuation, listener-oriented panning, strict
RIFF/WAV input, PCM16 WAV output, and a miniaudio callback playback device.
The public header uses standard C++ and GLM types; miniaudio types are private
to the implementation.

The slice does **not** provide audio streaming, scene or editor integration,
a playable audio example, or validation of audible hardware playback. The
automated device test uses miniaudio's explicit null backend and verifies a real
callback, not a speaker or other physical output device.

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
stereo/channel conversion, mixer/spatialization checks, validation, device
restart, and the null-device callback test. Hardware playback and
platform-specific backend behavior still require validation on a machine with
audio hardware.

The README includes a static waveform preview generated from actual mixer
output. Its provenance and limitations are recorded in `docs/media/README.md`;
it is not a screenshot, playable example, or hardware-playback test.
