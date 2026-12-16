// MATTER — host-independent processor: three engines, sample-accurate MIDI
// dispatch, per-engine ON/OFF / volume / pan / mute / MIDI channel filter,
// master output protection. A JUCE AudioProcessor (or any other host wrapper)
// only has to translate its buffers and MIDI into process() calls.
#pragma once
#include "Common.h"
#include "../Engines/MatterEngine.h"
#include "../Engines/OrganismEngine.h"
#include "../Engines/EntropyEngine.h"
#include "../Interaction/InteractionMatrix.h"
#include <atomic>
#include <vector>
#include <chrono>

namespace matter {

struct EngineSlot {
    EngineBase* engine = nullptr;
    bool enabled = true, mute = false;
    float volume = 1.0f, pan = 0.5f;
    int midiChannel = -1;           // -1 = omni
    Smoothed gain;                  // click-free ON/OFF and volume changes
    std::vector<float> busL, busR;  // per-engine bus (allocated in prepare)
    DCBlocker dcL, dcR;             // removes any DC/sub-sonic content from the engine output
    int userVoiceLimit = kMaxVoices;
    float peak = 0;
};

class MatterSynth {
public:
    MatterEngine matterE;
    OrganismEngine organismE;
    EntropyEngine entropyE;
    std::array<EngineSlot, 3> slots;
    float masterGain = 0.8f;
    // CPU monitor
    double lastLoad = 0, peakLoad = 0;

    InteractionMatrix interaction;
    GlobalMorph morph;
    static constexpr int kFrame = 64;          // control frame: interaction / morph update period

    MatterSynth() {
        slots[0].engine = &matterE; slots[1].engine = &organismE; slots[2].engine = &entropyE;
        // flattened engine parameter list (morph / host management)
        auto add = [&](auto& list) { for (int i = 0; i < list.count; ++i) { paramPtr[numParams] = &list.items[i]; discrete[numParams] = list.items[i].discrete; ++numParams; } };
        add(matterE.params); add(organismE.params); add(entropyE.params);
    }

    // ---- managed parameters: host writes base values, the synth applies Global Morph ----
    bool managedParams = false;
    int engineParamCount() const { return numParams; }
    const ParamInfo& engineParam(int i) const { return *paramPtr[i]; }
    void setBase(int i, float v) { if (i >= 0 && i < numParams) base[i] = v; }
    void requestCapture(int scene) { captureRequest.store(scene); }       // any thread
    void requestClear(int scene) { clearRequest.store(scene); }
    bool audioInjected(int engine) const { return injActive[engine]; }
    // write morph(base) into the engines immediately (prepare / state restore)
    void applyParamsNow() {
        if (!managedParams) return;
        morph.apply(base, morphed, discrete, numParams);
        for (int i = 0; i < numParams; ++i) *paramPtr[i]->value = morphed[i];
    }

    void prepare(float sampleRate, int maxBlock) {
        sr = sampleRate;
        for (auto& s : slots) {
            s.engine->prepare(sampleRate, maxBlock);
            s.busL.assign((size_t) maxBlock, 0.0f); s.busR.assign((size_t) maxBlock, 0.0f);
            s.dcL.setup(sampleRate); s.dcR.setup(sampleRate); s.dcL.reset(); s.dcR.reset();
            s.gain.setTime(0.01f, sampleRate); s.gain.reset(s.enabled && !s.mute ? s.volume : 0.0f);
        }
        limEnv = 1.0f;
        limRelease = std::exp(-1.0f / (0.08f * sampleRate));
        loadEma = 0; governorHold = 0; governorSteps = 0; accUs = 0; accSamples = 0; lastLoad = 0; peakLoad = 0;
        interaction.prepare(sampleRate / (float) kFrame);
        framePos = 0;
        for (int e = 0; e < 3; ++e) { std::fill_n(prevFrame[e], kFrame, 0.0f); std::fill_n(curFrame[e], kFrame, 0.0f); std::fill_n(injFrame[e], kFrame, 0.0f); }
        if (!managedParams) for (int i = 0; i < numParams; ++i) base[i] = *paramPtr[i]->value;
    }
    void setSeed(uint64_t seed) { for (int i = 0; i < 3; ++i) slots[i].engine->setSeed(seed * 3 + (uint64_t) i); }
    void reset() {
        for (auto& s : slots) { s.engine->reset(); s.engine->io = EngineIO {}; }
        interaction.reset(); framePos = 0;
        for (int e = 0; e < 3; ++e) { std::fill_n(prevFrame[e], kFrame, 0.0f); std::fill_n(curFrame[e], kFrame, 0.0f); }
    }
    void setTransport(double bpm, double ppq, bool playing) { for (auto& s : slots) s.engine->setTransport(bpm, ppq, playing); }

