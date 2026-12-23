// MATTER — proof suite for the three control points.
//   P1  each engine generates sound with its own DSP mechanism
//   P2  every mathematical algorithm is real and changes the sound (no decorative controls)
//   P3  all three engines run together: correct MIDI, no stuck notes, acceptable CPU
// Output: RESULT lines on stdout, out/results.tsv, WAV files for spectral analysis (analysis.py).
#include "TestConfig.h"
#include "../Source/Core/MatterSynth.h"
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <vector>
#include <string>
#include <functional>
#include <atomic>
#include <new>
#include <complex>
#include <set>
#include <map>

using namespace matter;

// ---------------------------------------------------------------- heap-allocation counter
static std::atomic<bool> gCount {false};
static std::atomic<long> gAllocs {0};
void* operator new(size_t n) { if (gCount) ++gAllocs; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](size_t n) { if (gCount) ++gAllocs; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }
// the nothrow forms too (std::stable_sort's temporary buffer), so every new/delete pair matches
void* operator new(size_t n, const std::nothrow_t&) noexcept { if (gCount) ++gAllocs; return std::malloc(n ? n : 1); }
void* operator new[](size_t n, const std::nothrow_t&) noexcept { if (gCount) ++gAllocs; return std::malloc(n ? n : 1); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

// ---------------------------------------------------------------- reporting
static FILE* gTsv = nullptr;
static int gPass = 0, gFail = 0;
static void result(const std::string& proof, const std::string& test, bool pass, const std::string& detail) {
    (pass ? gPass : gFail)++;
    std::printf("%s  %-4s %-46s %s\n", pass ? "PASS" : "FAIL", proof.c_str(), test.c_str(), detail.c_str());
    if (gTsv) std::fprintf(gTsv, "%s\t%s\t%s\t%s\n", proof.c_str(), test.c_str(), pass ? "PASS" : "FAIL", detail.c_str());
    std::fflush(stdout);
}
static std::string fmt(const char* f, ...) {
    char b[512]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a); return b;
}

// ---------------------------------------------------------------- rendering
struct Ev { double t; MidiType type; int ch; int note; float val; };
struct Render { std::vector<float> L, R; std::array<std::vector<float>, 3> bus; double maxLoad = 0, meanLoad = 0; long allocs = 0; };

static Render render(MatterSynth& s, std::vector<Ev> evs, double seconds, float sr, int block = 256,
                     std::function<void(MatterSynth&, double)> perBlock = nullptr, bool countAllocs = false) {
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
    const long total = (long) (seconds * sr);
    Render r; r.L.resize(total); r.R.resize(total);
    for (auto& b : r.bus) b.resize(total);
    std::vector<MidiEvent> blockEv; blockEv.reserve(evs.size() + 8);
    std::vector<float> L(block), R(block);
    size_t e = 0; double loadSum = 0; long nb = 0;
    for (long pos = 0; pos < total; pos += block) {
        const int n = (int) std::min<long>(block, total - pos);
        if (perBlock) perBlock(s, pos / (double) sr);
        blockEv.clear();
        while (e < evs.size() && (long) (evs[e].t * sr) < pos + n) {
            MidiEvent m; m.sampleOffset = (int) std::max<long>(0, (long) (evs[e].t * sr) - pos);
            m.type = evs[e].type; m.channel = (uint8_t) evs[e].ch; m.note = (uint8_t) evs[e].note; m.value = evs[e].val;
            blockEv.push_back(m); ++e;
        }
        if (countAllocs) { gAllocs = 0; gCount = true; }
        s.process(L.data(), R.data(), n, blockEv.data(), (int) blockEv.size());
        if (countAllocs) { gCount = false; r.allocs += gAllocs; }
        loadSum += s.lastLoad; ++nb; r.maxLoad = std::max(r.maxLoad, s.lastLoad);
        for (int i = 0; i < n; ++i) { r.L[pos + i] = L[i]; r.R[pos + i] = R[i]; }
        for (int k = 0; k < 3; ++k) for (int i = 0; i < n; ++i) r.bus[k][pos + i] = s.engineBusL(k)[i] + s.engineBusR(k)[i];
    }
    r.meanLoad = loadSum / std::max(1L, nb);
    return r;
}

static void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>* R, int sr) {
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    const int ch = R ? 2 : 1; const uint32_t n = (uint32_t) L.size(), data = n * ch * 4;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + data); std::fwrite("WAVEfmt ", 1, 8, f); w32(16); w16(3); w16((uint16_t) ch);
    w32((uint32_t) sr); w32((uint32_t) (sr * ch * 4)); w16((uint16_t) (ch * 4)); w16(32); std::fwrite("data", 1, 4, f); w32(data);
    for (uint32_t i = 0; i < n; ++i) { std::fwrite(&L[i], 4, 1, f); if (R) std::fwrite(&(*R)[i], 4, 1, f); }
    std::fclose(f);
}

static double rms(const std::vector<float>& x, size_t a = 0, size_t b = 0) {
    if (!b) b = x.size();
    double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, b - a));
}
static float peakAbs(const std::vector<float>& x) { float p = 0; for (float v : x) p = std::max(p, std::fabs(v)); return p; }
static bool allZero(const std::vector<float>& x) { for (float v : x) if (v != 0.0f) return false; return true; }

// ---------------------------------------------------------------- spectral metrics
static void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2 * M_PI / len; const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) { std::complex<double> w(1);
            for (size_t j = 0; j < len / 2; ++j) { auto u = a[i + j], v = a[i + j + len / 2] * w; a[i + j] = u + v; a[i + j + len / 2] = u - v; w *= wl; } }
    }
}
// 1/3-octave band energies (dB), 25 Hz .. 16 kHz
static std::vector<double> bandsDb(const std::vector<float>& x, float sr) {
    size_t n = 1; while (n < x.size()) n <<= 1;
    std::vector<std::complex<double>> a(n); for (size_t i = 0; i < x.size(); ++i) a[i] = x[i];
    fft(a);
    std::vector<double> out;
    for (double fc = 25; fc < 16000; fc *= std::pow(2.0, 1.0 / 3)) {
        const double lo = fc / std::pow(2.0, 1.0 / 6), hi = fc * std::pow(2.0, 1.0 / 6);
        double e = 1e-20;
        for (size_t k = (size_t) (lo * n / sr); k <= (size_t) (hi * n / sr) && k < n / 2; ++k) e += std::norm(a[k]);
        out.push_back(10 * std::log10(e));
    }
    return out;
}
struct Diff { double wave, lsd, env; };
static Diff difference(const std::vector<float>& a, const std::vector<float>& b, float sr) {
    double num = 0, da = 0, db = 0;
    for (size_t i = 0; i < a.size(); ++i) { num += (double) (a[i] - b[i]) * (a[i] - b[i]); da += (double) a[i] * a[i]; db += (double) b[i] * b[i]; }
    Diff d; d.wave = std::sqrt(num) / (std::sqrt(da) + std::sqrt(db) + 1e-30);
    auto A = bandsDb(a, sr), B = bandsDb(b, sr);
    double mx = -1e9; for (size_t i = 0; i < A.size(); ++i) mx = std::max(mx, std::max(A[i], B[i]));
    double s = 0; int c = 0;
    for (size_t i = 0; i < A.size(); ++i) if (std::max(A[i], B[i]) > mx - 60) { s += std::fabs(A[i] - B[i]); ++c; }
    d.lsd = c ? s / c : 0;
    const size_t fr = (size_t) (0.02 * sr); double es = 0; int ec = 0;
    for (size_t i = 0; i + fr <= a.size(); i += fr) {
        const double ra = rms(a, i, i + fr), rb = rms(b, i, i + fr);
        if (std::max(ra, rb) > 1e-4) { es += std::fabs(20 * std::log10((ra + 1e-9) / (rb + 1e-9))); ++ec; }
    }
    d.env = ec ? es / ec : 0;
    return d;
}

