// ENGINE 2 — ORGANISM : generative event & organic pulse synthesis.
//
// Generative core (runs on the audio thread, fixed memory):
//   * 16x16 multi-state cellular automaton (INACTIVE/ACTIVE/EXCITED/DECAYING/MUTATING),
//     six selectable life-like rule systems.
//   * 16x16 Gray–Scott reaction–diffusion. Coupled both ways (INTERACTION):
//     live cells inject activator, high inhibitor concentration suppresses births.
//     The RD concentration under a cell selects the event's sound category, so the
//     RD field partitions the matrix into evolving timbral regions.
//   * Stochastic events (Poisson-like extra events, DENSITY).
//   * Controlled random walk (MOVEMENT) shifts the pitch mapping across the matrix.
//   * Recursive event structures (COMPLEXITY): each event spawns sub-events at
//     step/2, step/4, ... with decaying amplitude and a 3:2 frequency relation.
// Each generation = one clock tick. Every newly born (EXCITED) cell emits an event:
//   column -> time offset inside the step + stereo position, row -> pitch.
// Synthesis: 32 event voices, four categories IMPULSE / NOISE / RESONANT / MICROTONAL.
// Modes: GENERATIVE (self-running) and PLAY (MIDI notes drive events at their pitch).
// Clock: SYNC (host tempo/ppq, division, swing, humanize) or FREE (internal, irregular).
#pragma once
#include "../Core/Common.h"
#include "../Mathematics/GenerativeSystems.h"
#include "../Mathematics/ChaoticSystems.h"

namespace matter {

enum EventCategory { EV_IMPULSE = 0, EV_NOISE, EV_RESONANT, EV_MICROTONAL };

class OrganismEngine : public EngineBase {
public:
    static constexpr int W = 16, H = 16;
    // ---- parameters ----
    float growth, density, mutation, energy, decay, interaction, movement, complexity;
    float rule, clockMode, division, swing, humanize, freeRate, irregularity;
    float playMode, freeze, baseFreq, edo, brightness, variation, categoryForce;
    ParamList<28> params;

    // diagnostics
    CellularAutomaton<W, H> ca;
    ReactionDiffusion<W, H> rd;
    uint64_t eventsEmitted = 0, ticks = 0;
    uint64_t revivals = 0;
    uint64_t birthEvents = 0, stochasticEvents = 0, recursiveEvents = 0, playEvents = 0, frozenEvents = 0;
    static constexpr int kLogMax = 4096;
    int onsetLog[kLogMax] {}; int onsetLogCount = 0; long long samplePos = 0;
    int categoryCount[4] {};

    OrganismEngine() {
        params.add("GROWTH", &growth, 0, 1, 0.85f);
        params.add("DENSITY", &density, 0, 1, 0.5f);
        params.add("MUTATION", &mutation, 0, 1, 0.05f);
        params.add("ENERGY", &energy, 0, 1, 0.7f);
        params.add("DECAY", &decay, 0, 1, 0.4f);
        params.add("INTERACTION", &interaction, 0, 1, 0.3f);
        params.add("MOVEMENT", &movement, 0, 1, 0.3f);
        params.add("COMPLEXITY", &complexity, 0, 1, 0.3f);
        params.add("rule", &rule, 0, kNumRules - 1, 0, true);
        params.add("clock(0=sync,1=free)", &clockMode, 0, 1, 1, true);
        params.add("sync.division", &division, 0, 5, 2, true);   // 1/4,1/8,1/16,1/32,1/8T,1/16 quintuplet
        params.add("sync.swing", &swing, 0, 1, 0.0f);
        params.add("sync.humanize", &humanize, 0, 1, 0.0f);
        params.add("free.rate", &freeRate, 0, 1, 0.5f);           // 1..32 Hz
        params.add("free.irregularity", &irregularity, 0, 1, 0.3f);
        params.add("mode(0=gen,1=play)", &playMode, 0, 1, 0, true);
        params.add("FREEZE", &freeze, 0, 1, 0, true);
        params.add("event.frequency", &baseFreq, 0, 1, 0.4f);     // 40..1000 Hz base
        params.add("event.tuningEDO", &edo, 5, 31, 19, true);
        params.add("event.spectral", &brightness, 0, 1, 0.5f);
        params.add("event.variation", &variation, 0, 1, 0.2f);
        params.add("event.category(4=RD)", &categoryForce, 0, 4, 4, true);
    }

