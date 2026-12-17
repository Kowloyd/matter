// ENGINE 1 — MATTER : physical material synthesis (modal).
//
// Model (an approximation, not an exact physical simulation):
//   Each voice is a bank of 24 damped complex resonators (one per vibration mode).
//   Mode k: frequency f0 * ratio_k, decay rate  alpha_k = (a + b f_k^2) * dampScale
//   (a = frequency-independent loss, b = viscous/thermo-elastic loss, which makes
//   high modes die faster — the classical material damping law used in modal synthesis).
//   Mode ratios come from analytic models of each object:
//     METAL    simply supported rectangular plate   f ~ (m/a)^2 + (n/b)^2
//     GLASS    thin shell / bowl                    f ~ n(n^2-1)/sqrt(n^2+1), split pairs (beating)
//     WOOD     free–free Euler–Bernoulli bar        f ~ beta_n^2, strong high-frequency damping
//     STONE    solid block                          f ~ sqrt(l^2/a^2 + m^2/b^2 + n^2/c^2), heavy damping
//     MEMBRANE circular membrane                    f ~ Bessel zeros j_mn / j_01
//     LIQUID   bubble cloud (Minnaert)              modes glide upward after excitation
//     CRYSTAL  stiff string-like near-harmonic      f ~ k sqrt(1 + B k^2), very low loss
//     HYBRID   interleaved plate + membrane modes   strong mode coupling
//   Nonlinear resonance: tension modulation — mode frequencies rise with vibration
//   energy (w_k = w0_k (1 + deform * nl * E)), producing the pitch-glide of struck
//   gongs/drums. Coupled modes: the summed output is fed back (through tanh) into
//   every mode input, so modes exchange energy.
//   Excitation: IMPACT (Hertz-like raised-cosine contact pulse, harder = shorter),
//   FRICTION (stick–slip bow nonlinearity with feedback from the resonator),
//   IMPULSE (stochastic impulse train), CONTINUOUS (coloured noise).
#pragma once
#include "../Core/Common.h"
#include <vector>

