// ENGINE 3 — ENTROPY : nonlinear & chaotic synthesis.
//
// Per voice (independent chaotic systems):
//   CHAOS GENERATOR     Lorenz attractor integrated (RK4) at audio rate. Its time step is
//                       tied to the note frequency, so the chaotic x(t) is a pitched,
//                       never-repeating waveform. CHAOS sets rho: rho < 24.74 the system
//                       settles on a fixed point (stable), above it is chaotic.
//                       Logistic map x <- r x (1-x), r = 2.8 .. 4.0 from CHAOS, iterated at a
//                       rate set by DENSITY. Its value steps the oscillator-network ratio, the
//                       feedback delay lengths and an amplitude accent: fixed point -> static,
//                       period-2/4 -> regular accent pattern, chaotic -> irregular stepping.
//   OSCILLATOR NETWORK  1..3 phase oscillators in a ring of cross phase-modulation
//                       (COMPLEXITY), frequency-modulated by Lorenz y (COUPLING). The network
//                       output is fed back into Lorenz x (bidirectional coupling).
//   FEEDBACK NETWORK    4-line feedback delay network, Hadamard mixing, tanh in the loop,
//                       delays tuned to multiples of the note period (FEEDBACK).
//   FRACTAL MODULATOR   Julia set z <- z^2 + c; smooth escape-time of a probe point that
//                       random-walks through the plane while c drifts with the Lorenz state.
//                       Result in [0,1] drives the wave-folder amount and PM index (FRACTAL DEPTH
//                       = iteration depth and modulation amount).
//   STOCHASTIC CONTROL  Bounded random walks (EVOLUTION) + noise forcing of Lorenz (TURBULENCE).
//   OUTPUT SHAPER       sine wave-folder, DC blocker, envelope, soft clip.
#pragma once
#include "../Core/Common.h"
#include "../Mathematics/ChaoticSystems.h"
#include <vector>

namespace matter {

class EntropyEngine : public EngineBase {
public:
    float chaos, complexity, feedback, turbulence, evolution, couplingP, fractalDepth, density;
    float mono, sharedChaos, attack, releaseT;
    ParamList<16> params;

    // diagnostics
    float lastJulia = 0, lastLogistic = 0;
    double lastLorenz[3] {};
    double icPerturb = 0.0;
    // visualizer: Lorenz (x, z) of the most recently started voice, one point every 8 samples
    static constexpr int kScope = 512;
    float scopeX[kScope] {}, scopeY[kScope] {}, scopeZ[kScope] {};
    // Visualizer state of the newest voice (audio thread writes, DSP never reads): oscillator
    // network phases / outputs / ratios / cross-PM index, feedback-network activity (peak of the
    // delay-network output, reset by the reader), Lorenz and logistic parameters.
    struct Viz { float phase[3] {}, out[3] {}, ratio[3] {1, 1.5f, 2}, pm = 0, fbAmt = 0, fbPeak = 0, rho = 28, r = 3.5f, w1 = 0.5f, w2 = 0.5f; int nOsc = 1; } viz;
    int scopeWrite = 0, scopeVoice = -1;   // test hook: offset added to the initial Lorenz x (sensitivity test)

    EntropyEngine() {
        params.add("CHAOS", &chaos, 0, 1, 0.6f);
        params.add("COMPLEXITY", &complexity, 0, 1, 0.5f);
        params.add("FEEDBACK", &feedback, 0, 1, 0.3f);
        params.add("TURBULENCE", &turbulence, 0, 1, 0.1f);
        params.add("EVOLUTION", &evolution, 0, 1, 0.3f);
        params.add("COUPLING", &couplingP, 0, 1, 0.4f);
        params.add("FRACTAL DEPTH", &fractalDepth, 0, 1, 0.4f);
        params.add("DENSITY", &density, 0, 1, 0.5f);
        params.add("mono", &mono, 0, 1, 0, true);
        params.add("sharedChaos", &sharedChaos, 0, 1, 0, true);
        params.add("env.attack", &attack, 0, 1, 0.05f);
        params.add("env.release", &releaseT, 0, 1, 0.3f);
    }
    const char* name() const override { return "ENTROPY"; }
    // Interaction-matrix destinations: CHAOS, FRACTAL DEPTH, FEEDBACK
    const char* modDestName(int k) const override { static const char* d[] = {"CHAOS", "FRACTAL", "FEEDBACK"}; return d[k % 3]; }
    ExpressionState expr;
    VoiceAllocator alloc;
    int userLimit = kMaxVoices;
    void setVoiceLimit(int n) override {
        userLimit = std::max(1, std::min(kMaxVoices, n));
        alloc.limit = mono >= 0.5f ? 1 : userLimit;
        for (int i = alloc.limit; i < kMaxVoices; ++i) if (alloc.slots[i].active) { alloc.slots[i].held = false; voices[i].released = true; voices[i].shed = true; }
    }
    int voiceLimit() const override { return userLimit; }

