// MATTER — global effects section (specification section 13).
//
// Chain:  MULTIBAND FILTER -> SATURATION -> DISTORTION -> GRANULAR -> DELAY -> REVERB -> STEREO -> OUTPUT
// then the existing master gain and peak limiter.
//
// Gain staging and protection
//   * every effect switches with a 20 ms cross-fade; when OFF it is bypassed bit-exactly
//   * SATURATION / DISTORTION are anti-aliased (first-order ADAA) and have automatic make-up gain
//     (the wet signal follows the dry RMS), so DRIVE changes colour, not loudness
//   * feedback loops (delay, reverb) are bounded: feedback <= 0.95, tanh in the loop, DC blocking,
//     reverb gains from RT60 (< 1, orthogonal Householder mixing) - they cannot run away
//   * granular output normalised by grain overlap
//   * a non-finite value anywhere clears the effect states (counted in 'protections')
//
// Real time: all buffers are allocated in prepare(); parameters are latched at control-frame
// boundaries and smoothed per sample, randomness comes from seeded generators - the output is
// independent of the host block size and exactly reproducible by the state recorder.
#pragma once
#include "../Core/Common.h"
#include <vector>
#include <cmath>
#include <algorithm>

namespace matter {

namespace fx {
// Cytomic / Zavalishin TPT state-variable filter (LP / BP / HP from one structure)
struct SVF {
    float ic1 = 0, ic2 = 0, g = 0, k = 1.4142f, a1 = 0, a2 = 0, a3 = 0;
    void set(float fc, float sr, float q = 0.70710678f) {
        g = std::tan(kPi * clampf(fc, 10.0f, 0.45f * sr) / sr); k = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    // returns low, writes band / high
    float tick(float x, float& bp, float& hp) {
        const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        bp = v1; hp = x - k * v1 - v2; return v2;
    }
    float lp(float x) { float b, h; return tick(x, b, h); }
    float hpf(float x) { float b, h; tick(x, b, h); return h; }
    void reset() { ic1 = ic2 = 0; }
};
// Linkwitz-Riley 4th order split: low + high sum to an all-pass (flat magnitude)
struct LR4 {
    SVF l1, l2, h1, h2;
    void set(float fc, float sr) { l1.set(fc, sr); l2.set(fc, sr); h1.set(fc, sr); h2.set(fc, sr); }
    void split(float x, float& lo, float& hi) { lo = l2.lp(l1.lp(x)); hi = h2.hpf(h1.hpf(x)); }
    void reset() { l1.reset(); l2.reset(); h1.reset(); h2.reset(); }
};
struct OnePole { float z = 0, a = 0.5f; void set(float fc, float sr) { a = 1.0f - std::exp(-kTwoPi * clampf(fc, 5.0f, 0.49f * sr) / sr); } float lp(float x) { z += a * (x - z); return z; } void reset() { z = 0; } };
inline float dbToGain(float db) { return std::pow(10.0f, db / 20.0f); }
// dB -> gain with a one-entry cache (the dB value changes at most once per control frame)
inline float dbToGainFast(float db, float& lastDb, float& lastGain) { if (db != lastDb) { lastDb = db; lastGain = std::pow(10.0f, db / 20.0f); } return lastGain; }
inline float logCosh(float x) { const float a = std::fabs(x); return a > 12.0f ? a - 0.693147f : std::log(std::cosh(x)); }
// first-order antiderivative anti-aliasing for a memoryless curve f with antiderivative F
template <typename Fn, typename Fa>
inline float adaa(float x, float& x1, float& F1, Fn f, Fa F) {
    const float Fx = F(x);
    const float d = x - x1;
    const float y = std::fabs(d) > 1e-5f ? (Fx - F1) / d : f(0.5f * (x + x1));
    x1 = x; F1 = Fx;
    return y;
}
// slow RMS follower used for automatic make-up gain
struct Rms { float ms = 1e-6f, a = 0.001f; void set(float sr, float sec = 0.3f) { a = 1.0f - std::exp(-1.0f / (sec * sr)); } void add(float x) { ms += a * (x * x - ms); } float rms() const { return std::sqrt(std::max(ms, 1e-12f)); } void reset() { ms = 1e-6f; } };
} // namespace fx

class EffectsProcessor {
public:
    // ---------------------------------------------------------------- parameters
    float filterOn = 0, filterLow = 0, filterMid = 0, filterHigh = 0, filterLowX = 250, filterHighX = 3000;
    float satOn = 0, satDrive = 6, satTone = 0.5f, satMix = 1;
    float distOn = 0, distMode = 0, distDrive = 12, distTone = 0.5f, distMix = 0.5f;
    float grainOn = 0, grainDensity = 0.4f, grainSize = 0.4f, grainPitch = 0, grainScatter = 0.3f, grainSpread = 0.5f, grainMix = 0.3f;
    float delayOn = 0, delayTime = 0.5f, delaySync = 0, delayDivision = 3, delayFeedback = 0.4f, delayDamp = 0.4f, delayPingPong = 0, delayMix = 0.3f;
    float reverbOn = 0, reverbSize = 0.6f, reverbDecay = 0.5f, reverbDamp = 0.5f, reverbPredelay = 0.1f, reverbMod = 0.3f, reverbMix = 0.25f;
    float stereoOn = 0, stereoWidth = 1, stereoHaas = 0, stereoBassMono = 0, stereoBalance = 0;
    float outputDb = 0;
    ParamList<64> params;

