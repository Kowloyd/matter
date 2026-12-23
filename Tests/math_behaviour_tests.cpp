// MATTER — Global Mathematics & Behaviour test suite.
#include "TestConfig.h"
#include "../Source/Core/MatterSynth.h"
#include <cstdio>
#include <cstdarg>
#include <vector>
#include <string>
#include <functional>
#include <memory>
#include <set>

using namespace matter;

static FILE* gTsv = nullptr;
static int gPass = 0, gFail = 0;
static void result(const std::string& test, bool pass, const std::string& detail) {
    (pass ? gPass : gFail)++;
    std::printf("%s  %-52s %s\n", pass ? "PASS" : "FAIL", test.c_str(), detail.c_str());
    if (gTsv) std::fprintf(gTsv, "P6\t%s\t%s\t%s\n", test.c_str(), pass ? "PASS" : "FAIL", detail.c_str());
    std::fflush(stdout);
}
static std::string fmt(const char* f, ...) { char b[700]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a); return b; }

static const float SR = 48000.0f;
static const float FR = SR / 64.0f;      // control frames per second
struct Ev { double t; MidiType type; int ch; int note; float val; };
struct Render { std::vector<float> L; std::array<std::vector<float>, 3> bus; double meanLoad = 0; };

static Render render(MatterSynth& s, std::vector<Ev> evs, double seconds, int block = 256,
                     std::function<void(MatterSynth&, double)> perBlock = nullptr, double bpm = 0, double ppq0 = 0) {
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
    const long total = (long) (seconds * SR);
    Render r; r.L.resize(total); for (auto& b : r.bus) b.resize(total);
    std::vector<MidiEvent> be; be.reserve(evs.size() + 4);
    std::vector<float> L(block), R(block);
    size_t e = 0; double ls = 0; long nb = 0;
    for (long pos = 0; pos < total; pos += block) {
        const int n = (int) std::min<long>(block, total - pos);
        if (bpm > 0) s.setTransport(bpm, ppq0 + pos / (double) SR * bpm / 60.0, true);
        if (perBlock) perBlock(s, pos / (double) SR);
        be.clear();
        while (e < evs.size() && (long) (evs[e].t * SR) < pos + n) {
            MidiEvent m; m.sampleOffset = (int) std::max<long>(0, (long) (evs[e].t * SR) - pos);
            m.type = evs[e].type; m.channel = (uint8_t) evs[e].ch; m.note = (uint8_t) evs[e].note; m.value = evs[e].val;
            be.push_back(m); ++e;
        }
        s.process(L.data(), R.data(), n, be.data(), (int) be.size());
        ls += s.lastLoad; ++nb;
        for (int i = 0; i < n; ++i) r.L[pos + i] = L[i];
        for (int k = 0; k < 3; ++k) for (int i = 0; i < n; ++i) r.bus[k][pos + i] = s.engineBusL(k)[i] + s.engineBusR(k)[i];
    }
    r.meanLoad = ls / std::max(1L, nb);
    return r;
}
static double rms(const std::vector<float>& x, size_t a = 0, size_t b = 0) {
    if (!b) b = x.size();
    double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i]; return std::sqrt(s / std::max<size_t>(1, b - a));
}
static double diffRatio(const std::vector<float>& a, const std::vector<float>& b) {
    double n = 0, d = 0; for (size_t i = 0; i < a.size(); ++i) { n += std::pow(a[i] - b[i], 2); d += (double) a[i] * a[i] + (double) b[i] * b[i]; }
    return std::sqrt(n / (d + 1e-30));
}
static std::vector<Ev> notes(std::initializer_list<int> ns, double on, double off, float vel = 0.8f) {
    std::vector<Ev> v; for (int n : ns) { v.push_back({on, MidiType::NoteOn, 0, n, vel}); if (off > 0) v.push_back({off, MidiType::NoteOff, 0, n, 0}); } return v;
}
static std::unique_ptr<MatterSynth> make(uint64_t seed = 5) {
    auto s = std::make_unique<MatterSynth>(); s->prepare(SR, 256); s->setSeed(seed); s->reset(); return s;
}
static const char* eng(int e) { static const char* n[] = {"MATTER", "ORGANISM", "ENTROPY"}; return n[e]; }