    void setSeed(uint64_t s) override { seed = s; }
    void prepare(float sampleRate, int) override {
        sr = sampleRate;
        maxDelay = 1; while (maxDelay < (int) (sr / 20.0f * 3.0f) + 4) maxDelay <<= 1;   // 3 periods of 20 Hz
        delayMem.assign((size_t) kMaxVoices * 4 * maxDelay, 0.0f);                        // allocation only here
        reset();
    }
    void reset() override {
        rng.reseed(seed);
        global.setState(0.1, 0.0, 0.0);
        std::fill(delayMem.begin(), delayMem.end(), 0.0f);
        for (int i = 0; i < kMaxVoices; ++i) { voices[i] = Voice {}; }
        subPos = 0;
        for (auto& s : alloc.slots) s = VoiceSlot {};
        alloc.clock = 0; expr.clearPerformance();
        scopeTick = 0; lobe = 0; kickStrength = 0; kickAge = 1e9f; scopeVoice = -1; scopeWrite = 0;
    }
    int activeVoices() const override { return alloc.activeCount(); }
    uint64_t voiceSteals() const override { return alloc.steals; }

    void handleMidi(const MidiEvent& e) override {
        switch (e.type) {
            case MidiType::NoteOn: {
                if (e.value <= 0) { noteOff(e.note, e.channel); break; }
                alloc.limit = mono >= 0.5f ? 1 : userLimit;
                const bool legato = mono >= 0.5f && alloc.slots[0].active;
                const int i = alloc.allocate(e.note, e.channel);
                startVoice(i, e.note, e.channel, e.value, legato);
                scopeVoice = i; ++io.eventsOut; io.eventStrength = 1.0f;
                break;
            }
            case MidiType::NoteOff: noteOff(e.note, e.channel); break;
            case MidiType::PolyPressure:
                for (int i = 0; i < kMaxVoices; ++i) if (alloc.slots[i].active && alloc.slots[i].note == e.note) voices[i].polyPressure = e.value;
                break;
            case MidiType::AllNotesOff:
                for (int i = 0; i < kMaxVoices; ++i) if (alloc.slots[i].active) { alloc.slots[i].held = false; voices[i].released = true; }
                break;
            default: {
                const bool was = expr.sustain; expr.apply(e);
                if (was && !expr.sustain) alloc.pedalUp([this](int i) { voices[i].released = true; });
            }
        }
    }

    void process(float* L, float* R, int n) override {
        // event routing: a trigger kicks every voice's Lorenz system across the separatrix
        if (io.triggers > 0) { kickStrength = io.triggerStrength; kickAge = 0; }
        for (; io.triggers > 0; --io.triggers)
            for (int i = 0; i < kMaxVoices; ++i)
                if (alloc.slots[i].active) {
                    auto& l = voices[i].lor;
                    l.x = -l.x * (0.5 + 0.5 * io.triggerStrength) + 3.0 * io.triggerStrength * rng.bi();
                    l.y = -l.y;
                }
        // control-rate clock (32 samples) on absolute sample time -> block-size independent
        int done = 0;
        while (done < n) {
            if (subPos == 0) {
                // optional shared global chaotic system (slow, 1 Lorenz step per sub-block)
                global.rho = 24.0 + 20.0 * chaos;
                global.step(0.004 + 0.02 * evolution);
                for (int i = 0; i < kMaxVoices; ++i) if (alloc.slots[i].active) prepareVoice(i);
            }
            const int len = std::min(kSub - subPos, n - done);
            const float* ain = io.audioIn ? io.audioIn + done : nullptr;
            for (int i = 0; i < kMaxVoices; ++i)
                if (alloc.slots[i].active) {
                    if (!voices[i].prepared) prepareVoice(i);
                    renderSamples(i, L + done, R + done, len, ain);
                }
            done += len; subPos += len;
            if (subPos == kSub) {
                subPos = 0;
                for (int i = 0; i < kMaxVoices; ++i) if (alloc.slots[i].active) finishVoice(i);
            }
        }
        // modulation output: Lorenz x of the newest voice (0..1); 0 when silent
        if (scopeVoice >= 0 && alloc.slots[scopeVoice].active)
            io.modOut = clampf(0.5f + 0.5f * voices[scopeVoice].lor.nx(), 0.0f, 1.0f) * voices[scopeVoice].env;
        else io.modOut = 0.0f;
    }

private:
    static constexpr int kSub = 32;
    float sr = 48000; uint64_t seed = 99;
    Rng rng {99};
    Lorenz global;
    uint32_t scopeTick = 0; int lobe = 0; float kickStrength = 0, kickAge = 1e9f;
    std::vector<float> delayMem; int maxDelay = 4096;