    const char* name() const override { return "ORGANISM"; }
    // Interaction-matrix destinations: DENSITY, ENERGY, MUTATION
    const char* modDestName(int k) const override { static const char* d[] = {"DENSITY", "ENERGY", "MUTATION"}; return d[k % 3]; }
    ExpressionState expr;
    // Visualizer state (audio thread writes, DSP never reads): the last 64 events with their
    // matrix cell and category, the current row shift (movement) and per-category counts.
    struct VizEvent { uint8_t x = 0, y = 0, cat = 0, source = 0; };   // source: 0 birth, 1 stochastic, 2 play, 3 routed, 4 frozen
    struct Viz { VizEvent ev[64]; uint64_t write = 0; int shift = 0; } viz;
    // generative initial condition (presets): a new seed and a starting cell pattern (or, with
    // none, a fresh random pattern from the seed). Sounding events and held notes continue.
    void setInitialCondition(uint64_t newSeed, const uint8_t* cells) {
        seed = newSeed; rng.reseed(seed);
        ca.clear();
        if (cells) for (int i = 0; i < W * H; ++i) ca.cells[(size_t) i] = cells[i] <= MUTATING ? cells[i] : 0;
        else ca.randomise(rng, 0.3f);
        rd.reset(rng); stagnant = 0;
        // the generative process restarts too: scheduled (not yet sounding) events are dropped and
        // the free clock / random walk start over, so the same preset evolves the same way
        pendingCount = 0; freeCounter = 0; freePeriod = sr / 8.0f; walk.value = 0.5f;
    }
    int frozenCountPublic() const { return frozenCount; }
    const auto& frozenCell(int i) const { return frozen[i]; }
    void vizEvent(int x, int y, int cat, int source) { auto& e = viz.ev[viz.write & 63]; e.x = (uint8_t) x; e.y = (uint8_t) y; e.cat = (uint8_t) cat; e.source = (uint8_t) source; ++viz.write; }
    VoiceAllocator notes; // held MIDI notes in PLAY mode

    void setSeed(uint64_t s) override { seed = s; }
    void prepare(float sampleRate, int) override {
        sr = sampleRate; reset();
        modDecay = std::exp(-1.0f / (0.15f * sr)); inRelease = std::exp(-1.0f / (0.03f * sr));
    }
    void reset() override {
        rng.reseed(seed);
        ca.clear(); ca.randomise(rng, 0.3f);
        rd.reset(rng);
        for (auto& v : ev) v = EventVoice {};
        for (auto& s : notes.slots) s = VoiceSlot {};
        pendingCount = 0; frozenCount = 0; wasFrozen = false; stagnant = 0; revivals = 0; modEnv = 0; inEnv = 0; inGate = false;
        stepPhase = 0; stepIndex = -1; freePeriod = sr / 8.0f; freeCounter = 0;
        walk.value = 0.5f;
        eventsEmitted = ticks = 0; onsetLogCount = 0; samplePos = 0;
        birthEvents = stochasticEvents = recursiveEvents = playEvents = frozenEvents = 0;
        for (auto& c : categoryCount) c = 0;
        expr.clearPerformance();
    }
    void setTransport(double b, double ppq, bool playing) override { bpm = b; hostPpq = ppq; hostPlaying = playing; havePpq = true; }

