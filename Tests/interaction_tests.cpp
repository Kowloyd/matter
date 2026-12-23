// MATTER — Interaction Matrix & Global Morph test suite.
// Every route must (1) change the destination, (2) leave the source untouched where the
// route is one-way, (3) carry exactly what the specification says, (4) stay stable.
#include "TestConfig.h"
#include "../Source/Core/MatterSynth.h"
#include <cstdio>
#include <cstdarg>
#include <vector>
#include <string>
#include <functional>
#include <chrono>
#include <memory>
#include <tuple>

using namespace matter;

static FILE* gTsv = nullptr;
static int gPass = 0, gFail = 0;
static void result(const std::string& test, bool pass, const std::string& detail) {
    (pass ? gPass : gFail)++;
    std::printf("%s  %-50s %s\n", pass ? "PASS" : "FAIL", test.c_str(), detail.c_str());
    if (gTsv) std::fprintf(gTsv, "P5\t%s\t%s\t%s\n", test.c_str(), pass ? "PASS" : "FAIL", detail.c_str());
    std::fflush(stdout);
}
static std::string fmt(const char* f, ...) { char b[600]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a); return b; }

static const float SR = 48000.0f;
struct Ev { double t; MidiType type; int ch; int note; float val; };
struct Render { std::vector<float> L; std::array<std::vector<float>, 3> bus; double meanLoad = 0; };