// ---------------------------------------------------------------- helpers
static const float SR = 48000.0f;
static std::string outDir = "out/";

static std::vector<Ev> chord(std::initializer_list<int> notes, double on, double off, float vel = 0.8f, int ch = 0) {
    std::vector<Ev> v;
    for (int n : notes) { v.push_back({on, MidiType::NoteOn, ch, n, vel}); if (off > 0) v.push_back({off, MidiType::NoteOff, ch, n, 0}); }
    return v;
}
static void solo(MatterSynth& s, int k) { for (int i = 0; i < 3; ++i) s.slots[i].enabled = (i == k); }

// =====================================================================================
// PROOF 1
// =====================================================================================
static void proof1() {
    std::printf("\n=== PROOF 1: each engine generates sound with its own DSP ===\n");
    // 1.1 isolation: only the enabled engine has signal on its bus; disabled buses are exactly zero
    for (int k = 0; k < 3; ++k) {
        MatterSynth s; solo(s, k); s.prepare(SR, 256); s.setSeed(42);
        if (k == 1) s.organismE.playMode = 1;
        auto ev = chord({48, 55, 62}, 0.05, 1.5);
        auto r = render(s, ev, 3.0, SR);
        const double own = rms(r.bus[k]);
        bool othersZero = true; for (int j = 0; j < 3; ++j) if (j != k && !allZero(r.bus[j])) othersZero = false;
        result("P1", fmt("isolation: %s alone", s.slots[k].engine->name()), own > 1e-3 && othersZero,
               fmt("own bus RMS %.4f (%.1f dBFS); other two buses bit-exact zero: %s", own, 20 * std::log10(own), othersZero ? "yes" : "NO"));
        std::vector<float> m = r.L; writeWav(outDir + fmt("p1_solo_%s.wav", s.slots[k].engine->name()), r.L, &r.R, (int) SR);
    }
    { // all engines off -> output is exactly zero (there is no hidden sound source)
        MatterSynth s; for (auto& sl : s.slots) sl.enabled = false; s.prepare(SR, 256);
        auto r = render(s, chord({48, 55, 62}, 0.05, 1.0), 2.0, SR);
        result("P1", "all engines OFF -> silence", allZero(r.L) && allZero(r.R), "output bit-exact zero with MIDI notes playing");
    }
    // 1.2 MATTER: the sound IS the modal bank — write single-note renders per material for spectral matching
    {
        auto mats = buildMaterials();
        FILE* f = std::fopen((outDir + "matter_predicted_ratios.tsv").c_str(), "w");
        for (int m = 0; m < kNumMaterials; ++m) {
            MatterSynth s; solo(s, 0); s.prepare(SR, 256); s.setSeed(7);
            s.matterE.materialA = (float) m; s.matterE.morph = 0; s.matterE.deform = 0; s.matterE.coupling = 0;
            s.matterE.position = 0.137f; s.matterE.damping = 0.8f; s.matterE.impactHardness = 0.9f;
            auto r = render(s, chord({45}, 0.0, 3.5, 1.0f), 4.0, SR);   // A2 = 110 Hz
            writeWav(outDir + fmt("p1_material_%s.wav", materialName(m)), r.bus[0], nullptr, (int) SR);
            std::fprintf(f, "%s", materialName(m));
            for (int k = 0; k < kModes; ++k) std::fprintf(f, "\t%.6f", mats[m].ratio[k]);
            std::fprintf(f, "\n");
        }
        std::fclose(f);
        std::printf("      (material spectra written, peak matching done in analysis.py)\n");
    }
    // 1.3 ORGANISM: every sound event originates from the generative systems (event accounting)
    {
        OrganismEngine o; o.setSeed(5); o.prepare(SR, 1); o.density = 1.0f; o.complexity = 0; o.mutation = 0;
        std::vector<float> L(1), R(1);
        long checkedTicks = 0, mismatches = 0; uint64_t lastTicks = 0, lastBirthEv = 0;
        int excitedBefore = 0;
        for (long i = 0; i < (long) (SR * 4); ++i) {
            // count EXCITED cells that the next tick will see (= births of the previous generation step)
            o.process(L.data(), R.data(), 1);
            if (o.ticks != lastTicks) {
                int excited = 0; for (auto c : o.ca.cells) excited += c == EXCITED;
                const uint64_t emitted = o.birthEvents - lastBirthEv;
                const int maxEv = 1 + (int) (o.density * 15.0f);
                if ((int) emitted != std::min(excited, maxEv)) ++mismatches;
                ++checkedTicks; lastTicks = o.ticks; lastBirthEv = o.birthEvents; excitedBefore = excited;
            }
        }
        (void) excitedBefore;
        const uint64_t sum = o.birthEvents + o.stochasticEvents + o.recursiveEvents + o.playEvents + o.frozenEvents;
        result("P1", "ORGANISM: events = CA births (+stochastic)", mismatches == 0 && checkedTicks > 10,
               fmt("%ld generations checked, births->events mismatches: %ld; %llu events (%llu CA births, %llu stochastic)",
                   checkedTicks, mismatches, (unsigned long long) o.eventsEmitted, (unsigned long long) o.birthEvents, (unsigned long long) o.stochasticEvents));
        result("P1", "ORGANISM: event accounting complete", sum == o.eventsEmitted + (uint64_t) o.pendingEvents(),
               fmt("generated by CA/stochastic/recursion: %llu = synthesised %llu + still scheduled %d", (unsigned long long) sum, (unsigned long long) o.eventsEmitted, o.pendingEvents()));
        result("P1", "ORGANISM: 4 synthesised categories used", o.categoryCount[0] > 0 && o.categoryCount[1] > 0 && o.categoryCount[2] > 0 && o.categoryCount[3] > 0,
               fmt("IMPULSE %d, NOISE %d, RESONANT %d, MICROTONAL %d (category chosen by reaction-diffusion field)",
                   o.categoryCount[0], o.categoryCount[1], o.categoryCount[2], o.categoryCount[3]));
    }
    // 1.4 ENTROPY: sensitive dependence on initial conditions (signature of a chaotic generator)
    for (float chaosV : {1.0f, 0.0f}) {
        auto run = [&](double pert) {
            MatterSynth s; solo(s, 2); s.prepare(SR, 256); s.setSeed(11);
            s.entropyE.chaos = chaosV; s.entropyE.icPerturb = pert; s.entropyE.turbulence = 0;
            // isolate the Lorenz generator: the Julia modulator is a fractal (discontinuous) map and is
            // itself sensitive to its input near the set boundary, so it is switched off here
            s.entropyE.fractalDepth = 0; s.entropyE.evolution = 0;
            return render(s, chord({45}, 0.0, 0), 2.0, SR);
        };
        auto a = run(0.0), b = run(1e-9);
        FILE* f = std::fopen((outDir + fmt("p1_entropy_divergence_chaos%.0f.tsv", chaosV)).c_str(), "w");
        double first = 0, maxd = 0; const size_t fr = (size_t) (0.01 * SR);
        for (size_t i = 0; i + fr <= a.bus[2].size(); i += fr) {
            double d = 0, ref = 0;
            for (size_t j = i; j < i + fr; ++j) { d += std::pow(a.bus[2][j] - b.bus[2][j], 2); ref += std::pow(a.bus[2][j], 2); }
            d = std::sqrt(d / fr); ref = std::sqrt(ref / fr);
            std::fprintf(f, "%.3f\t%.3e\t%.3e\n", i / SR, d, ref);
            if (i / SR > 0.02 && first == 0) first = d + 1e-30;
            maxd = std::max(maxd, d);
        }
        std::fclose(f);
        if (chaosV > 0.5f)
            result("P1", "ENTROPY: 1e-9 change in Lorenz x0 -> diverges", maxd > 1e-2 && maxd / first > 1e4,
                   fmt("CHAOS=1: difference grew from %.1e to %.1e (x%.0e) -> chaotic generator drives the audio", first, maxd, maxd / first));
        else
            result("P1", "ENTROPY: same test at CHAOS=0 stays tiny", maxd < 1e-4,
                   fmt("CHAOS=0 (rho=14, stable fixed point), Julia modulator off: max difference %.1e", maxd));
    }
    { // determinism: identical seed -> bit-identical output
        auto run = [&]() { MatterSynth s; s.prepare(SR, 256); s.setSeed(1234); s.organismE.playMode = 0;
                           return render(s, chord({48, 52, 55, 59}, 0.0, 1.5), 2.5, SR); };
        auto a = run(), b = run();
        bool same = a.L == b.L && a.R == b.R;
        result("P1", "determinism: same seed -> identical audio", same, "all 3 engines, 2.5 s, compared sample by sample");
    }
}