    EffectsProcessor() {
        params.add("filter.on", &filterOn, 0, 1, 0, true);
        params.add("filter.low", &filterLow, -24, 12, 0);
        params.add("filter.mid", &filterMid, -24, 12, 0);
        params.add("filter.high", &filterHigh, -24, 12, 0);
        params.add("filter.lowXover", &filterLowX, 60, 1000, 250);
        params.add("filter.highXover", &filterHighX, 1000, 10000, 3000);
        params.add("sat.on", &satOn, 0, 1, 0, true);
        params.add("sat.drive", &satDrive, 0, 24, 6);
        params.add("sat.tone", &satTone, 0, 1, 0.5f);
        params.add("sat.mix", &satMix, 0, 1, 1);
        params.add("dist.on", &distOn, 0, 1, 0, true);
        params.add("dist.mode", &distMode, 0, 2, 0, true);
        params.add("dist.drive", &distDrive, 0, 36, 12);
        params.add("dist.tone", &distTone, 0, 1, 0.5f);
        params.add("dist.mix", &distMix, 0, 1, 0.5f);
        params.add("grain.on", &grainOn, 0, 1, 0, true);
        params.add("grain.density", &grainDensity, 0, 1, 0.4f);
        params.add("grain.size", &grainSize, 0, 1, 0.4f);
        params.add("grain.pitch", &grainPitch, -12, 12, 0);
        params.add("grain.scatter", &grainScatter, 0, 1, 0.3f);
        params.add("grain.spread", &grainSpread, 0, 1, 0.5f);
        params.add("grain.mix", &grainMix, 0, 1, 0.3f);
        params.add("delay.on", &delayOn, 0, 1, 0, true);
        params.add("delay.time", &delayTime, 0, 1, 0.5f);
        params.add("delay.sync", &delaySync, 0, 1, 0, true);
        params.add("delay.division", &delayDivision, 0, 6, 3, true);
        params.add("delay.feedback", &delayFeedback, 0, 0.95f, 0.4f);
        params.add("delay.damp", &delayDamp, 0, 1, 0.4f);
        params.add("delay.pingpong", &delayPingPong, 0, 1, 0, true);
        params.add("delay.mix", &delayMix, 0, 1, 0.3f);
        params.add("reverb.on", &reverbOn, 0, 1, 0, true);
        params.add("reverb.size", &reverbSize, 0, 1, 0.6f);
        params.add("reverb.decay", &reverbDecay, 0, 1, 0.5f);
        params.add("reverb.damp", &reverbDamp, 0, 1, 0.5f);
        params.add("reverb.predelay", &reverbPredelay, 0, 1, 0.1f);
        params.add("reverb.mod", &reverbMod, 0, 1, 0.3f);
        params.add("reverb.mix", &reverbMix, 0, 1, 0.25f);
        params.add("stereo.on", &stereoOn, 0, 1, 0, true);
        params.add("stereo.width", &stereoWidth, 0, 2, 1);
        params.add("stereo.haas", &stereoHaas, 0, 1, 0);
        params.add("stereo.bassMono", &stereoBassMono, 0, 1, 0);
        params.add("stereo.balance", &stereoBalance, -1, 1, 0);
        params.add("output", &outputDb, -24, 12, 0);
    }

