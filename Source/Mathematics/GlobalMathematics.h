// MATTER — GLOBAL MATHEMATICS
// A control-signal generator that acts on all three engines at once. It produces no audio:
// every algorithm yields three normalised control channels (one per engine, -1..1) and
// event pulses per channel. It supplements the engines' own mathematics, never replaces it.
//
// Controls
//   ALGORITHM   LORENZ · LOGISTIC MAP · FRACTAL SEQUENCE · RANDOM WALK · REACTION-DIFFUSION · CELLULAR AUTOMATA
//   ITERATION   iteration speed, 0..1 -> 0.2 .. 200 steps/s (Lorenz: 0.05 .. 50 time units/s)
//   COMPLEXITY  the system's regime (Lorenz rho 20..45, logistic r 2.9..4.0, number of fractal scales,
//               random-walk coupling + heavy-tailed steps, Gray-Scott feed/kill regime, CA rule)
//   EVOLUTION   slow self-drift of the system's own parameters (sigma, r, sequence phase, step size,
//               feed/kill, mutation)
//   DEPTH       how far the control channels move the engines (modulation depth)
//   INFLUENCE   probability that algorithm events trigger the engines
//   SEED        initial conditions; identical seed -> identical output
//   RESET       restart from the seed (rising edge)
//   FREEZE      hold the state and outputs; no events
//
// Channel -> engine mapping (done by MatterSynth): channel e drives engine e's first modulation
// input; channel e+1 drives engine e's second input at half depth (couples the engines);
// events of channel e trigger engine e.
#pragma once
#include "../Core/Common.h"
#include "ChaoticSystems.h"
#include "GenerativeSystems.h"

namespace matter {

enum GlobalAlgorithm { GM_LORENZ = 0, GM_LOGISTIC, GM_FRACTAL, GM_WALK, GM_REACTION, GM_CELLULAR, kNumGlobalAlgorithms };
inline const char* globalAlgorithmName(int a) {
    static const char* n[] = {"LORENZ", "LOGISTIC MAP", "FRACTAL SEQUENCE", "RANDOM WALK", "REACTION-DIFFUSION", "CELLULAR AUTOMATA"};
    return n[a % kNumGlobalAlgorithms];
}

// --- closed-form self-similar sequences (used by FRACTAL SEQUENCE, tested against their definitions)
inline int rulerValue(uint64_t n) { int v = 0; uint64_t m = n + 1; while ((m & 1u) == 0) { m >>= 1; ++v; } return v; }   // 2-adic valuation of n+1
inline int thueMorse(uint64_t n) { int p = 0; while (n) { p ^= (int) (n & 1u); n >>= 1; } return p; }                 // parity of popcount
inline int fibonacciWord(uint64_t n) {                                                                                  // 0/1 Sturmian word, slope 1/phi^2
    const double phi = 1.6180339887498949;
    return (int) (std::floor((double) (n + 2) / phi) - std::floor((double) (n + 1) / phi)) == 1 ? 0 : 1;
}

class GlobalMathematics {
public:
    float algorithm = 0, iteration = 0.4f, complexity = 0.5f, evolution = 0.2f, depth = 0.0f, influence = 0.0f;
    float seed = 1, resetP = 0, freeze = 0;
    ParamList<12> params;

    // outputs (valid after step())
    float out[3] {};
    int events[3] {};

    // visualisation (written in step, read by the plug-in after the block)
    static constexpr int kHist = 128;
    float hist[3][kHist] {}; int histWrite = 0;
    float iterates[64] {}; int iterWrite = 0;          // logistic iterates (cobweb)
    float trailX[kHist] {}, trailZ[kHist] {};          // Lorenz x/z
    float grid[256] {};                                // RD v field or CA state (0..1)
    uint64_t stepCount = 0, totalEvents[3] {};