// =====================================================================================
// PROOF 2
// =====================================================================================
static void proof2_math() {
    std::printf("\n=== PROOF 2a: mathematical algorithms are genuine (checked against theory) ===\n");
    // Logistic map regions
    struct R { double r; int expectPeriod; const char* region; };
    for (R t : {R {2.9, 1, "stable"}, R {3.2, 2, "period-2"}, R {3.5, 4, "period-4"}, R {3.9, 0, "chaotic"}}) {
        LogisticMap m; m.r = t.r; m.x = 0.31;
        for (int i = 0; i < 5000; ++i) m.iterate();
        std::set<long> vals; for (int i = 0; i < 512; ++i) vals.insert(std::lround(m.iterate() * 1e6));
        const double ly = LogisticMap::lyapunov(t.r);
        const bool ok = t.expectPeriod ? ((int) vals.size() == t.expectPeriod && ly < 0) : (vals.size() > 100 && ly > 0);
        result("P2", fmt("logistic r=%.1f %s", t.r, t.region), ok, fmt("distinct values in orbit: %zu, Lyapunov exponent %.3f", vals.size(), ly));
    }
    // Lorenz: largest Lyapunov exponent (Benettin), literature value ~0.906 for (10,28,8/3)
    auto lyap = [](double rho) {
        Lorenz a, b; a.rho = b.rho = rho; a.setState(1, 1, 20);
        for (int i = 0; i < 20000; ++i) a.step(0.005);
        const double d0 = 1e-8; b.setState(a.x + d0, a.y, a.z); double acc = 0; int n = 0;
        for (int i = 0; i < 400000; ++i) {
            a.step(0.005); b.step(0.005);
            if (i % 10 == 9) {
                const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z, d = std::sqrt(dx * dx + dy * dy + dz * dz);
                acc += std::log(d / d0); ++n; b.setState(a.x + dx * d0 / d, a.y + dy * d0 / d, a.z + dz * d0 / d);
            }
        }
        return acc / (n * 10 * 0.005);
    };
    const double l28 = lyap(28.0), l14 = lyap(14.0);
    result("P2", "Lorenz largest Lyapunov exp. (rho=28)", std::fabs(l28 - 0.906) < 0.06, fmt("measured %.3f, literature 0.906", l28));
    result("P2", "Lorenz rho=14 is non-chaotic", l14 < 0, fmt("measured %.3f (negative = converges to fixed point)", l14));
    // Julia set known points
    {
        Julia j; j.maxIter = 200;
        j.cr = 0; j.ci = 0; bool a = j.inSet(0.5f, 0.5f) && !j.inSet(0.8f, 0.8f);
        j.cr = -1; j.ci = 0; bool b = j.inSet(0, 0) && j.inSet(-1, 0) && j.inSet(1.5f, 0) && !j.inSet(1.7f, 0);   // real slice of the basilica is [-phi, phi]
        j.cr = 0; j.ci = 1; bool c = j.inSet(0, 0) && !j.inSet(1.0f, 1.0f);        // c = i: 0 is pre-periodic (dendrite)
        int inside = 0; j.cr = -0.745f; j.ci = 0.113f;
        for (int y = 0; y < 100; ++y) for (int x = 0; x < 100; ++x) inside += j.inSet(-1.6f + 3.2f * x / 99, -1.2f + 2.4f * y / 99);
        result("P2", "Julia set membership (c=0, -1, i)", a && b && c, "c=0: |z|<1 in, >1 out; basilica c=-1: 0, -1, 1.5 in, 1.7 (>golden ratio) out; dendrite c=i: 0 in, 1+i out");
        result("P2", "Julia c=-0.745+0.113i bounded fraction", inside > 50 && inside < 9000, fmt("%d of 10000 grid points bounded (non-trivial fractal set)", inside));
    }
    // Random walk: bounded, diffusive (variance ~ n step^2 / 3)
    {
        Rng rng(3); RandomWalk w; w.step = 0.001f; w.pull = 0; bool bounded = true;
        const int trials = 2000, steps = 400; double msd = 0;
        for (int t = 0; t < trials; ++t) {
            w.value = 0.5f; for (int i = 0; i < steps; ++i) { w.update(rng); bounded &= w.value >= 0 && w.value <= 1; }
            msd += std::pow(w.value - 0.5, 2);
        }
        msd /= trials; const double theory = steps * w.step * w.step / 3.0;
        w.step = 0.2f; for (int i = 0; i < 1000000; ++i) { w.update(rng); bounded &= w.value >= 0 && w.value <= 1; }
        result("P2", "random walk diffusive + reflecting bounds", bounded && std::fabs(msd / theory - 1) < 0.15,
               fmt("mean-square displacement %.3e vs theory %.3e (ratio %.2f); 1e6 large steps stayed in [0,1]", msd, theory, msd / theory));
    }
    // Cellular automaton: Conway glider, blinker
    {
        Rng rng(1); CellularAutomaton<16, 16> ca; ca.clear(); ca.rule = 0; ca.decayGens = 1;
        const int g[5][2] = {{1, 0}, {2, 1}, {0, 2}, {1, 2}, {2, 2}};
        for (auto& p : g) ca.at(p[0] + 4, p[1] + 4) = ACTIVE;
        for (int i = 0; i < 4; ++i) ca.step(rng);
        bool glider = ca.population() == 5;
        for (auto& p : g) glider &= CellularAutomaton<16, 16>::alive(ca.get(p[0] + 5, p[1] + 5));
        ca.clear(); ca.at(7, 7) = ca.at(8, 7) = ca.at(9, 7) = ACTIVE;
        ca.step(rng); bool vert = ca.alive(ca.get(8, 6)) && ca.alive(ca.get(8, 8)) && !ca.alive(ca.get(7, 7)) && ca.population() == 3;
        ca.step(rng); bool horiz = ca.alive(ca.get(7, 7)) && ca.alive(ca.get(9, 7)) && ca.population() == 3;
        result("P2", "cellular automaton: Conway glider & blinker", glider && vert && horiz,
               fmt("glider moved (+1,+1) after 4 generations: %s; blinker period 2: %s", glider ? "yes" : "no", (vert && horiz) ? "yes" : "no"));
        // multi-state: decaying lifetime and mutation states appear
        ca.clear(); ca.randomise(rng, 0.35f); ca.mutationRate = 0.01f; ca.decayGens = 3;
        int seen[5] {};
        for (int i = 0; i < 50; ++i) { ca.step(rng); for (auto c : ca.cells) seen[c]++; }
        result("P2", "CA uses all 5 cell states", seen[0] && seen[1] && seen[2] && seen[3] && seen[4],
               fmt("INACTIVE %d ACTIVE %d EXCITED %d DECAYING %d MUTATING %d (cell-generations)", seen[0], seen[1], seen[2], seen[3], seen[4]));
    }
    // Reaction-diffusion: patterns emerge from a seed; homogeneous state stays homogeneous
    {
        Rng rng(2); ReactionDiffusion<16, 16> rd; rd.reset(rng);
        for (int i = 0; i < 3000; ++i) rd.step();
        const float var = rd.variance();
        bool inRange = true; for (int i = 0; i < 256; ++i) inRange &= rd.u[i] >= 0 && rd.u[i] <= 1 && rd.v[i] >= 0 && rd.v[i] <= 1;
        ReactionDiffusion<16, 16> flat; flat.u.fill(1); flat.v.fill(0); for (int i = 0; i < 3000; ++i) flat.step();
        result("P2", "Gray-Scott reaction-diffusion", var > 1e-3 && inRange && flat.variance() == 0.0f,
               fmt("pattern variance %.4f after 3000 steps from 4 seeds; unseeded field stays uniform (var %.1e) -> real dynamics", var, flat.variance()));
    }
}