    int activeVoices() const override { int n = 0; for (auto& v : ev) n += v.active ? 1 : 0; return n; }
    int heldNotes() const { return notes.heldCount(); }
    uint64_t voiceSteals() const override { return evSteals; }
    int pendingEvents() const { return pendingCount; }
    int evLimit = kMaxVoices;
    void setVoiceLimit(int n) override {
        evLimit = std::max(1, std::min(kMaxVoices, n));
        for (int i = evLimit; i < kMaxVoices; ++i) if (ev[i].active) ev[i].decayCoef = std::min(ev[i].decayCoef, 0.995f); // quick fade
    }
    int voiceLimit() const override { return evLimit; }

    void handleMidi(const MidiEvent& e) override {
        switch (e.type) {
            case MidiType::NoteOn: {
                if (e.value <= 0) { noteOff(e.note, e.channel); break; }
                const int i = notes.allocate(e.note, e.channel);
                noteVel[i] = e.value;
                if (playMode >= 0.5f) // immediate, sample-accurate event at the note's pitch
                    trigger(playCategory(e.note), midiToHz(e.note), e.value * (0.4f + 0.6f * effEnergy()), 0.5f, e.channel, e.note);
                break;
            }
            case MidiType::NoteOff: noteOff(e.note, e.channel); break;
            case MidiType::AllNotesOff: for (auto& s : notes.slots) s = VoiceSlot {}; break;
            default: {
                const bool was = expr.sustain; expr.apply(e);
                if (was && !expr.sustain) notes.pedalUp([this](int i) { notes.slots[i].active = false; });
            }
        }
    }

    void process(float* L, float* R, int n) override {
        if (clockMode < 0.5f && havePpq && hostPlaying) { // SYNC: lock phase to the host's musical position
            static const double divPpq[6] = {1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 0.2};
            const double ph = hostPpq / divPpq[(int) clampf(division, 0, 5)];
            if (std::fabs(ph - stepPhase) > 1e-3) { stepPhase = ph; stepIndex = (long long) std::ceil(ph - 1e-9) - 1; }
            havePpq = false;
        }
        // event routing: each external trigger becomes an immediate event at a random cell
        eventOrigin = io.triggerStrength * EngineIO::kHopDecay;    // events caused by routing are derived
        for (; io.triggers > 0; --io.triggers) {
            const int c = rng.below(W * H), x = c % W, y = c / W;
            const float f = (40.0f * std::pow(25.0f, baseFreq)) * std::exp2((float) y * 3.0f / edo);
            const int cat = categoryForce < 3.5f ? (int) categoryForce : rdCategory(x, y);
            trigger(cat, f, effEnergy() * clampf(io.triggerStrength, 0, 1), (float) x / (W - 1), -1, -1);
            vizEvent(x, y, cat, 3);
        }
        eventOrigin = 1.0f;
        for (int i = 0; i < n; ++i) {
            // audio routing: onsets in the incoming audio (envelope follower + hysteresis) trigger events
            if (io.audioIn) {
                const float a = std::fabs(io.audioIn[i]);
                inEnv = a > inEnv ? a : inEnv * inRelease;
                if (!inGate && inEnv > 0.12f) { inGate = true; ++io.triggers; io.triggerStrength = clampf(inEnv * 2.0f, 0.2f, 1.0f); }
                else if (inGate && inEnv < 0.05f) inGate = false;
            }
            if (io.triggers > 0 && io.audioIn) {     // audio-onset events start at the onset sample
                const int c = rng.below(W * H);
                eventOrigin = EngineIO::kHopDecay;
                trigger(categoryForce < 3.5f ? (int) categoryForce : rdCategory(c % W, c / W),
                        (40.0f * std::pow(25.0f, baseFreq)) * std::exp2((float) (c / W) * 3.0f / edo), effEnergy() * io.triggerStrength, 0.5f, -1, -1);
                io.triggers = 0; eventOrigin = 1.0f;
            }
            modEnv *= modDecay;
            if (clockTick()) onTick();
            // release scheduled events whose time has come
            for (int p = 0; p < pendingCount;) {
                if (pending[p].delay <= 0) {
                    const auto& q = pending[p];
                    trigger(q.cat, q.freq, q.amp, q.pan, q.channel, -1);
                    pending[p] = pending[--pendingCount];
                } else { --pending[p].delay; ++p; }
            }
            float l = 0, r = 0;
            for (auto& v : ev) if (v.active) renderEvent(v, l, r);
            L[i] += l; R[i] += r;
            ++samplePos;
        }
        io.modOut = clampf(modEnv, 0.0f, 1.0f);
    }

