// MATTER — Phase 8 tests: global effects section.
#include "TestConfig.h"
#include "../Source/Recording/StateRecorder.h"
#include <cstdio>
#include <cstdarg>
#include <string>
#include <memory>
#include <chrono>
#include <functional>

using namespace matter;

static int gPass = 0, gFail = 0;
static FILE* gTsv = nullptr;
static void result(const std::string& t, bool pass, const std::string& d) {
    (pass ? gPass : gFail)++;
    std::printf("%s  %-62s %s\n", pass ? "PASS" : "FAIL", t.c_str(), d.c_str());
    if (gTsv) std::fprintf(gTsv, "FX\t%s\t%s\t%s\n", t.c_str(), pass ? "PASS" : "FAIL", d.c_str());
    std::fflush(stdout);
}
static std::string fmt(const char* f, ...) { char b[700]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a); return b; }
static const float SR = 48000.0f;
static double db(double x) { return 20.0 * std::log10(std::max(1e-15, x)); }

// run the effects alone on a generated stereo signal
struct Sig { std::vector<float> L, R; };
static Sig runFx(EffectsProcessor& f, const std::function<float(long, int)>& in, double seconds, int block = 64, double bpm = 120) {
    const long n = (long) (seconds * SR); Sig o; o.L.resize((size_t) n); o.R.resize((size_t) n);
    for (long i = 0; i < n; ++i) { o.L[(size_t) i] = in(i, 0); o.R[(size_t) i] = in(i, 1); }
    for (long p = 0; p < n; p += block) {
        if (p % 64 == 0) f.latch(bpm);
        const int len = (int) std::min<long>(block, n - p);
        f.process(o.L.data() + p, o.R.data() + p, len);
    }
    return o;
}
static double rms(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i]; return std::sqrt(s / (double) (b - a)); }
static std::function<float(long, int)> sine(float f, float amp) { return [=](long i, int) { return amp * std::sin(kTwoPi * f * (float) i / SR); }; }
// power at frequency f (Hann-windowed Goertzel) over [a, b)
static double tone(const std::vector<float>& x, size_t a, size_t b, double f) {
    const size_t N = b - a; double re = 0, im = 0;
    for (size_t i = 0; i < N; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / (N - 1)); const double ph = 2 * M_PI * f * (double) i / SR; re += w * x[a + i] * std::cos(ph); im -= w * x[a + i] * std::sin(ph); }
    return (re * re + im * im) / (N * N * 0.25 * 0.25 * 4);
}
static std::unique_ptr<EffectsProcessor> make() { auto f = std::make_unique<EffectsProcessor>(); f->prepare(SR); return f; }

