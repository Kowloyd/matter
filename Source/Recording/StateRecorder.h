// MATTER — STATE RECORDER
// Records the behaviour of the whole system (or a single engine), not just knob positions:
//
//   initial state   a complete snapshot of every engine's internal state (voices, resonators,
//                   cellular automaton, reaction-diffusion field, chaotic systems, random
//                   generators), Interaction Matrix, Global Morph, Global Mathematics, Behaviour
//   inputs          sample-stamped MIDI (per engine, after channel filtering), effective engine
//                   parameter values (after morph/automation), global parameter values
//                   (routing, morph, mathematics, behaviour), mixer state, transport,
//                   CPU-governor decisions, FREEZE, and each engine's incoming modulation /
//                   events / routed audio (so one engine can be replayed on its own)
//   observations    every 8 control frames (~94 Hz at 48 kHz): CA matrix, RD field, Lorenz
//                   state, logistic / Julia values, Global Mathematics outputs and grid,
//                   Behaviour phase, Morph position, route modulation, engine outputs, voices,
//                   event counters, modal energies (export / analysis / visual reference)
//
// Playback
//   EXACT        restores the recorded initial snapshot and replays every recorded input,
//                including each engine's incoming modulation, events and routed audio.
//                Output is bit-identical to the recording, independent of host block size.
//   REGENERATE   resets the engines from the recorded seeds and initial parameter values and
//                replays only MIDI, parameters, mixer and transport; everything else
//                (generative events, chaos, interactions) is regenerated deterministically.
//                Identical to EXACT when the recording started from a clean state; different
//                when it started mid-performance.
//
// Real-time safety: the audio thread only copies into preallocated snapshots and pushes fixed-size
// records into lock-free single-producer/single-consumer rings. drain() (another thread) moves
// them into the recording. Commands arrive through a lock-free queue and execute at control-frame
// boundaries.
#pragma once
#include "../Core/MatterSynth.h"
#include <memory>
#include <string>
#include <cstdio>

namespace matter {

template <typename T, int N>   // single-producer / single-consumer ring, N = power of two
class SpscRing {
public:
    bool push(const T& v) {
        const uint32_t h = head.load(std::memory_order_relaxed);
        if (h - tail.load(std::memory_order_acquire) >= (uint32_t) N) return false;
        buf[h & (N - 1)] = v; head.store(h + 1, std::memory_order_release); return true;
    }
    bool pop(T& v) {
        const uint32_t t = tail.load(std::memory_order_relaxed);
        if (t == head.load(std::memory_order_acquire)) return false;
        v = buf[t & (N - 1)]; tail.store(t + 1, std::memory_order_release); return true;
    }
    bool empty() const { return tail.load(std::memory_order_acquire) == head.load(std::memory_order_acquire); }
    void clear() { tail.store(head.load()); }
private:
    std::unique_ptr<T[]> storage {new T[N]};
    T* buf = storage.get();
    std::atomic<uint32_t> head {0}, tail {0};
};

enum RecKind : uint8_t { REC_MIDI, REC_PARAM, REC_GPARAM, REC_IO, REC_SLOT, REC_GOV, REC_TRANSPORT, REC_FREEZE, REC_FRAMETIME, REC_MASTER };
struct Rec {
    uint64_t sample = 0;          // relative to the recording start
    uint8_t kind = 0, engine = 0;
    uint16_t index = 0;
    MidiEvent midi {};
    float v[5] {};
    double d[2] {};
};
struct AudioRec { uint64_t sample = 0; uint8_t engine = 0; float x[MatterSynth::kFrame] {}; };
struct Obs {
    uint64_t sample = 0;
    uint8_t cells[256] {}, rd[256] {}, gmGrid[256] {};
    float lorenz[3] {}, logistic = 0, julia = 0, gmOut[3] {};
    uint8_t gmAlgo = 0, bhType = 0, bhOn = 0, frozen = 0;
    float bhPhase = 0, morphPos = 0, morphAmt = 0, routeMod[6] {}, modOut[3] {}, modeEnergy[24] {};
    uint16_t voices[3] {}; uint32_t events[3] {};
};

enum class PlayMode : int { Exact = 0, Regenerate = 1 };
enum RecorderState : int { REC_IDLE = 0, REC_RECORDING, REC_FINALIZING, REC_READY, REC_PLAYING, REC_PAUSED };

struct Recording {
    float sampleRate = 48000;
    unsigned scope = MatterSynth::kAllState;   // bits 0..2 engines, bit 3 global systems
    uint64_t length = 0;                         // samples
    uint64_t seeds[3] {};
    std::vector<float> initialEngineParams, initialGlobalParams;
    bool initialSlotEnabled[3] {}, initialSlotMute[3] {}; float initialSlotVolume[3] {}, initialSlotPan[3] {}; int initialSlotChannel[3] {};
    std::vector<Rec> events;
    std::vector<AudioRec> audio;
    std::vector<Obs> obs;
    uint64_t dropped = 0;
};

class StateRecorder : public RecorderHooks {
public:
    static constexpr int kCaptureSlots = 4;
    static constexpr int kObsEveryFrames = 8;

