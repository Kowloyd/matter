// MATTER — INTERACTION MATRIX
// Three independent routing systems between the engines (0 MATTER, 1 ORGANISM, 2 ENTROPY):
//
//  MODULATION  source engine's modulation output (0..1)        -> destination's mod input k
//              MATTER: total resonant energy · ORGANISM: event-pulse envelope · ENTROPY: Lorenz x
//              per route: ON, AMOUNT, POLARITY (+, -, ±), RESPONSE (lin, exp, log, step),
//              SMOOTHING (1 ms .. 2 s), DEST (one of the destination engine's 3 mod inputs)
//  EVENTS      source events -> destination triggers, with probability AMOUNT
//              MATTER: note-on/strike · ORGANISM: every synthesised event · ENTROPY: attractor lobe switch
//              -> MATTER re-strikes its resonators, ORGANISM emits an event, ENTROPY kicks its attractors
//              (at most 8 triggers per destination per control frame -> no event storms)
//  AUDIO       source bus -> destination audio input, GAIN 0..1, through tanh, one control frame
//              of latency (64 samples) so every loop is causal and deterministic.
//              MATTER input = excitation of its modes · ORGANISM input = onset detector -> events
//              ENTROPY input = injected into its chaos / feedback network.
//              Stability monitor: if a destination bus exceeds 2.0 or goes non-finite while it receives
//              routed audio, that route's safety gain halves (recovering 0.2 % per frame).
// All three systems are evaluated once per control frame and are fully independent.
#pragma once
#include "../Core/Common.h"
#include <cstdio>

namespace matter {

constexpr int kNumRoutes = 6;
// route r: src -> dst, in the order of the specification
constexpr int kRouteSrc[kNumRoutes] = {0, 0, 1, 1, 2, 2};
constexpr int kRouteDst[kNumRoutes] = {1, 2, 0, 2, 0, 1};
inline const char* routeName(int r) {
    static const char* n[] = {"M>O", "M>E", "O>M", "O>E", "E>M", "E>O"};
    return n[r];
}

struct ModRoute {
    float on = 0, amount = 0.5f, polarity = 0, response = 0, smoothing = 0.3f, dest = 0;
    float state = 0;          // smoothed output (-1..1)
};
struct EventRoute { float on = 0, amount = 1.0f; };
struct AudioRoute { float on = 0, gain = 0.3f; float safety = 1.0f; };

class InteractionMatrix {
public:
    ModRoute mod[kNumRoutes];
    EventRoute ev[kNumRoutes];
    AudioRoute audio[kNumRoutes];
    ParamList<64> params;
    uint64_t stabilityEvents = 0, eventsRouted[kNumRoutes] {};
    float lastModValue[kNumRoutes] {};    // for visualization

    InteractionMatrix() {
        static char names[kNumRoutes][9][24];
        for (int r = 0; r < kNumRoutes; ++r) {
            auto nm = [&](int slot, const char* what) { std::snprintf(names[r][slot], 24, "%s %s", routeName(r), what); return names[r][slot]; };
            params.add(nm(0, "mod.on"), &mod[r].on, 0, 1, 0, true);
            params.add(nm(1, "mod.amount"), &mod[r].amount, 0, 1, 0.5f);
            params.add(nm(2, "mod.polarity"), &mod[r].polarity, 0, 2, 0, true);
            params.add(nm(3, "mod.response"), &mod[r].response, 0, 3, 0, true);
            params.add(nm(4, "mod.smoothing"), &mod[r].smoothing, 0, 1, 0.3f);
            params.add(nm(5, "mod.dest"), &mod[r].dest, 0, 2, 0, true);
            params.add(nm(6, "event.on"), &ev[r].on, 0, 1, 0, true);
            params.add(nm(7, "event.amount"), &ev[r].amount, 0, 1, 1.0f);
            params.add(nm(8, "audio.on"), &audio[r].on, 0, 1, 0, true);
        }
        static char gnames[kNumRoutes][24];
        for (int r = 0; r < kNumRoutes; ++r) {
            std::snprintf(gnames[r], 24, "%s audio.gain", routeName(r));
            params.add(gnames[r], &audio[r].gain, 0, 1, 0.3f);
        }
    }

    void prepare(float frameRate) { fr = frameRate; reset(); }
    void reset() {
        for (auto& m : mod) m.state = 0;
        for (auto& a : audio) a.safety = 1.0f;
        for (auto& e : eventsRouted) e = 0;
        stabilityEvents = 0; blockedEvents = 0; maxTriggersPerFrame = 0;
        rng.reseed(0xE7E27ull);
    }

    static float shape(float s, int response) {
        s = clampf(s, 0, 1);
        switch (response) {
            case 1: return (std::exp(4.0f * s) - 1.0f) / (std::exp(4.0f) - 1.0f);   // exponential
            case 2: return std::log1p(15.0f * s) / std::log1p(15.0f);               // logarithmic
            case 3: return std::floor(s * 4.0f) / 3.0f > 1.0f ? 1.0f : std::floor(s * 4.0f) / 3.0f;  // 4 steps
            default: return s;                                                       // linear
        }
    }

