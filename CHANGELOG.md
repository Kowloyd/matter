# Changelog

## 1.0.0 — 2026-12-23

First complete release of MATTER (all nine phases of the specification).

### Instrument
- Three polyphonic engines on a framework-independent C++17 core: MATTER (modal materials),
  ORGANISM (cellular automata + reaction–diffusion), ENTROPY (Lorenz / logistic / Julia + FDN).
- Interaction Matrix (6 directions × modulation / event / audio) and Global Morph (4 scenes).
- Global Mathematics (6 algorithms) and Behaviour (6 behaviours, DAW sync or free).
- State Recorder: EXACT (bit-identical) and REGENERATE playback, loop, pause, capture / recall,
  freeze, JSON export.
- Visualizers for every engine plus a combined overview.
- 28 factory presets (16 global with their own master-effect settings, 4 per engine),
  Random State, Mutation, A/B, 64-step history, glitch-free recall.
- Master effects: multiband filter, saturation, distortion, granular, delay, reverb, stereo,
  output with limiter.
- Nine-page GUI (MAIN, ENGINES, INTERACTION, MATHEMATICS, BEHAVIOUR, VISUALIZER, EFFECTS,
  RECORDER, PRESETS).
- VST3, AU and Standalone; CI on macOS (universal), Windows and Linux with auval and pluginval.

### Changes since the last CI-built revision
- ENTROPY: the per-voice 10 Hz DC blocker is replaced by a 2-pole high-pass that follows the
  note (0.45 × f0, 20–80 Hz). Sub-60 Hz rumble in the chaotic presets drops by 10–13 dB while
  period-doubling sub-harmonics (f0 / 2) are kept.
- Global factory presets now carry master-effect settings (reverb, delay, stereo, filter,
  saturation, granular as voiced).
- Fixed effect keys in the demo renderer (`fx_filter_lowxover` / `highxover` were miscased and
  ignored).
- Warning cleanup: shadowed locals in the reverb, preset parser and editor; misleading
  indentation in tests.
- Added `Tools/RenderDemo.cpp` (offline demo through the DSP core), `docs/UPUTSTVO.md`
  (user manual in Serbian) and this changelog.