    static constexpr int kGrains = 32;
    static constexpr int kLines = 8;
    // diagnostics / meters (audio thread writes, GUI reads)
    float meterIn = 0, meterOut = 0, satGain = 1, distGain = 1;
    int activeGrains = 0; uint64_t protections = 0;

    void prepare(float sampleRate) {
        sr = sampleRate;
        grainLen = (int) (2.5f * sr); grainBuf[0].assign((size_t) grainLen, 0.0f); grainBuf[1].assign((size_t) grainLen, 0.0f);
        delayLen = (int) (2.6f * sr); delayBuf[0].assign((size_t) delayLen, 0.0f); delayBuf[1].assign((size_t) delayLen, 0.0f);
        preLen = (int) (0.21f * sr) + 4; preBuf.assign((size_t) preLen, 0.0f);
        lineLen = (int) (0.16f * sr) + 64;
        for (auto& l : lines) l.assign((size_t) lineLen, 0.0f);
        haasLen = (int) (0.021f * sr) + 4; haasBuf.assign((size_t) haasLen, 0.0f);
        for (auto* s : {&sOn[0], &sOn[1], &sOn[2], &sOn[3], &sOn[4], &sOn[5], &sOn[6]}) s->setTime(0.02f, sr);
        for (auto* s : {&sGain[0], &sGain[1], &sGain[2], &sMix[0], &sMix[1], &sMix[2], &sMix[3], &sMix[4], &sMix[5], &sOut, &sWidth, &sBal, &sHaas, &sFb})
            s->setTime(0.015f, sr);
        sDelay[0].setTime(0.08f, sr); sDelay[1].setTime(0.08f, sr); sGain3.setTime(0.05f, sr); sGain4.setTime(0.05f, sr);
        for (auto* r : {&satIn, &satOut, &distIn, &distOut}) r->set(sr);
        for (auto& d : dc) d.setup(sr);
        latch(120.0);
        reset();
    }
    void reset() {
        for (auto* b : {&grainBuf[0], &grainBuf[1], &delayBuf[0], &delayBuf[1], &preBuf, &haasBuf}) std::fill(b->begin(), b->end(), 0.0f);
        for (auto& l : lines) std::fill(l.begin(), l.end(), 0.0f);
        for (auto& g : grains) g = Grain {};
        for (auto* f : {&xLow, &xHigh, &xAllpass}) for (auto& c : *f) c.reset();
        for (auto& s : satTilt) s.reset();
        for (auto& s : distLp) s.reset();
        for (auto& s : dlDamp) s.reset();
        for (auto& s : rvDamp) s.reset();
        for (auto& s : bassLp) s.reset();
        for (auto& d : dc) d.reset();
        for (auto* r : {&satIn, &satOut, &distIn, &distOut}) r->reset();
        satX1[0] = satX1[1] = satF1[0] = satF1[1] = distX1[0] = distX1[1] = distF1[0] = distF1[1] = 0;
        rng.reseed(0xF00Dull); grainPhase = 0; gw = dw = pw = hw = 0; for (auto& w : lw) w = 0; modPhase = 0;
        for (int i = 0; i < 7; ++i) sOn[i].reset(onTarget(i));
        sGain[0].reset(fx::dbToGain(p.filterLow)); sGain[1].reset(fx::dbToGain(p.filterMid)); sGain[2].reset(fx::dbToGain(p.filterHigh));
        const float mixes[6] = {p.satMix, p.distMix, p.grainMix, p.delayMix, p.reverbMix, 1};
        for (int i = 0; i < 6; ++i) sMix[i].reset(mixes[i]);
        sOut.reset(fx::dbToGain(p.outputDb)); sWidth.reset(p.stereoWidth); sBal.reset(p.stereoBalance); sHaas.reset(p.stereoHaas * 0.02f * sr); sFb.reset(p.delayFeedback);
        sDelay[0].reset(delaySamples()); sDelay[1].reset(delaySamples());
        satGain = distGain = 1; activeGrains = 0; sGain3.reset(1); sGain4.reset(1);
    }

