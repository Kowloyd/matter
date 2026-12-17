// MATTER — STATE RECORDING test suite (Phase 7).
// Proves that the recorder captures the behaviour of the system, not only knob positions:
// bit-exact playback independent of host block size, from clean and from mid-performance
// starts, CPU-governor decisions, single-engine playback beside live engines, loop, pause,
// capture/recall, freeze, JSON export, and that the audio thread never allocates.
#include "TestConfig.h"
#include "../Source/Recording/StateRecorder.h"
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <vector>
#include <string>
#include <functional>
#include <memory>
#include <chrono>
#include <new>

using namespace matter;

// ---- allocation counter (counts only while gCount is set: inside process()) -------------
static std::atomic<bool> gCount {false};
static std::atomic<long> gAllocs {0};
void* operator new(size_t n) { if (gCount.load(std::memory_order_relaxed)) gAllocs.fetch_add(1); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](size_t n) { if (gCount.load(std::memory_order_relaxed)) gAllocs.fetch_add(1); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }

static FILE* gTsv = nullptr;
static int gPass = 0, gFail = 0;
static void result(const std::string& test, bool pass, const std::string& detail) {
    (pass ? gPass : gFail)++;
    std::printf("%s  %-56s %s\n", pass ? "PASS" : "FAIL", test.c_str(), detail.c_str());
    if (gTsv) std::fprintf(gTsv, "P7\t%s\t%s\t%s\n", test.c_str(), pass ? "PASS" : "FAIL", detail.c_str());
    std::fflush(stdout);
}
static std::string fmt(const char* f, ...) { char b[700]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a); return b; }

static const float SR = 48000.0f;
static const int kMaxBlock = 2048;

// ---- a host: synth + recorder, a timeline of outputs indexed by the synth's sample clock --
struct Host {
    std::unique_ptr<MatterSynth> s = std::make_unique<MatterSynth>();
    StateRecorder rec;
    std::vector<float> out, bus[3];       // index = synth clock
    std::vector<MidiEvent> pending;       // live MIDI for the next block (offsets in samples)
    double hostTime = 0;                  // host seconds (runs on through pauses)
    bool transport = false; double bpm = 120;
    Rng blockRng {11};
    std::function<void(Host&)> automation;
    long processAllocs = 0;

    explicit Host(uint64_t seed = 5) {
        s->prepare(SR, kMaxBlock); s->setSeed(seed); s->reset();
        s->managedParams = true;          // like the plugin: the host writes base values, the core morphs per frame
        rec.prepare(*s, SR, kMaxBlock);
    }
    void rich() {   // everything interacting
        s->organismE.playMode = 1;
        s->globalMath.depth = 0.7f; s->globalMath.influence = 0.5f;
        s->behaviour.on = 1; s->behaviour.type = BH_COLLISION;
        for (int r = 0; r < kNumRoutes; ++r) { s->interaction.mod[r].on = 1; s->interaction.ev[r].on = 1; s->interaction.audio[r].on = 1; }
        s->matterE.excitation = FRICTION;
    }
    void note(int note, float vel, int offset = 0, bool on = true) {
        MidiEvent m; m.sampleOffset = offset; m.type = on ? MidiType::NoteOn : MidiType::NoteOff; m.channel = 0; m.note = (uint8_t) note; m.value = on ? vel : 0;
        pending.push_back(m);
    }
    // block: >0 fixed size, 0 = random 1..1500
    void run(double seconds, int block = 256) {
        const long total = (long) (seconds * SR);
        std::vector<float> L(kMaxBlock), R(kMaxBlock);
        for (long done = 0; done < total;) {
            int n = block > 0 ? block : 1 + (int) blockRng.below(1500);
            n = (int) std::min<long>(n, total - done);
            if (transport) s->setTransport(bpm, ppq, true);
            if (automation) automation(*this);
            std::vector<MidiEvent> ev; ev.swap(pending);
            for (auto& m : ev) m.sampleOffset = std::min(m.sampleOffset, n - 1);
            const uint64_t c0 = s->sampleClock();
            gAllocs.store(0); gCount.store(true);
            s->process(L.data(), R.data(), n, ev.data(), (int) ev.size());
            gCount.store(false); processAllocs += gAllocs.load();
            const uint64_t c1 = s->sampleClock();
            if (c1 > c0) {
                if (out.size() < c1) { out.resize(c1); for (auto& b : bus) b.resize(c1); }
                for (uint64_t i = 0; i < c1 - c0; ++i) {
                    out[c0 + i] = L[i];
                    for (int k = 0; k < 3; ++k) bus[k][c0 + i] = s->engineBusL(k)[i] + s->engineBusR(k)[i];
                }
            }
            if (transport) ppq += n / SR * bpm / 60.0;
            hostTime += n / SR; done += n;
            rec.drain();
        }
    }
    double ppq = 0;
    void settle() { for (int i = 0; i < 50 && !(rec.currentState() == REC_READY); ++i) rec.drain(); }
};