    struct Ctl { float f = 220, CH = 0, TU = 0, fold = 1, pmIndex = 0; int nOsc = 1; float logiRate = 2, dt = 0.001f, atk = 0.99f, rel = 0.999f,
                 fbAmt = 0, fb = 0, period = 200, pl = 0.7f, pr = 0.7f, w1 = 0.5f, w2 = 0.5f; };
    int subPos = 0;
    struct Voice {
        Lorenz lor; LogisticMap logi; RandomWalk rw1, rw2;
        float ph[3] {}, prev[3] {};
        int writePos = 0;
        float f0 = 220, vel = 0, env = 0, polyPressure = 0, logiPhase = 0, logiVal = 0.5f, logiSmooth = 0.5f;
        float julia = 0, pan = 0.5f, w1s = 0.5f, w2s = 0.5f;
        int channel = 0; bool released = false, shed = false, prepared = false;
        HighPass2 dc;                 // sub-sonic / rumble guard, cutoff follows the note
        Rng rng {1};
        Ctl ctl;
    };
    std::array<Voice, kMaxVoices> voices;

    void noteOff(int note, int ch) { alloc.release(note, ch, expr.sustain, [this](int i) { voices[i].released = true; }); }

    void startVoice(int i, int note, int ch, float vel, bool legato) {
        Voice& v = voices[i];
        v.f0 = midiToHz((float) note); v.channel = ch; v.vel = vel; v.released = false; v.shed = false; v.polyPressure = 0;
        v.prepared = false;
        if (legato) return; // mono legato: keep the chaotic state evolving, only re-pitch
        v.rng.reseed(rng.next() | ((uint64_t) rng.next() << 32));
        // deterministic but distinct initial conditions per note/voice
        v.lor.setState(0.1 + 0.01 * rng.bi() + icPerturb, 0.1 * rng.bi(), 20.0 + rng.bi());
        v.logi.x = 0.2 + 0.6 * rng.uni();
        v.rw1.value = rng.uni(); v.rw2.value = rng.uni();
        for (int k = 0; k < 3; ++k) { v.ph[k] = kTwoPi * rng.uni(); v.prev[k] = 0; }
        v.env = 0; v.logiPhase = 0; v.pan = 0.5f + 0.3f * rng.bi();
        v.dc.reset();
        std::fill(delayMem.begin() + (size_t) i * 4 * maxDelay, delayMem.begin() + (size_t) (i + 1) * 4 * maxDelay, 0.0f);
    }

