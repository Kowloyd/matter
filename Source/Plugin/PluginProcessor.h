// MATTER — JUCE wrapper around the host-independent MatterSynth core.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Core/MatterSynth.h"
#include "Recording/StateRecorder.h"
#include "VisualState.h"

namespace matter {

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
    ~MatterAudioProcessor() override { stopTimer(); }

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
    static const char* engineKey(int engine) { static const char* k[] = {"matter", "organism", "entropy", "interaction", "morph", "math", "behaviour"}; return k[engine]; }
    static juce::StringArray choicesFor(int engine, const juce::String& name);

    // Global Morph scenes (message thread). Captured values are also saved with the project.
    void captureScene(int scene) { core.requestCapture(scene); }
    void clearScene(int scene) { core.requestClear(scene); }

    // STATE RECORDING: commands from the editor (any non-audio thread), data moved off the
    // audio thread by a 25 Hz timer on the message thread
    StateRecorder& stateRecorder() { return recorder; }
    void drainRecorder() { recorder.drain(); }

    // test / tool access
    MatterSynth& synth() { return core; }
    uint64_t droppedMidiEvents() const { return dropped; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void bindParameters();
    void pushParameters(int numSamples);
    void publishVisualState();

    void timerCallback() override { recorder.drain(); }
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