    // events must be sorted by sampleOffset; L/R are overwritten.
    void process(float* L, float* R, int n, const MidiEvent* events, int numEvents) {
        const auto t0 = std::chrono::steady_clock::now();
        for (auto& s : slots) { std::fill_n(s.busL.data(), n, 0.0f); std::fill_n(s.busR.data(), n, 0.0f); }
        if (const int c = captureRequest.exchange(-1); c >= 0) morph.capture(c, base, numParams);
        if (const int c = clearRequest.exchange(-1); c >= 0) morph.clear(c);
        int pos = 0, e = 0;
        while (pos < n) {
            if (framePos == 0) beginFrame();
            while (e < numEvents && events[e].sampleOffset <= pos) { dispatch(events[e]); ++e; }
            int next = std::min(n, pos + (kFrame - framePos));
            if (e < numEvents) next = std::min(next, std::max(events[e].sampleOffset, pos + 1));
            const int len = next - pos;
            for (int k = 0; k < 3; ++k) {
                auto& s = slots[k];
                const bool audible = s.enabled || s.gain.cur > 1e-5f;  // disabled engine fades out, then stops
                s.engine->io.audioIn = injActive[k] ? injFrame[k] + framePos : nullptr;
                if (audible) s.engine->process(s.busL.data() + pos, s.busR.data() + pos, len);
                s.engine->io.audioIn = nullptr;
                for (int i = 0; i < len; ++i) curFrame[k][framePos + i] = 0.5f * (s.busL[pos + i] + s.busR[pos + i]);
            }
            framePos += len; pos = next;
            if (framePos >= kFrame) endFrame();
        }
        while (e < numEvents) dispatch(events[e++]);
        // mix + per-engine gain/pan
        for (int i = 0; i < n; ++i) { L[i] = 0; R[i] = 0; }
        for (auto& s : slots) {
            const float target = (s.enabled && !s.mute) ? s.volume : 0.0f;
            const float pl = std::sqrt(2.0f * (1.0f - s.pan)), pr = std::sqrt(2.0f * s.pan);
            float pk = 0;
            for (int i = 0; i < n; ++i) {
                const float g = s.gain.next(target);
                const float l = s.dcL.process(s.busL[i]) * g * std::min(1.0f, pl), r = s.dcR.process(s.busR[i]) * g * std::min(1.0f, pr);
                L[i] += l; R[i] += r; pk = std::max(pk, std::max(std::fabs(l), std::fabs(r)));
            }
            s.peak = pk;
        }
        // master: gain, peak limiter (-1 dBFS ceiling, instant attack, 80 ms release), NaN guard
        const float ceiling = 0.891f;
        for (int i = 0; i < n; ++i) {
            float l = L[i] * masterGain, r = R[i] * masterGain;
            if (!std::isfinite(l) || !std::isfinite(r)) { l = r = 0; ++nanEvents; }
            const float pk = std::max(std::fabs(l), std::fabs(r));
            const float need = pk > ceiling ? ceiling / pk : 1.0f;
            limEnv = need < limEnv ? need : need + (limEnv - need) * limRelease;
            L[i] = l * limEnv; R[i] = r * limEnv;
        }
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        // load is measured over windows of >= 10 ms of audio, so tiny host blocks
        // (where call overhead dominates) cannot fake an overload
        accUs += us; accSamples += n;
        if (accSamples >= (long) (0.01f * sr)) {
            lastLoad = accUs / (1e6 * (double) accSamples / sr);
            peakLoad = std::max(peakLoad, lastLoad);
            governCpu((int) accSamples);
            accUs = 0; accSamples = 0;
        }
    }

    // ---- CPU governor -------------------------------------------------------------
    // Smoothed load (fraction of real time). Above 'target' the polyphony of every engine is
    // reduced step by step (quietest/oldest voices are released, never cut); below
    // 'recover' it grows back to the user's limit. Disabled by default in tests that measure
    // raw cost.
    bool governorEnabled = false;
    float governorTarget = 0.70f, governorRecover = 0.45f;
    double loadEma = 0;
    int governorSteps = 0;
    void setUserVoiceLimit(int engine, int n) { slots[engine].userVoiceLimit = n; slots[engine].engine->setVoiceLimit(n); }