// run the generator alone for N frames, collecting outputs and events
struct GmRun { std::vector<float> out[3]; uint64_t events[3] {}; };
static GmRun runGm(GlobalMathematics& g, int frames) {
    GmRun r;
    for (int f = 0; f < frames; ++f) {
        g.step();
        for (int c = 0; c < 3; ++c) { r.out[c].push_back(g.out[c]); r.events[c] += (uint64_t) g.events[c]; }
    }
    return r;
}
static double stddev(const std::vector<float>& x, size_t from = 0) {
    double m = 0; for (size_t i = from; i < x.size(); ++i) m += x[i]; m /= (double) (x.size() - from);
    double v = 0; for (size_t i = from; i < x.size(); ++i) v += (x[i] - m) * (x[i] - m); return std::sqrt(v / (double) (x.size() - from));
}

// =============================================================================================
static void testGlobalMath() {
    std::printf("\n=== GLOBAL MATHEMATICS: every algorithm ===\n");
    for (int a = 0; a < kNumGlobalAlgorithms; ++a) {
        GlobalMathematics g; g.prepare(FR); g.algorithm = (float) a; g.iteration = 1.0f; g.complexity = 1.0f; g.evolution = 1.0f; g.seed = 3;
        auto r = runGm(g, (int) (60 * FR));               // 60 s at maximum iteration and complexity
        bool bounded = true; for (auto& ch : r.out) for (float v : ch) bounded &= std::isfinite(v) && v >= -1.0f && v <= 1.0f;
        double sd = 0; for (auto& ch : r.out) sd += stddev(ch) / 3.0;
        uint64_t ev = r.events[0] + r.events[1] + r.events[2];
        result(fmt("%s: bounded, alive, produces events", globalAlgorithmName(a)), bounded && sd > 0.05 && ev > 10,
               fmt("60 s at full iteration/complexity: all outputs finite in [-1,1]; mean std %.3f; events %llu / %llu / %llu",
                   sd, (unsigned long long) r.events[0], (unsigned long long) r.events[1], (unsigned long long) r.events[2]));
    }
    // determinism, seed sensitivity, RESET
    {
        std::string d; bool ok = true;
        for (int a = 0; a < kNumGlobalAlgorithms; ++a) {
            GlobalMathematics g1, g2, g3; for (auto* g : {&g1, &g2, &g3}) { g->prepare(FR); g->algorithm = (float) a; g->iteration = 0.8f; }
            g1.seed = g2.seed = 42; g3.seed = 43;
            g1.reset(); g2.reset(); g3.reset();
            auto r1 = runGm(g1, 3000), r2 = runGm(g2, 3000), r3 = runGm(g3, 3000);
            const bool same = r1.out[0] == r2.out[0] && r1.out[1] == r2.out[1] && r1.out[2] == r2.out[2];
            const bool differs = r1.out[0] != r3.out[0] || r1.out[1] != r3.out[1];
            // RESET: rising edge restarts from the seed -> the next 3000 frames repeat r1 exactly
            g1.resetP = 1; g1.step(); g1.resetP = 0;
            GlobalMathematics fresh; fresh.prepare(FR); fresh.algorithm = (float) a; fresh.iteration = 0.8f; fresh.seed = 42; fresh.reset(); fresh.step();
            bool resetOk = g1.out[0] == fresh.out[0] && g1.out[1] == fresh.out[1] && g1.out[2] == fresh.out[2];
            auto ra = runGm(g1, 500), rb = runGm(fresh, 500); resetOk &= ra.out[0] == rb.out[0] && ra.out[2] == rb.out[2];
            ok &= same && differs && resetOk;
            d += fmt("%s %s/%s/%s  ", globalAlgorithmName(a), same ? "det" : "NONDET", differs ? "seed" : "NOSEED", resetOk ? "reset" : "NORESET");
        }
        result("deterministic per SEED; RESET restarts exactly", ok, d);
    }
    // FREEZE
    {
        GlobalMathematics g; g.prepare(FR); g.algorithm = GM_LORENZ; g.iteration = 0.8f;
        runGm(g, 500); g.freeze = 1;
        const float held[3] = {g.out[0], g.out[1], g.out[2]};
        auto fz = runGm(g, 2000);
        bool constant = true; for (int c = 0; c < 3; ++c) for (float v : fz.out[c]) constant &= v == held[c];
        g.freeze = 0; auto after = runGm(g, 500);
        result("FREEZE holds outputs, stops events, resumes", constant && fz.events[0] + fz.events[1] + fz.events[2] == 0 && stddev(after.out[0]) > 0.01,
               fmt("2000 frozen frames: outputs constant, %llu events; after release std %.3f", (unsigned long long) (fz.events[0] + fz.events[1] + fz.events[2]), stddev(after.out[0])));
    }
    // mathematical correctness of the individual algorithms
    {   // Lorenz regime: COMPLEXITY 0 -> rho 20 (converges), 1 -> rho 45 (chaotic)
        GlobalMathematics lo, hi; for (auto* g : {&lo, &hi}) { g->prepare(FR); g->algorithm = GM_LORENZ; g->iteration = 0.7f; g->evolution = 0; }
        lo.complexity = 0; hi.complexity = 1; lo.reset(); hi.reset();
        auto rl = runGm(lo, 20000), rh = runGm(hi, 20000);
        result("LORENZ: COMPLEXITY moves rho across the chaos threshold", stddev(rl.out[0], 15000) < 0.01 && stddev(rh.out[0], 15000) > 0.2,
               fmt("late std of x: rho 20 -> %.4f (fixed point), rho 45 -> %.3f (chaotic)", stddev(rl.out[0], 15000), stddev(rh.out[0], 15000)));
    }
    {   // logistic canon: channel 1 = channel 0 one iteration earlier, channel 2 = two earlier
        GlobalMathematics g; g.prepare(FR); g.algorithm = GM_LOGISTIC; g.iteration = 1.0f; g.complexity = 1.0f; g.evolution = 0; g.reset();
        std::vector<float> c0, c1, c2; float last = 9;
        for (int f = 0; f < 20000; ++f) { g.step(); if (g.out[0] != last) { c0.push_back(g.out[0]); c1.push_back(g.out[1]); c2.push_back(g.out[2]); last = g.out[0]; } }
        bool canon = c0.size() > 100;
        for (size_t i = 3; i < c0.size(); ++i) canon &= c1[i] == c0[i - 1] && c2[i] == c0[i - 2];   // index 0 = initial output
        // regimes through COMPLEXITY: r = 2.9 + 1.1 c
        std::string d; bool reg = true;
        for (float c : {0.0f, 0.3f, 1.0f}) {
            GlobalMathematics h; h.prepare(FR); h.algorithm = GM_LOGISTIC; h.iteration = 1.0f; h.complexity = c; h.evolution = 0; h.reset();
            std::set<long> vals; for (int f = 0; f < 30000; ++f) { h.step(); if (f > 20000) vals.insert(std::lround(h.out[0] * 1e5)); }
            d += fmt("r=%.2f: %zu values; ", 2.9 + 1.1 * c, vals.size());
            if (c == 0.0f) reg &= vals.size() == 1;
            if (c == 0.3f) reg &= vals.size() == 2;
            if (c == 1.0f) reg &= vals.size() > 50;
        }
        result("LOGISTIC MAP: exact 3-voice canon + regimes", canon && reg, fmt("%zu iterations checked: ch1 = ch0[n-1], ch2 = ch0[n-2] exactly; ", c0.size()) + d);
    }
    {   // fractal sequences against their mathematical definitions
        bool ruler = true, tm = true, selfSim = true;
        for (uint64_t n = 0; n < 4096; ++n) {
            uint64_t m = n + 1; int v = 0; while (m % 2 == 0) { m /= 2; ++v; } ruler &= rulerValue(n) == v;
            int p = 0; for (uint64_t b = n; b; b &= b - 1) p ^= 1;   /* parity of the set bits (portable popcount) */ tm &= thueMorse(n) == p;
            selfSim &= thueMorse(2 * n) == thueMorse(n) && thueMorse(2 * n + 1) == 1 - thueMorse(n);
        }
        std::string w = "0";                         // Fibonacci word by substitution 0 -> 01, 1 -> 0
        while (w.size() < 5000) { std::string nx; for (char c : w) nx += (c == '0') ? "01" : "0"; w = nx; }
        int same = 0, inv = 0; for (int n = 0; n < 4096; ++n) { same += fibonacciWord(n) == w[n] - '0'; inv += fibonacciWord(n) != w[n] - '0'; }
        result("FRACTAL SEQUENCE: ruler, Thue–Morse, Fibonacci word exact", ruler && tm && selfSim && (same == 4096 || inv == 4096),
               fmt("4096 terms each: ruler = 2-adic valuation of n+1: %s; Thue–Morse = popcount parity: %s, t(2n)=t(n), t(2n+1)=1-t(n): %s; Fibonacci word = substitution 0->01,1->0 (%s): %s",
                   ruler ? "yes" : "NO", tm ? "yes" : "NO", selfSim ? "yes" : "NO", same == 4096 ? "same symbols" : "symbols swapped", (same == 4096 || inv == 4096) ? "yes" : "NO"));
    }
    {   // random walk: COMPLEXITY couples the walkers
        auto corr = [&](float c) {
            GlobalMathematics g; g.prepare(FR); g.algorithm = GM_WALK; g.iteration = 1.0f; g.complexity = c; g.reset();
            auto r = runGm(g, 40000);
            std::vector<double> d0, d1; for (size_t i = 1; i < r.out[0].size(); ++i) if (r.out[0][i] != r.out[0][i - 1]) { d0.push_back(r.out[0][i] - r.out[0][i - 1]); d1.push_back(r.out[1][i] - r.out[1][i - 1]); }
            double m0 = 0, m1 = 0; for (size_t i = 0; i < d0.size(); ++i) { m0 += d0[i]; m1 += d1[i]; } m0 /= d0.size(); m1 /= d1.size();
            double sxy = 0, sx = 0, sy = 0; for (size_t i = 0; i < d0.size(); ++i) { sxy += (d0[i] - m0) * (d1[i] - m1); sx += std::pow(d0[i] - m0, 2); sy += std::pow(d1[i] - m1, 2); }
            return sxy / std::sqrt(sx * sy);
        };
        const double c0 = corr(0.0f), c5 = corr(0.5f), c9 = corr(0.9f);
        result("RANDOM WALK: COMPLEXITY = coupling between walkers", std::fabs(c0) < 0.1 && c5 > 0.3 && c9 > c5,
               fmt("step correlation MATTER/ORGANISM walker: %.2f / %.2f / %.2f at COMPLEXITY 0 / 0.5 / 0.9", c0, c5, c9));
    }
    {   // RD and CA regimes differ by COMPLEXITY (distinct band dynamics)
        std::string d; bool ok = true;
        for (int a : {GM_REACTION, GM_CELLULAR}) {
            double prev = -1; std::set<long> distinct;
            for (float c : {0.0f, 0.4f, 0.7f, 1.0f}) {
                GlobalMathematics g; g.prepare(FR); g.algorithm = (float) a; g.iteration = 1.0f; g.complexity = c; g.reset();
                auto r = runGm(g, 20000);
                double m = 0; for (float v : r.out[1]) m += v; m /= r.out[1].size();
                distinct.insert(std::lround(m * 1000)); d += fmt("%s c=%.1f mean %.3f; ", a == GM_REACTION ? "RD" : "CA", c, m); prev = m;
            }
            ok &= distinct.size() >= 3; (void) prev;
        }
        result("REACTION-DIFFUSION / CELLULAR AUTOMATA: COMPLEXITY selects regime", ok, d);
    }
    {   // ITERATION speeds the algorithm up (events per second rise)
        std::string d; bool ok = true;
        for (int a = 0; a < kNumGlobalAlgorithms; ++a) {
            uint64_t prev = 0; bool mono = true; std::string row;
            for (float it : {0.2f, 0.5f, 0.8f}) {
                GlobalMathematics g; g.prepare(FR); g.algorithm = (float) a; g.iteration = it; g.complexity = 0.8f; g.reset();
                auto r = runGm(g, (int) (30 * FR)); const uint64_t ev = r.events[0] + r.events[1] + r.events[2];
                mono &= ev >= prev; prev = ev; row += fmt("%llu ", (unsigned long long) ev);
            }
            ok &= mono; d += fmt("%s [%s] ", globalAlgorithmName(a), row.c_str());
        }
        result("ITERATION raises the event rate (30 s, 0.2/0.5/0.8)", ok, d);
    }
    // effect on the engines
    {
        auto run = [&](float depth, float influence, int algo) {
            auto s = make(9); s->organismE.playMode = 1;
            s->globalMath.algorithm = (float) algo; s->globalMath.depth = depth; s->globalMath.influence = influence; s->globalMath.iteration = 0.6f;
            std::vector<float> received;
            auto r = render(*s, notes({45, 52, 57}, 0.0, 0), 4.0, 256, [&](MatterSynth& m, double) { received.push_back(m.slots[2].engine->io.mod[0]); });
            return std::make_tuple(r, received, s->gmTriggers);
        };
        std::string d; bool ok = true;
        for (int a = 0; a < kNumGlobalAlgorithms; ++a) {
            auto [off, rOff, tOff] = run(0, 0, a);
            auto [mod, rMod, tMod] = run(1, 0, a);
            auto [ev, rEv, tEv] = run(0, 1, a);
            double dm = 0; for (int k = 0; k < 3; ++k) dm += diffRatio(off.bus[k], mod.bus[k]) / 3;
            double de = 0; for (int k = 0; k < 3; ++k) de += diffRatio(off.bus[k], ev.bus[k]) / 3;
            const bool silentWhenOff = tOff == 0 && *std::max_element(rOff.begin(), rOff.end()) == 0.0f;
            ok &= dm > 0.05 && de > 0.05 && tEv >= 1 && tMod == 0 && silentWhenOff;
            d += fmt("%s: DEPTH %.0f%%, INFLUENCE %.0f%% (%llu trig); ", globalAlgorithmName(a), dm * 100, de * 100, (unsigned long long) tEv);
        }
        result("DEPTH (modulation) and INFLUENCE (events) reach all engines", ok, d + "DEPTH/INFLUENCE 0 -> nothing reaches the engines");
    }
}