int main(int argc, char** argv) {
    if (argc > 1) gTsv = std::fopen(argv[1], "w");
    std::printf("MATTER  Phase 8 — EFFECTS\n\n");

    // ---------------------------------------------------------------- bypass
    {
        auto f = make();
        Rng r(1); const auto noise = [&](long, int) { return 0.5f * r.bi(); };
        auto o = runFx(*f, noise, 1.0);
        Rng r2(1); std::vector<float> ref; for (long i = 0; i < (long) SR; ++i) { ref.push_back(0.5f * r2.bi()); r2.bi(); }
        bool same = true; for (size_t i = 0; i < ref.size(); ++i) same &= o.L[i] == ref[i];
        result("all effects OFF: exact bypass", same, "bit-identical");
        f->reverbOn = 1; runFx(*f, sine(440, 0.3f), 0.5); f->reverbOn = 0;
        runFx(*f, [](long, int) { return 0.0f; }, 0.3);            // fade out (20 ms) + tail ignored
        Rng r3(5); const auto n3 = [&](long, int c) { (void) c; return 0.4f * r3.bi(); };
        auto o2 = runFx(*f, n3, 0.2);
        Rng r4(5); bool same2 = true; for (size_t i = 0; i < o2.L.size(); ++i) { const float a = 0.4f * r4.bi(); const float b = 0.4f * r4.bi(); same2 &= o2.L[i] == a && o2.R[i] == b; }
        result("switched ON then OFF: exact bypass again after the cross-fade", same2, "");
    }
    // ---------------------------------------------------------------- multiband filter
    {
        double worst = 0;
        for (float fq : {50.f, 120.f, 250.f, 600.f, 1500.f, 3000.f, 6000.f, 12000.f}) {
            auto f = make(); f->filterOn = 1;
            auto o = runFx(*f, sine(fq, 0.3f), 0.6);
            worst = std::max(worst, std::abs(db(rms(o.L, 14400, 28800) / (0.3 / std::sqrt(2.0)))));
        }
        result("MULTIBAND at 0 dB: flat (LR4 crossovers sum to an all-pass)", worst < 0.15, fmt("max deviation %.3f dB, 50 Hz .. 12 kHz", worst));
        auto measure = [&](float fq) { auto f = make(); f->filterOn = 1; f->filterLow = -24; f->filterHigh = 6; auto o = runFx(*f, sine(fq, 0.2f), 0.6); return db(rms(o.L, 14400, 28800) / (0.2 / std::sqrt(2.0))); };
        const double lo = measure(60), mid = measure(1000), hi = measure(10000);
        result("MULTIBAND band gains (LOW -24 dB, HIGH +6 dB)", lo < -20 && std::abs(mid) < 1.0 && std::abs(hi - 6) < 1.0, fmt("60 Hz %.1f dB, 1 kHz %.2f dB, 10 kHz %.2f dB", lo, mid, hi));
    }
    // ---------------------------------------------------------------- saturation / distortion
    {
        double worst = 0; double thd0 = 0, thd24 = 0;
        for (float d : {0.f, 6.f, 12.f, 18.f, 24.f}) {
            auto f = make(); f->satOn = 1; f->satDrive = d; f->satTone = 0.5f;
            auto o = runFx(*f, sine(220, 0.25f), 2.0);
            worst = std::max(worst, std::abs(db(rms(o.L, 48000, 96000) / (0.25 / std::sqrt(2.0)))));
            const double h1 = tone(o.L, 48000, 96000, 220), h3 = tone(o.L, 48000, 96000, 660);
            if (d == 0) thd0 = std::sqrt(h3 / h1);
            if (d == 24) thd24 = std::sqrt(h3 / h1);
        }
        result("SATURATION: automatic make-up keeps the level (DRIVE 0..24 dB)", worst < 1.5, fmt("largest level change %.2f dB", worst));
        result("SATURATION: drive adds harmonics", thd24 > 10 * thd0 && thd24 > 0.05, fmt("3rd harmonic %.1f %% at 0 dB, %.1f %% at 24 dB", 100 * thd0, 100 * thd24));
        // anti-aliasing: compare with naive tanh on a high tone
        auto f = make(); f->satOn = 1; f->satDrive = 24; f->satTone = 0.5f;
        const float f0 = 4567.0f;
        auto o = runFx(*f, sine(f0, 0.5f), 1.0);
        std::vector<float> naive(o.L.size()); const float drive = std::pow(10.0f, 24 / 20.0f);
        for (size_t i = 0; i < naive.size(); ++i) naive[i] = std::tanh(drive * 0.5f * std::sin(kTwoPi * f0 * (float) i / SR));
        auto aliasRatio = [&](const std::vector<float>& x) {
            double harm = 0; for (int k = 1; k * f0 < SR / 2; ++k) harm += tone(x, 24000, 48000, k * f0);
            double alias = 0; for (double fq = 200; fq < SR / 2 - 200; fq += 97) { bool nearH = false; for (int k = 1; k * f0 < SR / 2; ++k) nearH |= std::abs(fq - k * f0) < 150; if (!nearH) alias += tone(x, 24000, 48000, fq); }
            return alias / harm;
        };
        const double a = aliasRatio(o.L), b = aliasRatio(naive);
        result("SATURATION: anti-aliased (ADAA) vs naive tanh", a < b * 0.5, fmt("alias / harmonic power %.2e vs %.2e (%.1f dB less)", a, b, db(std::sqrt(b / a))));
        double worstD = 0; bool bounded = true;
        for (int m = 0; m < 3; ++m) for (float d : {0.f, 18.f, 36.f}) {
            auto g = make(); g->distOn = 1; g->distMode = (float) m; g->distDrive = d; g->distMix = 1;
            auto x = runFx(*g, sine(220, 0.25f), 2.0);
            worstD = std::max(worstD, std::abs(db(rms(x.L, 48000, 96000) / (0.25 / std::sqrt(2.0)))));
            for (float v : x.L) bounded &= std::isfinite(v) && std::fabs(v) < 4.0f;
        }
        result("DISTORTION (CLIP / FOLD / DIODE): level kept, bounded", worstD < 3.0 && bounded, fmt("largest level change %.2f dB over 3 modes x 3 drives", worstD));
    }
    // ---------------------------------------------------------------- granular
    {
        auto f = make(); f->grainOn = 1; f->grainMix = 1; f->grainPitch = 12; f->grainSize = 0.5f; f->grainDensity = 0.5f; f->grainScatter = 0.1f;
        auto o = runFx(*f, sine(300, 0.3f), 3.0);
        std::vector<float> wet(o.L.size()); for (size_t i = 0; i < wet.size(); ++i) wet[i] = o.L[i] - 0.3f * std::sin(kTwoPi * 300 * (float) i / SR);
        const double at600 = tone(wet, 48000, 144000, 600), at300 = tone(wet, 48000, 144000, 300);
        result("GRANULAR: PITCH +12 moves the grains up an octave", at600 > 10 * at300, fmt("600 Hz / 300 Hz power in the wet signal: %.1f dB", 10 * std::log10(at600 / at300)));
        double worst = 0;
        for (float dn : {0.f, 0.5f, 1.f}) for (float sz : {0.f, 0.5f, 1.f}) {
            auto g = make(); g->grainOn = 1; g->grainMix = 1; g->grainDensity = dn; g->grainSize = sz;
            Rng r(3); auto x = runFx(*g, [&](long, int) { return 0.3f * r.bi(); }, 3.0);
            std::vector<float> w(x.L.size()); Rng r2(3); for (size_t i = 0; i < w.size(); ++i) { w[i] = x.L[i] - 0.3f * r2.bi(); r2.bi(); }
            worst = std::max(worst, db(rms(w, 48000, 144000) / (0.3 / std::sqrt(3.0))));
        }
        result("GRANULAR: overlap normalisation (density x size)", worst < 3.0, fmt("loudest wet level %+.1f dB re input over 9 settings", worst));
    }
    // ---------------------------------------------------------------- delay
    {
        auto f = make(); f->delayOn = 1; f->delayMix = 1; f->delayFeedback = 0; f->delayTime = 0.5f;   // 10 ms * 200^0.5 = 141.4 ms
        auto o = runFx(*f, [](long i, int) { return i == 4800 ? 1.0f : 0.0f; }, 0.5);
        size_t pk = 0; for (size_t i = 4801; i < o.L.size(); ++i) if (std::fabs(o.L[i]) > std::fabs(o.L[pk])) pk = i;
        const double ms = (double) (pk - 4800) / SR * 1000.0;
        result("DELAY: echo at the set time", std::abs(ms - 141.42) < 0.2, fmt("%.2f ms (set 141.42 ms)", ms));
        auto g = make(); g->delayOn = 1; g->delayMix = 1; g->delayFeedback = 0; g->delaySync = 1; g->delayDivision = 5;   // 1/4 at 120 BPM = 500 ms
        auto x = runFx(*g, [](long i, int) { return i == 4800 ? 1.0f : 0.0f; }, 0.8, 64, 120);
        size_t pk2 = 0; for (size_t i = 4801; i < x.L.size(); ++i) if (std::fabs(x.L[i]) > std::fabs(x.L[pk2])) pk2 = i;
        result("DELAY: tempo sync (1/4 at 120 BPM)", std::abs((double) (pk2 - 4800) / SR - 0.5) < 0.001, fmt("%.1f ms", (double) (pk2 - 4800) / SR * 1000));
        auto h = make(); h->delayOn = 1; h->delayMix = 1; h->delayFeedback = 0.95f; h->delayDamp = 0; h->delayTime = 0.2f; h->delayPingPong = 1;
        Rng r(9); double peak = 0; bool fin = true;
        auto y = runFx(*h, [&](long i, int) { return i < (long) (2 * SR) ? 0.9f * r.bi() : 0.0f; }, 20.0);
        for (float v : y.L) { peak = std::max(peak, (double) std::fabs(v)); fin &= std::isfinite(v); }
        for (float v : y.R) { peak = std::max(peak, (double) std::fabs(v)); fin &= std::isfinite(v); }
        result("DELAY: maximum feedback cannot run away", fin && peak < 3.0, fmt("loud noise for 2 s, peak over 20 s %.2f (feedback 0.95, ping-pong)", peak));
    }
    // ---------------------------------------------------------------- reverb
    {
        bool ok = true; std::string detail;
        for (float dec : {0.25f, 0.5f, 0.75f}) {
            auto f = make(); f->reverbOn = 1; f->reverbMix = 1; f->reverbDecay = dec; f->reverbDamp = 0; f->reverbPredelay = 0; f->reverbMod = 0;
            const float rt = 0.3f * std::pow(20.0f / 0.3f, dec);
            Rng r(4); auto o = runFx(*f, [&](long i, int) { return i < 4800 ? 0.5f * r.bi() : 0.0f; }, rt * 1.2 + 0.5);
            // energy decay: time for the smoothed energy to fall by 30 dB after the burst, x2 = RT60
            std::vector<double> e; const size_t win = 960;
            for (size_t a = 4800; a + win < o.L.size(); a += win) { double s = 0; for (size_t i = a; i < a + win; ++i) s += o.L[i] * o.L[i] + o.R[i] * o.R[i]; e.push_back(s); }
            size_t start = 0; for (size_t i = 0; i < 10 && i < e.size(); ++i) if (e[i] > e[start]) start = i;
            size_t t30 = e.size(); for (size_t i = start; i < e.size(); ++i) if (10 * std::log10(e[i] / e[start]) < -30) { t30 = i; break; }
            const double measured = 2.0 * (double) (t30 - start) * win / SR;
            ok &= std::abs(measured / rt - 1.0) < 0.1;
            detail += fmt("%.2f s->%.2f s  ", rt, measured);
        }
        result("REVERB: decay time follows DECAY (RT60)", ok, detail);
        auto f = make(); f->reverbOn = 1; f->reverbMix = 1; f->reverbDecay = 1; f->reverbDamp = 0; f->reverbMod = 1; f->reverbSize = 1;
        Rng r(2); double peak = 0; bool fin = true;
        auto o = runFx(*f, [&](long i, int) { return i < (long) SR ? 0.9f * r.bi() : 0.0f; }, 12.0);
        for (size_t i = 0; i < o.L.size(); ++i) { peak = std::max(peak, (double) std::max(std::fabs(o.L[i]), std::fabs(o.R[i]))); fin &= std::isfinite(o.L[i]); }
        double c = 0, a = 0, b = 0; for (size_t i = 60000; i < 200000; ++i) { c += o.L[i] * o.R[i]; a += o.L[i] * o.L[i]; b += o.R[i] * o.R[i]; }
        result("REVERB: 20 s decay, full size and modulation: stable", fin && peak < 3.0, fmt("peak %.2f", peak));
        result("REVERB: stereo (decorrelated outputs)", std::abs(c / std::sqrt(a * b)) < 0.5, fmt("L/R correlation %.2f", c / std::sqrt(a * b)));
    }
    // ---------------------------------------------------------------- stereo
    {
        Rng r(6); auto stereoNoise = [&](long, int) { return 0.4f * r.bi(); };
        auto f = make(); f->stereoOn = 1; f->stereoWidth = 0;
        auto o = runFx(*f, stereoNoise, 0.5);
        double d = 0; for (size_t i = 12000; i < o.L.size(); ++i) d = std::max(d, (double) std::fabs(o.L[i] - o.R[i]));
        result("STEREO: WIDTH 0 = mono", d < 1e-5, fmt("max |L-R| %.1e", d));
        auto side = [&](float w, float bass, float fq) {
            auto g = make(); g->stereoOn = 1; g->stereoWidth = w; g->stereoBassMono = bass;
            auto x = runFx(*g, [&](long i, int c) { return (c ? -0.3f : 0.3f) * std::sin(kTwoPi * fq * (float) i / SR); }, 0.6);
            std::vector<float> s(x.L.size()); for (size_t i = 0; i < s.size(); ++i) s[i] = 0.5f * (x.L[i] - x.R[i]);
            return rms(s, 14400, 28800) / (0.3 / std::sqrt(2.0));
        };
        result("STEREO: WIDTH 2 doubles the side signal", std::abs(db(side(2, 0, 1000)) - 6.02) < 0.3, fmt("%+.2f dB", db(side(2, 0, 1000))));
        result("STEREO: BASS MONO removes low side content", db(side(1, 1, 50)) < -12 && std::abs(db(side(1, 1, 3000))) < 1, fmt("side at 50 Hz %.1f dB, at 3 kHz %.2f dB", db(side(1, 1, 50)), db(side(1, 1, 3000))));
    }
    // ---------------------------------------------------------------- protection
    {
        auto f = make(); f->delayOn = 1; f->reverbOn = 1; f->satOn = 1;
        auto o = runFx(*f, [](long i, int) { return i == 1000 ? std::numeric_limits<float>::quiet_NaN() : 0.1f * std::sin((float) i * 0.05f); }, 0.5);
        bool fin = true; for (size_t i = 1001; i < o.L.size(); ++i) fin &= std::isfinite(o.L[i]) && std::isfinite(o.R[i]);
        result("PROTECTION: a non-finite input clears the effects, output stays finite", fin && f->protections >= 1, fmt("%llu protection events", (unsigned long long) f->protections));
    }
    // ---------------------------------------------------------------- in the instrument
    auto allOn = [](MatterSynth& s) {
        auto& e = s.effects;
        e.filterOn = e.satOn = e.distOn = e.grainOn = e.delayOn = e.reverbOn = e.stereoOn = 1;
        e.filterLow = 3; e.filterHigh = -3; e.distMix = 0.3f; e.grainMix = 0.3f; e.delaySync = 1; e.delayMix = 0.3f; e.reverbMix = 0.3f; e.stereoWidth = 1.4f; e.stereoHaas = 0.2f; e.stereoBassMono = 0.4f;
    };
    auto render = [&](MatterSynth& s, double sec, int blockMode, uint64_t rs = 3) {
        std::vector<float> out; std::vector<float> L(2048), R(2048); Rng br(rs); long pos = 0; const long total = (long) (sec * SR); double ppq = 0;
        while (pos < total) {
            int n = blockMode > 0 ? blockMode : 1 + (int) br.below(1500); n = (int) std::min<long>(n, total - pos);
            std::vector<MidiEvent> ev;
            for (long t : {0L, 30001L, 96000L}) if (t >= pos && t < pos + n) { MidiEvent m; m.sampleOffset = (int) (t - pos); m.type = MidiType::NoteOn; m.note = (uint8_t) (45 + t % 7); m.value = 0.8f; ev.push_back(m); }
            s.setTransport(120, ppq, true);
            s.process(L.data(), R.data(), n, ev.data(), (int) ev.size()); ppq += n / SR * 2.0;
            for (int i = 0; i < n; ++i) out.push_back(L[(size_t) i]);
            pos += n;
        }
        return out;
    };
    {
        auto a = std::make_unique<MatterSynth>(), b = std::make_unique<MatterSynth>();
        for (auto* s : {a.get(), b.get()}) { s->prepare(SR, 2048); s->setSeed(7); s->reset(); allOn(*s); }
        const auto x = render(*a, 3.0, 256), y = render(*b, 3.0, 0);
        size_t d = x.size(); for (size_t i = 0; i < x.size(); ++i) if (x[i] != y[i]) { d = i; break; }
        result("all effects on: output independent of the host block size", d == x.size(), fmt("first difference at %zu of %zu", d, x.size()));
        // state recorder EXACT playback with all effects
        auto s = std::make_unique<MatterSynth>(); s->prepare(SR, 2048); s->setSeed(7); s->reset(); allOn(*s);
        StateRecorder rec; rec.prepare(*s, SR, 2048);
        std::vector<float> L(256), R(256), live, played;
        rec.record();
        for (int b2 = 0; b2 < 600; ++b2) {
            std::vector<MidiEvent> ev; if (b2 % 75 == 0) { MidiEvent m; m.type = MidiType::NoteOn; m.note = (uint8_t) (48 + b2 / 75); m.value = 0.8f; ev.push_back(m); }
            if (b2 == 300) s->effects.reverbDecay = 0.9f;
            s->process(L.data(), R.data(), 256, ev.data(), (int) ev.size()); live.insert(live.end(), L.begin(), L.end()); rec.drain();
        }
        const uint64_t a0 = rec.recordingStartSample();
        rec.stop(); s->process(L.data(), R.data(), 256, nullptr, 0); live.insert(live.end(), L.begin(), L.end());
        for (int i = 0; i < 20 && rec.currentState() != REC_READY; ++i) rec.drain();
        const uint64_t n = rec.recording().length;
        s->effects.reverbDecay = 0.1f; s->effects.delayFeedback = 0.9f;   // live knobs move: playback must not care
        const uint64_t c0 = s->sampleClock();
        rec.play(PlayMode::Exact);
        for (int b2 = 0; b2 < 640; ++b2) { s->process(L.data(), R.data(), 256, nullptr, 0); played.insert(played.end(), L.begin(), L.end()); }
        const uint64_t p0 = rec.playbackStartSample() - c0;
        uint64_t d2 = n; for (uint64_t i = 0; i < n; ++i) if (live[a0 + i] != played[p0 + i]) { d2 = i; break; }
        result("state recorder: EXACT playback including all effects", d2 == n, fmt("first difference at %llu of %llu", (unsigned long long) d2, (unsigned long long) n));
    }
    {   // CPU: all seven effects at once
        auto f = make(); f->filterOn = f->satOn = f->distOn = f->grainOn = f->delayOn = f->reverbOn = f->stereoOn = 1; f->grainDensity = 1; f->grainSize = 1;
        std::vector<float> L(64), R(64); Rng r(1);
        const auto t0 = std::chrono::steady_clock::now();
        const int blocks = (int) (10 * SR / 64);
        for (int b = 0; b < blocks; ++b) { f->latch(120); for (int i = 0; i < 64; ++i) { L[i] = 0.3f * r.bi(); R[i] = 0.3f * r.bi(); } f->process(L.data(), R.data(), 64); }
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        result("CPU: all seven effects (densest granular)", sec / 10.0 < 0.15 * matter_test::cpuTolerance(), fmt("%.1f %% of one core at 48 kHz", 100 * sec / 10.0));
    }
    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    if (gTsv) std::fclose(gTsv);
    return gFail ? 1 : 0;
}