    // Copies the parameters for the next control frame (called by the synth at frame start).
    void latch(double bpm) {
        p = Snapshot {filterOn, filterLow, filterMid, filterHigh, filterLowX, filterHighX, satOn, satDrive, satTone, satMix, distOn, distMode, distDrive, distTone, distMix,
                      grainOn, grainDensity, grainSize, grainPitch, grainScatter, grainSpread, grainMix, delayOn, delayTime, delaySync, delayDivision, delayFeedback, delayDamp,
                      delayPingPong, delayMix, reverbOn, reverbSize, reverbDecay, reverbDamp, reverbPredelay, reverbMod, reverbMix, stereoOn, stereoWidth, stereoHaas,
                      stereoBassMono, stereoBalance, outputDb};
        tempo = bpm > 1 ? bpm : 120.0;
        // frame-rate coefficient updates
        for (int c = 0; c < 2; ++c) { xLow[c].set(p.filterLowX, sr); xHigh[c].set(p.filterHighX, sr); xAllpass[c].set(p.filterHighX, sr); }
        const float tiltFc = 1800.0f;
        for (auto& s : satTilt) s.set(tiltFc, sr);
        for (auto& s : distLp) s.set(1000.0f * std::pow(18.0f, p.distTone), sr, 0.6f);
        for (auto& s : dlDamp) s.set(18000.0f * std::pow(0.06f, p.delayDamp), sr);
        for (auto& s : bassLp) s.set(40.0f + 260.0f * p.stereoBassMono, sr);
        const float rt60 = 0.3f * std::pow(20.0f / 0.3f, p.reverbDecay);
        const float sizeScale = 0.35f + 1.2f * p.reverbSize;
        for (int i = 0; i < kLines; ++i) {
            lineDelay[i] = std::round(std::min((float) lineLen - 40.0f, kLineMs[i] * 0.001f * sr * sizeScale));   // integer: no interpolation loss
            lineGain[i] = std::pow(10.0f, -3.0f * lineDelay[i] / (rt60 * sr));
            rvDamp[i].set(p.reverbDamp < 0.01f ? 0.49f * sr : 16000.0f * std::pow(0.08f, p.reverbDamp), sr);   // DAMP 0 = no HF loss
        }
        anyOn = false; for (int i = 0; i < 7; ++i) anyOn |= onTarget(i) > 0 || sOn[i].cur > 0;
    }

    bool active() const { return anyOn || sOut.cur != 1.0f || p.outputDb != 0.0f; }

