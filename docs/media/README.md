# Project media

## Audio mixer output

- `audio-waveform.png` is the static preview used by the README.
- `audio-waveform.svg` is the editable vector source for that preview.

Both images visualize actual samples produced by `AudioBuffer::sine` and
`AudioMixer::render`: a 440 Hz sine at 8 kHz for 250 ms, rendered as stereo with
the source positioned left, center, and right and with distance rolloff disabled.
The images are static generated-output visualizations, not screenshots, audio
recordings, playable examples, or validation of audible hardware playback.

## IllusionRP-inspired CPU rendering

- `illusion-raster.png` is a 256×256 capture from
  `sakura_illusion_renderer_demo`, using the native skin/hair/fabric material
  paths, weighted blended OIT, bloom, and Gran-Turismo tone mapping.
- `illusion-path.png` is a 128×128 deterministic CPU path-traced capture from
  the same demo with four samples per pixel and three bounces.

Both are generated software-renderer output, not Unity screenshots, editor
screenshots, GPU captures, or hardware-validation results. Reproduce them with:

```sh
./build/examples/sakura_illusion_renderer_demo /tmp/illusion-raster.ppm /tmp/illusion-path.ppm
convert /tmp/illusion-raster.ppm docs/media/illusion-raster.png
convert /tmp/illusion-path.ppm docs/media/illusion-path.png
```