    // GENERATIVE FREEZE introspection
    bool isFrozen() const { return freeze >= 0.5f; }

private:
    float sr = 48000; uint64_t seed = 777;
    Rng rng {777};
    RandomWalk walk;
    double bpm = 120, hostPpq = 0; bool hostPlaying = false, havePpq = false;
    double stepPhase = 0; long long stepIndex = 0;
    float freePeriod = 6000, freeCounter = 0;
    float noteVel[kMaxVoices] {};
    uint64_t evSteals = 0;

    struct Pending { int delay; int cat; float freq, amp, pan; int channel; };
    static constexpr int kMaxPending = 256;
    Pending pending[kMaxPending]; int pendingCount = 0;

    struct Frozen { int x, y; };
    Frozen frozen[W * H]; int frozenCount = 0; bool wasFrozen = false;

    struct EventVoice {
        bool active = false; int cat = 0, channel = -1, note = -1;
        float t = 0, dur = 1, amp = 0, freq = 100, bright = 0.5f, pan = 0.5f, env = 0, decayCoef = 0.999f;
        float s1 = 0, s2 = 0;                  // SVF state
        float zr[3] {}, zi[3] {}, mr[3] {}, mc[3] {}, ms[3] {};   // resonant modes
        float phase = 0, mphase = 0, glide = 1;
    };
    EventVoice ev[kMaxVoices];

    void noteOff(int note, int ch) { notes.release(note, ch, expr.sustain, [this](int i) { notes.slots[i].active = false; }); }

    int playCategory(int note) const {
        if (categoryForce < 3.5f) return (int) categoryForce;
        return rdCategory(note % W, (note / W) % H);
    }
    int rdCategory(int x, int y) const {
        float vmax = 1e-6f; for (float v : rd.v) vmax = std::max(vmax, v);
        const float c = std::sqrt(rd.v[y * W + x] / vmax);   // normalised inhibitor concentration (sqrt spreads low values)
        return clampf(c * 4.0f, 0, 3.999f);
    }

    // ---- clock: returns true on a generation tick ----
    bool clockTick() {
        if (clockMode < 0.5f) { // SYNC
            static const double divPpq[6] = {1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 0.2}; // quarter = 1 ppq
            const double stepPpq = divPpq[(int) clampf(division, 0, 5)];
            // swing: odd steps are delayed by swing * half a step
            const double threshold = (double) (stepIndex + 1) + (((stepIndex + 1) & 1) ? swing * 0.5 : 0.0);
            const bool tick = stepPhase >= threshold;
            if (tick) ++stepIndex;
            stepPhase += bpm / 60.0 / sr / stepPpq;
            return tick;
        }
        // FREE: own clock, period modulated by an irregular random walk (non-metric)
        freeCounter += 1.0f;
        if (freeCounter >= freePeriod) {
            freeCounter -= freePeriod;
            const float hz = std::pow(32.0f, freeRate);                 // 1..32 Hz
            walk.step = 0.05f + 0.25f * irregularity; walk.pull = 0.5f;
            const float w = walk.update(rng);
            freePeriod = sr / hz * (1.0f + irregularity * 1.6f * (w - 0.5f) + irregularity * 0.3f * rng.bi());
            freePeriod = std::max(freePeriod, sr * 0.004f);
            return true;
        }
        return false;
    }
    float currentStepSamples() const {
        if (clockMode < 0.5f) {
            static const double divPpq[6] = {1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 0.2};
            return (float) (60.0 / bpm * divPpq[(int) clampf(division, 0, 5)] * sr);
        }
        return freePeriod;
    }