    // in-place on a stereo segment (pre master gain / limiter)
    void process(float* L, float* R, int n) {
        if (!active()) return;
        float pin = meterIn, pout = meterOut;
        for (int i = 0; i < n; ++i) {
            float l = L[i], r = R[i];
            pin = std::max(pin, std::max(std::fabs(l), std::fabs(r)));
            float on[7];
            for (int k = 0; k < 7; ++k) {                       // cross-fade, snapped at the end so OFF is an exact bypass
                const float t = onTarget(k); on[k] = sOn[k].next(t);
                if (std::fabs(on[k] - t) < 1e-4f) { sOn[k].cur = t; on[k] = t; }
            }
            if (on[0] > 0) { float wl = l, wr = r; multiband(wl, wr); l += on[0] * (wl - l); r += on[0] * (wr - r); }
            if (on[1] > 0) { float wl = l, wr = r; saturate(wl, wr); const float m = on[1] * sMix[0].next(p.satMix); l += m * (wl - l); r += m * (wr - r); } else sMix[0].next(p.satMix);
            if (on[2] > 0) { float wl = l, wr = r; distort(wl, wr); const float m = on[2] * sMix[1].next(p.distMix); l += m * (wl - l); r += m * (wr - r); } else sMix[1].next(p.distMix);
            if (on[3] > 0 || activeGrains > 0) { float wl = l, wr = r; granular(wl, wr, on[3] > 0); const float m = on[3] * sMix[2].next(p.grainMix); l += m * wl; r += m * wr; }
            if (on[4] > 0) { float wl = l, wr = r; delay(wl, wr); const float m = on[4] * sMix[3].next(p.delayMix); l += m * wl; r += m * wr; }
            if (on[5] > 0) { float wl = l, wr = r; reverb(wl, wr); const float m = on[5] * sMix[4].next(p.reverbMix); l += m * wl; r += m * wr; }
            if (on[6] > 0) { float wl = l, wr = r; stereo(wl, wr); l += on[6] * (wl - l); r += on[6] * (wr - r); }
            const float gt = fx::dbToGainFast(p.outputDb, lastOutDb, lastOutGain);
            float g = sOut.next(gt); if (std::fabs(g - gt) < 1e-6f) { sOut.cur = gt; g = gt; }
            l *= g; r *= g;
            if (!std::isfinite(l) || !std::isfinite(r)) { ++protections; reset(); l = r = 0; }
            pout = std::max(pout, std::max(std::fabs(l), std::fabs(r)));
            L[i] = l; R[i] = r;
        }
        meterIn = pin; meterOut = pout;
    }

private:
    struct Snapshot {
        float filterOn, filterLow, filterMid, filterHigh, filterLowX, filterHighX, satOn, satDrive, satTone, satMix, distOn, distMode, distDrive, distTone, distMix,
              grainOn, grainDensity, grainSize, grainPitch, grainScatter, grainSpread, grainMix, delayOn, delayTime, delaySync, delayDivision, delayFeedback, delayDamp,
              delayPingPong, delayMix, reverbOn, reverbSize, reverbDecay, reverbDamp, reverbPredelay, reverbMod, reverbMix, stereoOn, stereoWidth, stereoHaas,
              stereoBassMono, stereoBalance, outputDb;
    } p {};
    float sr = 48000; double tempo = 120; bool anyOn = false;
    float onTarget(int k) const { const float o[7] = {p.filterOn, p.satOn, p.distOn, p.grainOn, p.delayOn, p.reverbOn, p.stereoOn}; return o[k] >= 0.5f ? 1.0f : 0.0f; }
    Smoothed sOn[7], sGain[3], sMix[6], sOut, sWidth, sBal, sHaas, sFb, sDelay[2];
    float lastOutDb = 0, lastOutGain = 1;

    // ---- MULTIBAND FILTER: 3 bands, LR4 crossovers, low band all-pass aligned
    fx::LR4 xLow[2], xHigh[2], xAllpass[2];
    void multiband(float& l, float& r) {
        const float gl = sGain[0].next(fx::dbToGainFast(p.filterLow, lastLowDb, lastLowG)), gm = sGain[1].next(fx::dbToGainFast(p.filterMid, lastMidDb, lastMidG)),
                    gh = sGain[2].next(fx::dbToGainFast(p.filterHigh, lastHighDb, lastHighG));
        float* ch[2] = {&l, &r};
        for (int c = 0; c < 2; ++c) {
            float lo, rest, mid, hi, a, b;
            xLow[c].split(*ch[c], lo, rest);
            xHigh[c].split(rest, mid, hi);
            xAllpass[c].split(lo, a, b); lo = a + b;          // same phase as mid + high
            *ch[c] = gl * lo + gm * mid + gh * hi;
        }
    }
    float lastLowDb = 0, lastLowG = 1, lastMidDb = 0, lastMidG = 1, lastHighDb = 0, lastHighG = 1;

