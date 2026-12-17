// MATTER — Phase 8 tests: presets, Random State / Mutation, history.
#include "TestConfig.h"
#include "../Source/Presets/FactoryPresets.h"
#include "../Source/Presets/StateGenerator.h"
#include "../Source/Presets/SynthState.h"
#include <cstdio>
#include <cstdarg>
#include <memory>
#include <set>
#include <chrono>

using namespace matter;

static int gPass = 0, gFail = 0;
static FILE* gTsv = nullptr;
static void result(const std::string& t, bool pass, const std::string& d) {
    (pass ? gPass : gFail)++;
    std::printf("%s  %-62s %s\n", pass ? "PASS" : "FAIL", t.c_str(), d.c_str());
    if (gTsv) std::fprintf(gTsv, "P8\t%s\t%s\t%s\n", t.c_str(), pass ? "PASS" : "FAIL", d.c_str());
    std::fflush(stdout);
}
static std::string fmt(const char* f, ...) { char b[700]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a); return b; }
static const float SR = 48000.0f;

struct Out { double prePeak = 0; std::vector<float> L; double bus[3] {}; double peak = 0, rms = 0, load = 0; bool finite = true; uint64_t organismEvents = 0; };
static std::unique_ptr<MatterSynth> synthFor(const Values& v, const Preset* p = nullptr) {
    auto s = std::make_unique<MatterSynth>();
    applyValuesToSynth(*s, v);
    s->prepare(SR, 512); s->setSeed(3); s->reset();
    if (p && p->hasSeeds) s->applyInitialConditions(p->seeds, nullptr, true);
    s->setTransport(120, 0, true);
    return s;
}
static Out play(MatterSynth& s, double seconds, std::initializer_list<int> chord = {48, 55, 60, 64}) {
    Out o; std::vector<float> L(256), R(256);
    const long total = (long) (seconds * SR); double sum = 0, b[3] {}; long nb = 0; double ppq = 0;
    const uint64_t ev0 = s.organismE.eventsEmitted; s.limiterInputPeak = 0;
    for (long pos = 0; pos < total; pos += 256) {
        std::vector<MidiEvent> ev;
        if (pos == 0) for (int n : chord) { MidiEvent m; m.type = MidiType::NoteOn; m.note = (uint8_t) n; m.value = 0.85f; ev.push_back(m); }
        if (pos == (long) (total * 0.75) / 256 * 256) for (int n : chord) { MidiEvent m; m.type = MidiType::NoteOff; m.note = (uint8_t) n; ev.push_back(m); }
        s.setTransport(120, ppq, true); ppq += 256 / SR * 2.0;
        s.process(L.data(), R.data(), 256, ev.data(), (int) ev.size());
        o.load += s.lastLoad; ++nb;
        for (int i = 0; i < 256; ++i) {
            o.finite &= std::isfinite(L[i]) && std::isfinite(R[i]);
            o.peak = std::max(o.peak, (double) std::max(std::fabs(L[i]), std::fabs(R[i])));
            sum += (double) L[i] * L[i]; o.L.push_back(L[i]);
            for (int k = 0; k < 3; ++k) { const double x = s.engineBusL(k)[i]; b[k] += x * x; }
        }
    }
    o.prePeak = s.limiterInputPeak;
    o.rms = std::sqrt(sum / (double) o.L.size()); for (int k = 0; k < 3; ++k) o.bus[k] = std::sqrt(b[k] / (double) o.L.size());
    o.load /= (double) std::max(1L, nb); o.organismEvents = s.organismE.eventsEmitted - ev0;
    return o;
}
static double db(double x) { return 20.0 * std::log10(std::max(1e-12, x)); }
static double centroid(const std::vector<float>& x) {   // zero-crossing rate as a cheap brightness measure
    long zc = 0; for (size_t i = 1; i < x.size(); ++i) zc += (x[i] >= 0) != (x[i - 1] >= 0);
    return 0.5 * zc / (x.size() / SR);
}