namespace matter {

constexpr int kModes = 24;
enum Material { METAL = 0, GLASS, WOOD, STONE, MEMBRANE, LIQUID, CRYSTAL, HYBRID, kNumMaterials };
enum Excitation { IMPACT = 0, FRICTION, IMPULSE_TRAIN, CONTINUOUS };
inline const char* materialName(int m) {
    static const char* n[] = {"METAL", "GLASS", "WOOD", "STONE", "MEMBRANE", "LIQUID", "CRYSTAL", "HYBRID"};
    return n[clampf((float) m, 0, 7) == m ? m : 0];
}

struct MaterialDef {
    float ratio[kModes];
    float amp[kModes];
    float a, b;          // damping law: alpha = a + b f^2  (1/s)
    float nl;            // tension-modulation coefficient
    float glide;         // upward glide (relative per second), LIQUID
    float coupling;      // natural mode coupling
};

inline void sortAscending(std::vector<float>& v) { std::sort(v.begin(), v.end()); }

// Builds the analytic modal tables once (called from prepare, not the audio thread).
inline std::array<MaterialDef, kNumMaterials> buildMaterials() {
    std::array<MaterialDef, kNumMaterials> M {};
    auto fill = [](MaterialDef& d, std::vector<float> r, float rolloff) {
        sortAscending(r);
        const float base = r[0];
        for (int k = 0; k < kModes; ++k) {
            d.ratio[k] = r[std::min<int>(k, (int) r.size() - 1)] / base;
            d.amp[k] = 1.0f / std::pow((float) (k + 1), rolloff);
        }
    };
    { // METAL: simply supported plate, aspect 1 : 1.37
        std::vector<float> r;
        for (int m = 1; m <= 8; ++m) for (int n = 1; n <= 8; ++n) r.push_back(m * m + (n / 1.37f) * (n / 1.37f));
        fill(M[METAL], r, 0.55f); M[METAL].a = 0.9f; M[METAL].b = 2.0e-7f; M[METAL].nl = 0.35f; M[METAL].glide = 0; M[METAL].coupling = 0.15f;
    }
    { // GLASS: shell modes n = 2.., each split into a slightly detuned pair (imperfection -> beating)
        std::vector<float> r;
        for (int n = 2; n < 14; ++n) {
            const float f = n * (n * n - 1.0f) / std::sqrt(n * n + 1.0f);
            r.push_back(f * 0.9985f); r.push_back(f * 1.0015f);
        }
        fill(M[GLASS], r, 0.9f); M[GLASS].a = 0.45f; M[GLASS].b = 1.2e-7f; M[GLASS].nl = 0.05f; M[GLASS].glide = 0; M[GLASS].coupling = 0.05f;
    }
    { // WOOD: free-free bar beta_n L
        std::vector<float> r;
        const float b0[4] = {4.7300f, 7.8532f, 10.9956f, 14.1372f};
        for (int n = 0; n < kModes; ++n) { const float b = n < 4 ? b0[n] : (2 * n + 3) * kPi * 0.5f; r.push_back(b * b); }
        fill(M[WOOD], r, 0.7f); M[WOOD].a = 5.0f; M[WOOD].b = 3.5e-5f; M[WOOD].nl = 0.08f; M[WOOD].glide = 0; M[WOOD].coupling = 0.1f;
    }
    { // STONE: solid block 1 : 1.31 : 1.73 (dense, irregular)
        std::vector<float> r;
        for (int l = 0; l <= 4; ++l) for (int m = 0; m <= 4; ++m) for (int n = 0; n <= 4; ++n)
            if (l + m + n > 0) r.push_back(std::sqrt(l * l + (m / 1.31f) * (m / 1.31f) + (n / 1.73f) * (n / 1.73f)));
        fill(M[STONE], r, 0.35f); M[STONE].a = 14.0f; M[STONE].b = 2.2e-5f; M[STONE].nl = 0.02f; M[STONE].glide = 0; M[STONE].coupling = 0.2f;
    }
    { // MEMBRANE: Bessel zero ratios j_mn / j_01
        std::vector<float> r = {1.000f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f, 3.600f, 3.652f, 4.060f, 4.154f,
                                4.601f, 4.832f, 4.903f, 5.131f, 5.412f, 5.553f, 5.650f, 5.976f, 6.152f, 6.209f, 6.528f, 6.746f};
        fill(M[MEMBRANE], r, 0.6f); M[MEMBRANE].a = 3.5f; M[MEMBRANE].b = 6.0e-6f; M[MEMBRANE].nl = 0.9f; M[MEMBRANE].glide = 0; M[MEMBRANE].coupling = 0.12f;
    }
    { // LIQUID: bubble population, sizes ~ 1/ratio (Minnaert f ~ 1/R)
        std::vector<float> r;
        for (int k = 0; k < kModes; ++k) r.push_back(1.0f + 0.47f * k + 0.11f * std::sin(k * 2.3f));
        fill(M[LIQUID], r, 1.6f); M[LIQUID].a = 22.0f; M[LIQUID].b = 4.0e-6f; M[LIQUID].nl = 0.1f; M[LIQUID].glide = 1.0f; M[LIQUID].coupling = 0.0f;
    }
    { // CRYSTAL: stiff near-harmonic series, inharmonicity B = 6e-4
        std::vector<float> r;
        for (int k = 1; k <= kModes; ++k) r.push_back(k * std::sqrt(1.0f + 6.0e-4f * k * k));
        fill(M[CRYSTAL], r, 1.1f); M[CRYSTAL].a = 0.22f; M[CRYSTAL].b = 3.0e-8f; M[CRYSTAL].nl = 0.02f; M[CRYSTAL].glide = 0; M[CRYSTAL].coupling = 0.02f;
    }
    { // HYBRID: plate and membrane modes interleaved
        for (int k = 0; k < kModes; ++k) {
            const auto& src = (k % 2 == 0) ? M[METAL] : M[MEMBRANE];
            M[HYBRID].ratio[k] = src.ratio[k / 2 + (k % 2)];
            M[HYBRID].amp[k] = 1.0f / std::pow((float) (k + 1), 0.5f);
        }
        std::sort(M[HYBRID].ratio, M[HYBRID].ratio + kModes);
        M[HYBRID].a = 1.8f; M[HYBRID].b = 8e-6f; M[HYBRID].nl = 0.6f; M[HYBRID].glide = 0.3f; M[HYBRID].coupling = 0.45f;
    }
    return M;
}

class MatterEngine : public EngineBase {
public:
    // ---- parameters (all registered; see params) ----
    float materialA, materialB, morph, opMode, excitation;
    float damping, position, stretch, deform, coupling, release;
    float impactHardness, frictionPressure, frictionSpeed, impulseRate, impulseJitter, continuousColor;
    float experimentalInvert, pressureTarget;
    ParamList<24> params;