    // non-real-time: allocate snapshot storage (same configuration as the live synth)
    void prepare(MatterSynth& liveSynth, float sampleRate, int maxBlock) {
        live = &liveSynth;
        auto make = [&]() { auto s = std::make_unique<MatterSynth>(); s->prepare(sampleRate, maxBlock); return s; };
        snapshot = make();
        for (auto& c : captures) c = make();
        live->recorder = this;
        sr = sampleRate;
        state.store(REC_IDLE);
    }

    // ---- commands (any one non-audio thread; executed at the next control frame) ----
    void record(unsigned scopeMask = MatterSynth::kAllState) { push(CMD_RECORD, (int) scopeMask); }
    void stop() { push(CMD_STOP, 0); }
    void play(PlayMode m = PlayMode::Exact) { push(CMD_PLAY, (int) m); }
    void pause() { push(CMD_PAUSE, 0); }
    void setLoop(bool on) { loop.store(on); }
    void capture(int slot) { push(CMD_CAPTURE, slot); }
    void recall(int slot) { push(CMD_RECALL, slot); }
    void setFreeze(bool on) { push(CMD_FREEZE, on ? 1 : 0); }

    // ---- non-real-time: move recorded data out of the rings ----
    void drain() {
        if (const uint32_t g = generation.load(); g != drainedGeneration) {
            drainedGeneration = g; rec.events.clear(); rec.audio.clear(); rec.obs.clear();
        }
        Rec r; while (evRing.pop(r)) rec.events.push_back(r);
        AudioRec a; while (audioRing.pop(a)) rec.audio.push_back(a);
        Obs o; while (obsRing.pop(o)) rec.obs.push_back(o);
        if (state.load() == REC_FINALIZING && evRing.empty() && audioRing.empty() && obsRing.empty()) {
            rec.dropped = dropped.load();
            state.store(REC_READY);
        }
    }
    int currentState() const { return state.load(); }
    bool hasRecording() const { const int s = state.load(); return s == REC_READY || s == REC_PLAYING || s == REC_PAUSED; }
    const Recording& recording() const { return rec; }            // valid when hasRecording()
    double recordedSeconds() const { return (double) (state.load() == REC_RECORDING ? (lastFrame - recStartLive) : rec.length) / sr; }
    double playbackSeconds() const { return (double) playCursor / sr; }
    bool captured(int slot) const { return slot >= 0 && slot < kCaptureSlots && capValid[slot].load(); }
    bool isLooping() const { return loop.load(); }
    uint64_t droppedRecords() const { return dropped.load(); }
    PlayMode playMode() const { return mode; }
    uint64_t recordingStartSample() const { return recStartLive; }     // synth clock of the first recorded sample
    uint64_t playbackStartSample() const { return playStart; }

    // ---- EXPORT (non-real-time, when a recording exists) ----
    bool exportJson(const std::string& path) const;