// Every registered parameter must change the audio.
struct Ctx { std::vector<Ev> ev; double dur; };
static Ctx context(int eng, const std::string& name, MatterSynth& s) {
    Ctx c;
    if (eng == 0) {
        c.ev = chord({48, 55, 62}, 0.02, 1.0); c.dur = 2.0;
        if (name.rfind("friction.", 0) == 0) s.matterE.excitation = FRICTION;
        if (name.rfind("impulse.", 0) == 0) s.matterE.excitation = IMPULSE_TRAIN;
        if (name.rfind("continuous.", 0) == 0) s.matterE.excitation = CONTINUOUS;
        if (name == "exp.invert") s.matterE.opMode = 1;
        if (name == "material.B") s.matterE.morph = 0.5f;
        if (name == "pressure.target") c.ev.push_back({0.1, MidiType::ChannelPressure, 0, 0, 0.9f});
    } else if (eng == 1) {
        c.ev = {}; c.dur = 4.0;
        if (name.rfind("sync.", 0) == 0) { s.organismE.clockMode = 0; s.setTransport(120, 0, true); }
        if (name.rfind("mode(", 0) == 0) c.ev = chord({50, 57, 64}, 0.05, 3.0);
    } else {
        c.ev = chord({48, 55, 60}, 0.02, 1.5); c.dur = 2.5;
    }
    return c;
}
static void proof2_params() {
    std::printf("\n=== PROOF 2b: every control changes the DSP output (min vs max, same seed) ===\n");
    FILE* f = std::fopen((outDir + "param_sweep.tsv").c_str(), "w");
    std::fprintf(f, "engine\tparam\twave_diff\tspectral_dB\tenvelope_dB\n");
    for (int eng = 0; eng < 3; ++eng) {
        MatterSynth probe;
        ParamInfo* items = nullptr; int count = 0;
        if (eng == 0) { items = probe.matterE.params.items.data(); count = probe.matterE.params.count; }
        if (eng == 1) { items = probe.organismE.params.items.data(); count = probe.organismE.params.count; }
        if (eng == 2) { items = probe.entropyE.params.items.data(); count = probe.entropyE.params.count; }
        int passed = 0; std::string weak;
        for (int p = 0; p < count; ++p) {
            const std::string pname = items[p].name;
            auto run = [&](float value) {
                MatterSynth s; solo(s, eng); s.prepare(SR, 256); s.setSeed(77);
                Ctx c = context(eng, pname, s);
                ParamInfo* list = eng == 0 ? s.matterE.params.items.data() : eng == 1 ? s.organismE.params.items.data() : s.entropyE.params.items.data();
                *list[p].value = value;
                s.reset();
                return render(s, c.ev, c.dur, SR).bus[eng];
            };
            const float lo = items[p].minV, hi = items[p].maxV;
            auto a = run(lo), b = run(hi);
            const Diff d = difference(a, b, SR);
            const bool ok = d.wave > 0.01 && (rms(a) > 1e-5 || rms(b) > 1e-5);
            passed += ok;
            if (ok && d.lsd < 1.0 && d.env < 1.0) weak += pname + " ";
            std::fprintf(f, "%s\t%s\t%.4f\t%.2f\t%.2f\n", probe.slots[eng].engine->name(), pname.c_str(), d.wave, d.lsd, d.env);
            if (!ok) result("P2", fmt("%s.%s", probe.slots[eng].engine->name(), pname.c_str()), false, fmt("wave diff %.4f — no effect", d.wave));
        }
        result("P2", fmt("%s: all %d controls affect audio", probe.slots[eng].engine->name(), count), passed == count,
               fmt("%d/%d change the output (table: param_sweep.tsv)%s%s", passed, count, weak.empty() ? "" : "; subtle (<1 dB): ", weak.c_str()));
    }
    std::fclose(f);
}