    GlobalMathematics() {
        params.add("ALGORITHM", &algorithm, 0, kNumGlobalAlgorithms - 1, 0, true);
        params.add("ITERATION", &iteration, 0, 1, 0.4f);
        params.add("COMPLEXITY", &complexity, 0, 1, 0.5f);
        params.add("EVOLUTION", &evolution, 0, 1, 0.2f);
        params.add("DEPTH", &depth, 0, 1, 0.0f);
        params.add("INFLUENCE", &influence, 0, 1, 0.0f);
        params.add("SEED", &seed, 1, 9999, 1, true);
        params.add("RESET", &resetP, 0, 1, 0, true);
        params.add("FREEZE", &freeze, 0, 1, 0, true);
    }

    void prepare(float frameRate) { fr = frameRate; reset(); }

    void reset() {
        const uint64_t s = (uint64_t) std::max(1.0f, seed);
        rng.reseed(s * 0x9E3779B97F4A7C15ull + 17);
        lorenz = Lorenz {}; lorenz.setState(0.1 + 0.01 * rng.bi(), 0.1 * rng.bi(), 22.0 + rng.bi());
        logi.x = 0.2 + 0.6 * rng.uni(); lag1 = lag2 = logi.x;
        seqIndex = (uint64_t) (s * 37u) % 1024u; phaseWalk.value = 0.5f;
        for (auto& w : walk) { w.value = 0.3f + 0.4f * rng.uni(); }
        rd.reset(rng); ca.clear(); ca.randomise(rng, 0.35f);
        for (int i = 0; i < 3; ++i) { out[i] = 0; held[i] = 0; above[i] = false; running[i] = 0; bandMax[i] = 1e-6f; }
        param = 0.5f; accum = 0; lastAlgo = -1; stepCount = 0;
        for (auto& t : totalEvents) t = 0;
        evolveWalk.value = 0.5f;
        lastLobe = 0; lastYSign = 1; lastZUp = false;   // event detectors start fresh as well
    }

