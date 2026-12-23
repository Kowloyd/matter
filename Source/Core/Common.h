// MATTER — framework-independent DSP core
// Common utilities: deterministic RNG, MIDI event type, parameter registry,
// smoothing, voice allocation. No JUCE dependency, no allocation in process().
#pragma once
#include <cstdint>
#include <cmath>
#include <array>
#include <algorithm>
#include <cstring>

namespace matter {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr int kMaxVoices = 32;

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float midiToHz(float note) { return 440.0f * std::exp2((note - 69.0f) / 12.0f); }

// ---------------------------------------------------------------------------
// Deterministic RNG (xoshiro128+ seeded through splitmix64).
// Same seed -> identical sequence on every platform (pure integer arithmetic).
// ---------------------------------------------------------------------------
struct Rng {
    uint32_t s[4] {1, 2, 3, 4};
    explicit Rng(uint64_t seed = 0x9E3779B97F4A7C15ull) { reseed(seed); }
    void reseed(uint64_t seed) {
        for (int i = 0; i < 4; ++i) {
            seed += 0x9E3779B97F4A7C15ull;
            uint64_t z = seed;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            s[i] = (uint32_t) (z ^ (z >> 31));
        }
        if ((s[0] | s[1] | s[2] | s[3]) == 0) s[0] = 1;
    }
    static uint32_t rotl(uint32_t x, int k) { return (x << k) | (x >> (32 - k)); }
    uint32_t next() {
        const uint32_t r = s[0] + s[3];
        const uint32_t t = s[1] << 9;
        s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3];
        s[2] ^= t; s[3] = rotl(s[3], 11);
        return r;
    }
    float uni() { return (next() >> 8) * (1.0f / 16777216.0f); }          // [0,1)
    float bi() { return uni() * 2.0f - 1.0f; }                             // [-1,1)
    int below(int n) { return (int) (uni() * (float) n) % (n > 0 ? n : 1); }
};

// ---------------------------------------------------------------------------
// MIDI
// ---------------------------------------------------------------------------
enum class MidiType : uint8_t { NoteOn, NoteOff, PitchBend, ChannelPressure, PolyPressure, CC, AllNotesOff };

struct MidiEvent {
    int sampleOffset = 0;   // position inside the current block
    MidiType type = MidiType::NoteOn;
    uint8_t channel = 0;    // 0..15
    uint8_t note = 60;      // note or CC number
    float value = 0.0f;     // velocity 0..1, bend -1..1, pressure 0..1, CC 0..1
};

// Per-channel expression state (MPE aware). In non-MPE mode channel 0 is used for all.
struct ExpressionState {
    std::array<float, 16> bend {};       // -1..1
    std::array<float, 16> pressure {};   // 0..1
    std::array<float, 16> timbre {};     // CC74, 0..1
    float bendRangeSemis = 2.0f;         // 48 typical in MPE
    bool mpe = false;
    bool sustain = false;
    int chan(int c) const { return mpe ? c : 0; }
    void clearPerformance() { bend.fill(0); pressure.fill(0); timbre.fill(0); sustain = false; }   // keeps MPE / bend range
    void apply(const MidiEvent& e) {
        const int c = mpe ? e.channel : 0;
        switch (e.type) {
            case MidiType::PitchBend: bend[c] = e.value; break;
            case MidiType::ChannelPressure: pressure[c] = e.value; break;
            case MidiType::CC:
                if (e.note == 74) timbre[c] = e.value;
                if (e.note == 64) sustain = e.value >= 0.5f;
                break;
            default: break;
        }
    }
};

// ---------------------------------------------------------------------------
// Parameter registry — every exposed control is listed here, so the test
// suite can prove each one changes the audio ("no decorative controls").
// ---------------------------------------------------------------------------
struct ParamInfo {
    const char* name = "";
    float* value = nullptr;
    float minV = 0, maxV = 1, defV = 0;
    bool discrete = false;
};

template <int N>
struct ParamList {
    std::array<ParamInfo, N> items {};
    int count = 0;
    ParamList() = default;
    ParamList(const ParamList&) = delete;
    // State copies (snapshots) copy parameter VALUES through their owners; the registry itself
    // holds pointers into its owner and must never be copied across objects.
    ParamList& operator=(const ParamList&) { return *this; }
    void add(const char* n, float* v, float lo, float hi, float def, bool discrete = false) {
        if (count < N) { items[count++] = {n, v, lo, hi, def, discrete}; *v = def; }
    }
};

// One-pole parameter smoother (click-free changes).
struct Smoothed {
    float cur = 0, coef = 0.999f;
    void setTime(float seconds, float sr) { coef = std::exp(-1.0f / std::max(1.0f, seconds * sr)); }
    void reset(float v) { cur = v; }
    float next(float target) { cur = target + (cur - target) * coef; return cur; }
};

// DC blocker (one-zero / one-pole high-pass ~ 10 Hz).
struct DCBlocker {
    float x1 = 0, y1 = 0, R = 0.9995f;
    void setup(float sr) { R = 1.0f - (kTwoPi * 10.0f / sr); }
    float process(float x) { float y = x - x1 + R * y1; x1 = x; y1 = y; return y; }
    void reset() { x1 = y1 = 0; }
};

