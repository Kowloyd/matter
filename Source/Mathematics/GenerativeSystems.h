// MATTER — generative systems used by ORGANISM: multi-state cellular automaton
// and Gray–Scott reaction–diffusion. Fixed-size arrays, no allocation.
#pragma once
#include "../Core/Common.h"

namespace matter {

enum CellState : uint8_t { INACTIVE = 0, ACTIVE = 1, EXCITED = 2, DECAYING = 3, MUTATING = 4 };

// Life-like rule expressed as birth/survival bitmasks over the Moore
// neighbour count (0..8). bit k set = rule applies for k live neighbours.
struct LifeRule { uint16_t birth, survive; const char* name; };
constexpr LifeRule kRules[] = {
    { 1u << 3,                         (1u << 2) | (1u << 3),                   "Conway B3/S23" },
    { (1u << 3) | (1u << 6),           (1u << 2) | (1u << 3),                   "HighLife B36/S23" },
    { 1u << 2,                         0,                                       "Seeds B2/S" },
    { (1u<<3)|(1u<<6)|(1u<<7)|(1u<<8), (1u<<3)|(1u<<4)|(1u<<6)|(1u<<7)|(1u<<8), "Day&Night B3678/S34678" },
    { (1u << 3) | (1u << 5) | (1u << 7), (1u<<1)|(1u<<3)|(1u<<5)|(1u<<7),      "Replicator-like B357/S1357" },
    { 1u << 3,                         (1u<<1)|(1u<<2)|(1u<<3)|(1u<<4)|(1u<<5), "Maze B3/S12345" },
};
constexpr int kNumRules = (int) (sizeof(kRules) / sizeof(kRules[0]));

// Multi-state automaton on a toroidal W x H grid (W,H <= 32).
// State semantics:
//   INACTIVE  : dead.
//   EXCITED   : just born this generation  -> emits a sound event.
//   ACTIVE    : alive (survived).
//   DECAYING  : died; lingers for 'decayGens' generations (dead for neighbour counting).
//   MUTATING  : selected by mutation; next generation it resolves randomly alive/dead.
template <int W, int H>
struct CellularAutomaton {
    std::array<uint8_t, W * H> cells {}, next {};
    std::array<uint8_t, W * H> age {};      // generations spent in DECAYING
    int rule = 0;
    float birthProbability = 1.0f;          // GROWTH: 1 = deterministic rule
    float mutationRate = 0.0f;              // MUTATION: per-generation probability per cell
    int decayGens = 2;                      // DECAY
    uint64_t generation = 0;
    int births = 0, deaths = 0;

    static bool alive(uint8_t s) { return s == ACTIVE || s == EXCITED; }
    uint8_t& at(int x, int y) { return cells[((y + H) % H) * W + ((x + W) % W)]; }
    uint8_t get(int x, int y) const { return cells[((y + H) % H) * W + ((x + W) % W)]; }

    void clear() { cells.fill(INACTIVE); age.fill(0); generation = 0; }
    void randomise(Rng& rng, float density) {
        for (auto& c : cells) c = rng.uni() < density ? ACTIVE : INACTIVE;
        age.fill(0);
    }
    int neighbours(int x, int y) const {
        int n = 0;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if ((dx | dy) && alive(get(x + dx, y + dy))) ++n;
        return n;
    }
    int population() const { int n = 0; for (auto c : cells) n += alive(c) ? 1 : 0; return n; }

    // 'inhibit' (optional, 0..1 per cell) comes from reaction–diffusion coupling:
    // high inhibitor concentration suppresses birth.
    void step(Rng& rng, const float* inhibit = nullptr, float inhibitAmount = 0.0f) {
        const LifeRule& R = kRules[rule % kNumRules];
        births = deaths = 0;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const int i = y * W + x;
                const uint8_t s = cells[i];
                const int n = neighbours(x, y);
                uint8_t ns = s;
                if (s == MUTATING) {
                    ns = rng.uni() < 0.5f ? EXCITED : DECAYING;
                    if (ns == EXCITED) ++births;
                } else if (alive(s)) {
                    if (R.survive & (1u << n)) ns = ACTIVE;
                    else { ns = DECAYING; age[i] = 0; ++deaths; }
                } else { // INACTIVE or DECAYING
                    bool born = (R.birth & (1u << n)) != 0;
                    if (born && birthProbability < 1.0f) born = rng.uni() < birthProbability;
                    if (born && inhibit && inhibitAmount > 0.0f) born = rng.uni() >= inhibit[i] * inhibitAmount;
                    if (born) { ns = EXCITED; ++births; }
                    else if (s == DECAYING) { if (++age[i] >= decayGens) ns = INACTIVE; }
                }
                if (mutationRate > 0.0f && rng.uni() < mutationRate) ns = MUTATING;
                next[i] = ns;
            }
        cells = next;
        ++generation;
    }
    uint64_t hash() const { uint64_t h = 1469598103934665603ull; for (auto c : cells) { h ^= c; h *= 1099511628211ull; } return h; }
};

// Gray–Scott reaction–diffusion on a toroidal grid.
//   du/dt = Du ∇²u − u v² + F (1 − u)
//   dv/dt = Dv ∇²v + u v² − (F + k) v
// Explicit Euler, dt = 1, Du = 0.16, Dv = 0.08 (stable for the 5-point Laplacian).
template <int W, int H>
struct ReactionDiffusion {
    std::array<float, W * H> u {}, v {}, nu {}, nv {};
    float feed = 0.037f, kill = 0.060f, Du = 0.16f, Dv = 0.08f;

    void reset(Rng& rng) {
        u.fill(1.0f); v.fill(0.0f);
        for (int k = 0; k < 4; ++k) { // a few random seeds
            const int cx = rng.below(W), cy = rng.below(H);
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                const int i = ((cy + dy + H) % H) * W + ((cx + dx + W) % W);
                u[i] = 0.5f; v[i] = 0.25f;
            }
        }
    }
    void inject(int x, int y, float amount) {
        const int i = ((y + H) % H) * W + ((x + W) % W);
        v[i] = clampf(v[i] + amount, 0.0f, 1.0f);
    }
    void step() {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const int i = y * W + x;
                const int l = y * W + (x + W - 1) % W, r = y * W + (x + 1) % W;
                const int t = ((y + H - 1) % H) * W + x, b = ((y + 1) % H) * W + x;
                const float lapU = u[l] + u[r] + u[t] + u[b] - 4.0f * u[i];
                const float lapV = v[l] + v[r] + v[t] + v[b] - 4.0f * v[i];
                const float uvv = u[i] * v[i] * v[i];
                nu[i] = clampf(u[i] + Du * lapU - uvv + feed * (1.0f - u[i]), 0.0f, 1.0f);
                nv[i] = clampf(v[i] + Dv * lapV + uvv - (feed + kill) * v[i], 0.0f, 1.0f);
            }
        u = nu; v = nv;
    }
    float variance() const {
        double m = 0, m2 = 0;
        for (float x : v) { m += x; m2 += (double) x * x; }
        m /= (W * H); return (float) (m2 / (W * H) - m * m);
    }
};

} // namespace matter
