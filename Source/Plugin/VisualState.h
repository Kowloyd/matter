// Lock-free audio -> GUI state transfer (sequence lock).
// The audio thread is the only writer and never waits; the GUI thread retries
// a read if the writer was active during the copy.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

namespace matter {

struct VisualState {
    float level[3] {};            // engine bus peak (linear)
    int voices[3] {};             // sounding voices per engine
    bool engineOn[3] {};
    float masterPeak[2] {};
    float cpu = 0;                // fraction of real time (smoothed)
    // MATTER
    float modeEnergy[24] {};
    float modeFreq[24] {};
    // ORGANISM
    uint8_t cells[256] {};
    float rd[256] {};
    uint64_t generation = 0;
    uint64_t events = 0;
    // ENTROPY
    float lorenz[3] {};
    float logistic = 0, julia = 0;
    float scopeX[512] {}, scopeY[512] {}, scopeZ[512] {};   // oldest -> newest (one point / 8 samples)
    // INTERACTION
    float modOut[3] {};
    float routeMod[6] {};
    uint64_t routeEvents[6] {};
    float audioSafety[6] {};
    bool sceneValid[4] {};
    float morphPosition = 0, morphAmount = 0;
    // GLOBAL MATHEMATICS
    int gmAlgo = 0; bool gmFrozen = false;
    float gmOut[3] {};
    float gmHist[3][128] {};                 // oldest -> newest
    float gmTrailX[128] {}, gmTrailZ[128] {};
    float gmIter[64] {}; float gmR = 3.5f;   // logistic iterates (oldest -> newest) and r
    float gmGrid[256] {};
    uint64_t gmEvents[3] {};
    // BEHAVIOUR
    int bhType = 0; bool bhOn = false; float bhPhase = 0; bool bhTarget[3] {};
    float bhHist[3][128] {};
    uint64_t bhTriggers = 0, bhPeriods = 0;
    // ---- VISUALIZER page -------------------------------------------------------------------
    // MATTER: per-mode energy (all voices), signed energy flow k -> k+1 (coupling), nominal and
    // actual frequency of the loudest voice (tension deformation), exciter peak since last frame
    float mFlow[24] {}, mNominal[24] {}, mFreq[24] {};
    float mTension = 1, mTheta = 0, mExcite = 0, mMorph = 0, mDeform = 0; int mExType = 0, mMatA = 0, mMatB = 0, mVoices = 0;
    // ORGANISM: last 64 events (cell, category, source), monotonic event index, row shift
    uint8_t oEvX[64] {}, oEvY[64] {}, oEvCat[64] {}, oEvSrc[64] {}; uint64_t oEvWrite = 0; int oShift = 0;
    uint64_t oCat[4] {};
    // ENTROPY: oscillator network and feedback network of the newest voice
    float ePhase[3] {}, eOut[3] {}, eRatio[3] {}, ePm = 0, eFbAmt = 0, eFbPeak = 0, eRho = 28, eR = 3.5f, eW[2] {}; int eNOsc = 1;
    // combined: monotonic event counters per engine (events each engine emitted)
    uint64_t engineEvents[3] {};
    double audioTime = 0;
    // EFFECTS
    bool fxOn[7] {}; float fxIn = 0, fxOut = 0, fxSatGain = 1, fxDistGain = 1, limGain = 1; int fxGrains = 0; uint64_t fxProtections = 0;          // seconds of audio processed (rates are measured in audio time)
    int gmAlgoName = 0; float gmDepth = 0, bhDepth = 0;
    // STATE RECORDING
    int recState = 0, recMode = 0, recScope = 15; bool recLoop = false, recFreeze = false;
    float recSeconds = 0, playSeconds = 0; bool recCaptured[4] {};
};

class VisualStateExchange {
public:
    void publish(const VisualState& s) noexcept {
        const uint32_t v = seq.load(std::memory_order_relaxed);
        seq.store(v + 1, std::memory_order_release);           // odd: writing
        std::atomic_thread_fence(std::memory_order_release);
        std::memcpy(&data, &s, sizeof(VisualState));
        std::atomic_thread_fence(std::memory_order_release);
        seq.store(v + 2, std::memory_order_release);           // even: stable
    }
    bool read(VisualState& out) const noexcept {
        for (int attempt = 0; attempt < 4; ++attempt) {
            const uint32_t a = seq.load(std::memory_order_acquire);
            if (a & 1u) continue;
            std::atomic_thread_fence(std::memory_order_acquire);
            std::memcpy(&out, &data, sizeof(VisualState));
            std::atomic_thread_fence(std::memory_order_acquire);
            if (seq.load(std::memory_order_acquire) == a) return true;
        }
        return false;
    }
private:
    std::atomic<uint32_t> seq {0};
    VisualState data;
};

} // namespace matter
