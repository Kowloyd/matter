// MATTER — BEHAVIOUR (global evolution system)
// Not a sound engine: it changes how the three engines evolve over time by sending them
// modulation offsets and event triggers, once per control frame.
//
//   REPEAT     the same motif every period: 4 triggers at fixed positions with a seeded accent
//              pattern, and an identical modulation contour each cycle
//   DRIFT      slow, smooth wander of all three modulation inputs: Ornstein–Uhlenbeck process
//              (time constant = one period) followed by a one-pole smoother
//   MUTATE     at every period boundary the modulation inputs jump to new random values
//              (30 ms glide); with probability DEPTH the change is struck as an event
//   COLLISION  two particles bounce in a box with incommensurate speeds (ratio = golden ratio);
//              every collision triggers all targets and sends a decaying modulation spike
//   BURST      at every period start a burst of 2..12 triggers, 25 ms apart (count = DEPTH),
//              with an energy pulse on the second modulation input
//   DISSOLVE   during each period the targets dissolve: MATTER damping rises, ORGANISM density
//              and energy fall, ENTROPY chaos rises and feedback falls; snaps back at the next period
//
// TARGETS: any combination of MATTER / ORGANISM / ENTROPY.
// CLOCK: FREE (RATE 0.05 .. 8 Hz) or DAW SYNC (DIVISION of the host tempo, phase-locked to the
// host's musical position).
#pragma once
#include "../Core/Common.h"

namespace matter {

enum BehaviourType { BH_REPEAT = 0, BH_DRIFT, BH_MUTATE, BH_COLLISION, BH_BURST, BH_DISSOLVE, kNumBehaviours };
inline const char* behaviourName(int b) { static const char* n[] = {"REPEAT", "DRIFT", "MUTATE", "COLLISION", "BURST", "DISSOLVE"}; return n[b % kNumBehaviours]; }

class Behaviour {
public:
    float on = 0, type = 0, rate = 0.3f, sync = 0, division = 2, depth = 0.5f;
    float target[3] {1, 1, 1};
    ParamList<12> params;

    // outputs per frame
    float mod[3][3] {};
    int triggers[3] {};
    // diagnostics / visualisation
    float phase = 0;               // 0..1 position in the current period
    uint64_t periods = 0, triggerCount = 0;
    static constexpr int kHist = 128;
    float hist[3][kHist] {}; int histWrite = 0;

    Behaviour() {
        params.add("ON", &on, 0, 1, 0, true);
        params.add("TYPE", &type, 0, kNumBehaviours - 1, 0, true);
        params.add("RATE", &rate, 0, 1, 0.3f);                       // free: 0.05 .. 8 Hz
        params.add("SYNC", &sync, 0, 1, 0, true);
        params.add("DIVISION", &division, 0, 6, 2, true);            // 4 bars, 2 bars, 1 bar, 1/2, 1/4, 1/8, 1/16
        params.add("DEPTH", &depth, 0, 1, 0.5f);
        params.add("TARGET MATTER", &target[0], 0, 1, 1, true);
        params.add("TARGET ORGANISM", &target[1], 0, 1, 1, true);
        params.add("TARGET ENTROPY", &target[2], 0, 1, 1, true);
    }

    void prepare(float frameRate) { fr = frameRate; reset(); }
    void reset() {
        rng.reseed(0xB3A7ull); phase = 0; periods = 0; triggerCount = 0; framesInPeriod = 0;
        for (auto& r : mod) for (auto& v : r) v = 0;
        for (auto& r : ou) for (auto& v : r) v = 0;
        for (auto& r : smooth) for (auto& v : r) v = 0;
        for (auto& r : mutTarget) for (auto& v : r) v = 0;
        for (int k = 0; k < 4; ++k) accent[k] = 0.5f + 0.5f * rng.uni();
        pA = 0.1f; pB = 0.7f; vA = 1.0f; vB = -1.618034f; spike = 0; burstLeft = 0; burstTimer = 0; lastType = -1; firedMotif = 0;
    }