    // Diagnostics for tests / visualizer (written on audio thread, read after)
    float lastModeFreq[kModes] {};
    float lastModeEnergy[kModes] {};
    // Visualizer state (written on the audio thread, never read by the DSP). Per 16-sample
    // control block: modal energy summed over all voices, signed energy flow between
    // neighbouring modes (coupling), and for the loudest voice the nominal and actual mode
    // frequencies (tension-modulation deformation), the coupling angle and the excitation type.
    struct Viz {
        float energy[kModes] {}, flow[kModes] {}, nominal[kModes] {}, freq[kModes] {};
        float tension = 1, theta = 0, loudEnergy = 0, excitePeak = 0;   // excitePeak: max |exciter| (reset by the reader)
        int exType = 0, voices = 0;
        float acc[kModes] {}, flowAcc[kModes] {}, accLoud = 0; int accVoices = 0;
    } viz;

    MatterEngine() {
        params.add("material.A", &materialA, 0, 7, METAL, true);
        params.add("material.B", &materialB, 0, 7, GLASS, true);
        params.add("morph", &morph, 0, 1, 0);
        params.add("mode(0=phys,1=exp)", &opMode, 0, 1, 0, true);
        params.add("excitation", &excitation, 0, 3, IMPACT, true);
        params.add("damping", &damping, 0, 1, 0.5f);
        params.add("position", &position, 0.02f, 0.5f, 0.23f);
        params.add("stretch", &stretch, 0, 1, 0.5f);
        params.add("deform", &deform, 0, 1, 0.2f);
        params.add("coupling", &coupling, 0, 1, 0.2f);
        params.add("release", &release, 0, 1, 0.5f);
        params.add("impact.hardness", &impactHardness, 0, 1, 0.6f);
        params.add("friction.pressure", &frictionPressure, 0, 1, 0.5f);
        params.add("friction.speed", &frictionSpeed, 0, 1, 0.5f);
        params.add("impulse.rate", &impulseRate, 0, 1, 0.3f);
        params.add("impulse.jitter", &impulseJitter, 0, 1, 0.3f);
        params.add("continuous.color", &continuousColor, 0, 1, 0.5f);
        params.add("exp.invert", &experimentalInvert, 0, 1, 0.0f);
        params.add("pressure.target", &pressureTarget, 0, 3, 0, true);
    }

    const char* name() const override { return "MATTER"; }
    // Interaction-matrix destinations: MORPH, DEFORM, DAMPING
    const char* modDestName(int k) const override { static const char* d[] = {"MORPH", "DEFORM", "DAMPING"}; return d[k % 3]; }
    ExpressionState expr;

    void prepare(float sampleRate, int) override {
        sr = sampleRate;
        materials = buildMaterials();
        morphSmooth.setTime(0.05f, sr / kSub);
        morphSmooth.reset(morph);
        for (auto& d : dc) d.setup(sr);
        reset();
    }
    void reset() override {
        rng.reseed(seed);
        for (auto& v : voices) v = Voice {};
        subPos = 0;
        for (auto& s : alloc.slots) s = VoiceSlot {};
        alloc.clock = 0;
        for (auto& d : dc) d.reset();
        morphSmooth.reset(clampf(morph, 0.0f, 1.0f)); lastNote = 48; expr.clearPerformance();
    }
    void setSeed(uint64_t s) override { seed = s; rng.reseed(s); }
    int activeVoices() const override { return alloc.activeCount(); }
    uint64_t voiceSteals() const override { return alloc.steals; }
    VoiceAllocator alloc;
    void setVoiceLimit(int n) override {
        alloc.limit = std::max(1, std::min(kMaxVoices, n));
        for (int i = alloc.limit; i < kMaxVoices; ++i) if (alloc.slots[i].active) { alloc.slots[i].held = false; voices[i].released = true; voices[i].shed = true; }
    }
    int voiceLimit() const override { return alloc.limit; }

    void handleMidi(const MidiEvent& e) override {
        switch (e.type) {
            case MidiType::NoteOn: {
                if (e.value <= 0) { noteOff(e.note, e.channel); break; }
                const int i = alloc.allocate(e.note, e.channel);
                startVoice(i, e.note, e.channel, e.value);
                lastNote = e.note; ++io.eventsOut; io.eventStrength = 1.0f;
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
                const bool wasSustain = expr.sustain;
                expr.apply(e);
                if (wasSustain && !expr.sustain) alloc.pedalUp([this](int i) { voices[i].released = true; });
            }
        }
    }