    void onTick() {
        ++ticks;
        const bool frozenNow = freeze >= 0.5f || io.freeze;
        if (frozenNow && !wasFrozen) { // capture the current generation's events
            frozenCount = 0;
            for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
                if (ca.cells[y * W + x] == EXCITED || ca.cells[y * W + x] == ACTIVE) frozen[frozenCount++] = {x, y};
        }
        wasFrozen = frozenNow;
        if (!frozenNow) {
            ca.rule = (int) rule;
            ca.birthProbability = 0.25f + 0.75f * growth;
            const float mut = clampf(mutation + io.mod[2], 0, 1);
            ca.mutationRate = mut * mut * 0.08f;
            ca.decayGens = 1 + (int) (decay * 6);
            // reaction–diffusion: 3 sub-steps per generation, coupled to the automaton
            for (int i = 0; i < W * H; ++i) if (ca.cells[i] == EXCITED) rd.v[i] = clampf(rd.v[i] + 0.3f * interaction, 0, 1);
            rd.feed = 0.030f + 0.02f * growth; rd.kill = 0.058f + 0.006f * decay;
            for (int k = 0; k < 3; ++k) rd.step();
            float vmax = 1e-6f; for (float v : rd.v) vmax = std::max(vmax, v);
            float inhibit[W * H]; for (int i = 0; i < W * H; ++i) inhibit[i] = rd.v[i] / vmax;
            ca.step(rng, inhibit, interaction * 0.8f);
            // keep the organism alive: re-seed a dying colony, and break up a frozen one (still lifes
            // and blinkers produce no births, i.e. no events) after 3 generations without a birth
            if (ca.population() < 3) for (int k = 0; k < 12; ++k) ca.cells[rng.below(W * H)] = ACTIVE;
            stagnant = ca.births == 0 ? stagnant + 1 : 0;
            if (stagnant >= 3) {
                const int cx = rng.below(W), cy = rng.below(H);
                for (int k = 0; k < 10; ++k) ca.at(cx + rng.below(5) - 2, cy + rng.below(5) - 2) = ACTIVE;
                stagnant = 0; ++revivals;
            }
        }
        walk.step = 0.002f + 0.12f * movement; walk.pull = 0.0f;
        const float focus = walk.update(rng);
        const int shift = (int) (focus * H * movement * 2.0f);
        viz.shift = shift;
        const float step = currentStepSamples();

        if (playMode >= 0.5f) { // PLAY: held notes retrigger when their CA row has births
            for (int i = 0; i < kMaxVoices; ++i) {
                const auto& s = notes.slots[i];
                if (!(s.active && (s.held || s.sustained))) continue;
                const int row = s.note % H; int births = 0, col = 0;
                for (int x = 0; x < W; ++x) if (ca.cells[row * W + x] == EXCITED) { ++births; col = x; }
                if (births > 0 || (frozenNow && rng.uni() < 0.5f)) {
                    ++playEvents; vizEvent(col, row, playCategory(s.note), 2);
                    const int c = expr.chan(s.channel);
                    const float press = expr.pressure[c];
                    schedule(playCategory(s.note), midiToHz((float) s.note),
                             noteVel[i] * (0.3f + 0.7f * effEnergy()) * (0.6f + 0.4f * press), (float) col / W,
                             (int) (col / (float) W * step * 0.9f), s.channel, 0, step);
                }
            }
            return;
        }
        // GENERATIVE: events from births (or from the frozen generation)
        const float dens = clampf(density + io.mod[0], 0, 1);
        int maxEvents = 1 + (int) (dens * 15.0f);
        int emitted = 0;
        auto emitCell = [&](int x, int y, uint64_t& counter) {
            if (emitted >= maxEvents) return;
            ++counter;
            vizEvent(x, y, categoryForce < 3.5f ? (int) categoryForce : rdCategory(x, y), &counter == &stochasticEvents ? 1 : &counter == &frozenEvents ? 4 : 0);
            const int row = (y + shift) % H;
            const float f = (40.0f * std::pow(25.0f, baseFreq)) * std::exp2((float) row * 3.0f / edo);
            const int cat = categoryForce < 3.5f ? (int) categoryForce : rdCategory(x, y);
            int delay = (int) ((float) x / W * step * 0.9f);
            if (clockMode < 0.5f && humanize > 0) delay += (int) (humanize * 0.1f * step * rng.bi());
            schedule(cat, f, effEnergy() * (0.5f + 0.5f * rd.u[y * W + x]), (float) x / (W - 1), std::max(0, delay), -1, 0, step);
            ++emitted;
        };
        if (frozenNow) { for (int i = 0; i < frozenCount; ++i) emitCell(frozen[i].x, frozen[i].y, frozenEvents); }
        else {
            // visit cells starting at a random offset so DENSITY caps do not bias one corner
            const int start = rng.below(W * H);
            for (int k = 0; k < W * H; ++k) { const int i = (start + k) % (W * H); if (ca.cells[i] == EXCITED) emitCell(i % W, i / W, birthEvents); }
            // stochastic events
            const int extra = (int) (dens * dens * 3.0f * rng.uni() + 0.5f);
            for (int k = 0; k < extra; ++k) { const int i = rng.below(W * H); emitCell(i % W, i / W, stochasticEvents); }
        }
    }