// =============================================================================================
static void testBehaviour() {
    std::printf("\n=== BEHAVIOUR ===\n");
    // every behaviour changes its targets and only its targets (single, pairs, all three)
    const int masks[7][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}};
    for (int b = 0; b < kNumBehaviours; ++b) {
        bool ok = true; std::string d;
        auto base = [&]() { auto s = make(4); s->organismE.playMode = 1; s->matterE.materialA = GLASS; return s; };
        auto off = base(); auto ro = render(*off, notes({45, 52, 57}, 0.0, 0), 4.0);
        for (auto& m : masks) {
            auto s = base(); s->behaviour.on = 1; s->behaviour.type = (float) b; s->behaviour.rate = 0.55f; s->behaviour.depth = 0.9f;
            for (int e = 0; e < 3; ++e) s->behaviour.target[e] = (float) m[e];
            auto r = render(*s, notes({45, 52, 57}, 0.0, 0), 4.0);
            for (int e = 0; e < 3; ++e) {
                const double dr = diffRatio(ro.bus[e], r.bus[e]);
                if (m[e]) ok &= dr > 0.02; else ok &= r.bus[e] == ro.bus[e];
            }
        }
        { auto s = base(); s->behaviour.on = 1; s->behaviour.type = (float) b; s->behaviour.rate = 0.55f; s->behaviour.depth = 0.9f;
          auto r = render(*s, notes({45, 52, 57}, 0.0, 0), 4.0);
          for (int e = 0; e < 3; ++e) d += fmt("%s %.0f%% ", eng(e), diffRatio(ro.bus[e], r.bus[e]) * 100); }
        result(fmt("%s: acts on targets only (7 combinations)", behaviourName(b)), ok,
               "change with all three targeted: " + d + "/ untargeted engines bit-identical in every combination");
    }
    // behaviour-specific signatures, measured on the generator itself
    auto runB = [&](int type, float rate, float depth, int frames, std::vector<long>& trigFrames, std::vector<float>& m0) {
        Behaviour b; b.prepare(FR); b.on = 1; b.type = (float) type; b.rate = rate; b.depth = depth;
        for (int f = 0; f < frames; ++f) { b.step(120, 0, false); if (b.triggers[0] > 0) trigFrames.push_back(f); m0.push_back(b.mod[0][0] + b.mod[0][1] + b.mod[0][2]); }
        return b.periods;
    };
    {
        std::vector<long> t; std::vector<float> m; runB(BH_REPEAT, 0.4f, 0.8f, (int) (20 * FR), t, m);
        const double period = FR / (0.05 * std::pow(160.0, 0.4));
        bool periodic = t.size() > 8; double maxErr = 0;
        for (size_t i = 4; i < t.size(); ++i) maxErr = std::max(maxErr, std::fabs((double) (t[i] - t[i - 4]) - period));
        // identical contour each cycle
        const long P = (long) std::lround(period); double contourDiff = 0;
        for (long f = 2 * P; f < 3 * P && f + P < (long) m.size(); ++f) contourDiff = std::max(contourDiff, (double) std::fabs(m[f] - m[f + P]));
        result("REPEAT: identical motif every period", periodic && maxErr <= 1.5 && contourDiff < 0.05,
               fmt("4 triggers per period, period %.1f frames, max timing deviation %.1f frames; contour difference between cycles %.3f", period, maxErr, contourDiff));
    }
    {
        std::vector<long> t; std::vector<float> m; runB(BH_DRIFT, 0.3f, 1.0f, (int) (60 * FR), t, m);
        float maxStep = 0; for (size_t i = 1; i < m.size(); ++i) maxStep = std::max(maxStep, std::fabs(m[i] - m[i - 1]));
        result("DRIFT: smooth continuous wander, no events", t.empty() && stddev(m) > 0.1 && maxStep < 0.01,
               fmt("std %.2f over 60 s, largest frame-to-frame change %.3f, triggers %zu", stddev(m), maxStep, t.size()));
    }
    {
        std::vector<long> t; std::vector<float> m; const auto periods = runB(BH_MUTATE, 0.4f, 1.0f, (int) (30 * FR), t, m);
        // changes concentrate right after period boundaries
        const double period = FR / (0.05 * std::pow(160.0, 0.4));
        double nearB = 0, elsewhere = 0;
        for (size_t i = 1; i < m.size(); ++i) { const double ph = std::fmod((double) i, period) / period; (ph < 0.15 ? nearB : elsewhere) += std::fabs(m[i] - m[i - 1]); }
        result("MUTATE: jumps at period boundaries", nearB > 10 * elsewhere && periods > 5,
               fmt("%llu periods; change within 15 %% of a boundary %.2f vs rest of period %.3f; struck events %zu", (unsigned long long) periods, nearB, elsewhere, t.size()));
    }
    {
        std::vector<long> t; std::vector<float> m; runB(BH_COLLISION, 0.4f, 0.8f, (int) (60 * FR), t, m);
        std::vector<double> iv; for (size_t i = 1; i < t.size(); ++i) iv.push_back((double) (t[i] - t[i - 1]));
        double mu = 0; for (double v : iv) mu += v; mu /= std::max<size_t>(1, iv.size());
        double sd = 0; for (double v : iv) sd += (v - mu) * (v - mu); sd = std::sqrt(sd / std::max<size_t>(1, iv.size()));
        result("COLLISION: irregular collisions (golden-ratio speeds)", t.size() > 10 && sd / mu > 0.2,
               fmt("%zu collisions in 60 s, interval coefficient of variation %.2f", t.size(), sd / mu));
    }
    {
        std::string d; bool ok = true;
        for (float depth : {0.0f, 0.5f, 1.0f}) {
            std::vector<long> t; std::vector<float> m; const auto p = runB(BH_BURST, 0.2f, depth, (int) (30 * FR), t, m);
            const int expect = 2 + (int) (depth * 10.0f);
            const double perPeriod = (double) t.size() / (double) std::max<uint64_t>(1, p);
            ok &= std::fabs(perPeriod - expect) < 1.0;
            long gap = t.size() > 1 ? t[1] - t[0] : 0;
            d += fmt("DEPTH %.1f: %.1f triggers/period (design %d), spacing %ld frames; ", depth, perPeriod, expect, gap);
        }
        result("BURST: 2..12 triggers per period, 25 ms apart", ok, d);
    }
    {   // DISSOLVE: target engine level falls through the period
        auto s = make(4); s->organismE.playMode = 0; s->slots[0].enabled = false; s->slots[2].enabled = false;
        s->behaviour.on = 1; s->behaviour.type = BH_DISSOLVE; s->behaviour.rate = 0.25f; s->behaviour.depth = 1; s->behaviour.target[0] = 0; s->behaviour.target[2] = 0;
        auto r = render(*s, {}, 24.0);
        const double period = 1.0 / (0.05 * std::pow(160.0, 0.25));
        double early = 0, late = 0; int n = 0;
        for (double p0 = period; p0 + period < 24.0; p0 += period, ++n) {
            early += rms(r.bus[1], (size_t) ((p0 + 0.05 * period) * SR), (size_t) ((p0 + 0.3 * period) * SR));
            late += rms(r.bus[1], (size_t) ((p0 + 0.7 * period) * SR), (size_t) ((p0 + 0.95 * period) * SR));
        }
        result("DISSOLVE: ORGANISM thins out through each period", n >= 2 && late < 0.6 * early,
               fmt("%d periods of %.2f s: level in first part %.4f, last part %.4f (density and energy pulled down)", n, period, early / n, late / n));
    }
    // DAW sync: period boundaries land on bar lines
    {
        auto s = make(4); s->behaviour.on = 1; s->behaviour.type = BH_REPEAT; s->behaviour.sync = 1; s->behaviour.division = 2;   // 1 bar
        std::vector<double> trigTimes; double lastP = 0;
        render(*s, {}, 9.0, 64, [&](MatterSynth& m, double t) { if (m.behaviour.periods != lastP) { trigTimes.push_back(t); lastP = (double) m.behaviour.periods; } }, 120.0, 0.0);
        double maxErr = 0; for (size_t i = 0; i < trigTimes.size(); ++i) maxErr = std::max(maxErr, std::fabs(trigTimes[i] - 2.0 * std::round(trigTimes[i] / 2.0)));
        result("DAW SYNC: periods start on bar lines (120 BPM, 1 bar)", trigTimes.size() >= 4 && maxErr <= 64.0 / SR + 1e-9,
               fmt("%zu bar starts in 9 s, max offset from the bar line %.2f ms", trigTimes.size(), maxErr * 1000.0));
        // tempo change follows immediately
        auto t2 = make(4); t2->behaviour.on = 1; t2->behaviour.type = BH_REPEAT; t2->behaviour.sync = 1; t2->behaviour.division = 4;  // 1/4
        uint64_t p90 = 0, p180 = 0;
        render(*t2, {}, 4.0, 64, nullptr, 90.0, 0.0); p90 = t2->behaviour.periods;
        auto t3 = make(4); t3->behaviour.on = 1; t3->behaviour.type = BH_REPEAT; t3->behaviour.sync = 1; t3->behaviour.division = 4;
        render(*t3, {}, 4.0, 64, nullptr, 180.0, 0.0); p180 = t3->behaviour.periods;
        result("DAW SYNC follows tempo (1/4 notes, 4 s)", p90 >= 6 && p90 <= 7 && p180 >= 12 && p180 <= 13,
               fmt("90 BPM: %llu periods (expect 6), 180 BPM: %llu (expect 12)", (unsigned long long) p90, (unsigned long long) p180));
    }
}