    void process(float* L, float* R, int n) override {
        if (io.triggers > 0) { strike(io.triggers, io.triggerStrength); io.triggers = 0; }
        // The control-rate clock (16 samples) runs on absolute sample time, independent of how the
        // host or MIDI splits the block: identical input -> identical output for any block size.
        int done = 0;
        while (done < n) {
            if (subPos == 0) {
                std::copy_n(viz.acc, kModes, viz.energy); std::copy_n(viz.flowAcc, kModes, viz.flow);
                std::fill_n(viz.acc, kModes, 0.0f); std::fill_n(viz.flowAcc, kModes, 0.0f);
                viz.loudEnergy = viz.accLoud; viz.voices = viz.accVoices; viz.accLoud = 0; viz.accVoices = 0;
                updateModeTables();
                for (int i = 0; i < kMaxVoices; ++i) if (alloc.slots[i].active) prepareVoice(i);
            }
            const int len = std::min(kSub - subPos, n - done);
            const float* ain = io.audioIn ? io.audioIn + done : nullptr;
            for (int i = 0; i < kMaxVoices; ++i)
                if (alloc.slots[i].active) {
                    if (!voices[i].prepared) prepareVoice(i);     // voice started inside this sub-block
                    renderSamples(i, L + done, R + done, len, ain);
                }
            done += len; subPos += len;
            if (subPos == kSub) {
                subPos = 0;
                for (int i = 0; i < kMaxVoices; ++i) if (alloc.slots[i].active) finishVoice(i);
            }
        }
        // modulation output: total resonant energy of all voices, -60..0 dB -> 0..1
        float etot = 0; for (int i = 0; i < kMaxVoices; ++i) if (alloc.slots[i].active) etot += voices[i].energy;
        io.modOut = clampf((10.0f * std::log10(etot + 1e-12f) + 60.0f) / 60.0f, 0.0f, 1.0f);
    }

    // External excitation (event routing): re-strike every sounding voice; with no voice
    // sounding, strike a one-shot IMPACT voice on the last played note.
    void strike(int count, float strength) {
        bool any = false;
        for (int i = 0; i < kMaxVoices; ++i) {
            if (!alloc.slots[i].active || voices[i].released) continue;
            auto& v = voices[i];
            v.strikeT = 0; v.strikeAmp = clampf(strength, 0, 1) * (0.5f + 0.5f * v.vel); any = true;
        }
        if (!any) {
            const int i = alloc.allocate(lastNote, 0);
            startVoice(i, lastNote, 0, clampf(strength, 0.05f, 1.0f));
            voices[i].exType = IMPACT;            // one-shot: rings out on its own
            alloc.slots[i].held = false;
        }
        io.eventsOut += count;
        io.eventStrength = std::max(io.eventStrength, strength * EngineIO::kHopDecay);   // derived event
    }

private:
    static constexpr int kSub = 16;           // control-rate sub-block
    float sr = 48000;
    Rng rng {12345}; uint64_t seed = 12345;
    std::array<MaterialDef, kNumMaterials> materials {};
    Smoothed morphSmooth;
    std::array<DCBlocker, 2> dc;

    // current morphed tables (shared by all voices, updated per sub-block)
    float curRatio[kModes] {}, curAmp[kModes] {};
    float curA = 1, curB = 0, curNl = 0, curGlide = 0, curCoupling = 0;

    struct Voice {
        float zr[kModes] {}, zi[kModes] {};
        float c[kModes] {}, s[kModes] {}, r[kModes] {}, g[kModes] {}, gc[kModes] {};
        float jitter[kModes] {};              // per-note random detune (LIQUID / experimental)
        float f0 = 220, vel = 0, t = 0, energy = 0, lastY = 0, polyPressure = 0, pan = 0.5f;
        int channel = 0; bool released = false, shed = false; uint32_t couplePhase = 0;
        // excitation state
        int exType = 0; float exT = 0, exDur = 0, exAmp = 0, nextImpulse = 0, noiseLp = 0, bowEnv = 0;
        float strikeT = 1e9f, strikeAmp = 0;   // externally triggered strike (event routing)
        float tension = 1;                     // (visualizer) tension-modulation factor of this block
        bool prepared = false;
        float theta = 0, cth = 1, sth = 0, pl = 0.7f, pr = 0.7f;
        Rng rng {1};                           // per-voice noise: independent of render order
    };
    int subPos = 0;
    int lastNote = 48;
    std::array<Voice, kMaxVoices> voices;