    // =================================================================== RecorderHooks
    void preFrame(MatterSynth& s, uint64_t sample) override {
        lastFrame = sample;
        runCommands(s, sample);
        if (state.load(std::memory_order_relaxed) == REC_PLAYING) playPreFrame(s, sample);
        else if (state.load(std::memory_order_relaxed) == REC_PAUSED && !(rec.scope & 8u)) pauseFrames += MatterSynth::kFrame;  // single-engine pause: cursor holds
    }
    void frame(MatterSynth& s, uint64_t sample) override {
        const int st = state.load(std::memory_order_relaxed);
        if (st == REC_RECORDING) recordFrame(s, sample);
        else if (st == REC_PLAYING) playPostFrame(s);
    }
    bool liveMidi(MatterSynth&, uint64_t sample, int engine, const MidiEvent& ev) override {
        const int st = state.load(std::memory_order_relaxed);
        if (st == REC_RECORDING && (recScope & (1u << engine))) {
            Rec r; r.kind = REC_MIDI; r.engine = (uint8_t) engine; r.sample = sample - recStartLive; r.midi = ev; r.midi.sampleOffset = 0;
            pushRec(r);
        }
        return !engineControlledByPlayback(engine);
    }
    uint64_t nextScheduled(uint64_t from) override {
        if (state.load(std::memory_order_relaxed) != REC_PLAYING) return UINT64_MAX;
        const uint64_t relFrom = from >= playStart ? from - playStart : 0;
        for (size_t i = midiCursor; i < rec.events.size(); ++i) {
            const auto& r = rec.events[i];
            if ((r.kind == REC_MIDI || r.kind == REC_GOV || r.kind == REC_TRANSPORT) && r.sample >= relFrom) return r.sample + playStart;
        }
        return UINT64_MAX;
    }
    void dispatchDue(MatterSynth& s, uint64_t sample) override {
        if (state.load(std::memory_order_relaxed) != REC_PLAYING || sample < playStart) return;
        const uint64_t rel = sample - playStart;
        while (midiCursor < rec.events.size() && rec.events[midiCursor].sample <= rel) {
            const auto& r = rec.events[midiCursor++];
            if (r.sample < rel) continue;                       // (cannot happen: playback splits at every event)
            if (r.kind == REC_MIDI) s.deliverRecorded(r.engine, r.midi);
            else if (r.kind == REC_GOV) s.applyVoiceLimit(r.engine, r.index);
            else if (r.kind == REC_TRANSPORT && !(r.engine == 1 && mode == PlayMode::Exact))      // the snapshot already holds the initial transport
                for (int e = 0; e < 3; ++e) if (rec.scope & (1u << e)) s.applyTransport(e, r.d[0], r.d[1], r.index != 0);
        }
    }
    void transport(MatterSynth&, uint64_t sample, double bpm, double ppq, bool playing) override {
        if (state.load(std::memory_order_relaxed) == REC_RECORDING) {
            Rec r; r.engine = 0; r.kind = REC_TRANSPORT; r.sample = sample - recStartLive; r.d[0] = bpm; r.d[1] = ppq; r.index = playing ? 1 : 0;
            pushRec(r);
        }
    }
    void governorLimit(MatterSynth&, uint64_t sample, int engine, int limit) override {
        if (state.load(std::memory_order_relaxed) == REC_RECORDING && (recScope & (1u << engine))) {
            Rec r; r.kind = REC_GOV; r.engine = (uint8_t) engine; r.index = (uint16_t) limit; r.sample = sample - recStartLive;
            pushRec(r);
        }
    }
    bool engineControlledByPlayback(int engine) const override {
        const int st = state.load(std::memory_order_relaxed);
        return (st == REC_PLAYING || st == REC_PAUSED) && (rec.scope & (1u << engine));
    }
    bool enginePaused(int engine) const override { return state.load(std::memory_order_relaxed) == REC_PAUSED && (rec.scope & (1u << engine)); }
    bool systemPaused() const override { return state.load(std::memory_order_relaxed) == REC_PAUSED && (rec.scope & 8u); }
    void idle(MatterSynth& s) override { runCommands(s, lastFrame); }

private:
    enum Cmd { CMD_RECORD, CMD_STOP, CMD_PLAY, CMD_PAUSE, CMD_CAPTURE, CMD_RECALL, CMD_FREEZE };
    struct Command { int type = 0, arg = 0; };
    SpscRing<Command, 64> commands;
    void push(Cmd c, int arg) { commands.push({c, arg}); }

    MatterSynth* live = nullptr;
    std::unique_ptr<MatterSynth> snapshot;
    std::unique_ptr<MatterSynth> captures[kCaptureSlots];
    std::atomic<bool> capValid[kCaptureSlots] {};
    float sr = 48000;
    std::atomic<int> state {REC_IDLE};
    std::atomic<bool> loop {false};
    std::atomic<uint64_t> dropped {0};
    std::atomic<uint32_t> generation {0};
    uint32_t drainedGeneration = 0;
    Recording rec;
    PlayMode mode = PlayMode::Exact;

    // recording
    unsigned recScope = MatterSynth::kAllState;
    uint64_t recStartLive = 0, lastFrame = 0;
    int obsCounter = 0;
    std::array<float, GlobalMorph::kMaxParams> lastEngineParam {};
    std::array<float, 128> lastGlobalParam {};
    struct IoState { float mod[3]; int triggers; float strength; bool audio; };
    IoState lastIo[3] {};
    struct SlotState { bool enabled, mute; float volume, pan; int channel; };
    SlotState lastSlot[3] {};
    bool lastFreeze = false;
    double lastFrameTime[3] {};
    float lastMaster = -1;
    SpscRing<Rec, 65536> evRing;
    SpscRing<AudioRec, 8192> audioRing;
    SpscRing<Obs, 4096> obsRing;

    // playback
    uint64_t playStart = 0, playCursor = 0, pauseFrames = 0;
    size_t evCursor = 0, midiCursor = 0, audioCursor = 0;
    std::array<float, GlobalMorph::kMaxParams> playEngineParam {};
    std::array<float, 128> playGlobalParam {};
    IoState playIo[3] {};
    SlotState playSlot[3] {};

    void pushRec(const Rec& r) { if (!evRing.push(r)) dropped.fetch_add(1); }