static double rms(const std::vector<float>& x, uint64_t a, uint64_t n) { double s = 0; for (uint64_t i = a; i < a + n; ++i) s += (double) x[i] * x[i]; return std::sqrt(s / (double) std::max<uint64_t>(1, n)); }
// first index where the two ranges differ (n if identical)
static uint64_t firstDiff(const std::vector<float>& x, uint64_t a, const std::vector<float>& y, uint64_t b, uint64_t n) {
    for (uint64_t i = 0; i < n; ++i) if (x[a + i] != y[b + i]) return i;
    return n;
}
static double diffRatio(const std::vector<float>& x, uint64_t a, const std::vector<float>& y, uint64_t b, uint64_t n) {
    double num = 0, den = 0;
    for (uint64_t i = 0; i < n; ++i) { const double d = x[a + i] - y[b + i]; num += d * d; den += (double) x[a + i] * x[a + i] + (double) y[b + i] * y[b + i]; }
    return std::sqrt(num / (den + 1e-30));
}

// a performance: chords, a melody, parameter automation (engine base values + global + mixer)
static void perform(Host& h, double seconds, int block = 256, int seedNotes = 0) {
    const int steps = (int) (seconds / 0.25);
    for (int i = 0; i < steps; ++i) {
        const int k = i + seedNotes;
        if (k % 4 == 0) { h.note(40 + (k * 7) % 12, 0.8f); h.note(47 + (k * 5) % 12, 0.6f); }
        h.note(60 + (k * 3) % 14, 0.5f + 0.05f * (k % 7));
        if (k % 3 == 2) h.note(60 + ((k - 2) * 3) % 14, 0, 0, false);
        h.run(0.25, block);
    }
}
static void automate(Host& h) {
    h.automation = [](Host& x) {
        auto& s = *x.s;
        const double t = x.hostTime;
        // engine parameters through the host's base values (as the plugin does)
        for (int i : {1, 3, 30, 45}) {
            if (i >= s.engineParamCount()) continue;
            const auto& p = s.engineParam(i);
            if (p.discrete) continue;
            s.setBase(i, p.minV + (p.maxV - p.minV) * (float) (0.5 + 0.4 * std::sin(t * (0.7 + i * 0.05))));
        }
        // global parameters (written directly, as the plugin does; not while playback owns them)
        if (!s.recorder->engineControlledByPlayback(3)) {
            s.interaction.mod[0].amount = (float) (0.5 + 0.5 * std::sin(t * 1.3));
            s.globalMath.depth = (float) (0.5 + 0.3 * std::sin(t * 0.9));
            s.morph.position = (float) (1.5 + 1.5 * std::sin(t * 0.4));
            s.masterGain = (float) (0.75 + 0.05 * std::sin(t * 2.1));
        }
        for (int e = 0; e < 3; ++e) if (!s.recorder->engineControlledByPlayback(e)) s.slots[e].volume = (float) (0.8 + 0.15 * std::sin(t * (1.1 + e)));
    };
}
static void captureScenes(Host& h) {   // morph scenes so the morph position matters
    auto& s = *h.s;
    for (int sc = 0; sc < 4; ++sc) {
        for (int i = 0; i < s.engineParamCount(); ++i) {
            const auto& p = s.engineParam(i);
            if (!p.discrete) s.setBase(i, p.minV + (p.maxV - p.minV) * (0.2f + 0.2f * (float) ((i * 7 + sc * 3) % 4)));
        }
        s.requestCapture(sc); h.run(64 / SR * 2, 64);
    }
    s.morph.amount = 1.0f;
}