    void noteOff(int note, int ch) {
        alloc.release(note, ch, expr.sustain, [this](int i) { voices[i].released = true; });
    }

    void startVoice(int i, int note, int ch, float vel) {
        Voice& v = voices[i];
        const bool stolen = v.energy > 1e-6f;
        v.f0 = midiToHz((float) note);
        v.vel = vel; v.t = 0; v.channel = ch; v.released = false; v.polyPressure = 0;
        v.exType = (int) excitation; v.exT = 0; v.shed = false;
        // Hertz contact: harder material/higher velocity -> shorter contact time (0.08 .. 4 ms)
        v.exDur = std::max(1.0f, sr * (0.004f * std::pow(1.0f - impactHardness, 2.0f) + 0.00008f) * (1.2f - 0.4f * vel));
        v.exAmp = vel;
        v.nextImpulse = 0; v.noiseLp = 0; v.bowEnv = 0; v.strikeT = 1e9f; v.strikeAmp = 0;
        v.pan = 0.5f + 0.35f * rng.bi();
        v.rng.reseed(rng.next() | ((uint64_t) rng.next() << 32));
        v.prepared = false;
        for (int k = 0; k < kModes; ++k) {
            v.jitter[k] = rng.bi();
            if (!stolen) { v.zr[k] = 0; v.zi[k] = 0; }
            else { v.zr[k] *= 0.3f; v.zi[k] *= 0.3f; } // fast duck of stolen voice instead of hard cut
        }
    }

    // Material morph: ratios interpolated in log-frequency, damping/amp linearly.
    void updateModeTables() {
        const float m = morphSmooth.next(clampf(morph + io.mod[0], 0.0f, 1.0f));
        const auto& A = materials[(int) clampf(materialA, 0, 7)];
        const auto& B = materials[(int) clampf(materialB, 0, 7)];
        const bool exp = opMode >= 0.5f;
        // stretch exponent: PHYSICAL keeps realistic relations (±3 %), EXPERIMENTAL 0.35..2.2
        const float S = exp ? lerpf(0.35f, 2.2f, stretch) : lerpf(0.97f, 1.03f, stretch);
        for (int k = 0; k < kModes; ++k) {
            float ratio = std::exp(lerpf(std::log(A.ratio[k]), std::log(B.ratio[k]), m));
            ratio = std::pow(ratio, S);
            if (exp && experimentalInvert > 0.0f && (k % 2 == 1)) // unphysical: fold odd modes below the fundamental
                ratio = std::exp(lerpf(std::log(ratio), std::log(1.0f / ratio + 0.25f), experimentalInvert));
            curRatio[k] = ratio;
            curAmp[k] = lerpf(A.amp[k], B.amp[k], m);
        }
        curA = lerpf(A.a, B.a, m); curB = lerpf(A.b, B.b, m);
        curNl = lerpf(A.nl, B.nl, m); curGlide = lerpf(A.glide, B.glide, m);
        curCoupling = lerpf(A.coupling, B.coupling, m);
    }

    float excitationSample(Voice& v, float y) {
        float e = 0;
        switch (v.exType) {
            case IMPACT:
                if (v.exT < v.exDur) e = v.exAmp * (1.0f - std::cos(kTwoPi * v.exT / v.exDur)) / v.exDur; // unit-area pulse
                if (v.exT < v.exDur * 4) e += 0.02f * v.exAmp * v.rng.bi() / v.exDur * (1.0f - impactHardness); // contact noise
                break;
            case FRICTION: {
                const float target = v.released ? 0.0f : 1.0f;
                v.bowEnv += (target - v.bowEnv) * 0.0015f;
                const float vb = 0.15f + 0.6f * frictionSpeed;          // bow velocity
                const float dv = vb - 6.0f * y;                          // relative velocity (resonator feedback)
                const float P = 0.2f + 1.8f * frictionPressure;
                // stick–slip friction curve: rises steeply, then falls with |dv|
                const float phi = dv * 4.0f * std::exp(-2.0f * dv * dv) ;
                e = v.bowEnv * v.vel * P * (phi + 0.15f * v.rng.bi());
                break;
            }
            case IMPULSE_TRAIN: {
                if (!v.released && v.exT >= v.nextImpulse) {
                    e = v.exAmp * (0.6f + 0.4f * v.rng.uni());
                    const float rate = 0.5f * std::pow(160.0f, impulseRate); // 0.5..80 Hz
                    v.nextImpulse = v.exT + sr / rate * (1.0f + impulseJitter * v.rng.bi() * 0.9f);
                }
                break;
            }
            case CONTINUOUS: {
                const float target = v.released ? 0.0f : 1.0f;
                v.bowEnv += (target - v.bowEnv) * 0.002f;
                const float cut = 0.01f + 0.98f * continuousColor * continuousColor;
                v.noiseLp += cut * (v.rng.bi() - v.noiseLp);
                e = v.bowEnv * v.vel * 0.5f * v.noiseLp / std::sqrt(cut);
                break;
            }
        }
        if (v.strikeT < v.exDur) e += v.strikeAmp * (1.0f - std::cos(kTwoPi * v.strikeT / v.exDur)) / v.exDur;
        v.strikeT += 1.0f;
        v.exT += 1.0f;
        return e;
    }