    // Advance one control frame. Returns events in events[]; outputs in out[].
    void step() {
        for (auto& e : events) e = 0;
        // RESET on the rising edge, algorithm change restarts the algorithm's state cleanly
        if (resetP >= 0.5f && !resetHeld) reset();
        resetHeld = resetP >= 0.5f;
        const int algo = (int) clampf(algorithm, 0, kNumGlobalAlgorithms - 1);
        if (algo != lastAlgo) { const int keep = lastAlgo; reset(); lastAlgo = algo; (void) keep; }
        if (freeze >= 0.5f) return;                    // frozen: outputs held, no events

        // EVOLUTION: one slow random walk drifts the active algorithm's own parameter
        evolveWalk.step = 0.0005f + 0.01f * evolution; evolveWalk.pull = 0.3f;
        param = evolveWalk.update(rng);

        if (algo == GM_LORENZ) {
            const double unitsPerSecond = 0.05 * std::pow(1000.0, (double) iteration);
            lorenz.rho = 20.0 + 25.0 * complexity;
            lorenz.sigma = 10.0 + 6.0 * evolution * (param - 0.5);
            const double dt = unitsPerSecond / fr;
            const int sub = std::max(1, (int) std::ceil(dt / 0.005));
            for (int i = 0; i < sub; ++i) lorenz.step(dt / sub);
            const float v[3] = {(float) (lorenz.x / 20.0), (float) (lorenz.y / 27.0), (float) ((lorenz.z - 25.0) / 20.0)};
            for (int c = 0; c < 3; ++c) setOut(c, v[c]);
            // events: lobe switch (x), y sign change, z rising through its centre
            const int lobe = lorenz.x > 1.0 ? 1 : (lorenz.x < -1.0 ? -1 : lastLobe);
            if (lobe != lastLobe && lastLobe != 0) fire(0);
            lastLobe = lobe;
            const int ys = lorenz.y > 0 ? 1 : -1; if (ys != lastYSign) fire(1); lastYSign = ys;
            const bool zUp = lorenz.z > 25.0; if (zUp && !lastZUp) fire(2); lastZUp = zUp;
            ++stepCount;
            pushTrail((float) lorenz.x, (float) lorenz.z);
        } else if (stepDue()) {
            ++stepCount;
            switch (algo) {
                case GM_LOGISTIC: {
                    logi.r = clampf(2.9f + 1.1f * complexity + 0.08f * evolution * (param - 0.5f), 2.5f, 4.0f);
                    lag2 = lag1; lag1 = logi.x;
                    const double x = logi.iterate();
                    iterates[iterWrite] = (float) x; iterWrite = (iterWrite + 1) % 64;
                    // canon: the three engines receive the same orbit, one and two iterations apart
                    const double v[3] = {x, lag1, lag2};
                    for (int c = 0; c < 3; ++c) { setOut(c, (float) (2.0 * v[c] - 1.0)); crossing(c, v[c] > 0.5); }
                    break;
                }
                case GM_FRACTAL: {
                    // self-similar sequences summed over 1..7 octave scales: ruler, Thue–Morse, Fibonacci word
                    const int scales = 1 + (int) (complexity * 6.0f);
                    const uint64_t n = seqIndex++;
                    const uint64_t shift = (uint64_t) (evolution * 8.0f * phaseWalk.update(rng));
                    float s[3] = {0, 0, 0}, norm = 0, w = 1;
                    for (int j = 0; j < scales; ++j) {
                        const uint64_t k = (n >> j);
                        s[0] += w * (float) std::min(rulerValue(k), 4) / 4.0f;
                        s[1] += w * (float) thueMorse(k + shift);
                        s[2] += w * (float) fibonacciWord(k + 2 * shift);
                        norm += w; w *= 0.6f;
                    }
                    for (int c = 0; c < 3; ++c) setOut(c, 2.0f * s[c] / norm - 1.0f);
                    if (rulerValue(n) >= 1) fire(0);
                    if (thueMorse(n + shift) == 1) fire(1);
                    if (fibonacciWord(n + 2 * shift) == 1) fire(2);
                    break;
                }
                case GM_WALK: {
                    // three coupled walkers; COMPLEXITY = coupling + heavy-tailed (Levy-like) steps
                    const float stepSize = 0.01f + 0.08f * (0.3f + 0.7f * evolution);
                    const float common = rng.bi();
                    for (int c = 0; c < 3; ++c) {
                        float d = (1.0f - complexity) * rng.bi() + complexity * common;
                        if (complexity > 0.0f && rng.uni() < 0.05f * complexity) d *= 6.0f;      // rare long jumps
                        const float before = walk[c].value;
                        walk[c].value += stepSize * d;
                        bool hit = false;
                        if (walk[c].value > 1.0f) { walk[c].value = 2.0f - walk[c].value; hit = true; }
                        if (walk[c].value < 0.0f) { walk[c].value = -walk[c].value; hit = true; }
                        walk[c].value = clampf(walk[c].value, 0, 1);
                        setOut(c, 2.0f * walk[c].value - 1.0f);
                        // events: crossing the centre line, hitting a wall, or a long jump
                        const bool crossed = (before - 0.5f) * (walk[c].value - 0.5f) < 0.0f;
                        if (hit || crossed || std::fabs(walk[c].value - before) > 3.0f * stepSize) fire(c);
                    }
                    break;
                }
                case GM_REACTION: {
                    // Gray–Scott regimes along COMPLEXITY: spots -> worms -> waves -> chaos
                    static const float feeds[4] = {0.030f, 0.037f, 0.025f, 0.022f};
                    static const float kills[4] = {0.062f, 0.060f, 0.055f, 0.051f};
                    const float p = clampf(complexity * 3.0f, 0, 2.999f); const int i0 = (int) p; const float t = p - i0;
                    rd.feed = lerpf(feeds[i0], feeds[i0 + 1], t) + 0.004f * evolution * (param - 0.5f);
                    rd.kill = lerpf(kills[i0], kills[i0 + 1], t);
                    for (int k = 0; k < 4; ++k) rd.step();
                    if (rd.variance() < 1e-6f) for (int k = 0; k < 3; ++k) rd.inject(rng.below(16), rng.below(16), 0.5f);
                    bands(rd.v.data(), true);
                    for (int k = 0; k < 256; ++k) grid[k] = rd.v[k];
                    break;
                }
                case GM_CELLULAR: {
                    static const int rules[4] = {2 /*Seeds*/, 0 /*Conway*/, 1 /*HighLife*/, 3 /*Day&Night*/};
                    ca.rule = rules[(int) clampf(complexity * 3.999f, 0, 3)];
                    ca.mutationRate = 0.002f * evolution;
                    ca.decayGens = 1;
                    ca.step(rng);
                    if (ca.population() < 4) ca.randomise(rng, 0.3f);
                    float cells[256];
                    for (int k = 0; k < 256; ++k) cells[k] = CellularAutomaton<16, 16>::alive(ca.cells[k]) ? 1.0f : 0.0f;
                    bands(cells, false);
                    // events: births in the band of each engine
                    int births[3] = {0, 0, 0};
                    for (int k = 0; k < 256; ++k) if (ca.cells[k] == EXCITED) ++births[std::min(2, (k % 16) * 3 / 16)];
                    for (int c = 0; c < 3; ++c) if (births[c] >= 2) fire(c);
                    for (int k = 0; k < 256; ++k) grid[k] = cells[k];
                    break;
                }
                default: break;
            }
        }
        if (++histDecim >= 4) { histDecim = 0; for (int c = 0; c < 3; ++c) hist[c][histWrite] = out[c]; histWrite = (histWrite + 1) % kHist; }
    }