    // ------------------------------------------------------------------ commands
    void runCommands(MatterSynth& s, uint64_t sample) {
        Command c;
        while (commands.pop(c)) {
            const int st = state.load(std::memory_order_relaxed);
            switch (c.type) {
                case CMD_RECORD:
                    if (st == REC_RECORDING || st == REC_PLAYING || st == REC_PAUSED || st == REC_FINALIZING) break;
                    startRecording(s, sample, (unsigned) c.arg);
                    break;
                case CMD_STOP:
                    if (st == REC_RECORDING) { rec.length = sample - recStartLive; state.store(REC_FINALIZING); }
                    else if (st == REC_PLAYING || st == REC_PAUSED) stopPlayback(s);
                    break;
                case CMD_PLAY:
                    if (st == REC_READY || st == REC_PLAYING) { mode = (PlayMode) c.arg; startPlayback(s, sample); }
                    break;
                case CMD_PAUSE:
                    if (st == REC_PLAYING) state.store(REC_PAUSED);
                    else if (st == REC_PAUSED) { playStart += pauseFrames; pauseFrames = 0; state.store(REC_PLAYING); }
                    break;
                case CMD_CAPTURE:
                    if (c.arg >= 0 && c.arg < kCaptureSlots) { captures[c.arg]->copyStateFrom(s, MatterSynth::kAllState); capValid[c.arg].store(true); }
                    break;
                case CMD_RECALL:
                    if (c.arg >= 0 && c.arg < kCaptureSlots && capValid[c.arg].load() && st != REC_PLAYING && st != REC_PAUSED && st != REC_RECORDING)
                        s.copyStateFrom(*captures[c.arg], MatterSynth::kAllState);
                    break;
                case CMD_FREEZE:
                    if (!(engineControlledByPlayback(3))) s.freezeAll = c.arg != 0;
                    break;
            }
        }
    }

    // ------------------------------------------------------------------ recording
    void startRecording(MatterSynth& s, uint64_t sample, unsigned scope) {
        if ((scope & 7u) == 0) return;
        if (scope & 8u) scope = MatterSynth::kAllState;                 // "global" always means everything
        dropped.store(0);
        generation.fetch_add(1);     // drain() empties the previous recording before storing new records
        rec.scope = scope; rec.sampleRate = sr; rec.length = 0;
        for (int e = 0; e < 3; ++e) rec.seeds[e] = s.engineSeed(e);
        recScope = scope; recStartLive = sample; obsCounter = 0;
        snapshot->copyStateFrom(s, scope);                              // complete initial state
        // initial conditions (for REGENERATE and EXPORT)
        for (int i = 0; i < s.engineParamCount(); ++i) lastEngineParam[(size_t) i] = *s.engineParam(i).value;
        for (int i = 0; i < s.globalParamCount(); ++i) lastGlobalParam[(size_t) i] = *s.globalParam(i).value;
        for (int e = 0; e < 3; ++e) {
            const auto& sl = s.slots[e];
            lastSlot[e] = {sl.mixEnabled, sl.mixMute, sl.mixVolume, sl.mixPan, sl.midiChannel};
            lastIo[e] = {{1e9f, 1e9f, 1e9f}, -1, -1.0f, false};            // force a first IO record
        }
        lastFreeze = s.freezeAll;
        initialPending = true;
        state.store(REC_RECORDING);
    }
    bool initialPending = false;