    // control-rate part: coefficients for the next 16 samples
    void prepareVoice(int vi) {
        Voice& v = voices[vi];
        v.prepared = true;
        const int ch = expr.chan(v.channel);
        const float bend = std::exp2(expr.bend[ch] * expr.bendRangeSemis / 12.0f);
        const float press = std::max(expr.pressure[ch], v.polyPressure);
        float dDeform = clampf(deform + io.mod[1], 0, 1), dDamp = clampf(damping + 0.5f * io.mod[2], 0, 1), dCoup = coupling, dPos = position;
        switch ((int) pressureTarget) { // aftertouch / MPE pressure assignment
            case 0: dDeform = clampf(deform + press, 0, 1); break;
            case 1: dDamp = clampf(damping - 0.5f * press, 0, 1); break;
            case 2: dCoup = clampf(coupling + press, 0, 1); break;
            case 3: dPos = clampf(position + 0.3f * press, 0.02f, 0.5f); break;
        }
        const bool exp = opMode >= 0.5f;
        const float dampScale = exp ? std::pow(10.0f, lerpf(1.3f, -1.7f, dDamp)) : std::pow(10.0f, lerpf(0.5f, -0.5f, dDamp));
        const float deformGain = exp ? 6.0f : 1.0f;
        const float relDamp = v.shed ? 250.0f : (v.released ? lerpf(60.0f, 0.5f, release) : 0.0f);   // shed = 30 ms fade (CPU governor)
        const float glide = 1.0f + curGlide * std::min(v.t / sr, 0.25f) * 4.0f;
        // tension modulation: up to +25 % x nl at full energy in PHYSICAL mode (a hard drum hit
        // glides ~3-4 semitones on a membrane), x6 in EXPERIMENTAL mode
        const float tension = 1.0f + deformGain * dDeform * curNl * 0.25f * std::min(v.energy * 20.0f, 1.0f);
        v.tension = tension;
        const float nyq = 0.45f * sr;
        for (int k = 0; k < kModes; ++k) {
            float f = v.f0 * bend * curRatio[k] * glide * tension;
            if (curGlide > 0 || exp) f *= 1.0f + 0.012f * v.jitter[k] * (curGlide > 0 ? 1.0f : stretch);
            const float alpha = (curA + curB * f * f) * dampScale + relDamp;
            const bool ok = f < nyq;
            v.r[k] = ok ? std::exp(-alpha / sr) : 0.0f;
            const float w = kTwoPi * f / sr;
            v.c[k] = std::cos(w); v.s[k] = std::sin(w);
            // strike position on a 1-D mode shape -> |sin((k+1) pi x)|
            v.g[k] = ok ? curAmp[k] * std::fabs(std::sin((k + 1) * kPi * dPos)) : 0.0f;
            // sustained (force-driven) excitations: input scaled by the mode bandwidth so the
            // steady-state amplitude stays bounded independent of the mode's Q
            v.gc[k] = v.g[k] * std::min(1.0f, (1.0f - v.r[k]) * 60.0f);
            lastModeFreq[k] = f;
        }
        // Coupled modes: energy-conserving (orthogonal) rotation between neighbouring modes,
        // applied alternately to pairs (0,1)(2,3).. and (1,2)(3,4).. (Trotter splitting).
        // Total modal energy is preserved exactly, so coupling moves energy across the
        // spectrum (beating, timbral exchange) without adding damping or self-oscillation.
        // weak natural coupling of the material + user coupling (quadratic taper, strong at the top:
        // coupled modes repel in frequency and exchange energy audibly)
        const float theta = curCoupling * 0.004f + dCoup * dCoup * (exp ? 0.04f : 0.006f);
        const float cth = std::cos(theta), sth = std::sin(theta);
        v.theta = theta; v.cth = cth; v.sth = sth;
        v.pl = std::sqrt(1.0f - v.pan); v.pr = std::sqrt(v.pan);
    }

