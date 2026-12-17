// MATTER — host-independent processor: three engines, sample-accurate MIDI
// dispatch, per-engine ON/OFF / volume / pan / mute / MIDI channel filter,
// master output protection, Interaction Matrix, Global Morph, Global Mathematics,
// Behaviour, and the connection points used by the STATE RECORDER.
// A JUCE AudioProcessor (or any other host wrapper) only has to translate its buffers
// and MIDI into process() calls.
//
// Determinism: given the same initial state and the same inputs (MIDI, parameter values,
// transport, governor decisions) the output is bit-identical for ANY host block size —
// every control-rate clock (64-sample frames, 16/32-sample engine sub-blocks) runs on the
// absolute sample counter, and per-voice noise generators make the render order irrelevant.
#pragma once
#include "Common.h"
#include "../Engines/MatterEngine.h"
#include "../Engines/OrganismEngine.h"
#include "../Engines/EntropyEngine.h"
#include "../Interaction/InteractionMatrix.h"
#include "../Effects/EffectsProcessor.h"
#include "../Mathematics/GlobalMathematics.h"
#include "../Behaviour/Behaviour.h"
#include <atomic>
#include <vector>
#include <chrono>

namespace matter {

class MatterSynth;

// Implemented by the state recorder. All calls happen on the audio thread.
struct RecorderHooks {
    virtual ~RecorderHooks() = default;
    // at the start of a control frame, before anything is computed (commands, global inputs)
    virtual void preFrame(MatterSynth& s, uint64_t sample) = 0;
    // after the frame's modulation/events/audio routing are computed, before engines run
    virtual void frame(MatterSynth& s, uint64_t sample) = 0;
    // a process() call while the whole system is paused: commands only
    virtual void idle(MatterSynth& s) = 0;
    // live MIDI that is about to reach engine e (after channel filtering); return false to block it
    virtual bool liveMidi(MatterSynth& s, uint64_t sample, int engine, const MidiEvent& ev) = 0;
    // earliest scheduled (played-back) event at or after 'from', or UINT64_MAX
    virtual uint64_t nextScheduled(uint64_t from) = 0;
    virtual void dispatchDue(MatterSynth& s, uint64_t sample) = 0;
    virtual void transport(MatterSynth& s, uint64_t sample, double bpm, double ppq, bool playing) = 0;
    virtual void governorLimit(MatterSynth& s, uint64_t sample, int engine, int limit) = 0;
    virtual bool engineControlledByPlayback(int engine) const = 0;
    virtual bool enginePaused(int engine) const = 0;
    virtual bool systemPaused() const = 0;
};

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
    // mixer values latched at each control frame (host changes take effect on frame boundaries,
    // so the output never depends on where the host splits its blocks)
    bool mixEnabled = true, mixMute = false;
    float mixVolume = 1.0f, mixPan = 0.5f;
    void latch() { mixEnabled = enabled; mixMute = mute; mixVolume = volume; mixPan = pan; }
    // state copy without the engine pointer and the bus buffers
    void copyStateFrom(const EngineSlot& o) {
        enabled = o.enabled; mute = o.mute; volume = o.volume; pan = o.pan; midiChannel = o.midiChannel;
        mixEnabled = o.mixEnabled; mixMute = o.mixMute; mixVolume = o.mixVolume; mixPan = o.mixPan;
        gain = o.gain; dcL = o.dcL; dcR = o.dcR; userVoiceLimit = o.userVoiceLimit; peak = o.peak;
    }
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
    GlobalMathematics globalMath;
    Behaviour behaviour;
    EffectsProcessor effects;                  // global effects section (after the engine mix)
    static constexpr int kFrame = 64;          // control frame: interaction / morph update period

    RecorderHooks* recorder = nullptr;
    bool freezeAll = false;                    // global FREEZE (state recorder control)