    void recordFrame(MatterSynth& s, uint64_t sample) {
        const uint64_t t = sample - recStartLive;
        if (initialPending) {   // the header's initial values travel through the ring as records at t = 0
            for (int i = 0; i < s.engineParamCount(); ++i) { Rec r; r.kind = REC_PARAM; r.index = (uint16_t) i; r.engine = (uint8_t) s.engineOfParam(i); r.v[0] = lastEngineParam[(size_t) i]; r.sample = 0; r.d[0] = 1; pushRec(r); }
            for (int i = 0; i < s.globalParamCount(); ++i) { Rec r; r.kind = REC_GPARAM; r.index = (uint16_t) i; r.v[0] = lastGlobalParam[(size_t) i]; r.sample = 0; r.d[0] = 1; pushRec(r); }
            for (int e = 0; e < 3; ++e) { Rec r; r.kind = REC_SLOT; r.engine = (uint8_t) e; r.sample = 0; r.d[0] = 1;
                r.v[0] = lastSlot[e].enabled; r.v[1] = lastSlot[e].mute; r.v[2] = lastSlot[e].volume; r.v[3] = lastSlot[e].pan; r.index = (uint16_t) (lastSlot[e].channel + 1); pushRec(r); }
            Rec f; f.kind = REC_FREEZE; f.index = lastFreeze ? 1 : 0; f.sample = 0; f.d[0] = 1; pushRec(f);
            Rec tr; tr.kind = REC_TRANSPORT; tr.sample = 0; tr.d[0] = s.hostBpmNow(); tr.d[1] = s.hostPpqNow(); tr.index = s.hostPlayingNow() ? 1 : 0; tr.engine = 1; pushRec(tr);   // engine = 1: initial (REGENERATE only)
            lastFrameTime[0] = -1; lastMaster = -1;
            initialPending = false;
        }
        // effective engine parameters (after morph / automation), engines in scope
        for (int i = 0; i < s.engineParamCount(); ++i) {
            const int e = s.engineOfParam(i);
            if (!(recScope & (1u << e))) continue;
            const float v = *s.engineParam(i).value;
            if (v != lastEngineParam[(size_t) i]) { lastEngineParam[(size_t) i] = v; Rec r; r.kind = REC_PARAM; r.index = (uint16_t) i; r.engine = (uint8_t) e; r.v[0] = v; r.sample = t; pushRec(r); }
        }
        if (recScope & 8u) {
            for (int i = 0; i < s.globalParamCount(); ++i) {
                const float v = *s.globalParam(i).value;
                if (v != lastGlobalParam[(size_t) i]) { lastGlobalParam[(size_t) i] = v; Rec r; r.kind = REC_GPARAM; r.index = (uint16_t) i; r.v[0] = v; r.sample = t; pushRec(r); }
            }
            if (s.framePlaying || s.frameBpm != lastFrameTime[0] || s.framePpq != lastFrameTime[1] || (s.framePlaying ? 1.0 : 0.0) != lastFrameTime[2]) {
                lastFrameTime[0] = s.frameBpm; lastFrameTime[1] = s.framePpq; lastFrameTime[2] = s.framePlaying ? 1.0 : 0.0;
                Rec r; r.kind = REC_FRAMETIME; r.sample = t; r.d[0] = s.frameBpm; r.d[1] = s.framePpq; r.index = s.framePlaying ? 1 : 0; pushRec(r);
            }
            if (s.mixMaster != lastMaster) { lastMaster = s.mixMaster; Rec r; r.kind = REC_MASTER; r.v[0] = lastMaster; r.sample = t; pushRec(r); }
            if (s.freezeAll != lastFreeze) { lastFreeze = s.freezeAll; Rec r; r.kind = REC_FREEZE; r.index = lastFreeze ? 1 : 0; r.sample = t; pushRec(r); }
        }
        for (int e = 0; e < 3; ++e) {
            if (!(recScope & (1u << e))) continue;
            const auto& sl = s.slots[e];
            const SlotState ss {sl.mixEnabled, sl.mixMute, sl.mixVolume, sl.mixPan, sl.midiChannel};
            if (ss.enabled != lastSlot[e].enabled || ss.mute != lastSlot[e].mute || ss.volume != lastSlot[e].volume || ss.pan != lastSlot[e].pan || ss.channel != lastSlot[e].channel) {
                lastSlot[e] = ss; Rec r; r.kind = REC_SLOT; r.engine = (uint8_t) e; r.sample = t;
                r.v[0] = ss.enabled; r.v[1] = ss.mute; r.v[2] = ss.volume; r.v[3] = ss.pan; r.index = (uint16_t) (ss.channel + 1); pushRec(r);
            }
            // incoming modulation / events / routed audio for this frame
            const auto& io = s.slots[e].engine->io;
            const bool aud = s.audioInjected(e);
            if (io.mod[0] != lastIo[e].mod[0] || io.mod[1] != lastIo[e].mod[1] || io.mod[2] != lastIo[e].mod[2] || io.triggers != 0 || lastIo[e].triggers != 0 || io.triggerStrength != lastIo[e].strength || aud != lastIo[e].audio) {
                Rec r; r.kind = REC_IO; r.engine = (uint8_t) e; r.sample = t;
                r.v[0] = io.mod[0]; r.v[1] = io.mod[1]; r.v[2] = io.mod[2]; r.v[3] = io.triggerStrength; r.v[4] = aud ? 1.0f : 0.0f; r.index = (uint16_t) io.triggers;
                pushRec(r);
                lastIo[e] = {{io.mod[0], io.mod[1], io.mod[2]}, io.triggers, io.triggerStrength, aud};
            }
            if (aud) { AudioRec a; a.sample = t; a.engine = (uint8_t) e; std::copy_n(s.injectedAudio(e), MatterSynth::kFrame, a.x); if (!audioRing.push(a)) dropped.fetch_add(1); }
        }
        if (++obsCounter >= kObsEveryFrames) { obsCounter = 0; observe(s, t); }
    }