static void proof2_functional() {
    std::printf("\n=== PROOF 2c: each algorithm's output is visible in the audio ===\n");
    // ENTROPY logistic map: CHAOS selects stable / period-2 / chaotic stepping inside the engine
    {
        FILE* f = std::fopen((outDir + "entropy_logistic_trace.tsv").c_str(), "w");
        std::string detail;
        bool ok = true;
        for (float ch : {0.1f, 0.25f, 0.75f}) {
            MatterSynth s; solo(s, 2); s.prepare(SR, 64); s.setSeed(3); s.entropyE.chaos = ch; s.entropyE.density = 0.9f;
            std::set<long> vals; std::vector<float> trace;
            render(s, chord({57}, 0.0, 0), 3.0, SR, 64, [&](MatterSynth& m, double t) {
                if (t > 1.0) { vals.insert(std::lround(m.entropyE.lastLogistic * 1e4)); trace.push_back(m.entropyE.lastLogistic); } });
            for (size_t i = 0; i < trace.size(); i += 8) std::fprintf(f, "%.2f\t%zu\t%.5f\n", ch, i, trace[i]);
            const double r = 2.8 + 1.2 * ch;
            detail += fmt("CHAOS %.2f (r=%.2f): %zu distinct values; ", ch, r, vals.size());
            if (ch == 0.1f) ok &= vals.size() == 1;
            if (ch == 0.25f) ok &= vals.size() == 2;
            if (ch == 0.75f) ok &= vals.size() > 20;
        }
        std::fclose(f);
        result("P2", "ENTROPY logistic map regimes inside engine", ok, detail);
    }
    // ENTROPY chaos sweep for spectral analysis
    for (float ch : {0.0f, 0.5f, 1.0f}) {
        MatterSynth s; solo(s, 2); s.prepare(SR, 256); s.setSeed(3); s.entropyE.chaos = ch;
        auto r = render(s, chord({45}, 0.0, 0), 3.0, SR);
        writeWav(outDir + fmt("p2_entropy_chaos_%.1f.wav", ch), r.bus[2], nullptr, (int) SR);
    }
    // ENTROPY Julia modulator: distribution of the fractal value + its effect
    {
        MatterSynth s; solo(s, 2); s.prepare(SR, 64); s.setSeed(3); s.entropyE.fractalDepth = 1.0f; s.entropyE.evolution = 0.8f;
        std::vector<float> js;
        render(s, chord({45}, 0.0, 0), 3.0, SR, 64, [&](MatterSynth& m, double t) { if (t > 0.1) js.push_back(m.entropyE.lastJulia); });
        double mn = 1, mx = 0, mean = 0; for (float v : js) { mn = std::min(mn, (double) v); mx = std::max(mx, (double) v); mean += v; }
        mean /= js.size(); double var = 0; for (float v : js) var += (v - mean) * (v - mean); var /= js.size();
        result("P2", "ENTROPY Julia modulator is live", mx - mn > 0.2 && var > 1e-3,
               fmt("escape-time value range [%.2f, %.2f], std %.3f over %zu control steps", mn, mx, std::sqrt(var), js.size()));
    }
    // ORGANISM: freeze holds the generative state but sound continues
    {
        MatterSynth s; solo(s, 1); s.prepare(SR, 256); s.setSeed(9);
        std::set<uint64_t> hashesFrozen; std::set<uint64_t> hashesLive; double frozenRms = 0;
        auto r = render(s, {}, 6.0, SR, 256, [&](MatterSynth& m, double t) {
            m.organismE.freeze = t >= 3.0 ? 1.0f : 0.0f;
            if (t > 1.0 && t < 3.0) hashesLive.insert(m.organismE.ca.hash());
            if (t > 3.1) hashesFrozen.insert(m.organismE.ca.hash());
        });
        frozenRms = rms(r.bus[1], (size_t) (3.2 * SR), r.bus[1].size());
        result("P2", "ORGANISM generative FREEZE", hashesFrozen.size() == 1 && hashesLive.size() > 5 && frozenRms > 1e-3,
               fmt("CA states before freeze: %zu distinct; after freeze: %zu (frozen); audio during freeze RMS %.4f", hashesLive.size(), hashesFrozen.size(), frozenRms));
        writeWav(outDir + "p2_organism_freeze.wav", r.L, &r.R, (int) SR);
    }
    // ORGANISM: SYNC mode — ticks land exactly on the 1/16 grid at 120 BPM, swing delays odd steps
    for (float sw : {0.0f, 0.5f}) {
        OrganismEngine o; o.setSeed(1); o.prepare(SR, 1); o.clockMode = 0; o.division = 2; o.swing = sw;
        o.setTransport(120, 0, true);
        std::vector<float> L(1), R(1); std::vector<long> tickPos; uint64_t lt = 0;
        for (long i = 0; i < (long) SR * 2; ++i) { o.process(L.data(), R.data(), 1); if (o.ticks != lt) { tickPos.push_back(i); lt = o.ticks; } }
        const double step = SR * 60.0 / 120.0 / 4.0; double maxErr = 0;
        for (size_t k = 0; k < tickPos.size(); ++k) {
            const double expect = k * step + ((k % 2) ? sw * 0.5 * step : 0.0);
            maxErr = std::max(maxErr, std::fabs(tickPos[k] - expect));
        }
        result("P2", fmt("ORGANISM SYNC grid 1/16 @120 BPM, swing %.0f%%", sw * 100), maxErr <= 1.0 && tickPos.size() >= 15,
               fmt("%zu ticks in 2 s, max timing error %.2f samples (expected step %.1f)", tickPos.size(), maxErr, step));
    }
    // ORGANISM: SYNC <-> FREE switch keeps the generative state (no reset)
    {
        MatterSynth s; solo(s, 1); s.prepare(SR, 256); s.setSeed(4); s.organismE.clockMode = 0; s.setTransport(120, 0, true);
        uint64_t genBefore = 0, genAfter = 0, hashBefore = 0, hashAfter = 0;
        render(s, {}, 4.0, SR, 256, [&](MatterSynth& m, double t) {
            if (t >= 2.0 && m.organismE.clockMode < 0.5f) { genBefore = m.organismE.ca.generation; hashBefore = m.organismE.ca.hash(); m.organismE.clockMode = 1; }
            if (t >= 2.0 && genAfter == 0 && m.organismE.clockMode > 0.5f) { genAfter = m.organismE.ca.generation; hashAfter = m.organismE.ca.hash(); }
        });
        result("P2", "ORGANISM SYNC->FREE without reset", genAfter == genBefore && hashAfter == hashBefore && s.organismE.ca.generation > genBefore,
               fmt("generation %llu kept across the switch, evolution continued to %llu", (unsigned long long) genBefore, (unsigned long long) s.organismE.ca.generation));
    }
    // ORGANISM rule systems produce different event structures
    {
        std::string d; std::set<uint64_t> counts;
        for (int rule = 0; rule < kNumRules; ++rule) {
            MatterSynth s; solo(s, 1); s.prepare(SR, 256); s.setSeed(8); s.organismE.rule = (float) rule; s.organismE.density = 1; s.organismE.complexity = 0; s.reset();
            render(s, {}, 4.0, SR);
            counts.insert(s.organismE.birthEvents);
            d += fmt("%s:%llu ", kRules[rule].name, (unsigned long long) s.organismE.birthEvents);
        }
        result("P2", "ORGANISM rule systems -> different event counts", counts.size() >= 5, d);
    }
    // ORGANISM recursive structures: COMPLEXITY adds recursive sub-events
    {
        uint64_t rec[2] {};
        for (int k = 0; k < 2; ++k) { MatterSynth s; solo(s, 1); s.prepare(SR, 256); s.setSeed(8); s.organismE.complexity = k ? 1.0f : 0.0f; s.reset(); render(s, {}, 3.0, SR); rec[k] = s.organismE.recursiveEvents; }
        result("P2", "ORGANISM recursive event structures", rec[0] == 0 && rec[1] > 20, fmt("recursive sub-events: COMPLEXITY 0 -> %llu, COMPLEXITY 1 -> %llu", (unsigned long long) rec[0], (unsigned long long) rec[1]));
    }
    // MATTER: morph is click-free (max sample step during a 2 s morph vs. static)
    {
        auto run = [&](bool morphing) {
            MatterSynth s; solo(s, 0); s.prepare(SR, 256); s.setSeed(2); s.matterE.excitation = CONTINUOUS; s.matterE.materialA = METAL; s.matterE.materialB = GLASS; s.reset();
            return render(s, chord({52}, 0.0, 0), 3.0, SR, 256, [&](MatterSynth& m, double t) { if (morphing) m.matterE.morph = (float) clampf((float) (t - 0.5) / 2.0f, 0, 1); });
        };
        auto a = run(false), b = run(true);
        auto maxStep = [](const std::vector<float>& x) { float m = 0; for (size_t i = (size_t) (0.6 * SR); i < x.size(); ++i) m = std::max(m, std::fabs(x[i] - x[i - 1])); return m; };
        const float sa = maxStep(a.bus[0]), sb = maxStep(b.bus[0]);
        const double rA = rms(a.bus[0], (size_t) (0.6 * SR), a.bus[0].size()), rB = rms(b.bus[0], (size_t) (0.6 * SR), b.bus[0].size());
        result("P2", "MATTER METAL->GLASS morph is click-free", sb / (rB + 1e-9) < 2.0 * sa / (rA + 1e-9),
               fmt("max sample step / RMS: static %.2f, morphing %.2f", sa / rA, sb / rB));
        writeWav(outDir + "p2_matter_morph_metal_glass.wav", b.L, &b.R, (int) SR);
    }
    // MATTER: renders for damping-law and deformation analysis (analysis.py)
    {
        MatterSynth s; solo(s, 0); s.prepare(SR, 256); s.setSeed(2); s.matterE.materialA = WOOD; s.matterE.deform = 0; s.matterE.coupling = 0; s.matterE.damping = 0.5f; s.reset();
        auto r = render(s, chord({45}, 0.0, 3.0, 1.0f), 3.0, SR);
        writeWav(outDir + "p2_matter_wood_decay.wav", r.bus[0], nullptr, (int) SR);
        for (int d = 0; d < 2; ++d) {
            MatterSynth t; solo(t, 0); t.prepare(SR, 256); t.setSeed(2); t.matterE.materialA = MEMBRANE; t.matterE.coupling = 0; t.matterE.deform = d ? 1.0f : 0.0f; t.matterE.opMode = 0;
            t.matterE.damping = 0.8f; t.reset();
            auto q = render(t, chord({45}, 0.0, 3.0, 1.0f), 2.0, SR);
            writeWav(outDir + fmt("p2_matter_membrane_deform%d.wav", d), q.bus[0], nullptr, (int) SR);
        }
        for (int e = 0; e < 4; ++e) {
            MatterSynth t; solo(t, 0); t.prepare(SR, 256); t.setSeed(2); t.matterE.excitation = (float) e; t.matterE.materialA = METAL; t.reset();
            auto q = render(t, chord({52}, 0.0, 1.5), 2.5, SR);
            writeWav(outDir + fmt("p2_matter_excitation_%d.wav", e), q.bus[0], nullptr, (int) SR);
        }
    }
}

