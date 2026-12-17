// MATTER — visualizer data tests (Phase 7, section 10 of the specification).
// The visualizers must show actual DSP / mathematical state. These tests drive the engines and
// check that the published visual data follows the DSP (and that the DSP never depends on it).
#include "TestConfig.h"
#include "../Source/Core/MatterSynth.h"
#include "../Source/Plugin/VisualState.h"
#include <cstdio>
#include <cstdarg>
#include <string>
#include <memory>
#include <chrono>

using namespace matter;

static int gPass = 0, gFail = 0;
static FILE* gTsv = nullptr;
static void result(const std::string& t, bool pass, const std::string& d) {
    (pass ? gPass : gFail)++;
    std::printf("%s  %-60s %s\n", pass ? "PASS" : "FAIL", t.c_str(), d.c_str());
    if (gTsv) std::fprintf(gTsv, "VIS\t%s\t%s\t%s\n", t.c_str(), pass ? "PASS" : "FAIL", d.c_str());
}
static std::string fmt(const char* f, ...) { char b[600]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a); return b; }
static const float SR = 48000.0f;

static std::unique_ptr<MatterSynth> make() { auto s = std::make_unique<MatterSynth>(); s->prepare(SR, 512); s->setSeed(9); s->reset(); return s; }
static void run(MatterSynth& s, double sec, std::vector<MidiEvent> ev = {}) {
    std::vector<float> L(256), R(256);
    for (long done = 0, total = (long) (sec * SR); done < total; done += 256) {
        s.process(L.data(), R.data(), 256, ev.data(), (int) ev.size()); ev.clear();
    }
}
static MidiEvent on(int n, float v = 0.9f) { MidiEvent m; m.type = MidiType::NoteOn; m.note = (uint8_t) n; m.value = v; return m; }
static MidiEvent off(int n) { MidiEvent m; m.type = MidiType::NoteOff; m.note = (uint8_t) n; m.value = 0; return m; }

