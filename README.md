# MATTER — experimental generative synthesizer

[![build](https://github.com/Kowloyd/matter/actions/workflows/build.yml/badge.svg)](https://github.com/Kowloyd/matter/actions/workflows/build.yml)

Three independent polyphonic engines (MATTER · ORGANISM · ENTROPY) on a
framework-independent C++17 DSP core, wrapped as a JUCE plug-in (VST3, AU, Standalone).

**Version 1.0.0** — see [CHANGELOG.md](CHANGELOG.md). User manual (Serbian): [docs/UPUTSTVO.md](docs/UPUTSTVO.md).

## Layout

| Path | Contents |
| --- | --- |
| `Source/Core` | `MatterSynth` (engine host, sample-accurate MIDI, limiter, CPU governor), common utilities |
| `Source/Engines` | `MatterEngine` (modal), `OrganismEngine` (CA + reaction–diffusion), `EntropyEngine` (Lorenz, logistic, Julia, FDN) |
| `Source/Mathematics` | chaotic and generative systems |
| `Source/Interaction` | Interaction Matrix (modulation / event / audio routing) and Global Morph |
| `Source/Mathematics/GlobalMathematics.h` | Global Mathematics generator (6 algorithms, 3 control channels + events) |
| `Source/Behaviour` | Behaviour module (REPEAT, DRIFT, MUTATE, COLLISION, BURST, DISSOLVE; DAW sync / free) |
| `Source/Recording` | State Recorder: initial full-state snapshot + sample-stamped inputs, EXACT / REGENERATE playback, loop, pause, capture / recall, freeze, JSON export |
| `Source/Effects` | global effects chain: multiband filter, saturation, distortion, granular, delay, reverb, stereo |
| `Source/Presets` | parameter registry (stable keys), presets + text file format, 28 factory presets, Random State / Mutation generator, history |
| `Source/Plugin` | JUCE processor, editor, look-and-feel, visualizers, lock-free GUI state |
| `Tests` | `proofs.cpp` (50 core tests), `analysis.py` (15 spectral tests), `interaction_tests.cpp` (35 Interaction Matrix / Morph tests), `math_behaviour_tests.cpp` (32 Global Mathematics / Behaviour tests), `recording_tests.cpp` (32 State Recording tests), `visualizer_tests.cpp` (15 visualizer-data tests), `preset_tests.cpp` (30 preset / random / mutation tests), `effects_tests.cpp` (23 effects tests) |
| `Tools` | `HostTest` (loads the built VST3 like a DAW, 28 tests), `Snapshot` (renders the GUI to PNG), `RenderDemo` (offline audio demo of the factory presets) |
| `docs` | `UPUTSTVO.md` — user manual |

## Build

Requires CMake ≥ 3.22 and a JUCE 8 checkout (tested with 8.0.4).

```
git clone --depth 1 --branch 8.0.4 https://github.com/juce-framework/JUCE.git ../JUCE
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DJUCE_DIR=../JUCE
cmake --build build --config Release --target MATTER_VST3 MATTER_Standalone   # + MATTER_AU on macOS
```

macOS Apple Silicon + Intel universal binary: add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`.
Windows: use the Visual Studio 2022 generator (`-G "Visual Studio 17 2022"`).
Linux build hosts without X11-extension / ALSA headers: add `-DMATTER_MINIMAL_LINUX_DEPS=ON`
and export the same `JUCE_USE_*=0` flags in `CXXFLAGS` (juceaide is built in a sub-configure).

## Tests

```
g++ -std=c++17 -O3 -march=native -o build_proofs Tests/proofs.cpp && ./build_proofs Tests/out
g++ -std=c++17 -O3 -march=native -o build_itests Tests/interaction_tests.cpp && ./build_itests Tests/out
g++ -std=c++17 -O3 -march=native -o build_mbtests Tests/math_behaviour_tests.cpp && ./build_mbtests Tests/out
g++ -std=c++17 -O3 -march=native -o build_rtests Tests/recording_tests.cpp && ./build_rtests Tests/out/recording_results.tsv
g++ -std=c++17 -O3 -march=native -o build_vtests Tests/visualizer_tests.cpp && ./build_vtests Tests/out/visualizer_results.tsv
g++ -std=c++17 -O3 -march=native -o build_ptests Tests/preset_tests.cpp && ./build_ptests Tests/out/preset_results.tsv
g++ -std=c++17 -O3 -march=native -o build_ftests Tests/effects_tests.cpp && ./build_ftests Tests/out/effects_results.tsv
python3 Tests/analysis.py Tests/out
build/MatterHostTest_artefacts/Release/MatterHostTest build/MATTER_artefacts/Release/VST3/MATTER.vst3
```

## State recording

The core is deterministic and independent of the host's block size, so a recording is the
complete system state at the first sample plus every input with its exact sample position:
MIDI per engine, effective parameter values after Global Morph, routing / mathematics /
behaviour parameters, mixer, host transport, CPU-governor decisions, FREEZE, and each engine's
incoming modulation, events and routed audio. Observations (CA matrix, reaction–diffusion field,
Lorenz / logistic / Julia state, Global Mathematics, Behaviour, Morph, route modulation, voices)
are logged at ~94 Hz for export and display.

* **EXACT** restores the snapshot and replays every input: the output is bit-identical to the
  recording, for any host buffer size (tested at plugin level as well).
* **REGENERATE** starts from the recorded seeds and initial parameters and replays only MIDI,
  parameters, mixer and transport; generative events, chaos and interactions evolve again.
* One engine can be recorded and played back while the other two keep playing live.
* The audio thread never allocates or blocks: snapshot memory is reserved in `prepareToPlay`,
  records go through lock-free rings and are collected by a message-thread timer.

## Visualizers

The VISUALIZER page shows three independent engine views and a combined overview, all drawn
from state the audio thread publishes (lock-free, at most ~60 times per second, 14 kB):

* **MATTER** — modes at their actual frequencies with the undeformed position (tension
  deformation), resonance waterfall, energy flow between coupled modes, excitation and energy.
* **ORGANISM** — CA matrix over the reaction–diffusion field with each event at its cell
  (category colour), population per state, pulse density and row shift (movement).
* **ENTROPY** — Lorenz attractor (x–z, depth = y), cross-PM oscillator ring, feedback-network
  activity, logistic orbit and Julia escape.
* **COMBINED** — engines, routes (width = modulation, particles = routed events, dashed = audio),
  Global Mathematics and Behaviour, plus a synchronised timeline of all three engines.

The visual fields are written by the DSP but never read by it (tested: scrambling them leaves
the audio bit-identical).

## Presets, Random State, Mutation

* **Libraries:** GLOBAL, MATTER, ORGANISM, ENTROPY; factory (16 global + 4 per engine, read-only)
  and user presets (`<user app data>/MATTER/Presets/<kind>/*.matterpreset`, plain text). Load,
  save, rename, delete; previous / next in the master column.
* A **global preset** stores every parameter, Morph scenes, the engines' seeds and ORGANISM's cell
  pattern, so the generative evolution after a recall repeats. Unknown keys are ignored and
  missing ones fall back to defaults, so presets survive new parameters. Factory presets are
  gain-staged to peak about -3 dBFS before the output limiter.
* **Recall without glitches:** the output fades out over 10 ms, every value is applied at once
  (no half-smoothed discrete switches), then it fades back in.
* **RANDOM STATE / MUTATE** use musical rules per parameter, plus relationships between
  parameters (e.g. release follows damping, chaos + feedback + turbulence is limited, at most
  three event routes, Behaviour always has a target). The same seed gives the same result.
  FREEZE keeps chosen systems as they are; mutation intensity 0–100 %; RESET; four capture
  slots; A/B; a mutation history with undo / redo / jump.

## Effects

Global chain after the engine mix: MULTIBAND FILTER (3 bands, Linkwitz-Riley 24 dB, flat at
0 dB) -> SATURATION (ADAA tanh, tone tilt) -> DISTORTION (CLIP / FOLD / DIODE, ADAA) -> GRANULAR
(32 grains, pitch, scatter, spread) -> DELAY (free / tempo-synced, damping, ping-pong) -> REVERB
(8-line FDN, RT60 0.3-20 s, damping, modulation, pre-delay) -> STEREO (width, Haas, bass mono,
balance) -> FX OUTPUT -> master gain and limiter.

* Gain staging: SATURATION and DISTORTION have automatic make-up gain (the level stays the same
  while DRIVE changes); granular output is normalised to grain overlap.
* Protection: feedback is capped at 0.95, loops are tanh-bounded and DC-blocked, and the reverb
  gains are derived from RT60 with orthogonal mixing, so the loops cannot run away. A
  non-finite value clears the effect states.
* All effects OFF is an exact bypass. The effects are block-size independent and part of the
  state recording (EXACT playback stays bit-identical).

## Pages

MAIN (whole instrument at a glance; click a panel to open it) · ENGINES · INTERACTION ·
MATHEMATICS · BEHAVIOUR · VISUALIZER · EFFECTS · RECORDER · PRESETS. The master column (level,
CPU gauge, CPU guard, MPE, bend range, preset strip, zoom 50–150 %) is visible on every page;
the editor reopens on the page it was closed on and knobs show their value while dragged.

## Continuous integration

`.github/workflows/build.yml` builds and validates on every push:

| Platform | Builds | Validation |
| --- | --- | --- |
| macOS 15 (universal arm64 + x86_64) | AU, VST3, Standalone | ctest, hosted VST3 test, GUI snapshot checks, `auval -strict`, pluginval (AU + VST3, strictness 5) |
| Windows (MSVC 2022, x64) | VST3, Standalone | ctest, hosted VST3 test, GUI snapshot checks, pluginval (VST3) |
| Linux (Ubuntu 24.04) | VST3, Standalone | ctest, spectral analysis, hosted VST3 test, GUI snapshot checks, pluginval (VST3) |

Packages (zip per platform) and reports (logs, screenshots of every page, result tables) are
attached to each run. A tag `v*` publishes the packages as a GitHub release. The plug-ins are
ad-hoc signed on macOS; notarised distribution needs a Developer ID (not part of the CI).
To build one platform only, put `[windows]`, `[macos]` or `[linux]` in the commit message, or pick
the platform under Actions → build → Run workflow (tags always build all three).
CPU-time limits in the tests are multiplied by `MATTER_CPU_TOLERANCE` (3 on CI machines).
Logic Pro validation is manual: copy `MATTER.component` to `~/Library/Audio/Plug-Ins/Components`,
then rescan in Logic's Plug-in Manager.

With CMake the test suites also run as `ctest --test-dir build -C Release`.
