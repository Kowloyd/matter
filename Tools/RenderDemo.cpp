// MATTER — offline audio demo: factory presets played through the DSP core (no plug-in host).
// Each section renders a preset with a short phrase plus its tail; sections are cross-faded.
// Output: 48 kHz stereo 24-bit WAV.  Usage: RenderDemo out.wav
#include "../Source/Presets/FactoryPresets.h"
#include "../Source/Presets/SynthState.h"
#include <cstdio>
#include <vector>
#include <string>
#include <memory>
#include <cmath>

using namespace matter;
static const float SR = 48000.0f;

struct Note { double t, dur; int note; float vel; };
struct Section {
    const char* preset; double length;                 // seconds of phrase (tail added)
    std::vector<Note> notes;
    std::vector<std::pair<const char*, float>> extra;            // effect / parameter tweaks
    double bpm = 100;
};

static std::vector<Note> chord(double t, double dur, std::initializer_list<int> ns, float vel = 0.75f) { std::vector<Note> v; for (int n : ns) v.push_back({t, dur, n, vel}); return v; }
static void add(std::vector<Note>& a, const std::vector<Note>& b) { a.insert(a.end(), b.begin(), b.end()); }

int main(int argc, char** argv) {
    const char* out = argc > 1 ? argv[1] : "matter_demo.wav";
    static MatterSynth probe; const auto desc = describeParameters(probe); const Values defaults = defaultValues(desc);
    const auto presets = factoryPresets();
    auto find = [&](const char* n) -> const Preset* { for (auto& p : presets) if (p.name == n) return &p; return nullptr; };

    std::vector<Section> S;
    {   // 1. Bronze Bells — a slow pentatonic line over a low bell
        Section s {"Bronze Bells", 13, {}, {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.28f}, {"fx_reverb_decay", 0.6f}, {"fx_reverb_size", 0.8f}}};
        const int mel[] = {72, 76, 79, 81, 84, 81, 79, 76, 74, 79};
        add(s.notes, chord(0.0, 4.0, {48}, 0.7f));
        for (int i = 0; i < 10; ++i) s.notes.push_back({0.6 + i * 1.05, 0.9, mel[i], 0.55f + 0.04f * (i % 3)});
        add(s.notes, chord(7.0, 4.0, {43}, 0.65f));
        S.push_back(s);
    }
    {   // 2. Glass Harmonica — bowed chords
        Section s {"Glass Harmonica", 12, {}, {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.3f}, {"fx_reverb_decay", 0.65f}}};
        add(s.notes, chord(0.0, 5.5, {60, 64, 67}, 0.6f)); add(s.notes, chord(5.8, 5.5, {57, 62, 65}, 0.6f));
        S.push_back(s);
    }
    {   // 3. Wooden Rain — a held chord, ORGANISM rains strikes on it
        Section s {"Wooden Rain", 13, {}, {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.2f}, {"fx_stereo_on", 1}, {"fx_stereo_width", 1.4f}, {"fx_filter_on", 1}, {"fx_filter_low", -6}, {"fx_filter_lowXover", 80}}};
        add(s.notes, chord(0.0, 12.0, {45, 52, 57, 60, 64}, 0.7f));
        S.push_back(s);
    }
    {   // 4. Cellular Gamelan — five-tone equal temperament from HighLife births
        Section s {"Cellular Gamelan", 13, {}, {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.22f}, {"fx_delay_on", 1}, {"fx_delay_sync", 1}, {"fx_delay_division", 4}, {"fx_delay_mix", 0.2f}, {"fx_delay_pingpong", 1}}, 96};
        add(s.notes, chord(0.0, 6.0, {50, 57, 62}, 0.65f)); add(s.notes, chord(6.2, 6.0, {48, 55, 60}, 0.65f));
        S.push_back(s);
    }
    {   // 5. Strange Attractor Pad — chaotic oscillator network, slow chords
        Section s {"Strange Attractor Pad", 14, {}, {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.32f}, {"fx_reverb_decay", 0.7f}, {"fx_filter_on", 1}, {"fx_filter_low", -9}, {"fx_filter_lowXover", 90}, {"fx_filter_high", -4}}};
        add(s.notes, chord(0.0, 6.5, {45, 52, 60, 64}, 0.7f)); add(s.notes, chord(6.8, 6.5, {41, 48, 57, 60}, 0.7f));
        S.push_back(s);
    }
    {   // 6. Chaotic Bowed Steel — Lorenz x deforms bowed steel
        Section s {"Chaotic Bowed Steel", 12, {}, {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.25f}, {"fx_sat_on", 1}, {"fx_sat_drive", 5}}};
        add(s.notes, chord(0.0, 5.5, {38, 45}, 0.75f)); add(s.notes, chord(5.8, 5.5, {41, 48}, 0.75f));
        S.push_back(s);
    }
    {   // 7. Logistic Clockwork — tempo-synced generative rhythm
        Section s {"Logistic Clockwork", 12, {}, {{"fx_delay_on", 1}, {"fx_delay_sync", 1}, {"fx_delay_division", 3}, {"fx_delay_mix", 0.22f}, {"fx_delay_feedback", 0.35f}, {"fx_reverb_on", 1}, {"fx_reverb_mix", 0.15f},
                                                {"organism_event_frequency", 0.3f}, {"organism_event_spectral", 0.35f}, {"fx_filter_on", 1}, {"fx_filter_low", -6}, {"fx_filter_lowXover", 80}, {"fx_filter_high", -6}, {"fx_filter_highXover", 6000}}, 108};
        add(s.notes, chord(0.0, 11.5, {50, 57, 62}, 0.7f));
        S.push_back(s);
    }
    {   // 8. Crystal Lattice — impulse trains on crystal
        Section s {"Crystal Lattice", 11, {}, {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.3f}, {"fx_grain_on", 1}, {"fx_grain_mix", 0.18f}, {"fx_grain_pitch", 12}}};
        add(s.notes, chord(0.0, 5.0, {67, 71, 74}, 0.6f)); add(s.notes, chord(5.3, 5.0, {64, 69, 72}, 0.6f));
        S.push_back(s);
    }
    {   // 9. Three-Body Problem — the engines steer each other
        Section s {"Three-Body Problem", 15, {}, {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.22f}, {"fx_stereo_on", 1}, {"fx_stereo_width", 1.3f}}};
        add(s.notes, chord(0.0, 7.0, {43, 50, 55, 62}, 0.72f)); add(s.notes, chord(7.3, 7.0, {46, 53, 58, 65}, 0.72f));
        S.push_back(s);
    }
    {   // 10. Turbulent Feedback — finale
        Section s {"Turbulent Feedback", 12, {}, {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.3f}, {"fx_reverb_decay", 0.75f}, {"fx_filter_on", 1}, {"fx_filter_low", -9}, {"fx_filter_lowXover", 80}, {"fx_filter_high", -4}}};
        add(s.notes, chord(0.0, 9.0, {36, 43, 48}, 0.75f));
        S.push_back(s);
    }

    const double tail = 3.0, xfade = 1.5;
    std::vector<float> mixL, mixR;
    double cursor = 0;
    for (const auto& sec : S) {
        const Preset* p = find(sec.preset);
        if (!p) { std::fprintf(stderr, "missing preset %s\n", sec.preset); return 1; }
        Values v = applyPresetValues(*p, defaults, desc);
        for (const auto& [k, x] : sec.extra) v[k] = x;
        auto s = std::make_unique<MatterSynth>();
        applyValuesToSynth(*s, v);
        s->prepare(SR, 512); s->setSeed(p->hasSeeds ? p->seeds[0] : 7); s->reset();
        if (p->hasSeeds) s->applyInitialConditions(p->seeds, nullptr, true);
        const long total = (long) ((sec.length + tail) * SR);
        std::vector<float> L((size_t) total), R((size_t) total);
        double ppq = 0;
        for (long pos = 0; pos < total; pos += 256) {
            const int n = (int) std::min<long>(256, total - pos);
            std::vector<MidiEvent> ev;
            for (const auto& nt : sec.notes) {
                const long on = (long) (nt.t * SR), off = (long) ((nt.t + nt.dur) * SR);
                if (on >= pos && on < pos + n) { MidiEvent m; m.sampleOffset = (int) (on - pos); m.type = MidiType::NoteOn; m.note = (uint8_t) nt.note; m.value = nt.vel; ev.push_back(m); }
                if (off >= pos && off < pos + n) { MidiEvent m; m.sampleOffset = (int) (off - pos); m.type = MidiType::NoteOff; m.note = (uint8_t) nt.note; ev.push_back(m); }
            }
            std::sort(ev.begin(), ev.end(), [](const MidiEvent& a, const MidiEvent& b) { return a.sampleOffset < b.sampleOffset; });
            s->setTransport(sec.bpm, ppq, true); ppq += n / SR * sec.bpm / 60.0;
            s->process(L.data() + pos, R.data() + pos, n, ev.data(), (int) ev.size());
        }
        // generative sections keep going: fade the tail out
        const long fadeLen = (long) (tail * SR), fadeStart = total - fadeLen;
        for (long i = fadeStart; i < total; ++i) { const float g = 0.5f + 0.5f * std::cos((float) M_PI * (float) (i - fadeStart) / (float) fadeLen); L[(size_t) i] *= g; R[(size_t) i] *= g; }
        {   // loudness match (gated RMS of the phrase after a 100 Hz high-pass)
            const float a = std::exp(-2.0f * (float) M_PI * 100.0f / SR); float hpz = 0, prev = 0;
            std::vector<double> blocks; double acc = 0; long cnt = 0;
            for (long i = 0; i < (long) (sec.length * SR); ++i) {
                const float x = 0.5f * (L[(size_t) i] + R[(size_t) i]);
                hpz = a * (hpz + x - prev); prev = x;
                acc += (double) hpz * hpz; if (++cnt == (long) (0.4 * SR)) { blocks.push_back(acc / cnt); acc = 0; cnt = 0; }
            }
            double mx = 1e-20; for (double b : blocks) mx = std::max(mx, b);
            double sum = 0; int nb = 0; for (double b : blocks) if (b > mx * 1e-3) { sum += b; ++nb; }
            const double rmsNow = std::sqrt(sum / std::max(1, nb));
            const float gain = (float) std::min(8.0, 0.1 / std::max(1e-9, rmsNow));   // -20 dBFS
            for (long i = 0; i < total; ++i) { L[(size_t) i] *= gain; R[(size_t) i] *= gain; }
            std::printf("        level match %+5.1f dB\n", 20 * std::log10(gain));
        }
        const long start = (long) (cursor * SR);
        if ((long) mixL.size() < start + total) { mixL.resize((size_t) (start + total)); mixR.resize((size_t) (start + total)); }
        const long fadeIn = (long) (0.02 * SR);
        for (long i = 0; i < total; ++i) { const float g = i < fadeIn ? (float) i / fadeIn : 1.0f; mixL[(size_t) (start + i)] += g * L[(size_t) i]; mixR[(size_t) (start + i)] += g * R[(size_t) i]; }
        std::printf("%6.1f s  %-24s\n", cursor, sec.preset);
        cursor += sec.length + tail - xfade;
    }
    // master: smooth peak limiter (5 ms attack look-ahead, 120 ms release) to -1 dBFS
    {
        const long la = (long) (0.005 * SR); const float ceil = 0.891f, rel = std::exp(-1.0f / (0.12f * SR));
        std::vector<float> need(mixL.size(), 1.0f);
        for (size_t i = 0; i < mixL.size(); ++i) { const float pk2 = std::max(std::fabs(mixL[i]), std::fabs(mixR[i])); need[i] = pk2 > ceil ? ceil / pk2 : 1.0f; }
        // backwards minimum over the look-ahead window, then smooth release
        std::vector<float> gmin(mixL.size(), 1.0f); float env = 1.0f;
        for (long i = (long) mixL.size() - 1; i >= 0; --i) { float m = need[(size_t) i]; for (long k = 1; k <= la && i + k < (long) mixL.size(); k += 16) m = std::min(m, need[(size_t) (i + k)]); gmin[(size_t) i] = m; }
        for (size_t i = 0; i < mixL.size(); ++i) { env = gmin[i] < env ? gmin[i] : gmin[i] + (env - gmin[i]) * rel; mixL[i] *= env; mixR[i] *= env; }
    }
    float pk = 1e-9f; for (size_t i = 0; i < mixL.size(); ++i) pk = std::max(pk, std::max(std::fabs(mixL[i]), std::fabs(mixR[i])));
    const float g = std::min(1.0f, 0.891f / pk);
    FILE* f = std::fopen(out, "wb"); if (!f) return 1;
    const uint32_t frames = (uint32_t) mixL.size(), dataBytes = frames * 2 * 3;
    auto u32 = [&](uint32_t x) { std::fwrite(&x, 4, 1, f); }; auto u16 = [&](uint16_t x) { std::fwrite(&x, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + dataBytes); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2); u32(48000); u32(48000 * 6); u16(6); u16(24);
    std::fwrite("data", 1, 4, f); u32(dataBytes);
    for (uint32_t i = 0; i < frames; ++i) for (float x : {mixL[i], mixR[i]}) {
        const int v = (int) std::lround(std::max(-1.0f, std::min(1.0f, x * g)) * 8388607.0f);
        const uint8_t b[3] = {(uint8_t) (v & 0xff), (uint8_t) ((v >> 8) & 0xff), (uint8_t) ((v >> 16) & 0xff)};
        std::fwrite(b, 1, 3, f);
    }
    std::fclose(f);
    std::printf("%.1f s, gain %.2f dB, written %s\n", frames / SR, 20 * std::log10(g), out);
    return 0;
}