    void observe(MatterSynth& s, uint64_t t) {
        Obs o; o.sample = t;
        for (int i = 0; i < 256; ++i) o.cells[i] = s.organismE.ca.cells[(size_t) i];
        float vmax = 1e-9f; for (float v : s.organismE.rd.v) vmax = std::max(vmax, v);
        for (int i = 0; i < 256; ++i) o.rd[i] = (uint8_t) std::lround(255.0f * s.organismE.rd.v[(size_t) i] / vmax);
        float gmax = 1e-9f; for (float v : s.globalMath.grid) gmax = std::max(gmax, v);
        for (int i = 0; i < 256; ++i) o.gmGrid[i] = (uint8_t) std::lround(255.0f * s.globalMath.grid[i] / gmax);
        for (int k = 0; k < 3; ++k) o.lorenz[k] = (float) s.entropyE.lastLorenz[k];
        o.logistic = s.entropyE.lastLogistic; o.julia = s.entropyE.lastJulia;
        for (int k = 0; k < 3; ++k) { o.gmOut[k] = s.globalMath.out[k]; o.modOut[k] = s.slots[k].engine->io.modOut; o.voices[k] = (uint16_t) s.slots[k].engine->activeVoices(); }
        o.events[0] = 0; o.events[1] = (uint32_t) s.organismE.eventsEmitted; o.events[2] = (uint32_t) s.globalMath.totalEvents[0];
        o.gmAlgo = (uint8_t) s.globalMath.algorithm; o.bhType = (uint8_t) s.behaviour.type; o.bhOn = s.behaviour.on >= 0.5f; o.bhPhase = s.behaviour.phase;
        o.frozen = s.freezeAll; o.morphPos = s.morph.position; o.morphAmt = s.morph.amount;
        for (int r = 0; r < kNumRoutes; ++r) o.routeMod[r] = s.interaction.lastModValue[r];
        for (int k = 0; k < kModes; ++k) o.modeEnergy[k] = s.matterE.lastModeEnergy[k];
        if (!obsRing.push(o)) dropped.fetch_add(1);
    }

    // ------------------------------------------------------------------ playback
    void startPlayback(MatterSynth& s, uint64_t sample) {
        const unsigned sc = rec.scope;
        if (mode == PlayMode::Exact) s.copyStateFrom(*snapshot, sc);
        else regenerateStart(s, sc);
        playStart = sample; playCursor = 0; pauseFrames = 0;
        evCursor = midiCursor = audioCursor = 0;
        for (auto& io : playIo) io = {{0, 0, 0}, 0, 1.0f, false};
        s.transportOverride = (sc & 8u) != 0;
        state.store(REC_PLAYING);
    }
    void regenerateStart(MatterSynth& s, unsigned sc) {
        // initial conditions only: recorded parameter values + seeds, clean internal state
        for (const auto& r : rec.events) {
            if (r.sample != 0 || r.d[0] != 1) continue;
            if (r.kind == REC_PARAM && (sc & (1u << r.engine))) *s.engineParam(r.index).value = r.v[0];
            if (r.kind == REC_GPARAM && (sc & 8u)) *s.globalParam(r.index).value = r.v[0];
        }
        s.regenerateReset(sc, rec.seeds);
        for (const auto& r : rec.events)          // mixer smoothers start at the recorded initial levels
            if (r.sample == 0 && r.d[0] == 1 && r.kind == REC_SLOT && (sc & (1u << r.engine)))
                s.slots[r.engine].gain.reset(r.v[0] >= 0.5f && r.v[1] < 0.5f ? r.v[2] : 0.0f);
    }
    void stopPlayback(MatterSynth& s) {
        const unsigned sc = rec.scope;
        state.store(REC_READY);
        s.transportOverride = false;
        for (int e = 0; e < 3; ++e) if (sc & (1u << e)) { MidiEvent off; off.type = MidiType::AllNotesOff; s.deliverRecorded(e, off); }
    }

    // frame start: end/loop handling, then every record stamped for this frame; global inputs now
    void playPreFrame(MatterSynth& s, uint64_t sample) {
        if (sample - playStart >= rec.length) {                    // end of the recording
            if (loop.load()) startPlayback(s, sample);
            else { stopPlayback(s); return; }
        }
        const uint64_t rel = sample - playStart;
        playCursor = rel;
        const unsigned sc = rec.scope;
        while (evCursor < rec.events.size() && rec.events[evCursor].sample <= rel) {
            const auto& r = rec.events[evCursor++];
            switch (r.kind) {
                case REC_PARAM: playEngineParam[r.index] = r.v[0]; break;
                case REC_GPARAM: playGlobalParam[r.index] = r.v[0]; break;
                case REC_SLOT: playSlot[r.engine] = {r.v[0] >= 0.5f, r.v[1] >= 0.5f, r.v[2], r.v[3], (int) r.index - 1}; break;
                case REC_MASTER: if (sc & 8u) s.masterGain = r.v[0]; break;
                case REC_IO: playIo[r.engine] = {{r.v[0], r.v[1], r.v[2]}, (int) r.index, r.v[3], r.v[4] >= 0.5f}; break;
                case REC_FREEZE: if (sc & 8u) s.freezeAll = r.index != 0; break;
            case REC_FRAMETIME: if (sc & 8u) { s.overrideBpm = r.d[0]; s.overridePpq = r.d[1]; s.overridePlaying = r.index != 0; } break;
                default: break;   // MIDI, governor and engine transport are dispatched sample-accurately in dispatchDue
            }
        }
        if (sc & 8u) for (int i = 0; i < s.globalParamCount(); ++i) *s.globalParam(i).value = playGlobalParam[(size_t) i];
        for (int e = 0; e < 3; ++e) if (sc & (1u << e)) {     // mixer: latched by the synth right after this hook
            auto& sl = s.slots[e];
            sl.enabled = playSlot[e].enabled; sl.mute = playSlot[e].mute; sl.volume = playSlot[e].volume; sl.pan = playSlot[e].pan; sl.midiChannel = playSlot[e].channel;
        }
    }