    // schedules an event and its recursive children
    void schedule(int cat, float freq, float amp, float pan, int delay, int channel, int depth, float step) {
        if (pendingCount < kMaxPending) pending[pendingCount++] = {delay, cat, freq, amp, pan, channel};
        const int maxDepth = (int) (complexity * 3.0f + 0.5f);
        if (depth < maxDepth && rng.uni() < 0.75f) {
            const float sub = step / (float) (2 << depth);
            ++recursiveEvents;
            schedule(cat, freq * 1.5f, amp * 0.6f, clampf(pan + 0.2f * rng.bi(), 0, 1), delay + (int) sub, channel, depth + 1, step);
        }
    }

    float effEnergy() const { return clampf(energy + io.mod[1], 0, 1); }
    int stagnant = 0;
    float modEnv = 0, modDecay = 0.9999f, inEnv = 0, inRelease = 0.999f, eventOrigin = 1.0f; bool inGate = false;

    void trigger(int cat, float freq, float amp, float pan, int channel, int note) {
        // pick free voice, else steal the quietest
        int best = -1; float q = 1e9f;
        for (int i = 0; i < evLimit; ++i) {
            if (!ev[i].active) { best = i; break; }
            if (ev[i].env * ev[i].amp < q) { q = ev[i].env * ev[i].amp; best = i; }
        }
        if (ev[best].active) ++evSteals;
        EventVoice& v = ev[best];
        v = EventVoice {};
        const float var = variation;
        v.active = true; v.cat = cat; v.channel = channel; v.note = note;
        v.freq = freq * (1.0f + 0.06f * var * rng.bi());
        v.amp = clampf(amp * (1.0f + 0.4f * var * rng.bi()), 0, 1.5f);
        v.bright = clampf(brightness + 0.3f * var * rng.bi(), 0, 1);
        v.pan = pan;
        const float durSec = (0.01f + 0.6f * decay * decay) * (cat == EV_IMPULSE ? 0.3f : 1.0f) * (1.0f + 0.5f * var * rng.bi());
        v.dur = std::max(16.0f, durSec * sr);
        v.decayCoef = std::exp(-6.9f / v.dur);   // -60 dB over the duration
        v.env = 1.0f;
        v.glide = 1.0f + 0.05f * var * rng.uni() + (cat == EV_IMPULSE ? 0.5f + 6.0f * v.bright : 0.0f);   // IMPULSE: spectral = sweep depth
        if (cat == EV_RESONANT) {
            const float ratios[3] = {1.0f, 2.756f * (1.0f + 0.03f * var * rng.bi()), 5.404f};
            for (int k = 0; k < 3; ++k) {
                const float f = std::min(freq * ratios[k], 0.45f * sr);
                v.mc[k] = std::cos(kTwoPi * f / sr); v.ms[k] = std::sin(kTwoPi * f / sr);
                v.mr[k] = std::exp(-6.9f / (v.dur * (1.0f - 0.25f * k) * (0.5f + v.bright)));
                v.zr[k] = v.amp / (1.0f + k * (1.5f - v.bright));      // struck: initial displacement
            }
        }
        ++eventsEmitted; ++categoryCount[cat]; ++io.eventsOut; io.eventStrength = std::max(io.eventStrength, eventOrigin);
        modEnv = std::min(1.0f, modEnv + 0.35f * v.amp);
        if (onsetLogCount < kLogMax) onsetLog[onsetLogCount++] = (int) samplePos;
    }