    MatterSynth() {
        slots[0].engine = &matterE; slots[1].engine = &organismE; slots[2].engine = &entropyE;
        // flattened engine parameter list (morph / host management / recording)
        auto add = [&](auto& list, int e) {
            for (int i = 0; i < list.count; ++i) { paramPtr[numParams] = &list.items[i]; discrete[numParams] = list.items[i].discrete; paramEngine[numParams] = e; ++numParams; }
        };
        add(matterE.params, 0); add(organismE.params, 1); add(entropyE.params, 2);
        // global (non-engine) parameters
        auto addG = [&](auto& list) { for (int i = 0; i < list.count; ++i) globalPtr[numGlobal++] = &list.items[i]; };
        addG(interaction.params); addG(morph.params); addG(globalMath.params); addG(behaviour.params); addG(effects.params);
    }
    MatterSynth(const MatterSynth&) = delete;
    MatterSynth& operator=(const MatterSynth&) = delete;

    // ---- managed parameters: host writes base values, the synth applies Global Morph ----
    bool managedParams = false;
    int engineParamCount() const { return numParams; }
    const ParamInfo& engineParam(int i) const { return *paramPtr[i]; }
    int engineOfParam(int i) const { return paramEngine[i]; }
    int globalParamCount() const { return numGlobal; }
    const ParamInfo& globalParam(int i) const { return *globalPtr[i]; }
    void setBase(int i, float v) { if (i >= 0 && i < numParams) base[i] = v; }
    void requestCapture(int scene) { captureRequest.store(scene); }       // any thread
    void requestClear(int scene) { clearRequest.store(scene); }
    bool audioInjected(int engine) const { return injActive[engine]; }
    uint64_t sampleClock() const { return clock; }
    float sampleRate() const { return sr; }
    uint64_t engineSeed(int e) const { return seeds[e]; }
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
        globalMath.prepare(sampleRate / (float) kFrame);
        behaviour.prepare(sampleRate / (float) kFrame);
        effects.prepare(sampleRate);
        framePos = 0; clock = 0;
        for (int e = 0; e < 3; ++e) { std::fill_n(prevFrame[e], kFrame, 0.0f); std::fill_n(curFrame[e], kFrame, 0.0f); std::fill_n(injFrame[e], kFrame, 0.0f); injActive[e] = false; }
        if (!managedParams) for (int i = 0; i < numParams; ++i) base[i] = *paramPtr[i]->value;
    }
    void setSeed(uint64_t seed) { for (int i = 0; i < 3; ++i) { seeds[i] = seed * 3 + (uint64_t) i; slots[i].engine->setSeed(seeds[i]); } }
    void reset() {
        for (auto& s : slots) { s.engine->reset(); s.engine->io = EngineIO {}; }
        interaction.reset(); globalMath.reset(); behaviour.reset(); effects.reset(); gmRng.reseed(0x6A7Bull); framePos = 0; limEnv = 1.0f;
        for (auto& s : slots) { s.dcL.reset(); s.dcR.reset(); }
        for (int e = 0; e < 3; ++e) { std::fill_n(prevFrame[e], kFrame, 0.0f); std::fill_n(curFrame[e], kFrame, 0.0f); injActive[e] = false; }
    }
    // clean start for REGENERATE playback: engines in 'mask' from the given seeds, and with bit 3
    // the interaction / mathematics / behaviour systems; routed-audio history of those engines is cleared
    void regenerateReset(unsigned mask, const uint64_t* engineSeeds) {
        for (int e = 0; e < 3; ++e) if (mask & (1u << e)) {
            seeds[e] = engineSeeds[e]; resetEngine(e);
            std::fill_n(prevFrame[e], kFrame, 0.0f); std::fill_n(curFrame[e], kFrame, 0.0f); injActive[e] = false;
            slots[e].dcL.reset(); slots[e].dcR.reset();
        }
        if (mask & 8u) { interaction.reset(); globalMath.reset(); behaviour.reset(); effects.reset(); gmRng.reseed(0x6A7Bull); limEnv = 1.0f; }
    }
    // musical time the global systems used in the current control frame; playback can impose it
    double frameBpm = 120, framePpq = 0; bool framePlaying = false;
    bool transportOverride = false; double overrideBpm = 120, overridePpq = 0; bool overridePlaying = false;
    // preset initial conditions: engine seeds (deterministic continuation of every random source),
    // ORGANISM's starting pattern, and a restart of Global Mathematics from its SEED parameter
    void applyInitialConditions(const uint64_t engineSeeds[3], const uint8_t* organismCells, bool restartMathematics, unsigned engineMask = 7u) {
        for (int e = 0; e < 3; ++e) if (engineMask & (1u << e)) { seeds[e] = engineSeeds[e]; slots[e].engine->setSeed(seeds[e]); }
        if (engineMask & 2u) organismE.setInitialCondition(seeds[1], organismCells);
        if (restartMathematics) { globalMath.reset(); behaviour.reset(); gmRng.reseed(0x6A7Bull); }
    }
    double hostPpqNow() const { return hostPpq + (double) currentPos / sr * hostBpm / 60.0; }
    bool hostPlayingNow() const { return hostPlaying; }
    void resetEngine(int e) { slots[e].engine->setSeed(seeds[e]); slots[e].engine->reset(); slots[e].engine->io = EngineIO {}; }
    void setTransport(double bpm, double ppq, bool playing) {
        if (recorder) recorder->transport(*this, clock, bpm, ppq, playing);
        for (int e = 0; e < 3; ++e)
            if (!(recorder && recorder->engineControlledByPlayback(e))) slots[e].engine->setTransport(bpm, ppq, playing);
        if (!(recorder && recorder->engineControlledByPlayback(3))) { hostBpm = bpm; hostPpq = ppq; hostPlaying = playing; }
    }
    // used by playback: transport for one engine (3 = global systems)
    void applyTransport(int e, double bpm, double ppq, bool playing) {
        if (e < 3) slots[e].engine->setTransport(bpm, ppq, playing);
        else { hostBpm = bpm; hostPpq = ppq; hostPlaying = playing; }
    }

    // ---- state copy (snapshots). mask bits 0..2 = engines, bit 3 = global systems + mixer --
    static constexpr unsigned kAllState = 0xF;
    void copyStateFrom(const MatterSynth& o, unsigned mask) {
        if (mask & 1u) { matterE = o.matterE; slots[0].copyStateFrom(o.slots[0]); }
        if (mask & 2u) { organismE = o.organismE; slots[1].copyStateFrom(o.slots[1]); }
        if (mask & 4u) { entropyE = o.entropyE; slots[2].copyStateFrom(o.slots[2]); }
        for (int e = 0; e < 3; ++e) if (mask & (1u << e)) {
            std::copy_n(o.prevFrame[e], kFrame, prevFrame[e]); std::copy_n(o.curFrame[e], kFrame, curFrame[e]);
            std::copy_n(o.injFrame[e], kFrame, injFrame[e]); injActive[e] = o.injActive[e];
            for (int i = 0; i < numParams; ++i) if (paramEngine[i] == e) { base[i] = o.base[i]; morphed[i] = o.morphed[i]; }
        }
        if (mask & 8u) {
            interaction = o.interaction; morph = o.morph; globalMath = o.globalMath; behaviour = o.behaviour; effects = o.effects;
            masterGain = o.masterGain; mixMaster = o.mixMaster; limEnv = o.limEnv; gmRng = o.gmRng; gmTriggers = o.gmTriggers;
            hostBpm = o.hostBpm; hostPpq = o.hostPpq; hostPlaying = o.hostPlaying; freezeAll = o.freezeAll;
            loadEma = o.loadEma; governorHold = o.governorHold;
        }
    }

    // events must be sorted by sampleOffset; L/R are overwritten.
    void process(float* L, float* R, int n, const MidiEvent* events, int numEvents) {
        const auto t0 = std::chrono::steady_clock::now();
        for (auto& s : slots) { std::fill_n(s.busL.data(), n, 0.0f); std::fill_n(s.busR.data(), n, 0.0f); s.peak = 0; }
        if (recorder && recorder->systemPaused()) {          // PAUSE of a whole-system playback: time stands still
            recorder->idle(*this);                           // resume / stop commands
            if (recorder->systemPaused()) { for (int i = 0; i < n; ++i) { L[i] = 0; R[i] = 0; } return; }
        }
        if (const int c = captureRequest.exchange(-1); c >= 0) morph.capture(c, base, numParams);
        if (const int c = clearRequest.exchange(-1); c >= 0) morph.clear(c);
        int pos = 0, e = 0;
        while (pos < n) {
            if (framePos == 0) {
                beginFrame(pos);
                if (recorder && recorder->systemPaused()) {  // PAUSE took effect at this frame: the rest of the block is silent
                    for (int i = pos; i < n; ++i) { L[i] = 0; R[i] = 0; }
                    clock += (uint64_t) pos;
                    if (hostPlaying) hostPpq += (double) pos / sr * hostBpm / 60.0;
                    return;
                }
            }
            if (recorder) recorder->dispatchDue(*this, clock + (uint64_t) pos);
            currentPos = pos;
            while (e < numEvents && events[e].sampleOffset <= pos) { dispatch(events[e]); ++e; }
            int next = std::min(n, pos + (kFrame - framePos));
            if (e < numEvents) next = std::min(next, std::max(events[e].sampleOffset, pos + 1));
            if (recorder) {
                const uint64_t ns = recorder->nextScheduled(clock + (uint64_t) pos + 1);
                if (ns != UINT64_MAX && ns < clock + (uint64_t) next) next = (int) (ns - clock);
            }
            const int len = next - pos;
            for (int k = 0; k < 3; ++k) {
                auto& s = slots[k];
                const bool audible = (s.mixEnabled || s.gain.cur > 1e-5f) && !(recorder && recorder->enginePaused(k));
                s.engine->io.audioIn = injActive[k] ? injFrame[k] + framePos : nullptr;
                if (audible) s.engine->process(s.busL.data() + pos, s.busR.data() + pos, len);
                s.engine->io.audioIn = nullptr;
                for (int i = 0; i < len; ++i) curFrame[k][framePos + i] = 0.5f * (s.busL[pos + i] + s.busR[pos + i]);
            }
            mixSegment(L, R, pos, len);
            framePos += len; pos = next;
            if (framePos >= kFrame) endFrame();
        }
        currentPos = n;
        while (e < numEvents) dispatch(events[e++]);
        clock += (uint64_t) n;
        if (hostPlaying) hostPpq += (double) n / sr * hostBpm / 60.0;   // keep the musical position across chunks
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
    // 'recover' it grows back to the user's limit. Its decisions depend on wall-clock time, so
    // the state recorder records them as inputs.
    bool governorEnabled = false;
    float governorTarget = 0.70f, governorRecover = 0.45f;
    double loadEma = 0;
    int governorSteps = 0;
    void setUserVoiceLimit(int engine, int n) { slots[engine].userVoiceLimit = n; slots[engine].engine->setVoiceLimit(n); }
    void applyVoiceLimit(int engine, int n) { slots[engine].engine->setVoiceLimit(n); }

    // Switching an engine off releases its notes so nothing can hang when it is switched on again.
    void setEnabled(int i, bool on) {
        if (slots[i].enabled && !on) { MidiEvent off; off.type = MidiType::AllNotesOff; deliver(i, off); }
        slots[i].enabled = on;
    }
    // MIDI to one engine (live path, recorded). Played-back MIDI uses deliverRecorded().
    void deliver(int e, const MidiEvent& ev) {
        if (recorder && !recorder->liveMidi(*this, clock + (uint64_t) currentPos, e, ev)) return;
        slots[e].engine->handleMidi(ev);
    }
    void deliverRecorded(int e, const MidiEvent& ev) { slots[e].engine->handleMidi(ev); }
    const float* engineBusL(int i) const { return slots[i].busL.data(); }
    const float* engineBusR(int i) const { return slots[i].busR.data(); }
    uint64_t nanEvents = 0;

    // read-only views for the recorder
    const float* injectedAudio(int e) const { return injFrame[e]; }
    float* injectedAudioW(int e) { return injFrame[e]; }
    void setInjectedActive(int e, bool on) { injActive[e] = on; }
    double hostBpmNow() const { return hostBpm; }

private:
    float sr = 48000, limEnv = 1.0f, limRelease = 0.9999f;
    uint64_t clock = 0;                       // absolute sample counter
    int currentPos = 0;                       // sample offset inside the current process() call
    uint64_t seeds[3] {1, 2, 3};
    // ---- control frames ---------------------------------------------------------------
    std::array<ParamInfo*, GlobalMorph::kMaxParams> paramPtr {};
    int paramEngine[GlobalMorph::kMaxParams] {};
    std::array<ParamInfo*, 192> globalPtr {};
    int numGlobal = 0;
    bool discrete[GlobalMorph::kMaxParams] {};
    float base[GlobalMorph::kMaxParams] {}, morphed[GlobalMorph::kMaxParams] {};
    int numParams = 0;
    std::atomic<int> captureRequest {-1}, clearRequest {-1};
    float prevFrame[3][kFrame] {}, curFrame[3][kFrame] {}, injFrame[3][kFrame] {};
    bool injActive[3] {};
    int framePos = 0;

    // mixer for one segment of the block: per-engine DC blocker, gain/pan, master gain, peak limiter
    // (-1 dBFS ceiling, instant attack, 80 ms release), NaN guard
    void mixSegment(float* L, float* R, int pos, int len) {
        for (int i = pos; i < pos + len; ++i) { L[i] = 0; R[i] = 0; }
        for (auto& s : slots) {
            const float target = (s.mixEnabled && !s.mixMute) ? s.mixVolume : 0.0f;
            const float pl = std::min(1.0f, std::sqrt(2.0f * (1.0f - s.mixPan))), pr = std::min(1.0f, std::sqrt(2.0f * s.mixPan));
            float pk = s.peak;
            for (int i = pos; i < pos + len; ++i) {
                const float g = s.gain.next(target);
                const float l = s.dcL.process(s.busL[i]) * g * pl, r = s.dcR.process(s.busR[i]) * g * pr;
                L[i] += l; R[i] += r; pk = std::max(pk, std::max(std::fabs(l), std::fabs(r)));
            }
            s.peak = pk;
        }
        effects.process(L + pos, R + pos, len);
        const float ceiling = 0.891f;
        for (int i = pos; i < pos + len; ++i) {
            float l = L[i] * mixMaster, r = R[i] * mixMaster;
            if (!std::isfinite(l) || !std::isfinite(r)) { l = r = 0; ++nanEvents; }
            const float pk = std::max(std::fabs(l), std::fabs(r));
            limiterInputPeak = std::max(limiterInputPeak, pk);
            limiterMinGain = std::min(limiterMinGain, limEnv);
            const float need = pk > ceiling ? ceiling / pk : 1.0f;
            limEnv = need < limEnv ? need : need + (limEnv - need) * limRelease;
            L[i] = l * limEnv; R[i] = r * limEnv;
        }
    }
public:
    float mixMaster = 0.8f;
    float limiterInputPeak = 0;
    float limiterMinGain = 1;                 // deepest limiter gain since the last read (reset by the reader)               // highest master level before the limiter (reset by the reader)                   // master gain latched at the current frame
private:

    void beginFrame(int posInBlock) {
        currentPos = posInBlock;
        if (recorder) recorder->preFrame(*this, clock + (uint64_t) posInBlock);
        for (auto& s : slots) s.latch();
        mixMaster = masterGain;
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
            io.freeze = freezeAll;
        }
        for (int k = 0; k < 3; ++k) engineEvents[k] += (uint64_t) evIn[k];
        interaction.modulate(srcOut, modIn);
        interaction.routeEvents(evIn, strIn, trig, strOut);
        // Global Mathematics: channel e -> engine e (input 0), channel e+1 -> engine e (input 1, half depth)
        if (!freezeAll) globalMath.step(); else for (auto& v : globalMath.events) v = 0;
        for (int k = 0; k < 3; ++k) {
            modIn[k][0] += globalMath.depth * globalMath.out[k];
            modIn[k][1] += 0.5f * globalMath.depth * globalMath.out[(k + 1) % 3];
            for (int n = 0; n < globalMath.events[k]; ++n)
                if (globalMath.influence > 0.0f && gmRng.uni() < globalMath.influence) { ++trig[k]; strOut[k] = 1.0f; ++gmTriggers; }
        }
        // Behaviour: host-synchronous position of this frame (FREEZE holds it in place)
        frameBpm = hostBpm; framePpq = hostPpq + (double) posInBlock / sr * hostBpm / 60.0; framePlaying = hostPlaying;
        if (transportOverride) { frameBpm = overrideBpm; framePpq = overridePpq; framePlaying = overridePlaying; }   // playback
        if (!freezeAll) behaviour.step(frameBpm, framePpq, framePlaying); else for (auto& t : behaviour.triggers) t = 0;
        effects.latch(frameBpm);
        for (int k = 0; k < 3; ++k) {
            for (int d = 0; d < 3; ++d) modIn[k][d] += behaviour.mod[k][d];
            if (behaviour.triggers[k] > 0) { trig[k] += behaviour.triggers[k]; strOut[k] = 1.0f; }
        }
        for (int k = 0; k < 3; ++k) {
            auto& io = slots[k].engine->io;
            for (int d = 0; d < 3; ++d) io.mod[d] = clampf(modIn[k][d], -1.0f, 1.0f);
            if (trig[k] > 0) { io.triggers = std::min(8, io.triggers + trig[k]); io.triggerStrength = strOut[k]; }
        }
        const float* prev[3] = {prevFrame[0], prevFrame[1], prevFrame[2]};
        float* inj[3] = {injFrame[0], injFrame[1], injFrame[2]};
        interaction.routeAudio(prev, inj, kFrame, injActive);
        if (recorder) recorder->frame(*this, clock + (uint64_t) posInBlock);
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
    double hostBpm = 120, hostPpq = 0; bool hostPlaying = false;
    Rng gmRng {0x6A7Bull};
public:
    uint64_t gmTriggers = 0;
    uint64_t engineEvents[3] {};   // events emitted per engine (visualizer)
private:
    void governCpu(int n) {
        loadEma = 0.9 * loadEma + 0.1 * lastLoad;
        if (!governorEnabled) return;
        if (governorHold > 0) { governorHold -= n; return; }
        auto setLimit = [&](int e, int l) {
            if (recorder && recorder->engineControlledByPlayback(e)) return;   // playback replays recorded decisions
            slots[e].engine->setVoiceLimit(l);
            if (recorder) recorder->governorLimit(*this, clock, e, l);
        };
        if (loadEma > governorTarget) {
            // shed ~1/8 of the polyphony, then wait until the released voices have faded
            for (int e = 0; e < 3; ++e) { const int l = slots[e].engine->voiceLimit(); if (l > 4) setLimit(e, l - std::max(1, l / 8)); }
            ++governorSteps; governorHold = (long) (0.35f * sr);
        } else if (loadEma < governorRecover) {
            for (int e = 0; e < 3; ++e) { const int l = slots[e].engine->voiceLimit(); if (l < slots[e].userVoiceLimit) setLimit(e, l + 1); }
            governorHold = (long) (0.5f * sr);
        }
    }
    void dispatch(const MidiEvent& ev) {
        for (int e = 0; e < 3; ++e) {
            auto& s = slots[e];
            if (!s.enabled) continue;                                   // disabled engines receive no notes
            if (s.midiChannel >= 0 && ev.channel != s.midiChannel && ev.type != MidiType::AllNotesOff) continue;
            deliver(e, ev);
        }
    }
};

} // namespace matter