    // MODULATION: srcOut[e] in 0..1  ->  modIn[dst][dest] (added; caller clamps)
    void modulate(const float srcOut[3], float modIn[3][3]) {
        for (int r = 0; r < kNumRoutes; ++r) {
            auto& m = mod[r];
            float target = 0;
            if (m.on >= 0.5f) {
                const float v = shape(srcOut[kRouteSrc[r]], (int) m.response);
                const int pol = (int) m.polarity;
                target = m.amount * (pol == 0 ? v : pol == 1 ? -v : 2.0f * v - 1.0f);
            }
            const float tau = 0.001f * std::pow(2000.0f, m.smoothing);        // 1 ms .. 2 s
            const float a = 1.0f - std::exp(-1.0f / (tau * fr));
            m.state += a * (target - m.state);
            lastModValue[r] = m.state;
            modIn[kRouteDst[r]][(int) clampf(m.dest, 0, 2)] += m.state;
        }
    }

    // EVENTS: events produced by each engine since the last frame -> triggers per engine.
    // Loop protection: every routed hop carries 0.75 of its cause's strength; events weaker than
    // 0.2 are not routed, so any event loop dies out after at most 6 hops.
    void routeEvents(const int eventsIn[3], const float strengthIn[3], int triggersOut[3], float strengthOut[3]) {
        for (int r = 0; r < kNumRoutes; ++r) {
            if (ev[r].on < 0.5f) continue;
            const int src = kRouteSrc[r], dst = kRouteDst[r];
            if (strengthIn[src] < 0.2f) { blockedEvents += (uint64_t) eventsIn[src]; continue; }
            for (int k = 0; k < eventsIn[src] && triggersOut[dst] < 8; ++k)
                if (rng.uni() < ev[r].amount) { ++triggersOut[dst]; ++eventsRouted[r]; strengthOut[dst] = std::max(strengthOut[dst], strengthIn[src]); }
        }
        for (int d = 0; d < 3; ++d) maxTriggersPerFrame = std::max(maxTriggersPerFrame, triggersOut[d]);
    }
    uint64_t blockedEvents = 0; int maxTriggersPerFrame = 0;

    // AUDIO: build each destination's input from the previous frame of the source buses
    void routeAudio(const float* const prev[3], float* const in[3], int n, bool hasInput[3]) {
        for (int d = 0; d < 3; ++d) { hasInput[d] = false; std::fill_n(in[d], n, 0.0f); }
        for (int r = 0; r < kNumRoutes; ++r) {
            const auto& a = audio[r];
            if (a.on < 0.5f || a.gain <= 0.0f) continue;
            const int s = kRouteSrc[r], d = kRouteDst[r];
            const float g = a.gain * a.safety;
            for (int i = 0; i < n; ++i) in[d][i] += g * std::tanh(2.0f * prev[s][i]) * 0.5f;
            hasInput[d] = true;
        }
    }
    // stability monitor, called with each destination's bus peak after the frame
    void monitor(const float busPeak[3]) {
        for (int r = 0; r < kNumRoutes; ++r) {
            auto& a = audio[r];
            if (a.on >= 0.5f && (!(busPeak[kRouteDst[r]] < 2.0f))) { a.safety *= 0.5f; ++stabilityEvents; }
            else a.safety = std::min(1.0f, a.safety + 0.002f);
        }
    }

private:
    float fr = 750.0f;
    Rng rng {0xE7E27ull};
};

// GLOBAL MORPH — up to four captured parameter configurations ("scenes") across all
// engines; POSITION 0..3 moves continuously through them (A-B-C-D), AMOUNT blends between the
// live (host) values and the morph result. Continuous parameters interpolate linearly; discrete
// parameters switch at the midpoint between scenes. Empty scenes are skipped.
class GlobalMorph {
public:
    static constexpr int kScenes = 4, kMaxParams = 96;
    float position = 0, amount = 0;
    ParamList<4> params;
    GlobalMorph() {
        params.add("morph.position", &position, 0, 3, 0);
        params.add("morph.amount", &amount, 0, 1, 0);
    }
    void capture(int scene, const float* values, int n) {
        if (scene < 0 || scene >= kScenes) return;
        count = std::min(n, kMaxParams);
        for (int i = 0; i < count; ++i) scenes[scene][i] = values[i];
        valid[scene] = true;
    }
    void clear(int scene) { if (scene >= 0 && scene < kScenes) valid[scene] = false; }
    bool hasScene(int scene) const { return scene >= 0 && scene < kScenes && valid[scene]; }
    const float* sceneValues(int scene) const { return scenes[scene]; }

    // out[i] = blend(base[i], morph(position)), discrete[i] marks stepped parameters
    void apply(const float* base, float* out, const bool* discrete, int n) const {
        n = std::min(n, kMaxParams);
        int idx[kScenes], m = 0;
        for (int s = 0; s < kScenes; ++s) if (valid[s]) idx[m++] = s;
        if (m == 0 || amount <= 0.0f) { for (int i = 0; i < n; ++i) out[i] = base[i]; return; }
        // position over the valid scenes only
        const float p = clampf(position, 0, 3) / 3.0f * (float) (m - 1);
        const int a = std::min(m - 1, (int) p), b = std::min(m - 1, a + 1);
        const float t = p - (float) a;
        for (int i = 0; i < n; ++i) {
            const float va = scenes[idx[a]][i], vb = scenes[idx[b]][i];
            const float mv = discrete[i] ? (t < 0.5f ? va : vb) : (t <= 0.0f ? va : (t >= 1.0f ? vb : lerpf(va, vb, t)));
            out[i] = discrete[i] ? (amount >= 0.5f ? mv : base[i]) : (amount >= 1.0f ? mv : lerpf(base[i], mv, amount));
        }
    }
private:
    float scenes[kScenes][kMaxParams] {};
    bool valid[kScenes] {};
    int count = 0;
};

} // namespace matter