    // Switching an engine off releases its notes so nothing can hang when it is switched on again.
    void setEnabled(int i, bool on) {
        if (slots[i].enabled && !on) { MidiEvent off; off.type = MidiType::AllNotesOff; slots[i].engine->handleMidi(off); }
        slots[i].enabled = on;
    }
    const float* engineBusL(int i) const { return slots[i].busL.data(); }
    const float* engineBusR(int i) const { return slots[i].busR.data(); }
    uint64_t nanEvents = 0;

private:
    float sr = 48000, limEnv = 1.0f, limRelease = 0.9999f;
    // ---- control frames ---------------------------------------------------------------
    std::array<ParamInfo*, GlobalMorph::kMaxParams> paramPtr {};
    bool discrete[GlobalMorph::kMaxParams] {};
    float base[GlobalMorph::kMaxParams] {}, morphed[GlobalMorph::kMaxParams] {};
    int numParams = 0;
    std::atomic<int> captureRequest {-1}, clearRequest {-1};
    float prevFrame[3][kFrame] {}, curFrame[3][kFrame] {}, injFrame[3][kFrame] {};
    bool injActive[3] {};
    int framePos = 0;

    void beginFrame() {
        // Global Morph over the host's base values
        if (managedParams) {
            morph.apply(base, morphed, discrete, numParams);
            for (int i = 0; i < numParams; ++i) *paramPtr[i]->value = morphed[i];
        }
        float srcOut[3], modIn[3][3] {};
        int evIn[3], trig[3] {};
        float strIn[3], strOut[3] {};
        for (int k = 0; k < 3; ++k) {
            auto& io = slots[k].engine->io;
            srcOut[k] = io.modOut; evIn[k] = io.eventsOut; strIn[k] = io.eventStrength;
            io.eventsOut = 0; io.eventStrength = 0;
        }
        interaction.modulate(srcOut, modIn);
        interaction.routeEvents(evIn, strIn, trig, strOut);
        for (int k = 0; k < 3; ++k) {
            auto& io = slots[k].engine->io;
            for (int d = 0; d < 3; ++d) io.mod[d] = clampf(modIn[k][d], -1.0f, 1.0f);
            if (trig[k] > 0) { io.triggers = std::min(8, io.triggers + trig[k]); io.triggerStrength = strOut[k]; }
        }
        const float* prev[3] = {prevFrame[0], prevFrame[1], prevFrame[2]};
        float* inj[3] = {injFrame[0], injFrame[1], injFrame[2]};
        interaction.routeAudio(prev, inj, kFrame, injActive);
    }
    void endFrame() {
        float pk[3];
        for (int k = 0; k < 3; ++k) {
            float m = 0; bool finite = true;
            for (int i = 0; i < kFrame; ++i) { const float v = curFrame[k][i]; finite &= std::isfinite(v); m = std::max(m, std::fabs(v)); prevFrame[k][i] = finite ? v : 0.0f; }
            pk[k] = finite ? m : 1e9f;
        }
        interaction.monitor(pk);
        framePos = 0;
    }

    long governorHold = 0;   // samples
    double accUs = 0; long accSamples = 0;
    void governCpu(int n) {
        loadEma = 0.9 * loadEma + 0.1 * lastLoad;
        if (!governorEnabled) return;
        if (governorHold > 0) { governorHold -= n; return; }
        if (loadEma > governorTarget) {
            // shed ~1/8 of the polyphony, then wait until the released voices have faded
            for (auto& s : slots) { const int l = s.engine->voiceLimit(); if (l > 4) s.engine->setVoiceLimit(l - std::max(1, l / 8)); }
            ++governorSteps; governorHold = (long) (0.35f * sr);
        } else if (loadEma < governorRecover) {
            for (auto& s : slots) { const int l = s.engine->voiceLimit(); if (l < s.userVoiceLimit) s.engine->setVoiceLimit(l + 1); }
            governorHold = (long) (0.5f * sr);
        }
    }
    void dispatch(const MidiEvent& ev) {
        for (auto& s : slots) {
            if (!s.enabled) continue;                                   // disabled engines receive no notes
            if (s.midiChannel >= 0 && ev.channel != s.midiChannel && ev.type != MidiType::AllNotesOff) continue;
            s.engine->handleMidi(ev);
        }
    }
};

} // namespace matter
