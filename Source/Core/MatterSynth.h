// MATTER — host-independent processor: three engines, sample-accurate MIDI
// dispatch, per-engine ON/OFF / volume / pan / mute / MIDI channel filter,
// master output protection. A JUCE AudioProcessor (or any other host wrapper)
// only has to translate its buffers and MIDI into process() calls.
#pragma once
#include "Common.h"
#include "../Engines/MatterEngine.h"
#include "../Engines/OrganismEngine.h"
#include "../Engines/EntropyEngine.h"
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

    MatterSynth() {
        slots[0].engine = &matterE; slots[1].engine = &organismE; slots[2].engine = &entropyE;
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
    }
    void setSeed(uint64_t seed) { for (int i = 0; i < 3; ++i) slots[i].engine->setSeed(seed * 3 + (uint64_t) i); }
    void reset() { for (auto& s : slots) s.engine->reset(); }
    void setTransport(double bpm, double ppq, bool playing) { for (auto& s : slots) s.engine->setTransport(bpm, ppq, playing); }

    // events must be sorted by sampleOffset; L/R are overwritten.
    void process(float* L, float* R, int n, const MidiEvent* events, int numEvents) {
        const auto t0 = std::chrono::steady_clock::now();
        for (auto& s : slots) { std::fill_n(s.busL.data(), n, 0.0f); std::fill_n(s.busR.data(), n, 0.0f); }
        int pos = 0, e = 0;
        while (pos < n) {
            while (e < numEvents && events[e].sampleOffset <= pos) { dispatch(events[e]); ++e; }
            const int next = (e < numEvents) ? std::min(n, std::max(events[e].sampleOffset, pos + 1)) : n;
            for (auto& s : slots) {
                const bool audible = s.enabled || s.gain.cur > 1e-5f;  // disabled engine fades out, then stops
                if (audible) s.engine->process(s.busL.data() + pos, s.busR.data() + pos, next - pos);
            }
            pos = next;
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