// =====================================================================================
// PROOF 3
// =====================================================================================
static void proof3() {
    std::printf("\n=== PROOF 3: all engines simultaneously — MIDI correctness and CPU ===\n");
    // 3.1 full polyphony: 32 notes -> 32 voices in each engine = 96 voices
    {
        MatterSynth s; s.prepare(SR, 256); s.setSeed(5); s.organismE.playMode = 1; s.matterE.excitation = CONTINUOUS;
        std::vector<Ev> ev; for (int n = 36; n < 68; ++n) ev.push_back({0.01, MidiType::NoteOn, 0, n, 0.7f});
        int m = 0, o = 0, e = 0;
        render(s, ev, 0.5, SR, 256, [&](MatterSynth& x, double t) { if (t > 0.3) { m = x.matterE.activeVoices(); o = x.organismE.heldNotes(); e = x.entropyE.activeVoices(); } });
        result("P3", "96 voices: 32 notes into 3 engines", m == 32 && o == 32 && e == 32, fmt("MATTER %d voices, ORGANISM %d held notes, ENTROPY %d voices", m, o, e));
        // 8 more notes -> voice stealing, never above the limit
        std::vector<Ev> more; for (int n = 70; n < 78; ++n) more.push_back({0.0, MidiType::NoteOn, 0, n, 0.7f});
        int mMax = 0, eMax = 0;
        render(s, more, 0.3, SR, 256, [&](MatterSynth& x, double) { mMax = std::max(mMax, x.matterE.activeVoices()); eMax = std::max(eMax, x.entropyE.activeVoices()); });
        result("P3", "voice stealing at the 32-voice limit", mMax <= 32 && eMax <= 32 && s.matterE.voiceSteals() == 8 && s.entropyE.voiceSteals() == 8,
               fmt("max active MATTER %d / ENTROPY %d; steals MATTER %llu, ENTROPY %llu", mMax, eMax, (unsigned long long) s.matterE.voiceSteals(), (unsigned long long) s.entropyE.voiceSteals()));
    }
    // 3.2 rapid MIDI stress (normal + MPE), then check for stuck notes
    for (int mpe = 0; mpe < 2; ++mpe) {
        MatterSynth s; s.prepare(SR, 128); s.setSeed(6); s.organismE.playMode = 1;
        for (auto* ex : {&s.matterE.expr, &s.organismE.expr, &s.entropyE.expr}) { ex->mpe = mpe; if (mpe) ex->bendRangeSemis = 48; }
        Rng rng(99); std::vector<Ev> ev; std::map<std::pair<int, int>, int> down;
        int nOn = 0;
        for (int i = 0; i < 4000; ++i) {
            const double t = 0.01 + rng.uni() * 9.5;
            const int ch = mpe ? 1 + rng.below(15) : 0;
            const float r = rng.uni();
            if (r < 0.45f) { const int n = 30 + rng.below(60); ev.push_back({t, MidiType::NoteOn, ch, n, 0.1f + 0.9f * rng.uni()}); ++nOn; }
            else if (r < 0.80f) { ev.push_back({t, MidiType::NoteOff, ch, 30 + rng.below(60), 0}); }
            else if (r < 0.88f) ev.push_back({t, MidiType::PitchBend, ch, 0, rng.bi()});
            else if (r < 0.94f) ev.push_back({t, MidiType::ChannelPressure, ch, 0, rng.uni()});
            else if (r < 0.97f) ev.push_back({t, MidiType::PolyPressure, ch, 30 + rng.below(60), rng.uni()});
            else ev.push_back({t, MidiType::CC, 0, 64, rng.uni() < 0.5f ? 1.0f : 0.0f}); // sustain pedal
        }
        // same note retriggered at the same instant (overlap edge case)
        ev.push_back({5.0, MidiType::NoteOn, mpe ? 2 : 0, 60, 0.8f}); ev.push_back({5.0, MidiType::NoteOn, mpe ? 2 : 0, 60, 0.8f});
        // closing: pedal up, then note-off for every note/channel pair, as a real controller would release keys
        ev.push_back({10.0, MidiType::CC, 0, 64, 0.0f});
        for (int c = 0; c < 16; ++c) for (int n = 0; n < 128; ++n) ev.push_back({10.01, MidiType::NoteOff, c, n, 0});
        auto r = render(s, ev, 16.0, SR, 128, nullptr, true);
        const int stuckM = s.matterE.activeVoices(), stuckE = s.entropyE.activeVoices(), stuckO = s.organismE.heldNotes(), evO = s.organismE.activeVoices();
        double dc = 0; for (float v : r.L) dc += v; dc /= r.L.size();
        const float pk = std::max(peakAbs(r.L), peakAbs(r.R));
        result("P3", fmt("rapid MIDI stress %s: no stuck notes", mpe ? "(MPE, 15 ch)" : "(1 ch)"), stuckM == 0 && stuckE == 0 && stuckO == 0 && evO == 0,
               fmt("%d note-ons + bends/pressure/pedal in 9.5 s; 6 s after release: MATTER %d, ORGANISM %d held/%d sounding, ENTROPY %d voices", nOn, stuckM, stuckO, evO, stuckE));
        result("P3", fmt("stress %s: output sane", mpe ? "(MPE)" : "(1 ch)"), s.nanEvents == 0 && pk <= 0.8915f && std::fabs(dc) < 2e-3,
               fmt("NaN/Inf %llu, peak %.3f (ceiling 0.891), DC offset %.1e", (unsigned long long) s.nanEvents, pk, dc));
        result("P3", fmt("stress %s: zero heap allocations in process()", mpe ? "(MPE)" : "(1 ch)"), r.allocs == 0, fmt("%ld allocations during %ld blocks", r.allocs, (long) (16 * SR / 128)));
    }
    // 3.3 sample-accurate note start in every engine
    {
        MatterSynth s; s.prepare(SR, 512); s.setSeed(1); s.organismE.playMode = 1; s.organismE.categoryForce = EV_IMPULSE;
        MidiEvent on; on.sampleOffset = 137; on.type = MidiType::NoteOn; on.note = 60; on.value = 0.9f;
        std::vector<float> L(512), R(512); s.process(L.data(), R.data(), 512, &on, 1);
        std::string d; bool ok = true;
        for (int k = 0; k < 3; ++k) {
            int first = -1; for (int i = 0; i < 512; ++i) if (s.engineBusL(k)[i] != 0 || s.engineBusR(k)[i] != 0) { first = i; break; }
            d += fmt("%s first sample %d; ", s.slots[k].engine->name(), first); ok &= first >= 137 && first <= 138;
        }
        result("P3", "sample-accurate MIDI (note at offset 137)", ok, d);
    }
    // 3.4 pitch / bend renders for analysis.py
    {
        for (int b = 0; b < 2; ++b) {
            MatterSynth s; solo(s, 2); s.prepare(SR, 256); s.setSeed(1);
            s.entropyE.chaos = 0; s.entropyE.complexity = 0; s.entropyE.feedback = 0; s.entropyE.fractalDepth = 0; s.entropyE.turbulence = 0; s.entropyE.couplingP = 0;
            std::vector<Ev> ev = chord({69}, 0.0, 0); if (b) ev.push_back({0.0, MidiType::PitchBend, 0, 0, 1.0f});
            auto r = render(s, ev, 2.0, SR); writeWav(outDir + fmt("p3_pitch_entropy_bend%d.wav", b), r.bus[2], nullptr, (int) SR);
            MatterSynth m; solo(m, 0); m.prepare(SR, 256); m.setSeed(1); m.matterE.materialA = CRYSTAL; m.matterE.deform = 0;
            auto q = render(m, ev, 2.0, SR); writeWav(outDir + fmt("p3_pitch_matter_bend%d.wav", b), q.bus[0], nullptr, (int) SR);
            MatterSynth o; solo(o, 1); o.prepare(SR, 256); o.setSeed(1); o.organismE.playMode = 1; o.organismE.categoryForce = EV_MICROTONAL; o.organismE.decay = 1.0f; o.organismE.variation = 0;
            auto w = render(o, ev, 2.0, SR); writeWav(outDir + fmt("p3_pitch_organism_bend%d.wav", b), w.bus[1], nullptr, (int) SR);
        }
    }
    // 3.5 independence: switching ENTROPY off mid-performance leaves MATTER and ORGANISM bit-identical
    {
        auto run = [&](bool entropyAlwaysOff) {
            MatterSynth s; s.prepare(SR, 256); s.setSeed(21); s.organismE.playMode = 1;
            if (entropyAlwaysOff) s.setEnabled(2, false);
            return render(s, chord({48, 55, 60, 64}, 0.02, 2.0), 3.0, SR, 256, [&](MatterSynth& m, double t) { if (t >= 1.0 && m.slots[2].enabled) m.setEnabled(2, false); });
        };
        auto a = run(false), b = run(true);
        const bool same = a.bus[0] == b.bus[0] && a.bus[1] == b.bus[1];
        double tail = rms(a.bus[2], (size_t) (1.05 * SR), a.bus[2].size());
        result("P3", "disabling ENTROPY does not disturb the others", same,
               fmt("MATTER and ORGANISM buses bit-identical to a run without ENTROPY; ENTROPY fades out in 10 ms (later RMS %.1e)", tail));
        writeWav(outDir + "p3_all_three_engines.wav", a.L, &a.R, (int) SR);
    }
    // 3.6 CPU
    {
        FILE* f = std::fopen((outDir + "cpu.tsv").c_str(), "w");
        std::fprintf(f, "scenario\tsample_rate\tbuffer\tvoices\tmean_load_pct\tmax_block_load_pct\n");
        auto worst = [&](float sr, int buf, int notesPerEngine, double& mean, double& mx) {
            MatterSynth s; s.prepare(sr, buf); s.setSeed(1);
            s.organismE.playMode = 1; s.organismE.decay = 1.0f; s.organismE.freeRate = 1.0f; s.organismE.density = 1.0f;
            s.matterE.excitation = CONTINUOUS; s.entropyE.feedback = 0.8f; s.entropyE.complexity = 1.0f; s.entropyE.fractalDepth = 1.0f;
            std::vector<Ev> ev; for (int n = 0; n < notesPerEngine; ++n) ev.push_back({0.0, MidiType::NoteOn, 0, 36 + n, 0.7f});
            // warm-up then measure
            render(s, ev, 0.5, sr, buf);
            auto r = render(s, {}, 2.0, sr, buf);
            mean = r.meanLoad * 100; mx = r.maxLoad * 100;
            return s.matterE.activeVoices() + s.entropyE.activeVoices() + s.organismE.activeVoices();
        };
        double mean, mx; std::string d; bool ok = true;
        for (float sr : {44100.f, 48000.f, 88200.f, 96000.f, 176400.f, 192000.f}) {
            const int v = worst(sr, 256, 32, mean, mx);
            std::fprintf(f, "worst-case\t%.0f\t256\t%d\t%.1f\t%.1f\n", sr, v, mean, mx);
            d += fmt("%.1fk:%.0f%% ", sr / 1000, mean);
            if (sr <= 48000) ok &= mean < 70.0 * matter_test::cpuTolerance();
        }
        result("P3", "CPU worst case (96 voices), buffer 256", ok, d + "(mean load of ONE core)");
        d.clear();
        for (int buf : {32, 64, 128, 256, 512, 1024}) {
            const int v = worst(48000, buf, 32, mean, mx);
            std::fprintf(f, "worst-case\t48000\t%d\t%d\t%.1f\t%.1f\n", buf, v, mean, mx);
            d += fmt("%d:%.0f%% ", buf, mean);
        }
        result("P3", "CPU worst case at 48 kHz, buffer sizes", true, d);
        // per-engine cost (worst-case settings, 32 voices, 48 kHz / 256)
        d.clear();
        for (int k = 0; k < 3; ++k) {
            MatterSynth s; solo(s, k); s.prepare(48000, 256); s.setSeed(1);
            s.organismE.playMode = 1; s.organismE.decay = 1.0f; s.organismE.freeRate = 1.0f; s.organismE.density = 1.0f;
            s.matterE.excitation = CONTINUOUS; s.entropyE.feedback = 0.8f; s.entropyE.complexity = 1.0f; s.entropyE.fractalDepth = 1.0f;
            std::vector<Ev> ev; for (int n = 0; n < 32; ++n) ev.push_back({0.0, MidiType::NoteOn, 0, 36 + n, 0.7f});
            render(s, ev, 0.5, 48000, 256); auto r = render(s, {}, 2.0, 48000, 256);
            std::fprintf(f, "solo-%s\t48000\t256\t32\t%.1f\t%.1f\n", s.slots[k].engine->name(), r.meanLoad * 100, r.maxLoad * 100);
            d += fmt("%s %.1f%%  ", s.slots[k].engine->name(), r.meanLoad * 100);
        }
        result("P3", "CPU per engine (32 voices each, 48k)", true, d);
        // governor: at 176.4/192 kHz the worst case exceeds one core -> polyphony is reduced automatically
        for (float sr : {176400.f, 192000.f}) {
            MatterSynth s; s.prepare(sr, 256); s.setSeed(1); s.governorEnabled = true;
            s.organismE.playMode = 1; s.organismE.decay = 1.0f; s.organismE.freeRate = 1.0f; s.organismE.density = 1.0f;
            s.matterE.excitation = CONTINUOUS; s.entropyE.feedback = 0.8f; s.entropyE.complexity = 1.0f; s.entropyE.fractalDepth = 1.0f;
            std::vector<Ev> ev; for (int n = 0; n < 32; ++n) ev.push_back({0.0, MidiType::NoteOn, 0, 36 + n, 0.7f});
            auto first = render(s, ev, 2.0, sr, 256);
            render(s, {}, 2.0, sr, 256);                         // the governor keeps working
            auto r = render(s, {}, 2.0, sr, 256);
            const int v = s.matterE.activeVoices() + s.entropyE.activeVoices() + s.organismE.activeVoices();
            std::fprintf(f, "governed\t%.0f\t256\t%d\t%.1f\t%.1f\n", sr, v, r.meanLoad * 100, r.maxLoad * 100);
            // reaches the target on a desktop core; on a slower machine it must still be shedding
            // steadily (load falling, polyphony reduced) - the voice floor may be reached first
            const bool atTarget = r.meanLoad < 0.80;
            const bool converging = matter_test::cpuTolerance() > 1.0 && r.meanLoad < 0.85 * first.meanLoad && s.governorSteps >= 5 && v < 64;
            result("P3", fmt("CPU governor at %.1f kHz", sr / 1000), atTarget || converging,
                   fmt("governor shed voices in %d steps -> %d voices left sounding, load %.0f%% -> %.0f%% (target 70%%)",
                       s.governorSteps, v, first.meanLoad * 100, r.meanLoad * 100));
        }
        const int v = worst(48000, 256, 8, mean, mx);
        std::fprintf(f, "typical-8-notes\t48000\t256\t%d\t%.1f\t%.1f\n", v, mean, mx);
        result("P3", "CPU typical (8 notes per engine), 48 kHz", mean < 25.0 * matter_test::cpuTolerance(), fmt("%d voices sounding, mean %.1f%%, worst block %.1f%% of one core", v, mean, mx));
        std::fclose(f);
    }
}