    // Logistic canon check helpers (tests)
    double logisticState() const { return logi.x; }
    int trailWrite() const { return trailW; }

private:
    float fr = 750.0f;
    Rng rng {1};
    Lorenz lorenz; LogisticMap logi; double lag1 = 0.5, lag2 = 0.5;
    uint64_t seqIndex = 0; RandomWalk phaseWalk, evolveWalk;
    RandomWalk walk[3];
    ReactionDiffusion<16, 16> rd; CellularAutomaton<16, 16> ca;
    float held[3] {}, running[3] {}, bandMax[3] {};
    bool above[3] {}, resetHeld = false, lastZUp = false;
    int lastLobe = 0, lastYSign = 1, lastAlgo = -1, histDecim = 0;
    float param = 0.5f; double accum = 0;

    bool stepDue() {
        accum += 0.2 * std::pow(1000.0, (double) iteration) / fr;      // 0.2 .. 200 steps per second
        if (accum >= 1.0) { accum -= std::floor(accum); return true; }
        return false;
    }
    void setOut(int c, float v) { out[c] = clampf(v, -1.0f, 1.0f); }
    void fire(int c) { ++events[c]; ++totalEvents[c]; }
    void crossing(int c, bool now) { if (now && !above[c]) fire(c); above[c] = now; }
    void pushTrail(float x, float z) { if ((stepCount & 3u) == 0) { trailX[trailW] = x; trailZ[trailW] = z; trailW = (trailW + 1) % kHist; } }
    int trailW = 0;
    // three column bands (left / centre / right = MATTER / ORGANISM / ENTROPY) -> normalised level,
    // event when a band rises 15 % above its running average
    void bands(const float* f, bool adaptive) {
        for (int c = 0; c < 3; ++c) {
            float s = 0; int n = 0;
            for (int y = 0; y < 16; ++y) for (int x = c * 16 / 3; x < (c + 1) * 16 / 3; ++x) { s += f[y * 16 + x]; ++n; }   // columns 0-4, 5-9, 10-15
            float m = s / (float) std::max(1, n);
            if (adaptive) { bandMax[c] = std::max(bandMax[c] * 0.999f, m); m = m / bandMax[c]; }
            setOut(c, 2.0f * m - 1.0f);
            const bool hi = m > running[c] * 1.15f + 0.02f;
            if (hi && !above[c]) fire(c);
            above[c] = hi;
            running[c] += 0.05f * (m - running[c]);
        }
    }
};

} // namespace matter