static void testSystem() {
    std::printf("\n=== everything together ===\n");
    auto full = [&](uint64_t seed) {
        auto s = make(seed); s->organismE.playMode = 1;
        s->globalMath.algorithm = GM_LORENZ; s->globalMath.depth = 1; s->globalMath.influence = 1; s->globalMath.iteration = 0.8f;
        s->behaviour.on = 1; s->behaviour.type = BH_COLLISION; s->behaviour.depth = 1;
        for (int r = 0; r < kNumRoutes; ++r) { s->interaction.mod[r].on = 1; s->interaction.mod[r].amount = 1; s->interaction.ev[r].on = 1; s->interaction.audio[r].on = 1; s->interaction.audio[r].gain = 1; }
        return s;
    };
    {
        auto s = full(3);
        auto r = render(*s, notes({36, 43, 48, 52, 55, 60, 64, 67}, 0.0, 8.0, 1.0f), 15.0);
        float pk = 0; bool finite = true; for (float v : r.L) { pk = std::max(pk, std::fabs(v)); finite &= std::isfinite(v); }
        const double tail = rms(r.L, (size_t) (14.0 * SR));
        result("GM + BEHAVIOUR + all 18 routes at maximum: stable", finite && pk <= 0.8915f && s->nanEvents == 0,
               fmt("output peak %.3f, NaN %llu; RMS 6 s after release %.2e (behaviour keeps striking by design)", pk, (unsigned long long) s->nanEvents, tail));
        auto a = full(11), b = full(11);
        auto ra = render(*a, notes({45, 52}, 0.0, 2.0), 3.0), rb = render(*b, notes({45, 52}, 0.0, 2.0), 3.0);
        result("deterministic with GM, behaviour and routing", ra.L == rb.L, "3 s, sample by sample");
    }
    {   // CPU
        auto cpu = [&](bool everything) {
            auto s = make(1); s->organismE.playMode = 1; s->organismE.decay = 1; s->organismE.freeRate = 1; s->organismE.density = 1;
            s->matterE.excitation = CONTINUOUS; s->entropyE.feedback = 0.8f; s->entropyE.complexity = 1; s->entropyE.fractalDepth = 1;
            if (everything) {
                s->globalMath.algorithm = GM_REACTION; s->globalMath.depth = 1; s->globalMath.influence = 1; s->globalMath.iteration = 1;
                s->behaviour.on = 1; s->behaviour.type = BH_DRIFT;
                for (int r = 0; r < kNumRoutes; ++r) { s->interaction.mod[r].on = 1; s->interaction.ev[r].on = 1; s->interaction.audio[r].on = 1; }
            }
            std::vector<Ev> ev; for (int n = 0; n < 32; ++n) ev.push_back({0.0, MidiType::NoteOn, 0, 36 + n, 0.7f});
            render(*s, ev, 0.5); return render(*s, {}, 2.0).meanLoad;
        };
        const double a = cpu(false), b = cpu(true);
        result("CPU, 96 voices, 48 kHz", b < 0.7 * matter_test::cpuTolerance(), fmt("engines only %.1f %%; + GM (reaction-diffusion, max speed) + behaviour + all routes %.1f %% of one core", a * 100, b * 100));
    }
}

int main(int argc, char** argv) {
    std::string out = argc > 1 ? argv[1] : "out";
    gTsv = std::fopen((out + "/math_behaviour_results.tsv").c_str(), "w");
    if (!gTsv) { std::fprintf(stderr, "cannot write results to %s (does the folder exist?)\n", out.c_str()); return 2; }
    testGlobalMath();
    testBehaviour();
    testSystem();
    std::printf("\nMATH/BEHAVIOUR TOTAL: %d passed, %d failed\n", gPass, gFail);
    std::fclose(gTsv);
    return gFail ? 1 : 0;
}