int main(int argc, char** argv) {
    if (argc > 1) gTsv = std::fopen(argv[1], "w");
    std::printf("MATTER  Phase 7 — STATE RECORDING\n\n");

    // ================================================================== 1. EXACT, clean start, all engines
    {
        Host h; h.rich(); captureScenes(h); automate(h); h.transport = true;
        h.s->setSeed(5); h.s->reset();               // clean start (scenes stay)
        h.rec.record();                               // ALL
        perform(h, 4.0, 256);
        h.rec.stop(); h.run(0.25); h.settle();
        const auto& R = h.rec.recording();
        const uint64_t a = h.rec.recordingStartSample(), n = R.length;
        result("recording finalised (READY)", h.rec.currentState() == REC_READY,
               fmt("%.3f s, %zu input records, %zu routed-audio frames, %zu observations", n / SR, R.events.size(), R.audio.size(), R.obs.size()));
        h.rec.play(PlayMode::Exact); h.run(n / SR + 0.3, 0);      // random host blocks 1..1500
        const uint64_t b = h.rec.playbackStartSample();
        const uint64_t d = firstDiff(h.out, a, h.out, b, n);
        result("EXACT playback is bit-identical (random host blocks)", d == n && rms(h.out, a, n) > 1e-3,
               fmt("first difference at %llu of %llu samples, rms %.4f", (unsigned long long) d, (unsigned long long) n, rms(h.out, a, n)));
        bool busesOk = true; for (int k = 0; k < 3; ++k) busesOk &= firstDiff(h.bus[k], a, h.bus[k], b, n) == n;
        result("EXACT: every engine bus bit-identical", busesOk, "MATTER, ORGANISM, ENTROPY");
        result("playback ended by itself (READY, not looping)", h.rec.currentState() == REC_READY, "");
        // second EXACT playback at block 64: identical again
        h.rec.play(PlayMode::Exact); h.run(n / SR + 0.1, 64);
        const uint64_t b2 = h.rec.playbackStartSample();
        result("EXACT playback repeatable (block 64)", firstDiff(h.out, a, h.out, b2, n) == n, "");
        // REGENERATE from a clean start: same system, regenerated rather than replayed
        h.rec.play(PlayMode::Regenerate); h.run(n / SR + 0.1, 512);
        const uint64_t b3 = h.rec.playbackStartSample();
        const double dr = diffRatio(h.out, a, h.out, b3, n);
        result("REGENERATE from a clean-start recording = original", dr < 1e-3, fmt("difference %.2e; buses first diff %llu/%llu/%llu", dr, (unsigned long long) firstDiff(h.bus[0], a, h.bus[0], b3, n),
                   (unsigned long long) firstDiff(h.bus[1], a, h.bus[1], b3, n), (unsigned long long) firstDiff(h.bus[2], a, h.bus[2], b3, n)));
        // export
        const bool ok = h.rec.exportJson("matter_recording.json");
        std::string cmd = matter_test::python() + " -c \"import json,sys; d=json.load(open('matter_recording.json')); "
                          "ev=d['events']; ob=d['observations']; "
                          "print(len(ev), sum(1 for e in ev if e['type']=='midi' and e['status']=='noteOn'), len(ob), "
                          "len(set(o['organism']['cells'] for o in ob)), sum(1 for e in ev if e['type']=='parameter'))\" > rec_json.txt";
        const int rc = std::system(cmd.c_str());
        long nev = 0, non = 0, nob = 0, ncells = 0, npar = 0;
        if (FILE* f = std::fopen("rec_json.txt", "r")) { if (std::fscanf(f, "%ld %ld %ld %ld %ld", &nev, &non, &nob, &ncells, &npar) != 5) nev = 0; std::fclose(f); }
        long sent = 0; for (const auto& e : R.events) if (e.kind == REC_MIDI && e.midi.type == MidiType::NoteOn) ++sent;
        result("EXPORT: valid JSON, all inputs and observations", ok && rc == 0 && nev == (long) R.events.size() && non == sent && nob == (long) R.obs.size() && ncells > 10,
               fmt("%ld events (%ld note-ons, %ld parameter changes), %ld observations, %ld distinct CA states", nev, non, npar, nob, ncells));
        result("observation rate", std::abs((double) R.obs.size() - n / 512.0) <= 2, fmt("%zu observations / %.2f s = %.1f Hz", R.obs.size(), n / SR, R.obs.size() / (n / SR)));
        result("no records dropped", R.dropped == 0, fmt("%llu", (unsigned long long) R.dropped));
        result("audio thread allocates nothing (record + 3 playbacks)", h.processAllocs == 0, fmt("%ld allocations inside process()", h.processAllocs));
        long perSec = (long) (R.events.size() / (n / SR));
        result("recording data rate", true, fmt("%ld input records/s, %.1f kB/s inputs + %.1f kB/s routed audio + %.1f kB/s observations", perSec,
               perSec * sizeof(Rec) / 1024.0, R.audio.size() * sizeof(AudioRec) / (n / SR) / 1024.0, R.obs.size() * sizeof(Obs) / (n / SR) / 1024.0));
    }

    // ================================================================== 2. mid-performance start
    {
        Host h; h.rich(); automate(h); h.transport = true;
        perform(h, 2.0, 256);                          // the system is already alive
        h.rec.record();
        perform(h, 3.0, 256, 8);
        h.rec.stop(); h.run(0.1); h.settle();
        const uint64_t a = h.rec.recordingStartSample(), n = h.rec.recording().length;
        h.rec.play(PlayMode::Exact); h.run(n / SR + 0.2, 0);
        const uint64_t b = h.rec.playbackStartSample();
        const uint64_t d = firstDiff(h.out, a, h.out, b, n);
        result("mid-performance start: EXACT bit-identical", d == n, fmt("first difference at %llu of %llu", (unsigned long long) d, (unsigned long long) n));
        h.rec.play(PlayMode::Regenerate); h.run(n / SR + 0.2, 256);
        const uint64_t c = h.rec.playbackStartSample();
        const double dr = diffRatio(h.out, a, h.out, c, n);
        const double r = rms(h.out, c, n);
        result("mid-performance start: REGENERATE re-creates, not replays", dr > 0.1 && r > 1e-3, fmt("difference %.2f, rms %.4f (original %.4f)", dr, r, rms(h.out, a, n)));
        h.rec.play(PlayMode::Regenerate); h.run(n / SR + 0.2, 0);
        const uint64_t c2 = h.rec.playbackStartSample();
        result("REGENERATE is itself deterministic (other block sizes)", firstDiff(h.out, c, h.out, c2, n) == n,
               fmt("first difference %llu; buses %llu/%llu/%llu", (unsigned long long) firstDiff(h.out, c, h.out, c2, n), (unsigned long long) firstDiff(h.bus[0], c, h.bus[0], c2, n),
                   (unsigned long long) firstDiff(h.bus[1], c, h.bus[1], c2, n), (unsigned long long) firstDiff(h.bus[2], c, h.bus[2], c2, n)));
        // REGENERATE starts from a clean state: the voices that were already sounding when the
        // recording began (2 s of playing) are absent; only the recorded notes start
        const auto& o0 = h.rec.recording().obs.front();
        const int origVoices = o0.voices[0] + o0.voices[1] + o0.voices[2];
        h.rec.play(PlayMode::Regenerate); h.run((o0.sample + 64) / SR, 64);
        int regenVoices = 0; for (int e = 0; e < 3; ++e) regenVoices += h.s->slots[(size_t) e].engine->activeVoices();
        h.rec.stop(); h.run(0.05, 64);
        result("REGENERATE starts from silence + recorded seeds", regenVoices < origVoices,
               fmt("%d voices %.0f ms into the regenerated playback vs %d in the original (held notes absent)", regenVoices, 1000.0 * (o0.sample + 64) / SR, origVoices));
    }

    // ================================================================== 3. CPU governor decisions are replayed
    {
        Host h; h.rich();
        h.s->governorEnabled = true; h.s->governorTarget = 1e-6f; h.s->governorRecover = 0;   // forces shedding
        h.rec.record();
        for (int i = 0; i < 12; ++i) { for (int k = 0; k < 6; ++k) h.note(36 + (i * 7 + k * 5) % 40, 0.7f); h.run(0.25, 256); }
        h.rec.stop(); h.run(0.1); h.settle();
        long gov = 0; for (const auto& e : h.rec.recording().events) gov += e.kind == REC_GOV;
        const uint64_t a = h.rec.recordingStartSample(), n = h.rec.recording().length;
        int limitsAfterRec[3]; for (int e = 0; e < 3; ++e) limitsAfterRec[e] = h.s->slots[e].engine->voiceLimit();
        // the live governor keeps running during playback (it simply leaves the played-back engines alone)
        h.s->governorTarget = 0.7f; h.s->governorRecover = 0.45f;
        for (int e = 0; e < 3; ++e) h.s->setUserVoiceLimit(e, kMaxVoices);
        h.rec.play(PlayMode::Exact); h.run(n / SR + 0.2, 0);
        const uint64_t b = h.rec.playbackStartSample();
        const uint64_t d = firstDiff(h.out, a, h.out, b, n);
        int lim[3]; for (int e = 0; e < 3; ++e) lim[e] = h.s->slots[e].engine->voiceLimit();
        result("governor decisions recorded", gov > 0, fmt("%ld voice-limit decisions", gov));
        result("governor: EXACT playback bit-identical", d == n, fmt("first difference at %llu of %llu; limits at end %d/%d/%d (recorded %d/%d/%d)",
               (unsigned long long) d, (unsigned long long) n, lim[0], lim[1], lim[2], limitsAfterRec[0], limitsAfterRec[1], limitsAfterRec[2]));
    }

    // ================================================================== 4. one engine plays back, the others stay live
    {
        Host h; h.rich(); automate(h);
        perform(h, 1.0, 256);
        h.rec.record(2u);                              // ORGANISM only
        perform(h, 3.0, 256, 3);
        h.rec.stop(); h.run(0.1); h.settle();
        const uint64_t a = h.rec.recordingStartSample(), n = h.rec.recording().length;
        h.rec.play(PlayMode::Exact);
        // different live notes during playback: they reach MATTER and ENTROPY but not ORGANISM
        for (int i = 0; i < (int) (n / SR / 0.25) + 1; ++i) { h.note(30 + (i * 11) % 30, 0.9f); h.run(0.25, 0); }
        const uint64_t b = h.rec.playbackStartSample();
        const uint64_t d = firstDiff(h.bus[1], a, h.bus[1], b, n);
        result("single engine (ORGANISM): bus bit-identical", d == n && rms(h.bus[1], a, n) > 1e-4, fmt("first difference at %llu of %llu", (unsigned long long) d, (unsigned long long) n));
        const double other = diffRatio(h.bus[0], a, h.bus[0], b, n);
        result("…while MATTER plays live (different)", other > 0.2, fmt("MATTER difference %.2f", other));
        long recMidi = 0, liveMidiInRecording = 0;
        for (const auto& e : h.rec.recording().events) if (e.kind == REC_MIDI) { ++recMidi; liveMidiInRecording += e.engine != 1; }
        result("single-engine recording holds only that engine's inputs", recMidi > 0 && liveMidiInRecording == 0, fmt("%ld ORGANISM MIDI events, %ld of other engines", recMidi, liveMidiInRecording));
        // REGENERATE for one engine: incoming modulation is live, so it may differ, but it plays
        h.rec.play(PlayMode::Regenerate); h.run(n / SR + 0.1, 256);
        const uint64_t c = h.rec.playbackStartSample();
        result("single engine REGENERATE: plays with live interaction", rms(h.bus[1], c, n) > 1e-4, fmt("rms %.4f, difference to EXACT %.2f", rms(h.bus[1], c, n), diffRatio(h.bus[1], a, h.bus[1], c, n)));
    }

    // ================================================================== 5. loop
    {
        Host h; h.rich();
        h.rec.record();
        perform(h, 1.5, 256);
        h.rec.stop(); h.run(0.1); h.settle();
        const uint64_t a = h.rec.recordingStartSample(), n = h.rec.recording().length;
        h.rec.setLoop(true); h.rec.play(PlayMode::Exact);
        h.run(3.0 * n / SR + 0.05, 0);
        const uint64_t b0 = h.rec.playbackStartSample();          // start of the current (3rd/4th) pass
        const uint64_t p1 = b0 - n * ((b0 - a) / n > 0 ? 1 : 0);
        bool ok = true; int passes = 0;
        for (uint64_t start = b0; start >= n && passes < 3; start -= n, ++passes) {
            if (start + n > h.out.size()) continue;
            ok &= firstDiff(h.out, a, h.out, start, n) == n;
            if (start < a + 2 * n) break;
        }
        (void) p1;
        result("LOOP: every pass bit-identical to the recording", ok && passes >= 1, fmt("%d complete passes checked", passes));
        h.rec.setLoop(false); h.rec.stop(); h.run(0.1);
        result("STOP ends playback", h.rec.currentState() == REC_READY, "");
    }

    // ================================================================== 6. pause
    {
        Host h; h.rich(); automate(h); h.transport = true;
        h.rec.record();
        perform(h, 2.0, 256);
        h.rec.stop(); h.run(0.1); h.settle();
        const uint64_t a = h.rec.recordingStartSample(), n = h.rec.recording().length;
        h.rec.play(PlayMode::Exact); h.run(0.75, 256);
        h.rec.pause(); h.run(0.5, 0);                  // whole system: time stands still
        const bool paused = h.rec.currentState() == REC_PAUSED;
        h.rec.pause(); h.run(n / SR, 0);               // resume
        const uint64_t b = h.rec.playbackStartSample();
        const uint64_t d = firstDiff(h.out, a, h.out, b, n);
        result("PAUSE (all): resumes exactly where it stopped", paused && d == n, fmt("first difference at %llu of %llu", (unsigned long long) d, (unsigned long long) n));

        // single engine: ORGANISM pauses, MATTER and ENTROPY run on
        Host g; g.rich();
        g.rec.record(2u); perform(g, 2.0, 256); g.rec.stop(); g.run(0.1); g.settle();
        const uint64_t a2 = g.rec.recordingStartSample(), n2 = g.rec.recording().length;
        g.rec.play(PlayMode::Exact); g.run(0.75, 256);
        const uint64_t t0 = (g.s->sampleClock() + 63) / 64 * 64;     // commands act at the next control frame
        g.rec.pause(); g.run(0.5, 256);
        const uint64_t t1 = (g.s->sampleClock() + 63) / 64 * 64;
        g.rec.pause(); g.run(0.02, 256);   // resume
        g.run(n2 / SR, 256);
        const uint64_t b2 = g.rec.playbackStartSample();
        // samples of the playback with the paused span cut out
        std::vector<float> joined; for (uint64_t i = b2 - (t1 - t0); i < t0; ++i) joined.push_back(g.bus[1][i]);
        for (uint64_t i = t1; joined.size() < n2; ++i) joined.push_back(g.bus[1][i]);
        double silent = rms(g.bus[1], t0 + 640, (t1 - t0) - 1280);   // the engine's release tail is cut by the pause
        const uint64_t d2 = firstDiff(g.bus[1], a2, joined, 0, n2);
        result("PAUSE (one engine): that engine halts, then continues exactly", d2 == n2 && silent == 0,
               fmt("paused span rms %.2e, first difference at %llu of %llu", silent, (unsigned long long) d2, (unsigned long long) n2));
        result("…the live engines keep playing during the pause", rms(g.bus[0], t0, t1 - t0) + rms(g.bus[2], t0, t1 - t0) > 1e-5, "");
        (void) b2;
    }

    // ================================================================== 7. CAPTURE / RECALL
    {
        Host h; h.rich();
        perform(h, 1.5, 256);
        for (int k = 0; k < 4; ++k) h.note(50 + k * 4, 0.8f);
        h.run(0.1, 256);
        h.rec.capture(1); const uint64_t c0 = h.s->sampleClock(); h.run(1.0, 256);   // captured at the next frame = c0
        h.run(0.7, 0);                                                                  // the system moves on
        h.rec.recall(1); const uint64_t r0 = (h.s->sampleClock() + 63) / 64 * 64; h.run(1.05, 256);   // executes at the next frame boundary
        const uint64_t n = (uint64_t) SR;
        const uint64_t d = firstDiff(h.out, c0, h.out, r0, n);
        result("CAPTURE/RECALL: recalled state continues identically", h.rec.captured(1) && d == n && rms(h.out, c0, n) > 1e-4,
               fmt("first difference at %llu of %llu (cells, fields, chaos, voices, routes)", (unsigned long long) d, (unsigned long long) n));
        result("recall slot without capture is ignored", !h.rec.captured(3), "");
    }

    // ================================================================== 8. FREEZE
    {
        Host h; h.rich();
        h.s->organismE.playMode = 1;
        perform(h, 1.0, 256);
        h.note(48, 0.8f); h.note(55, 0.8f);
        h.run(0.2);
        h.rec.setFreeze(true); h.run(0.05);
        const auto cells0 = h.s->organismE.ca.cells; const float gm0 = h.s->globalMath.out[0]; const float bh0 = h.s->behaviour.phase;
        const uint64_t a = h.s->sampleClock(); h.run(1.0);
        const bool still = cells0 == h.s->organismE.ca.cells && gm0 == h.s->globalMath.out[0] && bh0 == h.s->behaviour.phase;
        const double r = rms(h.out, a, (uint64_t) SR);
        result("FREEZE: generative and mathematical systems hold still", still, "CA cells, Global Mathematics, Behaviour phase unchanged for 1 s");
        result("…while the sound keeps sounding", r > 1e-4, fmt("rms %.4f", r));
        h.rec.setFreeze(false); h.run(1.0);
        result("FREEZE off: evolution resumes", cells0 != h.s->organismE.ca.cells || gm0 != h.s->globalMath.out[0], "");
    }

    // ================================================================== 9. snapshot cost
    {
        Host h; h.rich(); perform(h, 1.0, 256);
        MatterSynth copy; copy.prepare(SR, kMaxBlock);
        const int N = 200;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < N; ++i) copy.copyStateFrom(*h.s, MatterSynth::kAllState);
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / N;
        const double budget = 1e6 * 256 / SR;   // one 256-sample host block
        result("full-state snapshot cost (audio thread, once per RECORD/CAPTURE)", us < 0.5 * budget * matter_test::cpuTolerance(),
               fmt("%.0f us per snapshot incl. effect buffers, %.0f%% of one 256-sample block (once, not per block)", us, 100 * us / budget));
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    if (gTsv) std::fclose(gTsv);
    return gFail ? 1 : 0;
}