static Render render(MatterSynth& s, std::vector<Ev> evs, double seconds, int block = 256,
                     std::function<void(MatterSynth&, double)> perBlock = nullptr) {
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
    const long total = (long) (seconds * SR);
    Render r; r.L.resize(total); for (auto& b : r.bus) b.resize(total);
    std::vector<MidiEvent> be; be.reserve(evs.size() + 4);
    std::vector<float> L(block), R(block);
    size_t e = 0; double ls = 0; long nb = 0;
    for (long pos = 0; pos < total; pos += block) {
        const int n = (int) std::min<long>(block, total - pos);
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

static const char* s_name(int e) { static const char* n[] = {"MATTER", "ORGANISM", "ENTROPY"}; return n[e]; }

// ------------------------------------------------------------------------------------------
static void testShapes() {
    std::printf("\n=== modulation response, polarity, smoothing ===\n");
    const float lin = InteractionMatrix::shape(0.5f, 0), ex = InteractionMatrix::shape(0.5f, 1), lg = InteractionMatrix::shape(0.5f, 2), st = InteractionMatrix::shape(0.5f, 3);
    result("RESPONSE curves at input 0.5", std::fabs(lin - 0.5f) < 1e-6f && ex < 0.15f && lg > 0.7f && std::fabs(st - 2.0f / 3.0f) < 1e-6f,
           fmt("linear %.3f, exponential %.3f, logarithmic %.3f, step %.3f; all map 0->0 and 1->1: %s", lin, ex, lg, st,
               (InteractionMatrix::shape(0, 1) == 0 && InteractionMatrix::shape(1, 1) > 0.999f && InteractionMatrix::shape(1, 2) > 0.999f && InteractionMatrix::shape(1, 3) == 1.0f) ? "yes" : "no"));
    // polarity: constant source 0.75, amount 0.8, fastest smoothing
    std::string d; bool ok = true;
    const float expect[3] = {0.6f, -0.6f, 0.4f};
    for (int pol = 0; pol < 3; ++pol) {
        InteractionMatrix m; m.prepare(750); m.mod[2].on = 1; m.mod[2].amount = 0.8f; m.mod[2].polarity = (float) pol; m.mod[2].smoothing = 0; m.mod[2].dest = 1;
        float in[3][3] {}; const float src[3] = {0, 0.75f, 0};
        for (int i = 0; i < 50; ++i) { for (auto& r : in) for (auto& v : r) v = 0; m.modulate(src, in); }
        d += fmt("%s %.3f ", pol == 0 ? "+" : pol == 1 ? "-" : "+/-", in[0][1]); ok &= std::fabs(in[0][1] - expect[pol]) < 1e-3f;
    }
    result("POLARITY (O>M, source 0.75, amount 0.8, dest DEFORM)", ok, d + "(expected 0.600 / -0.600 / 0.400)");
    // smoothing: measured time constant of a step
    d.clear(); ok = true;
    for (float sm : {0.0f, 0.5f, 1.0f}) {
        InteractionMatrix m; m.prepare(SR / 64); m.mod[0].on = 1; m.mod[0].amount = 1; m.mod[0].smoothing = sm;
        const float src[3] = {1, 0, 0}; int frames = 0;
        for (; frames < 100000; ++frames) { float in[3][3] {}; m.modulate(src, in); if (in[1][0] >= 0.632f) break; }
        const double tau = (frames + 1) / (SR / 64.0), expectTau = 0.001 * std::pow(2000.0, sm);
        d += fmt("smoothing %.1f: tau %.4f s (design %.4f); ", sm, tau, expectTau);
        ok &= std::fabs(tau / expectTau - 1) < 0.25 || std::fabs(tau - expectTau) < 2.0 / (SR / 64);
    }
    result("SMOOTHING time constant 1 ms .. 2 s", ok, d);
}

static void testModRoutes() {
    std::printf("\n=== modulation routing: each of the 6 routes ===\n");
    for (int r = 0; r < kNumRoutes; ++r) {
        const int src = kRouteSrc[r], dst = kRouteDst[r];
        auto run = [&](bool on) {
            auto s = make(9);
            s->organismE.playMode = 0;    // generative: produces events/modOut without notes
            s->interaction.mod[r].on = on ? 1.f : 0.f; s->interaction.mod[r].amount = 1.0f; s->interaction.mod[r].polarity = 2; s->interaction.mod[r].smoothing = 0.1f;
            s->interaction.mod[r].dest = 0;
            std::vector<float> received, sent;
            auto res = render(*s, notes({45, 52, 57}, 0.0, 0), 4.0, 256, [&](MatterSynth& m, double) {
                received.push_back(m.slots[dst].engine->io.mod[0]); sent.push_back(m.slots[src].engine->io.modOut); });
            return std::make_tuple(res, received, sent);
        };
        auto [a, recvOff, sentOff] = run(false);
        auto [b, recvOn, sentOn] = run(true);
        double recvRange = 0; for (float v : recvOn) recvRange = std::max(recvRange, (double) std::fabs(v));
        const double dDst = diffRatio(a.bus[dst], b.bus[dst]);
        const bool srcSame = a.bus[src] == b.bus[src];
        const bool offSilent = *std::max_element(recvOff.begin(), recvOff.end()) == 0.0f && *std::min_element(recvOff.begin(), recvOff.end()) == 0.0f;
        result(fmt("MOD %s (%s -> %s %s)", routeName(r), s_name(src), s_name(dst), "dest 0"), dDst > 0.05 && srcSame && recvRange > 0.05 && offSilent,
               fmt("dest received |mod| up to %.2f; dest audio changed %.0f %%; source bus bit-identical: %s; route OFF -> 0 received", recvRange, dDst * 100, srcSame ? "yes" : "NO"));
    }
}

// Generic scenario: every engine sounds (ORGANISM generative), one route ON vs OFF.
struct Scenario { bool organismPlay = false; int organismChannel = -1; std::vector<Ev> ev; double dur = 4.0; };
static Scenario baseScenario() { Scenario sc; sc.ev = notes({45, 52, 57}, 0.0, 0, 0.8f); return sc; }

static void testEventRoutes() {
    std::printf("\n=== event routing: each of the 6 routes ===\n");
    for (int r = 0; r < kNumRoutes; ++r) {
        const int src = kRouteSrc[r], dst = kRouteDst[r];
        auto run = [&](bool on) {
            auto s = make(3);
            s->organismE.playMode = 0; s->matterE.materialA = GLASS;
            s->interaction.ev[r].on = on ? 1.f : 0.f; s->interaction.ev[r].amount = 1;
            auto res = render(*s, notes({45, 52, 57}, 0.0, 0, 0.6f), 4.0);
            return std::make_pair(res, s->interaction.eventsRouted[r]);
        };
        auto [off, nOff] = run(false); auto [on, nOn] = run(true);
        const double dDst = diffRatio(off.bus[dst], on.bus[dst]);
        // the source is only unchanged if nothing loops back into it; with a single route nothing does
        const bool srcSame = off.bus[src] == on.bus[src];
        result(fmt("EVENT %s (%s -> %s)", routeName(r), s_name(src), s_name(dst)), nOn >= 3 && nOff == 0 && dDst > 0.02 && srcSame,
               fmt("%llu triggers routed in 4 s; destination audio changed %.0f %%; source bit-identical: %s",
                   (unsigned long long) nOn, dDst * 100, srcSame ? "yes" : "NO"));
    }
    std::printf("      (MATTER events = note-ons and strikes: the 3-note chord gives exactly 3)\n");
    // specific behaviours named in the specification
    {   // ORGANISM triggers MATTER excitation: a decayed GLASS note keeps being re-struck
        auto run = [&](bool on) {
            auto s = make(3); s->organismE.playMode = 0; s->matterE.materialA = WOOD; s->matterE.damping = 0.8f;
            s->interaction.ev[2].on = on;
            return render(*s, notes({57}, 0.0, 0, 0.5f), 6.0);
        };
        auto off = run(false), on = run(true);
        const double tOff = rms(off.bus[0], (size_t) (3 * SR)), tOn = rms(on.bus[0], (size_t) (3 * SR));
        result("ORGANISM triggers MATTER excitation", tOn > 20 * tOff, fmt("MATTER level 3-6 s after a WOOD strike: %.1e -> %.1e", tOff, tOn));
    }
    {   // ENTROPY triggers ORGANISM events: ORGANISM in PLAY mode with no notes of its own is silent unless routed
        auto run = [&](bool on) {
            auto s = make(4); s->organismE.playMode = 1; s->slots[1].midiChannel = 9;   // ORGANISM gets no notes
            s->entropyE.chaos = 1.0f; s->interaction.ev[5].on = on;
            auto r = render(*s, notes({40}, 0.0, 0), 4.0);
            return std::make_pair(r, s->organismE.eventsEmitted);
        };
        auto [off, eOff] = run(false); auto [on, eOn] = run(true);
        result("ENTROPY attractor lobe switches trigger ORGANISM events", eOff == 0 && eOn > 5 && rms(off.bus[1]) == 0.0 && rms(on.bus[1]) > 1e-3,
               fmt("ORGANISM events: %llu without route, %llu with (one per Lorenz lobe switch)", (unsigned long long) eOff, (unsigned long long) eOn));
    }
    {   // probability and rate limit
        auto s = make(3); s->organismE.playMode = 0; s->organismE.density = 1; s->organismE.complexity = 1;
        s->interaction.ev[1].on = 0; s->interaction.ev[3].on = 1; s->interaction.ev[3].amount = 0.5f;   // O>E at 50 %
        uint64_t srcEvents = 0; int maxPerFrame = 0;
        render(*s, notes({45}, 0.0, 0), 6.0, 64);
        maxPerFrame = s->interaction.maxTriggersPerFrame; (void) srcEvents;
        const double ratio = (double) s->interaction.eventsRouted[3] / std::max<uint64_t>(1, s->organismE.eventsEmitted);
        result("EVENT probability (AMOUNT 0.5) and rate limit", ratio > 0.40 && ratio < 0.60 && maxPerFrame <= 8,
               fmt("routed %llu of %llu source events (%.1f %%); max pending triggers per frame %d (limit 8)",
                   (unsigned long long) s->interaction.eventsRouted[3], (unsigned long long) s->organismE.eventsEmitted, ratio * 100, maxPerFrame));
    }
}

static void testAudioRoutes() {
    std::printf("\n=== audio routing ===\n");
    for (int r = 0; r < kNumRoutes; ++r) {
        const int src = kRouteSrc[r], dst = kRouteDst[r];
        auto run = [&](bool on, bool srcEnabled) {
            auto s = make(6); s->organismE.playMode = 0;
            s->slots[src].enabled = srcEnabled;
            s->interaction.audio[r].on = on; s->interaction.audio[r].gain = 0.8f;
            return render(*s, notes({45, 52, 57}, 0.0, 0, 0.7f), 3.0);
        };
        auto off = run(false, true), on = run(true, true), onNoSrc = run(true, false), offNoSrc = run(false, false);
        const double dDst = diffRatio(off.bus[dst], on.bus[dst]);
        const bool srcSame = off.bus[src] == on.bus[src];
        const bool needsSource = onNoSrc.bus[dst] == offNoSrc.bus[dst];   // with the source silent the route carries nothing
        result(fmt("AUDIO %s (%s -> %s)", routeName(r), s_name(src), s_name(dst)), dDst > 0.02 && srcSame && needsSource,
               fmt("destination audio changed %.0f %%; source bit-identical: %s; silent source -> destination unchanged: %s",
                   dDst * 100, srcSame ? "yes" : "NO", needsSource ? "yes" : "NO"));
    }
    {   // ENTROPY audio -> MATTER excitation keeps a decayed resonator sounding (and pitched at the resonator)
        auto run = [&](bool on) {
            auto s = make(6); s->slots[1].enabled = false; s->matterE.materialA = WOOD; s->matterE.damping = 0.8f;
            s->interaction.audio[4].on = on; s->interaction.audio[4].gain = 0.8f;
            return render(*s, notes({45, 57}, 0.0, 0, 0.7f), 4.0);
        };
        auto off = run(false), on = run(true);
        const double tOff = rms(off.bus[0], (size_t) (2 * SR)), tOn = rms(on.bus[0], (size_t) (2 * SR));
        result("ENTROPY audio drives MATTER excitation", tOn > 50 * tOff, fmt("MATTER level 2-4 s: %.1e -> %.1e", tOff, tOn));
    }
}

static void testStabilityAndIndependence() {
    std::printf("\n=== feedback protection, independence, determinism, CPU ===\n");
    auto allOn = [&](MatterSynth& s, bool modOn, bool evOn, bool audOn) {
        for (int r = 0; r < kNumRoutes; ++r) {
            s.interaction.mod[r].on = modOn; s.interaction.mod[r].amount = 1; s.interaction.mod[r].polarity = 2; s.interaction.mod[r].smoothing = 0;
            s.interaction.mod[r].dest = (float) (r % 3);
            s.interaction.ev[r].on = evOn; s.interaction.ev[r].amount = 1;
            s.interaction.audio[r].on = audOn; s.interaction.audio[r].gain = 1.0f;
        }
    };
    {   // everything at maximum, 12 s, 3 x 8 voices: bounded, finite, protected
        auto s = make(8); s->organismE.playMode = 1; s->entropyE.feedback = 1; s->entropyE.chaos = 1; s->matterE.excitation = CONTINUOUS;
        allOn(*s, true, true, true);
        std::vector<Ev> ev = notes({36, 43, 48, 52, 55, 60, 64, 67}, 0.0, 8.0, 1.0f);
        float busMax = 0;
        auto r = render(*s, ev, 14.0, 256, [&](MatterSynth& m, double) { for (int k = 0; k < 3; ++k) busMax = std::max(busMax, std::fabs(m.engineBusL(k)[0])); });
        float pk = 0; bool finite = true; for (float v : r.L) { pk = std::max(pk, std::fabs(v)); finite &= std::isfinite(v); }
        result("all 18 routes at maximum: stable", finite && s->nanEvents == 0 && pk <= 0.8915f && busMax < 4.0f,
               fmt("8 notes for 8 s, every mod/event/audio route at full: output peak %.3f, engine bus peak %.2f, NaN %llu, audio safety reductions %llu",
                   pk, busMax, (unsigned long long) s->nanEvents, (unsigned long long) s->interaction.stabilityEvents));
        const double tail = rms(r.L, (size_t) (13.0 * SR));
        result("all routes at maximum: no self-sustaining loop", tail < 1e-3,
               fmt("RMS 5-6 s after the last note-off: %.2e; event-loop hops blocked by the strength limit: %llu", tail, (unsigned long long) s->interaction.blockedEvents));
    }
    {   // the three systems are independent: each one alone leaves the others' state untouched
        auto s = make(2); s->organismE.playMode = 0; allOn(*s, false, false, true);
        render(*s, notes({45, 52}, 0.0, 0), 2.0);
        uint64_t routed = 0; for (auto v : s->interaction.eventsRouted) routed += v;
        float modAbs = 0; for (float v : s->interaction.lastModValue) modAbs = std::max(modAbs, std::fabs(v));
        auto t = make(2); t->organismE.playMode = 0; allOn(*t, true, false, false);
        bool noAudio = true;
        render(*t, notes({45, 52}, 0.0, 0), 2.0, 256, [&](MatterSynth& m, double) { for (int k = 0; k < 3; ++k) if (m.audioInjected(k)) noAudio = false; });
        result("audio / event / modulation routing are independent", routed == 0 && modAbs == 0.0f && noAudio,
               fmt("audio-only run: %llu events routed, max modulation %.1f; modulation-only run: audio injection used: %s",
                   (unsigned long long) routed, modAbs, noAudio ? "no" : "YES"));
    }
    {   // determinism with every route active
        auto run = [&]() { auto s = make(77); s->organismE.playMode = 0; allOn(*s, true, true, true); return render(*s, notes({45, 52, 59}, 0.0, 2.0), 3.0); };
        auto a = run(), b = run();
        result("deterministic with all routes active", a.L == b.L, "two runs, same seed, 3 s, compared sample by sample");
    }
    {   // CPU: 96 voices, everything on
        auto s = make(1); s->organismE.playMode = 1; s->organismE.decay = 1; s->organismE.freeRate = 1; s->organismE.density = 1;
        s->matterE.excitation = CONTINUOUS; s->entropyE.feedback = 0.8f; s->entropyE.complexity = 1; s->entropyE.fractalDepth = 1;
        allOn(*s, true, true, true);
        std::vector<Ev> ev; for (int n = 0; n < 32; ++n) ev.push_back({0.0, MidiType::NoteOn, 0, 36 + n, 0.7f});
        render(*s, ev, 0.5); auto r = render(*s, {}, 2.0);
        auto t = make(1); t->organismE.playMode = 1; t->organismE.decay = 1; t->organismE.freeRate = 1; t->organismE.density = 1;
        t->matterE.excitation = CONTINUOUS; t->entropyE.feedback = 0.8f; t->entropyE.complexity = 1; t->entropyE.fractalDepth = 1;
        render(*t, ev, 0.5); auto q = render(*t, {}, 2.0);
        result("CPU, 96 voices, 48 kHz: interaction overhead", r.meanLoad < 0.7 * matter_test::cpuTolerance(),
               fmt("all routes ON %.1f %% vs all OFF %.1f %% of one core", r.meanLoad * 100, q.meanLoad * 100));
    }
}

static void testMorph() {
    std::printf("\n=== global morph ===\n");
    // two scenes: A = METAL / CHAOS 0.1 / DENSITY 0.2, B = GLASS / CHAOS 0.9 / DENSITY 0.9
    auto setup = [&](MatterSynth& s) {
        s.managedParams = true;
        for (int i = 0; i < s.engineParamCount(); ++i) s.setBase(i, s.engineParam(i).defV);
    };
    auto idx = [&](MatterSynth& s, float* p) { for (int i = 0; i < s.engineParamCount(); ++i) if (s.engineParam(i).value == p) return i; return -1; };
    auto s = make(5); setup(*s);
    const int iMat = idx(*s, &s->matterE.materialA), iChaos = idx(*s, &s->entropyE.chaos), iDens = idx(*s, &s->organismE.density);
    s->setBase(iMat, METAL); s->setBase(iChaos, 0.1f); s->setBase(iDens, 0.2f); s->requestCapture(0);
    render(*s, {}, 0.01);
    s->setBase(iMat, GLASS); s->setBase(iChaos, 0.9f); s->setBase(iDens, 0.9f); s->requestCapture(1);
    render(*s, {}, 0.01);
    s->setBase(iMat, WOOD); s->setBase(iChaos, 0.5f); s->setBase(iDens, 0.5f);   // live (host) values differ from both scenes
    s->morph.amount = 1.0f;
    std::string d; bool ok = true;
    for (float pos : {0.0f, 0.75f, 1.5f, 2.25f, 3.0f}) {
        s->morph.position = pos; render(*s, {}, 0.01);
        const float t = pos / 3.0f;
        const float expC = 0.1f + 0.8f * t, expD = 0.2f + 0.7f * t; const float expM = t < 0.5f ? METAL : GLASS;
        ok &= std::fabs(s->entropyE.chaos - expC) < 1e-5f && std::fabs(s->organismE.density - expD) < 1e-5f && s->matterE.materialA == expM;
        d += fmt("pos %.2f: CHAOS %.2f DENSITY %.2f MAT %s; ", pos, s->entropyE.chaos, s->organismE.density, materialName((int) s->matterE.materialA));
    }
    result("MORPH interpolates continuous, switches discrete at midpoint", ok, d);
    s->morph.amount = 0.0f; render(*s, {}, 0.01);
    result("MORPH amount 0 -> live host values", s->entropyE.chaos == 0.5f && s->matterE.materialA == WOOD, fmt("CHAOS %.2f, MATERIAL %s", s->entropyE.chaos, materialName((int) s->matterE.materialA)));
    s->morph.amount = 0.5f; s->morph.position = 0; render(*s, {}, 0.01);
    result("MORPH amount 0.5 blends live and scene", std::fabs(s->entropyE.chaos - 0.3f) < 1e-5f, fmt("CHAOS %.3f (live 0.5, scene A 0.1)", s->entropyE.chaos));

    // audio proof: morph at scene A renders bit-identically to setting scene A directly
    auto direct = make(5); direct->matterE.materialA = METAL; direct->entropyE.chaos = 0.1f; direct->organismE.density = 0.2f; direct->reset();
    auto viaMorph = make(5); setup(*viaMorph);
    viaMorph->setBase(iMat, METAL); viaMorph->setBase(iChaos, 0.1f); viaMorph->setBase(iDens, 0.2f); viaMorph->requestCapture(0);
    render(*viaMorph, {}, 0.001);       // the capture is taken on the audio thread at the next block
    viaMorph->setBase(iMat, HYBRID); viaMorph->setBase(iChaos, 0.7f); viaMorph->setBase(iDens, 0.7f);
    viaMorph->morph.amount = 1; viaMorph->morph.position = 0; viaMorph->reset();
    auto a = render(*direct, notes({48, 55}, 0.0, 1.0), 2.0), b = render(*viaMorph, notes({48, 55}, 0.0, 1.0), 2.0);
    result("MORPH at a scene sounds exactly like that scene", a.L == b.L, "2 s, all three engines, sample by sample");

    // click-free morph sweep during sustained sound
    auto sw = make(5); setup(*sw); sw->setBase(idx(*sw, &sw->matterE.excitation), CONTINUOUS);
    sw->setBase(idx(*sw, &sw->matterE.materialA), METAL); sw->setBase(idx(*sw, &sw->entropyE.chaos), 0.2f); sw->requestCapture(0); render(*sw, {}, 0.01);
    sw->setBase(idx(*sw, &sw->matterE.materialA), CRYSTAL); sw->setBase(idx(*sw, &sw->entropyE.chaos), 0.9f); sw->requestCapture(1); render(*sw, {}, 0.01);
    sw->morph.amount = 1; sw->reset();
    auto st = render(*sw, notes({50}, 0.0, 0), 3.0);
    auto mv = render(*sw, notes({50}, 0.0, 0), 3.0, 256, [&](MatterSynth& m, double t) { m.morph.position = (float) clampf((float) t / 3.0f * 3.0f, 0, 3); });
    auto maxStep = [](const std::vector<float>& x) { float m = 0; for (size_t i = 1; i < x.size(); ++i) m = std::max(m, std::fabs(x[i] - x[i - 1])); return m; };
    const double rs = maxStep(st.bus[0]) / (rms(st.bus[0]) + 1e-9), rm = maxStep(mv.bus[0]) / (rms(mv.bus[0]) + 1e-9);
    result("MORPH sweep METAL->CRYSTAL is click-free", rm < 2.5 * rs, fmt("max sample step / RMS: static %.2f, morphing %.2f", rs, rm));
}

int main(int argc, char** argv) {
    std::string out = argc > 1 ? argv[1] : "out";
    gTsv = std::fopen((out + "/interaction_results.tsv").c_str(), "w");
    if (!gTsv) { std::fprintf(stderr, "cannot write results to %s (does the folder exist?)\n", out.c_str()); return 2; }
    testShapes();
    testModRoutes();
    testEventRoutes();
    testAudioRoutes();
    testStabilityAndIndependence();
    testMorph();
    std::printf("\nINTERACTION TOTAL: %d passed, %d failed\n", gPass, gFail);
    std::fclose(gTsv);
    return gFail ? 1 : 0;
}