    // ---- SATURATION: ADAA tanh, tilt tone, automatic make-up
    float satX1[2] {}, satF1[2] {}; fx::OnePole satTilt[2]; fx::Rms satIn, satOut;
    void saturate(float& l, float& r) {
        const float drive = fx::dbToGainFast(p.satDrive, lastSatDb, lastSatG);
        satIn.add(0.5f * (l + r));
        float* ch[2] = {&l, &r};
        for (int c = 0; c < 2; ++c) {
            float y = fx::adaa(*ch[c] * drive, satX1[c], satF1[c], [](float x) { return std::tanh(x); }, [](float x) { return fx::logCosh(x); });
            const float lp = satTilt[c].lp(y), hp = y - lp;
            const float gL = std::max(0.0f, 0.5f - p.satTone) * 1.2f, gH = std::max(0.0f, p.satTone - 0.5f) * 2.0f;
            *ch[c] = lp * (1.0f + gL) + hp * (1.0f + gH) * (1.0f - 0.8f * gL);
        }
        satOut.add(0.5f * (l + r));
        satGain = clampf(satIn.rms() / satOut.rms(), 0.05f, 4.0f);
        const float g = sGain3.next(satGain); l *= g; r *= g;
    }
    float lastSatDb = 0, lastSatG = 1; Smoothed sGain3;

    // ---- DISTORTION: CLIP / FOLD / DIODE, ADAA, post low-pass, DC blocker, make-up
    float distX1[2] {}, distF1[2] {}; fx::SVF distLp[2]; fx::Rms distIn, distOut; DCBlocker dc[4]; Smoothed sGain4;
    void distort(float& l, float& r) {
        const float drive = fx::dbToGainFast(p.distDrive, lastDistDb, lastDistG);
        distIn.add(0.5f * (l + r));
        const int mode = (int) clampf(p.distMode, 0, 2);
        float* ch[2] = {&l, &r};
        for (int c = 0; c < 2; ++c) {
            const float x = *ch[c] * drive;
            float y;
            if (mode == 0) y = fx::adaa(x, distX1[c], distF1[c], [](float v) { return clampf(v, -1.0f, 1.0f); },
                                        [](float v) { const float a = std::fabs(v); return a <= 1.0f ? 0.5f * v * v : a - 0.5f; });
            else if (mode == 1) y = fx::adaa(x, distX1[c], distF1[c], [](float v) { return std::sin(v); }, [](float v) { return -std::cos(v); });
            else y = fx::adaa(x, distX1[c], distF1[c], [](float v) { return std::tanh(v + 0.35f) - 0.33638f; }, [](float v) { return fx::logCosh(v + 0.35f) - 0.33638f * v; });
            y = dc[c].process(y);
            *ch[c] = distLp[c].lp(y);
        }
        distOut.add(0.5f * (l + r));
        distGain = clampf(distIn.rms() / distOut.rms(), 0.02f, 4.0f);
        const float g = sGain4.next(distGain); l *= g; r *= g;
    }
    float lastDistDb = 0, lastDistG = 1;