    void prepareVoice(int vi) {
        Voice& v = voices[vi];
        v.prepared = true;
        auto& c = v.ctl;
        const int ch = expr.chan(v.channel);
        const float bend = std::exp2(expr.bend[ch] * expr.bendRangeSemis / 12.0f);
        const float press = std::max(expr.pressure[ch], v.polyPressure);       // pressure -> chaos & turbulence
        const float timbre = expr.timbre[ch];                                    // MPE slide -> fractal depth
        const float CH = clampf(chaos + 0.4f * press + io.mod[0], 0, 1);
        const float TU = clampf(turbulence + 0.3f * press, 0, 1);
        const float FD = clampf(fractalDepth + 0.5f * timbre + io.mod[1], 0, 1);
        const float f = v.f0 * bend;
        v.dc.set(clampf(0.45f * f, 20.0f, 80.0f), sr);

        // ---- control-rate: logistic parameter, random walks, Julia modulator ----
        v.lor.rho = 14.0 + 32.0 * CH;            // < 24.74 stable fixed point, above: chaotic
        v.logi.r = 2.8 + 1.2 * CH;               // 2.8 stable .. 3.0 period-2 .. 3.57+ chaos .. 4.0
        v.rw1.step = v.rw2.step = 0.001f + 0.03f * evolution; v.rw1.pull = v.rw2.pull = 0.2f;
        const float w1 = io.freeze ? c.w1 : v.rw1.update(v.rng), w2 = io.freeze ? c.w2 : v.rw2.update(v.rng);   // FREEZE holds the walks
        // EVOLUTION: the random walks slowly drift Lorenz sigma (8..12) and the network ratios
        v.lor.sigma = 10.0 + 4.0 * (v.w2s - 0.5);
        Julia J; J.maxIter = 4 + (int) (FD * 60.0f);
        const double* src = sharedChaos >= 0.5f ? &global.x : &v.lor.x;
        J.cr = -0.745f + 0.12f * evolution * (float) (src[0] / 25.0);
        J.ci = 0.113f + 0.12f * evolution * (float) (src[1] / 25.0);
        if (!io.freeze) v.julia = J.evaluate((w1 - 0.5f) * 1.6f, (w2 - 0.5f) * 1.6f);
        lastJulia = v.julia;
        const float fold = 1.0f + FD * 3.0f * v.julia;
        const float pmIndex = (0.3f + 2.5f * complexity) * (0.5f + v.julia * FD);
        const int nOsc = 1 + (int) (complexity * 2.0f + 0.5f);
        const float logiRate = 2.0f * std::pow(2.0f, density * 9.0f);          // 2 .. 1024 iterations / s
        const float dt = (float) std::min(0.05, f * 0.72 / sr);
        const float atk = std::exp(-1.0f / (sr * (0.001f + 0.5f * attack * attack)));
        const float rel = std::exp(-1.0f / (sr * (v.shed ? 0.005f : 0.01f + 3.0f * releaseT * releaseT)));
        const float fbAmt = clampf(feedback + io.mod[2], 0, 1);
        const float fb = 0.97f * fbAmt;
        const float period = sr / f;
        const float pl = std::sqrt(1.0f - v.pan), pr = std::sqrt(v.pan);
        c = Ctl {f, CH, TU, fold, pmIndex, nOsc, logiRate, dt, atk, rel, fbAmt, fb, period, pl, pr, w1, w2};
    }