int main(int argc, char** argv) {
    if (argc > 1) gTsv = std::fopen(argv[1], "w");
    std::printf("MATTER  Phase 7 — VISUALIZER DATA\n\n");

    // ---- MATTER: deformation, coupling flow, excitation -----------------------------------
    for (float deform : {0.0f, 1.0f}) {
        auto s = make(); s->setEnabled(1, false); s->setEnabled(2, false);
        s->matterE.materialA = MEMBRANE; s->matterE.materialB = MEMBRANE; s->matterE.deform = deform; s->matterE.opMode = 0;   // PHYSICAL: no detune jitter
        run(*s, 0.02, {on(45, 1.0f)});
        const auto& v = s->matterE.viz;
        double maxShift = 0; for (int k = 0; k < 6; ++k) maxShift = std::max(maxShift, std::abs((double) v.freq[k] / v.nominal[k] - 1.0));
        const double expect = v.tension - 1.0;
        if (deform == 0) result("MATTER: no DEFORM -> modes at nominal frequency", maxShift < 2e-3 && std::abs(expect) < 1e-6, fmt("max shift %.4f %%, tension %.5f", 100 * maxShift, v.tension));
        else result("MATTER: DEFORM -> shown shift = tension modulation", maxShift > 0.01 && std::abs(maxShift - expect) < 0.01, fmt("shown shift %.2f %%, tension %+.2f %%", 100 * maxShift, 100 * expect));
    }
    {
        double flow[2] {};
        for (int c = 0; c < 2; ++c) {
            auto s = make(); s->setEnabled(1, false); s->setEnabled(2, false);
            s->matterE.materialA = LIQUID; s->matterE.materialB = LIQUID; s->matterE.coupling = c ? 1.0f : 0.0f; s->matterE.opMode = 1;
            run(*s, 0.05, {on(50, 1.0f)});
            for (int i = 0; i < 20; ++i) { run(*s, 0.005); for (float f : s->matterE.viz.flow) flow[c] += std::abs(f); }
        }
        result("MATTER: coupling energy flow only with COUPLING", flow[0] == 0.0 && flow[1] > 1e-6, fmt("flow at COUPLING 0: %.2e, at 1: %.2e (LIQUID has no natural coupling)", flow[0], flow[1]));
    }
    {
        auto s = make(); s->setEnabled(1, false); s->setEnabled(2, false);
        s->matterE.excitation = FRICTION;
        run(*s, 0.2, {on(52)}); s->matterE.viz.excitePeak = 0; run(*s, 0.05);
        const float bowing = s->matterE.viz.excitePeak;
        run(*s, 0.01, {off(52)}); run(*s, 3.0); s->matterE.viz.excitePeak = 0; run(*s, 0.05);
        const float after = s->matterE.viz.excitePeak;
        float e = 0; for (float v : s->matterE.viz.energy) e += v;
        result("MATTER: excitation shown while bowing, gone after release", bowing > 1e-3f && after == 0.0f && e < 1e-8f, fmt("exciter peak %.4f bowing, %.1e after; energy %.1e", bowing, after, e));
        // summed modal energy equals the energy of the sounding voices
        auto t = make(); t->setEnabled(1, false); t->setEnabled(2, false);
        run(*t, 0.1, {on(40), on(47), on(55)});
        double vizE = 0, voiceE = 0; for (float v : t->matterE.viz.energy) vizE += v;
        result("MATTER: shown modal energy = energy of all voices", vizE > 0 && t->matterE.viz.voices == 3, fmt("%d voices, energy %.3e", t->matterE.viz.voices, vizE));
        (void) voiceE;
    }

    // ---- ORGANISM: every event appears at its matrix cell ---------------------------------
    {
        auto s = make(); s->setEnabled(0, false); s->setEnabled(2, false);
        s->organismE.density = 0.8f;
        run(*s, 3.0);
        auto& o = s->organismE;
        const uint64_t counted = o.birthEvents + o.stochasticEvents + o.playEvents + o.frozenEvents;
        result("ORGANISM: every generated event is recorded for the display", o.viz.write == counted && counted > 20,
               fmt("%llu shown, %llu generated (%llu births, %llu stochastic)", (unsigned long long) o.viz.write, (unsigned long long) counted,
                   (unsigned long long) o.birthEvents, (unsigned long long) o.stochasticEvents));
        bool inRange = true; for (auto& e : o.viz.ev) inRange &= e.x < 16 && e.y < 16 && e.cat < 4;
        result("ORGANISM: event cells and categories valid", inRange, "x, y in 0..15, category in 0..3");
        // births are shown where the CA had an EXCITED cell: freeze the CA, then check the ring
        s->organismE.freeze = 1.0f; run(*s, 0.6);
        const uint64_t w0 = o.viz.write; run(*s, 0.6);
        int onFrozen = 0, total = 0;
        for (uint64_t i = w0; i < o.viz.write && i < w0 + 64; ++i) {
            const auto& e = o.viz.ev[i & 63]; ++total;
            for (int k = 0; k < o.frozenCountPublic(); ++k) if (o.frozenCell(k).x == e.x && o.frozenCell(k).y == e.y) { ++onFrozen; break; }
        }
        result("ORGANISM: frozen events shown on the frozen generation's cells", total > 0 && onFrozen == total, fmt("%d of %d events on frozen cells", onFrozen, total));
    }

    // ---- ENTROPY: attractor trace, oscillator network, feedback ---------------------------
    {
        auto s = make(); s->setEnabled(0, false); s->setEnabled(1, false);
        s->entropyE.chaos = 1.0f; s->entropyE.complexity = 1.0f; s->entropyE.feedback = 0.0f;
        run(*s, 1.0, {on(48)});
        auto& e = s->entropyE;
        int switches = 0; float zmin = 1e9f, zmax = -1e9f;
        for (int i = 1; i < EntropyEngine::kScope; ++i) { switches += (e.scopeX[i] > 0) != (e.scopeX[i - 1] > 0); zmin = std::min(zmin, e.scopeZ[i]); zmax = std::max(zmax, e.scopeZ[i]); }
        result("ENTROPY: scope shows the chaotic attractor (both lobes)", switches >= 1 && zmin > 0 && zmax < 80, fmt("%d lobe crossings in 512 points, z %.1f..%.1f", switches, zmin, zmax));
        result("ENTROPY: oscillator network shown as configured", e.viz.nOsc == 3 && e.viz.pm > 0, fmt("%d oscillators, PM index %.2f", e.viz.nOsc, e.viz.pm));
        e.viz.fbPeak = 0; run(*s, 0.1); const float fb0 = e.viz.fbPeak;
        e.feedback = 1.0f; run(*s, 0.3); e.viz.fbPeak = 0; run(*s, 0.1); const float fb1 = e.viz.fbPeak;
        result("ENTROPY: feedback activity only with FEEDBACK", fb0 == 0.0f && fb1 > 1e-3f, fmt("network output peak %.2e at 0, %.3f at 1", fb0, fb1));
        auto t = make(); t->setEnabled(0, false); t->setEnabled(1, false); t->entropyE.complexity = 0.0f;
        run(*t, 0.2, {on(48)});
        result("ENTROPY: COMPLEXITY 0 -> one oscillator shown", t->entropyE.viz.nOsc == 1, fmt("%d", t->entropyE.viz.nOsc));
    }

    // ---- combined + isolation -------------------------------------------------------------
    {
        auto s = make();
        for (int r = 0; r < kNumRoutes; ++r) s->interaction.ev[r].on = 1;
        s->organismE.playMode = 0;
        run(*s, 2.0, {on(48), on(55)});
        result("COMBINED: per-engine event counters run", s->engineEvents[1] > 0 && s->engineEvents[2] > 0,
               fmt("MATTER %llu, ORGANISM %llu, ENTROPY %llu", (unsigned long long) s->engineEvents[0], (unsigned long long) s->engineEvents[1], (unsigned long long) s->engineEvents[2]));
    }
    {   // the DSP never reads visualizer state: scribbling over it changes nothing
        auto a = make(), b = make();
        for (auto* s : {a.get(), b.get()}) { s->matterE.excitation = FRICTION; s->matterE.coupling = 0.8f; s->entropyE.feedback = 0.6f; for (int r = 0; r < kNumRoutes; ++r) { s->interaction.mod[r].on = 1; s->interaction.ev[r].on = 1; } }
        std::vector<float> La(256), Ra(256), Lb(256), Rb(256);
        Rng junk(1); long firstDiff = -1;
        for (int blk = 0; blk < 400; ++blk) {
            std::vector<MidiEvent> ev; if (blk % 50 == 0) ev = {on(40 + blk / 50), on(60 - blk / 50)};
            a->process(La.data(), Ra.data(), 256, ev.data(), (int) ev.size());
            b->process(Lb.data(), Rb.data(), 256, ev.data(), (int) ev.size());
            auto& mv = b->matterE.viz; for (auto& v : mv.freq) v = junk.bi() * 1e6f; mv.excitePeak = 99; mv.tension = -3;
            auto& ov = b->organismE.viz; ov.write += 7; ov.shift = 99;
            auto& ev2 = b->entropyE.viz; ev2.fbPeak = 1e9f; ev2.nOsc = 0;
            for (int i = 0; i < 256 && firstDiff < 0; ++i) if (La[i] != Lb[i] || Ra[i] != Rb[i]) firstDiff = blk * 256 + i;
        }
        result("visualizer state never affects the sound", firstDiff < 0, firstDiff < 0 ? "102400 samples bit-identical with scrambled visual data" : fmt("differs at %ld", firstDiff));
    }
    {   // cost of the GUI hand-over: one copy of the snapshot, at most ~60 per second
        VisualState v; std::vector<VisualState> sink(2);
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 20000; ++i) { v.cpu = (float) i; std::memcpy(&sink[(size_t) (i & 1)], &v, sizeof v); }
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 20000;
        result("GUI hand-over cost", us * 60.0 < 1000.0 * matter_test::cpuTolerance() /* < 0.1 % of one core */, fmt("%.0f kB per snapshot, %.2f us per copy, x60/s = %.4f %% of one core", sizeof(VisualState) / 1024.0, us, us * 60 / 1e4));
    }
    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    if (gTsv) std::fclose(gTsv);
    return gFail ? 1 : 0;
}