    // ppq = host musical position at this frame (quarters), bpm = tempo; playing = transport running
    void step(double bpm, double ppq, bool playing) {
        for (auto& t : triggers) t = 0;
        const int bt = (int) clampf(type, 0, kNumBehaviours - 1);
        if (bt != lastType) { lastType = bt; for (auto& r : mod) for (auto& v : r) v = 0; spike = 0; burstLeft = 0; }
        if (on < 0.5f) { for (auto& r : mod) for (auto& v : r) v = 0; record(); return; }

        // ---- clock: returns true at a period boundary
        bool boundary = false;
        double periodSec;
        if (sync >= 0.5f && playing && bpm > 0) {
            static const double quarters[7] = {16, 8, 4, 2, 1, 0.5, 0.25};
            const double q = quarters[(int) clampf(division, 0, 6)];
            const double ph = ppq / q;
            const double newPhase = ph - std::floor(ph);
            boundary = std::floor(ph) != std::floor(lastPpqPhase) || framesInPeriod < 0;
            lastPpqPhase = ph;
            phase = (float) newPhase;
            periodSec = q * 60.0 / bpm;
        } else {
            const double hz = 0.05 * std::pow(160.0, (double) rate);
            periodSec = 1.0 / hz;
            phase += (float) (1.0 / (periodSec * fr));
            if (phase >= 1.0f) { phase -= std::floor(phase); boundary = true; }
            lastPpqPhase = -1e9;
        }
        if (boundary) { ++periods; framesInPeriod = 0; firedMotif = 0; } else ++framesInPeriod;
        const float D = depth;

        switch (bt) {
            case BH_REPEAT: {
                // fixed motif: triggers at 0, 1/4, 1/2, 3/4 of the period (accents from the seed)
                const int slot = (int) (phase * 4.0f);
                if (slot >= firedMotif && slot < 4) { fireAll(accent[slot]); firedMotif = slot + 1; }
                const float contour = (1.0f - phase) * accent[slot < 4 ? slot : 3];          // identical every cycle
                setAll(0, D * contour); setAll(1, 0.5f * D * contour); setAll(2, 0);
                break;
            }
            case BH_DRIFT: {
                // Ornstein–Uhlenbeck, tau = one period, stationary std = 0.5 * DEPTH
                const float dt = 1.0f / fr, tau = (float) periodSec;
                const float sigma = 0.5f * D * std::sqrt(2.0f / tau);
                // second stage: one-pole smoothing (tau / 8) turns the Brownian path into a smooth drift
                const float a = 1.0f - std::exp(-dt / (tau * 0.125f));
                for (int e = 0; e < 3; ++e) for (int k = 0; k < 3; ++k) {
                    ou[e][k] += -ou[e][k] / tau * dt + sigma * std::sqrt(dt) * gauss();
                    smooth[e][k] += a * (ou[e][k] - smooth[e][k]);
                    mod[e][k] = target[e] >= 0.5f ? clampf(smooth[e][k], -1, 1) : 0.0f;
                }
                break;
            }
            case BH_MUTATE: {
                if (boundary) {
                    for (auto& r : mutTarget) for (auto& v : r) v = D * rng.bi();
                    if (rng.uni() < D) fireAll(0.9f);
                }
                const float a = 1.0f - std::exp(-1.0f / (0.03f * fr));
                for (int e = 0; e < 3; ++e) for (int k = 0; k < 3; ++k) {
                    mod[e][k] += a * (mutTarget[e][k] - mod[e][k]);
                    if (target[e] < 0.5f) mod[e][k] = 0;
                }
                break;
            }
            case BH_COLLISION: {
                const float speed = (float) (2.0 / periodSec) / fr;      // about two wall-to-wall crossings per period
                const float before = pA - pB;
                pA += vA * speed; pB += vB * speed;
                if (pA < 0) { pA = -pA; vA = -vA; } if (pA > 1) { pA = 2 - pA; vA = -vA; }
                if (pB < 0) { pB = -pB; vB = -vB; } if (pB > 1) { pB = 2 - pB; vB = -vB; }
                if ((before < 0) != (pA - pB < 0)) { fireAll(1.0f); spike = 1.0f; }      // the particles crossed
                spike *= std::exp(-1.0f / (0.25f * fr));
                setAll(0, D * spike); setAll(1, D * (pA - 0.5f)); setAll(2, D * (pB - 0.5f));
                break;
            }
            case BH_BURST: {
                if (boundary) { burstLeft = 2 + (int) (D * 10.0f); burstTimer = 0; }
                if (burstLeft > 0 && --burstTimer <= 0) { fireAll(0.6f + 0.4f * rng.uni()); --burstLeft; burstTimer = (int) (0.025f * fr); spike = 1.0f; }
                spike *= std::exp(-1.0f / (0.12f * fr));
                setAll(0, 0); setAll(1, D * spike); setAll(2, 0);
                break;
            }
            case BH_DISSOLVE: {
                const float r = D * phase;      // ramps through the period, snaps back at the boundary
                // per engine: {dest0, dest1, dest2}
                static const float dir[3][3] = {{0, 0, +1},     // MATTER: damping up
                                                {-1, -1, 0},    // ORGANISM: density, energy down
                                                {+1, 0, -1}};   // ENTROPY: chaos up, feedback down
                for (int e = 0; e < 3; ++e) for (int k = 0; k < 3; ++k) mod[e][k] = target[e] >= 0.5f ? r * dir[e][k] : 0.0f;
                break;
            }
            default: break;
        }
        record();
    }

private:
    float fr = 750;
    Rng rng {0xB3A7ull};
    float ou[3][3] {}, smooth[3][3] {}, mutTarget[3][3] {}, accent[4] {};
    float pA = 0.1f, pB = 0.7f, vA = 1.0f, vB = -1.618034f, spike = 0;
    int burstLeft = 0, burstTimer = 0, lastType = -1, firedMotif = 0, histDecim = 0;
    long framesInPeriod = -1; double lastPpqPhase = -1e9;

    float gauss() { float s = 0; for (int i = 0; i < 4; ++i) s += rng.bi(); return s * 0.8660254f; }   // ~N(0,1)
    void fireAll(float strength) {
        (void) strength;
        for (int e = 0; e < 3; ++e) if (target[e] >= 0.5f) { ++triggers[e]; ++triggerCount; }
    }
    void setAll(int k, float v) { for (int e = 0; e < 3; ++e) mod[e][k] = target[e] >= 0.5f ? clampf(v, -1, 1) : 0.0f; }
    void record() {
        if (++histDecim < 12) return;   // ~2 s of history in the display
        histDecim = 0;
        for (int e = 0; e < 3; ++e) hist[e][histWrite] = mod[e][0] + mod[e][1] + mod[e][2];
        histWrite = (histWrite + 1) % kHist;
    }
};

} // namespace matter