    // ---- GRANULAR: 2.5 s buffer, up to 32 Hann grains, pitch, scatter, spread
    struct Grain { bool on = false; double pos = 0; float step = 1, len = 0, t = 0, gl = 0.7f, gr = 0.7f; };
    Grain grains[kGrains];
    std::vector<float> grainBuf[2]; int grainLen = 1, gw = 0; double grainPhase = 0; Rng rng {0xF00Dull};
    void granular(float& l, float& r, bool spawn) {
        grainBuf[0][(size_t) gw] = l; grainBuf[1][(size_t) gw] = r;
        const float density = 2.0f * std::pow(40.0f, p.grainDensity);                    // 2 .. 80 grains / s
        const float sizeSec = 0.01f * std::pow(50.0f, p.grainSize);                       // 10 .. 500 ms
        if (spawn) {
            grainPhase += density / sr;
            if (grainPhase >= 1.0) {
                grainPhase -= 1.0;
                for (auto& g : grains) if (!g.on) {
                    const float ratio = std::exp2(p.grainPitch / 12.0f);
                    const float len = sizeSec * sr;
                    const float back = len * std::max(0.0f, ratio - 1.0f) + 64.0f + p.grainScatter * 1.5f * sr * rng.uni();
                    g.on = true; g.len = len; g.t = 0; g.step = ratio;
                    g.pos = gw - std::min(back, (float) grainLen - len * ratio - 8.0f); if (g.pos < 0) g.pos += grainLen;
                    const float pan = 0.5f + 0.5f * p.grainSpread * rng.bi();
                    g.gl = std::sqrt(1.0f - pan); g.gr = std::sqrt(pan);
                    break;
                }
            }
        }
        float ol = 0, orr = 0; int act = 0;
        for (auto& g : grains) {
            if (!g.on) continue;
            ++act;
            const int i0 = ((int) g.pos) % grainLen; const float fr = (float) (g.pos - std::floor(g.pos)); const int i1 = (i0 + 1) % grainLen;
            const float sl = grainBuf[0][(size_t) i0] + fr * (grainBuf[0][(size_t) i1] - grainBuf[0][(size_t) i0]);
            const float srr = grainBuf[1][(size_t) i0] + fr * (grainBuf[1][(size_t) i1] - grainBuf[1][(size_t) i0]);
            const float w = 0.5f - 0.5f * std::cos(kTwoPi * g.t / g.len);
            const float m = 0.5f * (sl + srr);
            ol += w * (0.5f * sl + 0.5f * m) * g.gl * 1.4142f; orr += w * (0.5f * srr + 0.5f * m) * g.gr * 1.4142f;
            g.pos += g.step; if (g.pos >= grainLen) g.pos -= grainLen;
            if (++g.t >= g.len) g.on = false;
        }
        activeGrains = act;
        gw = (gw + 1) % grainLen;
        const float overlap = std::max(1.0f, density * sizeSec * 0.5f);                  // Hann window: mean 0.5
        const float norm = 1.0f / std::sqrt(overlap);
        l = ol * norm; r = orr * norm;
    }

    // ---- DELAY: free / tempo-synced, damping, ping-pong, bounded feedback
    std::vector<float> delayBuf[2]; int delayLen = 1, dw = 0; fx::OnePole dlDamp[2];
    float delaySamples() const {
        static const float div[7] = {0.125f, 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 2.0f};   // quarters: 1/32 1/16 1/8T 1/8 1/8D 1/4 1/2
        const float sec = p.delaySync >= 0.5f ? (float) (60.0 / tempo) * div[(int) clampf(p.delayDivision, 0, 6)] : 0.01f * std::pow(200.0f, p.delayTime);
        return clampf(sec * sr, 16.0f, (float) delayLen - 8.0f);
    }
    float readDelay(int c, float d) const {
        float rp = (float) dw - d; while (rp < 0) rp += (float) delayLen;
        int i0 = (int) rp; const float fr = rp - (float) i0;
        if (i0 >= delayLen) i0 -= delayLen;
        const float a = delayBuf[c][(size_t) i0], b = delayBuf[c][(size_t) ((i0 + 1) % delayLen)];
        return a + fr * (b - a);
    }
    void delay(float& l, float& r) {
        const float target = delaySamples();
        const float dl = sDelay[0].next(target), dr = sDelay[1].next(target);
        const float fb = std::min(0.95f, sFb.next(p.delayFeedback));
        const float yl = readDelay(0, dl), yr = readDelay(1, dr);
        float inL, inR;
        if (p.delayPingPong >= 0.5f) { inL = 0.5f * (l + r) + fb * yr; inR = fb * yl; }
        else { inL = l + fb * yl; inR = r + fb * yr; }
        delayBuf[0][(size_t) dw] = dc[2].process(std::tanh(dlDamp[0].lp(inL)));
        delayBuf[1][(size_t) dw] = dc[3].process(std::tanh(dlDamp[1].lp(inR)));
        dw = (dw + 1) % delayLen;
        l = yl; r = yr;
    }

