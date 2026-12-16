# MATTER — experimental generative synthesizer

Three independent polyphonic engines (MATTER · ORGANISM · ENTROPY) on a
framework-independent C++17 DSP core, wrapped as a JUCE plug-in (VST3, AU, Standalone).

## Layout

| Path | Contents |
| --- | --- |
| `Source/Core` | `MatterSynth` (engine host, sample-accurate MIDI, limiter, CPU governor), common utilities |
| `Source/Engines` | `MatterEngine` (modal), `OrganismEngine` (CA + reaction–diffusion), `EntropyEngine` (Lorenz, logistic, Julia, FDN) |
| `Source/Mathematics` | chaotic and generative systems |
| `Source/Interaction` | Interaction Matrix (modulation / event / audio routing) and Global Morph |
| `Source/Plugin` | JUCE processor, editor, look-and-feel, visualizers, lock-free GUI state |
| `Tests` | `proofs.cpp` (50 core tests), `analysis.py` (15 spectral tests), `interaction_tests.cpp` (35 Interaction Matrix / Morph tests) |
| `Tools` | `HostTest` (loads the built VST3 like a DAW, 26 tests), `Snapshot` (renders the GUI to PNG) |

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
python3 Tests/analysis.py Tests/out
build/MatterHostTest_artefacts/Release/MatterHostTest build/MATTER_artefacts/Release/VST3/MATTER.vst3
```