    void renderEvent(EventVoice& v, float& l, float& r) {
        float bendF = 1.0f;
        if (v.channel >= 0) bendF = std::exp2(expr.bend[expr.chan(v.channel)] * expr.bendRangeSemis / 12.0f);
        float y = 0;
        switch (v.cat) {
            case EV_IMPULSE: { // mechanical micro-click: fast downward pitch sweep, very short
                v.glide = 1.0f + (v.glide - 1.0f) * 0.995f;
                v.phase += kTwoPi * v.freq * bendF * v.glide / sr; if (v.phase > kTwoPi) v.phase -= kTwoPi;
                y = std::sin(v.phase) * v.env * v.amp + (v.t < 1 + 4 * (1 - v.bright) ? (0.2f + 0.6f * v.bright) * v.amp : 0.0f);
                break;
            }
            case EV_NOISE: { // noise burst through a state-variable band-pass
                const float fc = std::min(v.freq * bendF * (1.0f + 3.0f * v.bright), 0.2f * sr);
                const float g = 2.0f * std::sin(kPi * fc / sr), q = 1.0f / (0.6f + 6.0f * v.bright);
                const float x = rng.bi() * v.env * v.amp;
                const float hp = x - v.s1 * q - v.s2; v.s1 += g * hp; v.s2 += g * v.s1;
                y = v.s1 * (0.5f + v.bright);
                break;
            }
            case EV_RESONANT: { // three struck inharmonic modes
                for (int k = 0; k < 3; ++k) {
                    const float zr = v.zr[k], zi = v.zi[k];
                    v.zr[k] = v.mr[k] * (v.mc[k] * zr - v.ms[k] * zi);
                    v.zi[k] = v.mr[k] * (v.ms[k] * zr + v.mc[k] * zi);
                    y += v.zi[k];
                }
                y *= 0.6f;
                break;
            }
            case EV_MICROTONAL: { // two-operator phase modulation, gliding into a microtonal pitch
                v.glide = 1.0f + (v.glide - 1.0f) * 0.999f;
                const float f = v.freq * bendF * v.glide;
                v.mphase += kTwoPi * f * 1.414f / sr; if (v.mphase > kTwoPi) v.mphase -= kTwoPi;
                v.phase += kTwoPi * f / sr; if (v.phase > kTwoPi) v.phase -= kTwoPi;
                y = std::sin(v.phase + 2.5f * v.bright * v.env * std::sin(v.mphase)) * v.env * v.amp * 0.5f;
                break;
            }
        }
        v.env *= v.decayCoef; v.t += 1.0f;
        l += y * std::sqrt(1.0f - v.pan) * 0.5f; r += y * std::sqrt(v.pan) * 0.5f;
        if (v.env < 1e-3f || v.t > v.dur * 1.5f) v.active = false;
    }
};

} // namespace matter