    // ---- REVERB: 8-line FDN, Householder feedback, RT60 gains, HF damping, modulation, pre-delay
    static constexpr float kLineMs[kLines] = {29.7f, 37.1f, 41.1f, 43.7f, 53.0f, 59.9f, 67.7f, 73.3f};
    std::vector<float> lines[kLines]; int lineLen = 1, lw[kLines] {}; float lineDelay[kLines] {}, lineGain[kLines] {};
    fx::OnePole rvDamp[kLines]; std::vector<float> preBuf; int preLen = 1, pw = 0; double modPhase = 0;
    void reverb(float& l, float& r) {
        preBuf[(size_t) pw] = 0.5f * (l + r);
        int rp = pw - (int) (p.reverbPredelay * 0.2f * sr); if (rp < 0) rp += preLen;
        const float in = preBuf[(size_t) rp];
        pw = (pw + 1) % preLen;
        float o[kLines]; float sum = 0;
        modPhase += kTwoPi * 0.37 / sr; if (modPhase > kTwoPi) modPhase -= kTwoPi;
        const float depth = p.reverbMod * 12.0f;
        for (int i = 0; i < kLines; ++i) {
            const auto& L_ = lines[i];
            float v;
            if (depth > 0.0f) {
                const float d = lineDelay[i] + depth * (float) std::sin(modPhase * (1.0 + 0.17 * i) + i);
                float rpos = (float) lw[i] - d; while (rpos < 0) rpos += (float) lineLen;
                int i0 = (int) rpos; const float fr = rpos - (float) i0;
                if (i0 >= lineLen) i0 -= lineLen;                 // -epsilon + length can round up to length
                v = L_[(size_t) i0] + fr * (L_[(size_t) ((i0 + 1) % lineLen)] - L_[(size_t) i0]);
            } else { int rp = lw[i] - (int) lineDelay[i]; if (rp < 0) rp += lineLen; v = L_[(size_t) rp]; }
            o[i] = (p.reverbDamp < 0.01f ? v : rvDamp[i].lp(v)) * lineGain[i];
            sum += o[i];
        }
        const float h = 2.0f / kLines * sum;                                                // Householder: I - 2/N 11^T
        static const float sgn[kLines] = {1, -1, 1, -1, 1, -1, 1, -1};
        for (int i = 0; i < kLines; ++i) { lines[i][(size_t) lw[i]] = o[i] - h + 0.35f * sgn[i] * in; lw[i] = (lw[i] + 1) % lineLen; }
        l = 0.6f * (o[0] - o[2] + o[4] - o[6] + 0.5f * (o[1] + o[5]));
        r = 0.6f * (o[1] - o[3] + o[5] - o[7] + 0.5f * (o[2] + o[6]));
    }

    // ---- STEREO: width (M/S), Haas delay, bass mono, balance
    std::vector<float> haasBuf; int haasLen = 1, hw = 0; fx::SVF bassLp[2];
    void stereo(float& l, float& r) {
        const float w = sWidth.next(p.stereoWidth);
        float m = 0.5f * (l + r), s = 0.5f * (l - r);
        if (p.stereoBassMono > 0.001f) s -= bassLp[0].lp(s);                               // side below the cutoff removed
        s *= w;
        l = m + s; r = m - s;
        haasBuf[(size_t) hw] = r;
        const float hd = sHaas.next(p.stereoHaas * 0.02f * sr);
        if (hd > 0.5f) { int rp = hw - (int) hd; if (rp < 0) rp += haasLen; r = haasBuf[(size_t) rp]; }
        hw = (hw + 1) % haasLen;
        const float b = sBal.next(p.stereoBalance);
        const float gl = std::sqrt(clampf(1.0f - b, 0.0f, 1.0f) * 0.5f) * 1.4142f, gr = std::sqrt(clampf(1.0f + b, 0.0f, 1.0f) * 0.5f) * 1.4142f;
        l *= std::min(1.0f, gl); r *= std::min(1.0f, gr);
    }
};

} // namespace matter