// 5-point sweeps of controls whose effect is temporal/structural (analysed in analysis.py)
static void proof2_sweeps() {
    struct S { int eng; const char* name; };
    for (S sw : {S {2, "CHAOS"}, S {2, "EVOLUTION"}, S {2, "COUPLING"}, S {2, "TURBULENCE"}, S {0, "coupling"}, S {0, "stretch"}, S {1, "event.spectral"}}) {
        for (int i = 0; i < 5; ++i) {
            MatterSynth s; solo(s, sw.eng); s.prepare(SR, 256); s.setSeed(31);
            ParamInfo* list = sw.eng == 0 ? s.matterE.params.items.data() : sw.eng == 1 ? s.organismE.params.items.data() : s.entropyE.params.items.data();
            const int cnt = sw.eng == 0 ? s.matterE.params.count : sw.eng == 1 ? s.organismE.params.count : s.entropyE.params.count;
            if (sw.eng == 2) { s.entropyE.fractalDepth = 0.0f; s.entropyE.density = 0.0f; s.entropyE.evolution = 0.0f; }
            for (int p = 0; p < cnt; ++p) if (std::string(list[p].name) == sw.name) *list[p].value = list[p].minV + (list[p].maxV - list[p].minV) * i / 4.0f;
            if (sw.eng == 0) { s.matterE.materialA = METAL; s.matterE.deform = 0; s.matterE.damping = 0.8f; }
            if (sw.eng == 2 && std::string(sw.name) == "EVOLUTION") s.entropyE.chaos = 0.0f;     // isolate drift from chaos
            s.reset();
            auto r = render(s, sw.eng == 1 ? std::vector<Ev> {} : chord({45}, 0.0, 0, 1.0f), 4.0, SR);
            writeWav(outDir + fmt("sweep_%s_%s_%d.wav", s.slots[sw.eng].engine->name(), sw.name, i), r.bus[sw.eng], nullptr, (int) SR);
        }
    }
}