// 2-pole high-pass (TPT state-variable, Butterworth Q).  Removes rumble below a cutoff that
// voices set relative to their own pitch, so sub-harmonics (f0/2 from period doubling) survive.
struct HighPass2 {
    float g = 0.0f, k = 1.41421356f, a1 = 1.0f, s1 = 0, s2 = 0;
    void set(float fc, float sr) { g = std::tan(kPi * std::min(fc, 0.45f * sr) / sr); a1 = 1.0f / (1.0f + g * (g + k)); }
    float process(float x) {
        const float hp = (x - (g + k) * s1 - s2) * a1;
        const float bp = g * hp + s1; s1 = g * hp + bp;
        const float lp = g * bp + s2; s2 = g * bp + lp;
        return hp;
    }
    void reset() { s1 = s2 = 0; }
};

// ---------------------------------------------------------------------------
// Voice allocator used by every engine (each engine owns its own instance).
// Policy: free voice -> oldest released voice -> quietest/oldest held voice.
// ---------------------------------------------------------------------------
struct VoiceSlot {
    bool active = false;     // producing sound
    bool held = false;       // key down
    bool sustained = false;  // released while pedal down
    int note = -1, channel = 0;
    uint64_t age = 0;
    float level = 0;         // engine-reported envelope estimate, used for stealing
};

struct VoiceAllocator {
    std::array<VoiceSlot, kMaxVoices> slots {};
    int limit = kMaxVoices;
    uint64_t clock = 0;
    uint64_t steals = 0;

    int allocate(int note, int channel) {
        ++clock;
        int best = -1;
        for (int i = 0; i < limit; ++i) if (!slots[i].active) { best = i; break; }
        if (best < 0) { // steal oldest released voice
            uint64_t oldest = ~0ull;
            for (int i = 0; i < limit; ++i)
                if (!slots[i].held && slots[i].age < oldest) { oldest = slots[i].age; best = i; }
        }
        if (best < 0) { // steal quietest held voice (ties -> oldest)
            float q = 1e30f; uint64_t oldest = ~0ull;
            for (int i = 0; i < limit; ++i) {
                const float l = slots[i].level;
                if (l < q - 1e-6f || (std::fabs(l - q) <= 1e-6f && slots[i].age < oldest)) { q = l; oldest = slots[i].age; best = i; }
            }
        }
        if (best < 0) best = 0;
        if (slots[best].active) ++steals;
        slots[best] = {true, true, false, note, channel, clock, 1.0f};
        return best;
    }
    // returns bitmask of voices that should enter release
    template <typename F> void release(int note, int channel, bool sustain, F&& onRelease) {
        for (int i = 0; i < kMaxVoices; ++i) {
            auto& s = slots[i];
            if (s.active && s.held && s.note == note && s.channel == channel) {
                s.held = false;
                if (sustain) s.sustained = true; else onRelease(i);
            }
        }
    }
    template <typename F> void pedalUp(F&& onRelease) {
        for (int i = 0; i < kMaxVoices; ++i)
            if (slots[i].active && slots[i].sustained) { slots[i].sustained = false; onRelease(i); }
    }
    int activeCount() const { int n = 0; for (auto& s : slots) n += s.active ? 1 : 0; return n; }
    int heldCount() const { int n = 0; for (auto& s : slots) n += (s.active && (s.held || s.sustained)) ? 1 : 0; return n; }
};

// Inter-engine connection points (written/read by the Interaction Matrix between
// control frames; never touched by other threads).
struct EngineIO {
    float mod[3] {};                  // modulation offsets, -1..1, for the engine's three destinations
    const float* audioIn = nullptr;   // external mono audio for the current process() call (already scaled)
    int triggers = 0;                 // external event triggers to execute in the next process() call
    float triggerStrength = 1.0f;
    float modOut = 0.0f;              // engine's modulation output, 0..1
    int eventsOut = 0;                // events produced since the consumer last cleared it
    float eventStrength = 0.0f;       // strongest of those events: 1 = native, x0.75 per routed hop
    bool freeze = false;              // global FREEZE: hold the engine's mathematical evolution
    static constexpr float kHopDecay = 0.75f;
};

// Common engine interface. process() ADDS into L/R.
struct EngineBase {
    EngineIO io;
    virtual const char* modDestName(int k) const = 0;
    virtual ~EngineBase() = default;
    virtual const char* name() const = 0;
    virtual void prepare(float sampleRate, int maxBlock) = 0;
    virtual void handleMidi(const MidiEvent& e) = 0;
    virtual void process(float* L, float* R, int n) = 0;
    virtual void reset() = 0;
    virtual int activeVoices() const = 0;
    virtual uint64_t voiceSteals() const = 0;
    virtual void setSeed(uint64_t seed) = 0;
    virtual void setTransport(double /*bpm*/, double /*ppqAtBlockStart*/, bool /*playing*/) {}
    // configurable polyphony (also used by the CPU governor); voices above the limit are released
    virtual void setVoiceLimit(int n) = 0;
    virtual int voiceLimit() const = 0;
};

} // namespace matter
