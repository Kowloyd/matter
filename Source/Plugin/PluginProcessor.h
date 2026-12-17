// MATTER — JUCE wrapper around the host-independent MatterSynth core.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Core/MatterSynth.h"
#include "Recording/StateRecorder.h"
#include "Presets/FactoryPresets.h"
#include "Presets/StateGenerator.h"
#include <mutex>
#include "VisualState.h"

namespace matter {

class PresetManager;

// One host parameter bound to one engine float.
struct BoundParam {
    std::atomic<float>* source = nullptr;   // APVTS raw value
    float* target = nullptr;                // engine parameter
    bool discrete = false;
    float smoothed = 0;
};

class MatterAudioProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    MatterAudioProcessor();
    ~MatterAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MATTER"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    VisualStateExchange visual;

    // parameter id helpers (shared with the editor)
    static juce::String paramId(int engine, const char* name);
    static const char* engineKey(int engine) { static const char* k[] = {"matter", "organism", "entropy", "interaction", "morph", "math", "behaviour", "output", "fx"}; return k[engine]; }
    static juce::StringArray choicesFor(int engine, const juce::String& name);

    // Global Morph scenes (message thread). Captured values are also saved with the project.
    void captureScene(int scene) { core.requestCapture(scene); }
    void clearScene(int scene) { core.requestClear(scene); }

    // STATE RECORDING: commands from the editor (any non-audio thread), data moved off the
    // audio thread by a 25 Hz timer on the message thread
    StateRecorder& stateRecorder() { return recorder; }
    void drainRecorder() { recorder.drain(); }

    // ---- PRESETS / RANDOM STATE (message thread) ----------------------------------------
    // Everything recalled (presets, random states, mutations, A/B, capture slots, history) goes
    // through recallState(): the audio thread fades the output out (10 ms), applies all values at
    // once without smoothing, then fades back in, so discrete switches never click.
    struct RecallExtras {
        bool scenes = false; bool sceneValid[GlobalMorph::kScenes] {}; Values sceneValues[GlobalMorph::kScenes];
        bool seeds = false; uint64_t seedValues[3] {}; unsigned engineMask = 7u; bool restartMath = false;
        bool cells = false; uint8_t cellValues[256] {};
    };
    const std::vector<ParamDesc>& registry() const { return reg; }
    Values captureValues() const;
    void recallState(const Values& v, const RecallExtras* extras = nullptr);
    void fillScenes(Preset& p) const;               // Global Morph scenes of the current state
    void fillInitialConditions(Preset& p) const;    // engine seeds + ORGANISM cells of the current state
    PresetManager& presetManager() { return *presets; }
    int editorPage = 0;                              // the editor reopens on the page it was closed on
    bool recallInProgress() const { return recallRequested.load() != appliedRecall.load(); }

    // test / tool access
    MatterSynth& synth() { return core; }
    const MatterSynth& synthConst() const { return core; }
    uint64_t droppedMidiEvents() const { return dropped; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void bindParameters();
    void pushParameters(int numSamples);
    void publishVisualState();

    void timerCallback() override { recorder.drain(); }
    // preset / state recall
    std::vector<ParamDesc> reg;
    std::map<std::string, juce::RangedAudioParameter*> paramByKey;
    struct PendingRecall {
        bool scenes = false; bool valid[GlobalMorph::kScenes] {}; float values[GlobalMorph::kScenes][GlobalMorph::kMaxParams] {};
        bool seeds = false; uint64_t seedValues[3] {}; unsigned engineMask = 7u; bool restartMath = false;
        bool cells = false; uint8_t cellValues[256] {};
    } pending;
    std::mutex recallLock;                                   // message thread locks; audio thread only try_locks
    std::atomic<uint32_t> recallRequested {0}, recallCommitted {0}, appliedRecall {0};
    int recallPhase = 0;                                     // 0 idle, 1 fading out, 2 fading in
    float recallGain = 1.0f;
    bool tryApplyRecall();
    void applyRecallFade(float* L, float* R, int n);
    std::unique_ptr<PresetManager> presets;
    MatterSynth core;
    StateRecorder recorder;
    std::vector<BoundParam> bound;
    std::vector<MidiEvent> events;          // preallocated in prepareToPlay
    static constexpr int kChunk = 512;
    double sr = 48000;
    uint64_t dropped = 0;
    float cpuSmoothed = 0, outPeak = 0;
    int samplesSincePublish = 1 << 20;
    float levelHold[3] {};
    bool lastEnabled[3] {true, true, true};

    // global parameters
    std::atomic<float>* pOn[3] {}; std::atomic<float>* pVol[3] {}; std::atomic<float>* pPan[3] {};
    std::atomic<float>* pMute[3] {}; std::atomic<float>* pPoly[3] {}; std::atomic<float>* pChan[3] {};
    std::atomic<float>* pMaster = nullptr; std::atomic<float>* pMpe = nullptr; std::atomic<float>* pBend = nullptr;
    std::atomic<float>* pGovernor = nullptr;
    size_t numEngineParams = 0;                     // bound[0 .. numEngineParams) are morphable engine params
    // scenes restored from a saved state are handed to the audio thread here (no locks, no allocation there)
    struct SceneTransfer { float values[GlobalMorph::kScenes][GlobalMorph::kMaxParams] {}; bool valid[GlobalMorph::kScenes] {}; int count = 0; };
    SceneTransfer pendingScenes;
    std::atomic<bool> scenesPending {false};
    int lastPoly[3] {-1, -1, -1};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MatterAudioProcessor)
};

} // namespace matter