// DENSITY: logistic map iteration rate. At CHAOS 0.6 (r = 3.52, period-4 window) the accent
// pattern must repeat at exactly rate/4 — checked in analysis.py.
static void proof2_density() {
    for (int i = 0; i < 5; ++i) {
        MatterSynth s; solo(s, 2); s.prepare(SR, 256); s.setSeed(31);
        s.entropyE.density = i / 4.0f; s.entropyE.chaos = 0.6f; s.entropyE.complexity = 0; s.entropyE.feedback = 0;
        s.entropyE.fractalDepth = 0; s.entropyE.turbulence = 0; s.entropyE.couplingP = 0; s.reset();
        auto r = render(s, chord({81}, 0.0, 0, 1.0f), 8.0, SR);
        writeWav(outDir + fmt("density_%d.wav", i), r.bus[2], nullptr, (int) SR);
    }
}

int main(int argc, char** argv) {
    if (argc > 1) outDir = std::string(argv[1]) + "/";
    gTsv = std::fopen((outDir + "results.tsv").c_str(), "w");
    if (!gTsv) { std::fprintf(stderr, "cannot write results to %s (does the folder exist?)\n", outDir.c_str()); return 2; }
    std::fprintf(gTsv, "proof\ttest\tstatus\tdetail\n");
    proof1();
    proof2_math();
    proof2_params();
    proof2_functional();
    proof2_sweeps();
    proof2_density();
    proof3();
    std::printf("\nTOTAL: %d passed, %d failed\n", gPass, gFail);
    std::fclose(gTsv);
    return gFail ? 1 : 0;
}