    void renderSamples(int vi, float* L, float* R, int len, const float* ain) {
        Voice& v = voices[vi];
        const Ctl& c = v.ctl;
        const float f = c.f, CH = c.CH, TU = c.TU, fold = c.fold, pmIndex = c.pmIndex, logiRate = c.logiRate, dt = c.dt;
        const float atk = c.atk, rel = c.rel, fbAmt = c.fbAmt, fb = c.fb, period = c.period, pl = c.pl, pr = c.pr, w1 = c.w1, w2 = c.w2;
        const int nOsc = c.nOsc;
        float* dl = delayMem.data() + (size_t) vi * 4 * maxDelay;
        const int mask = maxDelay - 1;

        for (int n = 0; n < len; ++n) {
            // logistic map: sample & hold at the DENSITY rate, lightly smoothed (no clicks)
            if (!io.freeze) v.logiPhase += logiRate / sr;   // FREEZE holds the logistic stepping
            if (v.logiPhase >= 1.0f) { v.logiPhase -= 1.0f; v.logiVal = (float) v.logi.iterate(); }
            v.logiSmooth += 0.05f * (v.logiVal - v.logiSmooth);   // ~0.4 ms de-click
            v.w1s += 0.002f * (w1 - v.w1s); v.w2s += 0.002f * (w2 - v.w2s);
            lastLogistic = v.logiVal;

            // chaos generator
            v.lor.step(dt);
            const double* cs = sharedChaos >= 0.5f ? &global.x : &v.lor.x;
            const float lx = v.lor.nx(), ly = (float) (cs[1] / 25.0);

            // oscillator network (ring cross-PM, Lorenz FM)
            const float fm = 1.0f + 0.5f * couplingP * ly;
            const float ratios[3] = {1.0f, 1.5f + complexity * (v.logiSmooth - 0.5f) + 0.5f * (v.w1s - 0.5f), 2.0f + 0.5f * (v.w2s - 0.5f)};
            float osc = 0;
            float out[3];
            for (int k = 0; k < nOsc; ++k) {
                v.ph[k] += kTwoPi * f * ratios[k] * fm / sr;
                if (v.ph[k] > kTwoPi) v.ph[k] -= kTwoPi;
                out[k] = std::sin(v.ph[k] + pmIndex * v.prev[(k + nOsc - 1) % nOsc]);
                osc += out[k];
            }
            for (int k = 0; k < nOsc; ++k) v.prev[k] = out[k];
            osc /= (float) nOsc;
            // bidirectional coupling: network drives Lorenz x
            v.lor.x += couplingP * osc * dt * 15.0;
            // turbulence: stochastic forcing
            const float noise = v.rng.bi();
            v.lor.y += TU * noise * std::sqrt(dt) * 8.0;

            const float cm = 0.15f + 0.6f * CH;
            float m = (1.0f - cm) * osc + cm * 1.4f * lx + 0.15f * TU * noise;
            if (ain) m += 2.0f * ain[n];          // audio routing: incoming audio enters the chaos network

            // feedback delay network (4 lines, Hadamard, tanh in loop)
            float net = 0;
            if (fb > 0.0f) {
                static const float mult[4] = {1.0f, 1.37f, 1.91f, 2.63f};
                float o[4];
                for (int j = 0; j < 4; ++j) {
                    float d = period * mult[j] * (1.0f + 0.08f * complexity * (v.logiSmooth - 0.5f));
                    d = clampf(d, 2.0f, (float) maxDelay - 2.0f);
                    const float rp = (float) v.writePos - d;
                    const int i0 = (int) std::floor(rp); const float fr = rp - (float) i0;
                    const float* line = dl + j * maxDelay;
                    o[j] = line[i0 & mask] + fr * (line[(i0 + 1) & mask] - line[i0 & mask]);
                    net += o[j];
                }
                const float h0 = o[0] + o[1] + o[2] + o[3], h1 = o[0] - o[1] + o[2] - o[3];
                const float h2 = o[0] + o[1] - o[2] - o[3], h3 = o[0] - o[1] - o[2] + o[3];
                const float h[4] = {h0, h1, h2, h3};
                for (int j = 0; j < 4; ++j) dl[j * maxDelay + v.writePos] = m + fb * std::tanh(0.5f * h[j]);
                net *= 0.25f;
            }
            v.writePos = (v.writePos + 1) & mask;
            if (vi == scopeVoice) {
                viz.fbPeak = std::max(viz.fbPeak, std::fabs(net));
                if (n == len - 1) {
                    for (int k = 0; k < 3; ++k) { viz.phase[k] = k < nOsc ? v.ph[k] + pmIndex * v.prev[(k + nOsc - 1) % nOsc] : 0.0f; viz.out[k] = k < nOsc ? out[k] : 0.0f; viz.ratio[k] = ratios[k]; }
                    viz.pm = pmIndex; viz.nOsc = nOsc; viz.fbAmt = fbAmt; viz.rho = (float) v.lor.rho; viz.r = (float) v.logi.r; viz.w1 = v.w1s; viz.w2 = v.w2s;
                }
            }
            float y = m * (1.0f - 0.5f * fbAmt) + net * fbAmt * 1.2f;

            // output shaper: sine wave-folder driven by the fractal modulator
            if (fold > 1.0001f) y = std::sin(kPi * 0.5f * fold * y) * (1.0f / std::sqrt(fold));
            y = v.dc.process(y);
            // envelope
            const float target = v.released ? 0.0f : 1.0f;
            v.env = target + (v.env - target) * (v.released ? rel : atk);
            // chaotic accent: the logistic orbit sets the amplitude of each step (fixed point -> steady,
            // period-2/4 -> regular accent pattern at DENSITY rate / 2 / 4, chaos -> irregular)
            const float accent = 0.55f + 0.45f * v.logiSmooth;
            y = std::tanh(1.2f * y) * v.env * v.vel * 0.3f * accent;
            L[n] += y * pl; R[n] += y * pr;
            if (vi == scopeVoice) {                // lobe switch of the newest voice = an ENTROPY event
                const int side = v.lor.x > 2.0 ? 1 : (v.lor.x < -2.0 ? -1 : lobe);
                if (side != lobe) {
                    if (lobe != 0) {   // a switch within 50 ms of a routed kick is a derived event
                        ++io.eventsOut;
                        io.eventStrength = std::max(io.eventStrength, kickAge < 0.05f * sr ? kickStrength * EngineIO::kHopDecay : 1.0f);
                    }
                    lobe = side;
                }
                ++kickAge;
            }
            if (vi == scopeVoice && ((++scopeTick & 7) == 0)) {
                scopeX[scopeWrite] = (float) v.lor.x; scopeY[scopeWrite] = (float) v.lor.y; scopeZ[scopeWrite] = (float) v.lor.z;
                scopeWrite = (scopeWrite + 1) % kScope;
            }
        }
    }

    void finishVoice(int vi) {
        Voice& v = voices[vi];
        lastLorenz[0] = v.lor.x; lastLorenz[1] = v.lor.y; lastLorenz[2] = v.lor.z;
        alloc.slots[vi].level = v.env * v.vel;
        if (v.released && v.env < 1e-4f) alloc.slots[vi].active = false;
    }
};

} // namespace matter