    // actual frequency of mode k of a voice, recovered from its resonator coefficients
    float lastModeFreqOf(const Voice& v, int k) const { return std::atan2(v.s[k], v.c[k]) * sr / kTwoPi; }

    void renderSamples(int vi, float* L, float* R, int len, const float* ain) {
        Voice& v = voices[vi];
        const float* gain = (v.exType == FRICTION || v.exType == CONTINUOUS) ? v.gc : v.g;
        const float theta = v.theta, cth = v.cth, sth = v.sth, pl = v.pl, pr = v.pr;
        float y = v.lastY, exPeak = 0;
        for (int n = 0; n < len; ++n) {
            const float ex = excitationSample(v, y);
            exPeak = std::max(exPeak, std::fabs(ex));
            const float ext = ain ? ain[n] : 0.0f;     // audio routing: another engine drives the modes
            float acc = 0;
            for (int k = 0; k < kModes; ++k) {
                const float zr = v.zr[k], zi = v.zi[k];
                const float nr = v.r[k] * (v.c[k] * zr - v.s[k] * zi) + gain[k] * ex + v.gc[k] * ext;
                const float ni = v.r[k] * (v.s[k] * zr + v.c[k] * zi);
                v.zr[k] = nr; v.zi[k] = ni; acc += ni;
            }
            if (theta > 0.0f) {
                for (int k = (int) (v.couplePhase & 1); k + 1 < kModes; k += 2) {
                    const float ar = v.zr[k], ai = v.zi[k], br = v.zr[k + 1], bi = v.zi[k + 1];
                    v.zr[k] = cth * ar + sth * br;     v.zi[k] = cth * ai + sth * bi;
                    v.zr[k + 1] = cth * br - sth * ar; v.zi[k + 1] = cth * bi - sth * ai;
                }
                ++v.couplePhase;
            }
            y = acc;
            const float out = 0.35f * y;
            L[n] += out * pl; R[n] += out * pr;
        }
        v.lastY = y; v.t += (float) len;
        viz.excitePeak = std::max(viz.excitePeak, exPeak);
    }

    // end of a 16-sample block: energy bookkeeping and voice end
    void finishVoice(int vi) {
        Voice& v = voices[vi];
        float E = 0;
        for (int k = 0; k < kModes; ++k) { const float e2 = v.zr[k] * v.zr[k] + v.zi[k] * v.zi[k]; E += e2; lastModeEnergy[k] = e2; viz.acc[k] += e2; }
        v.energy = E;
        // energy moved from mode k to k+1 by one coupling rotation: 2 sin(theta) Re(z_k conj z_k+1)
        if (v.theta > 0) for (int k = 0; k + 1 < kModes; ++k) viz.flowAcc[k] += 2.0f * v.sth * (v.zr[k] * v.zr[k + 1] + v.zi[k] * v.zi[k + 1]);
        ++viz.accVoices;
        if (E > viz.accLoud) {
            viz.accLoud = E; viz.tension = v.tension; viz.theta = v.theta; viz.exType = v.exType;
            for (int k = 0; k < kModes; ++k) { viz.nominal[k] = v.f0 * curRatio[k]; viz.freq[k] = lastModeFreqOf(v, k); }
        }
        alloc.slots[vi].level = std::sqrt(E);
        // voice end: released (or one-shot excitation finished) and energy gone
        const bool excitationDone = v.released || (v.exType == IMPACT && v.exT > v.exDur * 4);
        if (excitationDone && E < 1e-10f && v.t > sr * 0.01f) {
            if (v.released || !alloc.slots[vi].held) alloc.slots[vi].active = false;
        }
        if (!std::isfinite(E)) { for (int k = 0; k < kModes; ++k) v.zr[k] = v.zi[k] = 0; alloc.slots[vi].active = false; }
    }
};

} // namespace matter