int main(int argc, char** argv) {
    if (argc > 1) gTsv = std::fopen(argv[1], "w");
    std::printf("MATTER  Phase 8 — PRESETS, RANDOM STATE, MUTATION\n\n");
    MatterSynth probe;
    const auto desc = describeParameters(probe);
    std::set<std::string> keys; for (const auto& d : desc) keys.insert(d.key);
    result("every parameter has a unique key", keys.size() == desc.size(), fmt("%zu parameters, %zu keys", desc.size(), keys.size()));
    const Values defaults = defaultValues(desc);

    // ---------------------------------------------------------------- serialisation
    {
        Preset p; p.name = "Round Trip"; p.category = "Test"; p.author = "me"; p.comment = "two\nlines"; p.kind = PK_GLOBAL;
        Rng r(7); for (const auto& d : desc) p.values[d.key] = d.discrete ? std::round(d.minV + (d.maxV - d.minV) * r.uni()) : d.minV + (d.maxV - d.minV) * r.uni();
        p.sceneValid[1] = true; p.scenes[1]["matter_morph"] = 0.123456f; p.sceneValid[3] = true; p.scenes[3]["entropy_chaos"] = 0.9f;
        p.hasSeeds = true; p.seeds[0] = 12345678901234ull; p.seeds[1] = 2; p.seeds[2] = 3;
        p.cells = std::string(256, '0'); p.cells[17] = '2'; p.cells[200] = '1';
        p.randomSeed = 987654321ull; p.randomScope = "matter entropy";
        Preset q; const bool ok = deserialise(serialise(p), q);
        bool same = ok && q.name == p.name && q.category == p.category && q.author == p.author && q.comment == "two lines" && q.kind == p.kind
                    && q.values == p.values && q.sceneValid[1] && q.sceneValid[3] && !q.sceneValid[0] && q.scenes[1] == p.scenes[1] && q.scenes[3] == p.scenes[3]
                    && q.hasSeeds && q.seeds[0] == p.seeds[0] && q.cells == p.cells && q.randomSeed == p.randomSeed && q.randomScope == p.randomScope;
        result("preset file round trip (values, scenes, seeds, cells, origin)", same, fmt("%zu values, %zu bytes of text", q.values.size(), serialise(p).size()));
        Preset e; e.kind = PK_ENTROPY; e.name = "E";
        Preset f; deserialise(serialise(e), f);
        result("engine preset kind survives", f.kind == PK_ENTROPY, "");
        Preset bad; std::string err;
        result("non-preset text is rejected", !deserialise("hello\np x 1\n", bad, &err), err);
        Preset old; deserialise("MATTER-PRESET 1\nname=Old\nkind=global\np matter_morph 0.7\np no_such_param 3\np entropy_chaos nan\n", old);
        const Values v = applyPresetValues(old, defaults, desc);
        result("old / foreign presets: unknown keys ignored, missing -> default", v.at("matter_morph") == 0.7f && !v.count("no_such_param") && v.at("entropy_chaos") == defaults.at("entropy_chaos") && v.size() == defaults.size(),
               "an old preset recalls the same sound after parameters are added");
        Preset outOfRange; deserialise("MATTER-PRESET 1\nkind=global\np matter_material_a 42\np organism_density -5\n", outOfRange);
        const Values w = applyPresetValues(outOfRange, defaults, desc);
        result("out-of-range values are clamped", w.at("matter_material_a") == 7.0f && w.at("organism_density") == 0.0f, "");
        Preset eng; eng.kind = PK_MATTER; eng.values["matter_morph"] = 0.9f; eng.values["entropy_chaos"] = 0.0f;
        Values cur = defaults; cur["entropy_chaos"] = 0.77f; cur["matter_damping"] = 0.11f;
        const Values x = applyPresetValues(eng, cur, desc);
        result("engine preset changes only its engine", x.at("matter_morph") == 0.9f && x.at("entropy_chaos") == 0.77f && x.at("matter_damping") == defaults.at("matter_damping"),
               "MATTER preset leaves ENTROPY untouched, resets the rest of MATTER");
    }

    // ---------------------------------------------------------------- factory presets
    const auto factory = factoryPresets();
    {
        int unknown = 0, wrongKind = 0; std::string firstBad;
        for (const auto& p : factory) for (const auto& [k, v] : p.values) {
            if (!keys.count(k)) { ++unknown; if (firstBad.empty()) firstBad = p.name + ": " + k; }
            for (const auto& d : desc) if (d.key == k && !Preset::keyBelongs(d, p.kind)) { ++wrongKind; if (firstBad.empty()) firstBad = p.name + ": " + k; }
        }
        int n[4] {}; for (const auto& p : factory) ++n[p.kind + 1];
        result("factory presets: every key exists and fits the preset kind", unknown == 0 && wrongKind == 0, unknown || wrongKind ? firstBad : fmt("%d global, %d MATTER, %d ORGANISM, %d ENTROPY", n[0], n[1], n[2], n[3]));
        StateGenerator gen(desc);
        int ok = 0; std::string why, which;
        for (const auto& p : factory) { if (p.kind != PK_GLOBAL) continue; std::string w; if (gen.satisfiesConstraints(applyPresetValues(p, defaults, desc), &w)) ++ok; else if (which.empty()) { which = p.name; why = w; } }
        result("factory global presets respect the musical constraints", ok == n[0], which.empty() ? fmt("%d / %d", ok, n[0]) : which + ": " + why);
        // render every global preset with a chord
        int good = 0; double worstPeak = 0, worstLoad = 0; std::string bad; std::vector<double> zcr;
        for (const auto& p : factory) {
            if (p.kind != PK_GLOBAL) continue;
            const Values v = applyPresetValues(p, defaults, desc);
            auto s = synthFor(v, &p);
            const Out o = play(*s, 3.0);
            bool engines = true;
            for (int e = 0; e < 3; ++e) {
                const bool on = v.at(std::string(groupKey(e)) + "_on") >= 0.5f;
                if (on && o.bus[e] < 1e-4) engines = false;
                if (!on && o.bus[e] > 0) engines = false;
            }
            const bool g = o.finite && o.peak <= 0.892 && db(o.rms) > -45 && engines && db(o.prePeak) < 0.0 && db(o.prePeak) > -9.0;
            good += g; worstPeak = std::max(worstPeak, o.peak); worstLoad = std::max(worstLoad, o.load);
            if (!g && bad.empty()) bad = fmt("%s: pre-limiter %.1f dB, rms %.1f dB, peak %.3f, buses %.1e/%.1e/%.1e", p.name.c_str(), db(o.prePeak), db(o.rms), o.peak, o.bus[0], o.bus[1], o.bus[2]);
            zcr.push_back(centroid(o.L));
            std::printf("        %-24s pre-limiter %5.1f dB  rms %6.1f dB  peak %.3f  cpu %4.1f %%  brightness %6.0f Hz\n", p.name.c_str(), db(o.prePeak), db(o.rms), o.peak, 100 * o.load, zcr.back());
        }
        result("factory global presets: level, gain staging, right engines", good == n[0], bad.empty() ? fmt("%d / %d, worst peak %.3f, worst CPU %.1f %%", good, n[0], worstPeak, 100 * worstLoad) : bad);
        std::sort(zcr.begin(), zcr.end());
        result("factory presets cover a wide timbral range", zcr.back() / std::max(1.0, zcr.front()) > 3.0, fmt("brightness %.0f .. %.0f Hz", zcr.front(), zcr.back()));
        // engine presets on top of Init: the engine sounds
        int eg = 0, en = 0; std::string ebad;
        for (const auto& p : factory) {
            if (p.kind == PK_GLOBAL) continue;
            ++en;
            Values v = defaults; for (int e = 0; e < 3; ++e) v[std::string(groupKey(e)) + "_on"] = e == p.kind ? 1.0f : 0.0f;
            v = applyPresetValues(p, v, desc);
            auto s = synthFor(v);
            const Out o = play(*s, 2.5);
            const bool g = o.finite && o.peak <= 0.892 && o.bus[p.kind] > 1e-4;
            eg += g; if (!g && ebad.empty()) ebad = fmt("%s: bus %.1e peak %.3f", p.name.c_str(), o.bus[p.kind], o.peak);
        }
        result("factory engine presets sound on their engine", eg == en, ebad.empty() ? fmt("%d / %d", eg, en) : ebad);
    }

    // ---------------------------------------------------------------- initial conditions
    {
        const Preset& p = factory[3];   // Wooden Rain (generative)
        Values v = applyPresetValues(p, defaults, desc); v["matter_on"] = 0;
        auto s = synthFor(v);
        auto cellsAfter = [&](MatterSynth& x) {
            x.applyInitialConditions(p.seeds, nullptr, true);
            const uint64_t g0 = x.organismE.ca.generation;
            std::vector<float> L(64), R(64);
            while (x.organismE.ca.generation < g0 + 24) x.process(L.data(), R.data(), 64, nullptr, 0);
            return x.organismE.ca.cells;
        };
        const auto a = cellsAfter(*s);
        play(*s, 2.0, {40, 52});                         // other activity in between
        const auto b = cellsAfter(*s);
        result("recalled seeds + initial pattern repeat the evolution", a == b, "ORGANISM cells identical 24 generations after two recalls");
        auto t = synthFor(v); Preset q = p; q.seeds[1] += 1;
        t->applyInitialConditions(q.seeds, nullptr, true);
        const uint64_t g0 = t->organismE.ca.generation; std::vector<float> L(64), R(64);
        while (t->organismE.ca.generation < g0 + 24) t->process(L.data(), R.data(), 64, nullptr, 0);
        result("…and a different seed gives a different evolution", t->organismE.ca.cells != a, "");
        uint8_t pattern[256] {}; for (int i = 0; i < 256; ++i) pattern[i] = (i * 7 % 5 == 0) ? 1 : 0;
        t->applyInitialConditions(q.seeds, pattern, false);
        bool same = true; for (int i = 0; i < 256; ++i) same &= t->organismE.ca.cells[(size_t) i] == pattern[i];
        result("a stored cell pattern is restored exactly", same, "");
    }

    // ---------------------------------------------------------------- Random State
    StateGenerator gen(desc);
    GenScope all;
    {
        int ok = 0; std::string why; Values first; std::set<std::string> distinctMaterials;
        double minDist = 1e9; Values prev = defaults;
        std::vector<double> damp, rel;
        for (uint64_t sd = 1; sd <= 500; ++sd) {
            const Values v = gen.randomState(defaults, all, sd);
            std::string w; if (gen.satisfiesConstraints(v, &w)) ++ok; else if (why.empty()) why = fmt("seed %llu: %s", (unsigned long long) sd, w.c_str());
            if (sd > 1) minDist = std::min(minDist, gen.distance(v, prev, all));
            prev = v; damp.push_back(v.at("matter_damping")); rel.push_back(v.at("matter_release"));
        }
        result("500 random states satisfy every constraint", ok == 500, why.empty() ? "chaos/feedback, routing, behaviour targets, ORGANISM alive, physical limits" : why);
        result("random states are varied", minDist > 0.1, fmt("smallest distance between consecutive states %.3f", minDist));
        double md = 0, mr = 0; for (size_t i = 0; i < damp.size(); ++i) { md += damp[i]; mr += rel[i]; } md /= damp.size(); mr /= rel.size();
        double c = 0, vd = 0, vr = 0; for (size_t i = 0; i < damp.size(); ++i) { c += (damp[i] - md) * (rel[i] - mr); vd += (damp[i] - md) * (damp[i] - md); vr += (rel[i] - mr) * (rel[i] - mr); }
        const double corr = c / std::sqrt(vd * vr);
        result("parameters are related, not independent (MATTER damping vs release)", corr < -0.3, fmt("correlation %.2f (low damping -> long release)", corr));
        const Values a1 = gen.randomState(defaults, all, 4242), a2 = gen.randomState(defaults, all, 4242);
        result("same seed -> same state (repeatable)", a1 == a2, "seed 4242 twice");
        Values start = defaults; start["matter_volume"] = 0.33f; start["organism_mode_0_gen_1_play"] = 1; start["organism_clock_0_sync_1_free"] = 0; start["morph_morph_position"] = 2.2f;
        const Values r = gen.randomState(start, all, 99);
        bool kept = true; for (const auto& d : desc) if (d.group == G_OUTPUT || d.group == G_MORPH) kept &= r.at(d.key) == start.at(d.key);
        result("player-owned settings are never randomised", kept && r.at("organism_mode_0_gen_1_play") == 1 && r.at("organism_clock_0_sync_1_free") == 0,
               "volumes / pans / mutes, morph, ORGANISM GENERATIVE/PLAY and SYNC/FREE");
        GenScope onlyEntropy; for (bool& b : onlyEntropy.group) b = false; onlyEntropy.group[G_ENTROPY] = true;
        const Values e = gen.randomState(start, onlyEntropy, 5);
        int changed = 0, outside = 0; for (const auto& d : desc) if (e.at(d.key) != start.at(d.key)) { ++changed; outside += d.group != G_ENTROPY; }
        result("scope / FREEZE: only the selected systems change", changed > 5 && outside == 0, fmt("%d ENTROPY parameters changed, %d outside", changed, outside));
        // sound check of random states
        int good = 0, alive = 0, gen_ = 0; double worstPeak = 0, worstLoad = 0; std::string bad;
        for (uint64_t sd = 1; sd <= 40; ++sd) {
            const Values v = gen.randomState(defaults, all, sd * 7919);
            auto s = synthFor(v);
            const Out o = play(*s, 2.0);
            const bool g = o.finite && o.peak <= 0.892 && db(o.rms) > -50;
            good += g; worstPeak = std::max(worstPeak, o.peak); worstLoad = std::max(worstLoad, o.load);
            if (!g && bad.empty()) bad = fmt("seed %llu: rms %.1f dB peak %.3f finite %d", (unsigned long long) (sd * 7919), db(o.rms), o.peak, (int) o.finite);
            if (v.at("organism_mode_0_gen_1_play") < 0.5f) { ++gen_; alive += o.organismEvents > 0; }
        }
        result("40 random states: audible, finite, never clipping", good == 40, bad.empty() ? fmt("worst peak %.3f, worst CPU %.1f %%", worstPeak, 100 * worstLoad) : bad);
        result("random ORGANISM states are alive (events)", alive == gen_, fmt("%d / %d generate events", alive, gen_));
    }

    // ---------------------------------------------------------------- Mutation
    {
        const Values base = gen.randomState(defaults, all, 77);
        result("MUTATE intensity 0 changes nothing", gen.mutate(base, all, 0.0f, 5) == base, "");
        double d[5] {}; const float I[5] = {0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
        for (int k = 0; k < 5; ++k) { for (uint64_t sd = 1; sd <= 60; ++sd) d[k] += gen.distance(base, gen.mutate(base, all, I[k], sd), all); d[k] /= 60; }
        double rnd = 0; for (uint64_t sd = 1; sd <= 60; ++sd) rnd += gen.distance(base, gen.randomState(base, all, sd), all); rnd /= 60;
        const bool mono = d[0] < d[1] && d[1] < d[2] && d[2] < d[3] && d[3] < d[4];
        result("mutation distance grows with intensity", mono, fmt("%.3f %.3f %.3f %.3f %.3f (10..100 %%)", d[0], d[1], d[2], d[3], d[4]));
        result("mutation keeps the character (vs. a new random state)", d[1] < rnd / 3 && d[4] < rnd, fmt("25 %%: %.3f, 100 %%: %.3f, random: %.3f", d[1], d[4], rnd));
        int ok = 0; for (uint64_t sd = 1; sd <= 300; ++sd) ok += gen.satisfiesConstraints(gen.mutate(base, all, 1.0f, sd));
        result("mutated states satisfy every constraint", ok == 300, fmt("%d / 300 at 100 %%", ok));
        result("same seed -> same mutation", gen.mutate(base, all, 0.5f, 31) == gen.mutate(base, all, 0.5f, 31), "");
        // a chain of mutations drifts gradually
        Values x = base; double maxStep = 0;
        for (int i = 0; i < 20; ++i) { Values y = gen.mutate(x, all, 0.2f, 1000 + (uint64_t) i); maxStep = std::max(maxStep, gen.distance(x, y, all)); x = y; }
        result("a chain of small mutations drifts in small steps", maxStep < rnd / 3, fmt("largest step %.3f after 20 mutations, total drift %.3f", maxStep, gen.distance(base, x, all)));
    }

    // ---------------------------------------------------------------- history
    {
        StateHistory h; Values a = defaults, b = defaults, c = defaults; b["matter_morph"] = 0.5f; c["matter_morph"] = 0.9f;
        h.push("INIT", a); h.push("RANDOM", b, 11); h.push("MUTATE", c, 12);
        const auto* u1 = h.undo(); const auto* u2 = h.undo(); const bool noMore = h.undo() == nullptr;
        const auto* r1 = h.redo();
        bool ok = u1 && u1->label == "RANDOM" && u2 && u2->label == "INIT" && noMore && r1 && r1->values == b && h.canRedo();
        h.push("BRANCH", a); ok &= !h.canRedo() && h.list().size() == 3 && h.list().back().label == "BRANCH";
        for (int i = 0; i < 100; ++i) h.push("X", a, (uint64_t) i);
        ok &= h.list().size() == StateHistory::kCapacity && h.list().back().seed == 99;
        result("history: undo, redo, branch, capacity 64", ok, "");
    }
    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    if (gTsv) std::fclose(gTsv);
    return gFail ? 1 : 0;
}