    // after the frame's computations: engine parameters (after morph), mixer and, in EXACT mode,
    // the engines' recorded incoming modulation / triggers / routed audio
    void playPostFrame(MatterSynth& s) {
        const unsigned sc = rec.scope;
        const uint64_t rel = playCursor;
        for (int i = 0; i < s.engineParamCount(); ++i) if (sc & (1u << s.engineOfParam(i))) *s.engineParam(i).value = playEngineParam[(size_t) i];
        for (int e = 0; e < 3; ++e) {
            if (!(sc & (1u << e))) continue;
            if (mode != PlayMode::Exact) continue;
            auto& io = s.slots[e].engine->io;
            for (int d = 0; d < 3; ++d) io.mod[d] = playIo[e].mod[d];
            io.triggers = playIo[e].triggers; io.triggerStrength = playIo[e].strength;
            playIo[e].triggers = 0;                       // triggers belong to their frame only
            bool aud = false;
            while (audioCursor < rec.audio.size() && rec.audio[audioCursor].sample < rel) ++audioCursor;
            for (size_t k = audioCursor; k < rec.audio.size() && rec.audio[k].sample == rel; ++k)
                if (rec.audio[k].engine == e) { std::copy_n(rec.audio[k].x, MatterSynth::kFrame, s.injectedAudioW(e)); aud = true; }
            s.setInjectedActive(e, aud);
        }
    }
};

// ------------------------------------------------------------------------------ EXPORT
inline bool StateRecorder::exportJson(const std::string& path) const {
    if (!hasRecording() || !live) return false;
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return false;
    const auto& s = *live;
    static const char* eng[] = {"MATTER", "ORGANISM", "ENTROPY"};
    auto pname = [&](int i) { return std::string(eng[s.engineOfParam(i)]) + "/" + s.engineParam(i).name; };
    std::fprintf(f, "{\n  \"format\": \"MATTER state recording\",\n  \"version\": 1,\n  \"sampleRate\": %.1f,\n  \"lengthSamples\": %llu,\n  \"lengthSeconds\": %.6f,\n",
                 rec.sampleRate, (unsigned long long) rec.length, (double) rec.length / rec.sampleRate);
    std::fprintf(f, "  \"scope\": [");
    bool first = true;
    for (int e = 0; e < 3; ++e) if (rec.scope & (1u << e)) { std::fprintf(f, "%s\"%s\"", first ? "" : ", ", eng[e]); first = false; }
    if (rec.scope & 8u) std::fprintf(f, ", \"GLOBAL\"");
    std::fprintf(f, "],\n  \"seeds\": [%llu, %llu, %llu],\n  \"droppedRecords\": %llu,\n",
                 (unsigned long long) rec.seeds[0], (unsigned long long) rec.seeds[1], (unsigned long long) rec.seeds[2], (unsigned long long) rec.dropped);
    std::fprintf(f, "  \"playback\": {\"exact\": \"initial snapshot + every recorded input incl. inter-engine modulation, events and routed audio\", \"regenerate\": \"seeds + initial parameters + MIDI/parameter/mixer/transport inputs\"},\n");
    // events
    static const char* mt[] = {"noteOn", "noteOff", "pitchBend", "channelPressure", "polyPressure", "cc", "allNotesOff"};
    std::fprintf(f, "  \"events\": [\n");
    size_t n = 0;
    for (const auto& r : rec.events) {
        std::fprintf(f, "%s    {\"t\": %llu, ", n++ ? ",\n" : "", (unsigned long long) r.sample);
        switch (r.kind) {
            case REC_MIDI: std::fprintf(f, "\"type\": \"midi\", \"engine\": \"%s\", \"status\": \"%s\", \"channel\": %d, \"data\": %d, \"value\": %.6f}", eng[r.engine], mt[(int) r.midi.type], r.midi.channel + 1, r.midi.note, r.midi.value); break;
            case REC_PARAM: std::fprintf(f, "\"type\": \"parameter\", \"name\": \"%s\", \"value\": %.7g%s}", pname(r.index).c_str(), r.v[0], r.d[0] == 1 ? ", \"initial\": true" : ""); break;
            case REC_GPARAM: std::fprintf(f, "\"type\": \"globalParameter\", \"name\": \"%s\", \"value\": %.7g%s}", s.globalParam(r.index).name, r.v[0], r.d[0] == 1 ? ", \"initial\": true" : ""); break;
            case REC_IO: std::fprintf(f, "\"type\": \"engineInput\", \"engine\": \"%s\", \"mod\": [%.6f, %.6f, %.6f], \"triggers\": %d, \"strength\": %.4f, \"routedAudio\": %s}", eng[r.engine], r.v[0], r.v[1], r.v[2], r.index, r.v[3], r.v[4] >= 0.5f ? "true" : "false"); break;
            case REC_SLOT: std::fprintf(f, "\"type\": \"mixer\", \"engine\": \"%s\", \"on\": %s, \"mute\": %s, \"volume\": %.4f, \"pan\": %.4f, \"midiChannel\": %d}", eng[r.engine], r.v[0] >= 0.5f ? "true" : "false", r.v[1] >= 0.5f ? "true" : "false", r.v[2], r.v[3], (int) r.index - 1); break;
            case REC_GOV: std::fprintf(f, "\"type\": \"cpuGovernor\", \"engine\": \"%s\", \"voiceLimit\": %d}", eng[r.engine], r.index); break;
            case REC_TRANSPORT: std::fprintf(f, "\"type\": \"transport\", \"bpm\": %.4f, \"ppq\": %.6f, \"playing\": %s%s}", r.d[0], r.d[1], r.index ? "true" : "false", r.engine == 1 ? ", \"initial\": true" : ""); break;
            case REC_MASTER: std::fprintf(f, "\"type\": \"masterGain\", \"value\": %.5f}", r.v[0]); break;
            case REC_FRAMETIME: std::fprintf(f, "\"type\": \"frameTime\", \"bpm\": %.4f, \"ppq\": %.9f, \"playing\": %s}", r.d[0], r.d[1], r.index ? "true" : "false"); break;
            case REC_FREEZE: std::fprintf(f, "\"type\": \"freeze\", \"on\": %s}", r.index ? "true" : "false"); break;
            default: std::fprintf(f, "\"type\": \"unknown\"}");
        }
    }
    std::fprintf(f, "\n  ],\n  \"routedAudioFrames\": %zu,\n", rec.audio.size());
    // observations
    auto hex = [&](const uint8_t* b, int len) { static const char* d = "0123456789abcdef"; std::string out; out.reserve((size_t) len * 2); for (int i = 0; i < len; ++i) { out += d[b[i] >> 4]; out += d[b[i] & 15]; } return out; };
    std::fprintf(f, "  \"observationIntervalSamples\": %d,\n  \"observations\": [\n", kObsEveryFrames * MatterSynth::kFrame);
    n = 0;
    for (const auto& o : rec.obs) {
        std::fprintf(f, "%s    {\"t\": %llu, \"organism\": {\"cells\": \"%s\", \"reactionDiffusion\": \"%s\", \"events\": %u}, ", n++ ? ",\n" : "",
                     (unsigned long long) o.sample, hex(o.cells, 256).c_str(), hex(o.rd, 256).c_str(), o.events[1]);
        std::fprintf(f, "\"entropy\": {\"lorenz\": [%.5f, %.5f, %.5f], \"logistic\": %.5f, \"julia\": %.5f}, ", o.lorenz[0], o.lorenz[1], o.lorenz[2], o.logistic, o.julia);
        std::fprintf(f, "\"matter\": {\"modeEnergy\": [");
        for (int k = 0; k < kModes; ++k) std::fprintf(f, "%s%.3e", k ? ", " : "", o.modeEnergy[k]);
        std::fprintf(f, "]}, \"globalMath\": {\"algorithm\": \"%s\", \"out\": [%.5f, %.5f, %.5f], \"grid\": \"%s\"}, ", globalAlgorithmName(o.gmAlgo), o.gmOut[0], o.gmOut[1], o.gmOut[2], hex(o.gmGrid, 256).c_str());
        std::fprintf(f, "\"behaviour\": {\"on\": %s, \"type\": \"%s\", \"phase\": %.4f}, \"morph\": {\"position\": %.4f, \"amount\": %.4f}, \"frozen\": %s, ",
                     o.bhOn ? "true" : "false", behaviourName(o.bhType), o.bhPhase, o.morphPos, o.morphAmt, o.frozen ? "true" : "false");
        std::fprintf(f, "\"routeModulation\": [%.4f, %.4f, %.4f, %.4f, %.4f, %.4f], \"engineOutputs\": [%.4f, %.4f, %.4f], \"voices\": [%u, %u, %u]}",
                     o.routeMod[0], o.routeMod[1], o.routeMod[2], o.routeMod[3], o.routeMod[4], o.routeMod[5], o.modOut[0], o.modOut[1], o.modOut[2], o.voices[0], o.voices[1], o.voices[2]);
    }
    std::fprintf(f, "\n  ]\n}\n");
    std::fclose(f);
    return true;
}

} // namespace matter
