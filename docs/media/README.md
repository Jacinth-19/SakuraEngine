# Project media

## Audio mixer output

- `audio-waveform.png` is the static preview used by the README.
- `audio-waveform.svg` is the editable vector source for that preview.

Both images visualize actual samples produced by `AudioBuffer::sine` and
`AudioMixer::render`: a 440 Hz sine at 8 kHz for 250 ms, rendered as stereo with
the source positioned left, center, and right and with distance rolloff disabled.
The images are static generated-output visualizations, not screenshots, audio
recordings, playable examples, or validation of audible hardware playback.
