// MATTER — mathematical systems used by ENTROPY (and later the Global Mathematics layer).
// Each system has: defined input ranges, normalized output, deterministic behaviour.
#pragma once
#include "../Core/Common.h"

namespace matter {

// ---------------------------------------------------------------------------
// LORENZ ATTRACTOR
//   dx/dt = sigma (y - x)
//   dy/dt = x (rho - z) - y
//   dz/dt = x y - beta z
// Integrated with classic RK4. Inputs: sigma [5,15], rho [10,60], beta [1,4],
// dt per step. Outputs normalised: x,y in ~[-1,1] (/25), z in ~[0,1] (/60).
// ---------------------------------------------------------------------------
struct Lorenz {
    double x = 0.1, y = 0.0, z = 0.0;
    double sigma = 10.0, rho = 28.0, beta = 8.0 / 3.0;

    void setState(double X, double Y, double Z) { x = X; y = Y; z = Z; }
    void deriv(double X, double Y, double Z, double& dx, double& dy, double& dz) const {
        dx = sigma * (Y - X); dy = X * (rho - Z) - Y; dz = X * Y - beta * Z;
    }
    void step(double dt) {
        double k1x, k1y, k1z, k2x, k2y, k2z, k3x, k3y, k3z, k4x, k4y, k4z;
        deriv(x, y, z, k1x, k1y, k1z);
        deriv(x + 0.5 * dt * k1x, y + 0.5 * dt * k1y, z + 0.5 * dt * k1z, k2x, k2y, k2z);
        deriv(x + 0.5 * dt * k2x, y + 0.5 * dt * k2y, z + 0.5 * dt * k2z, k3x, k3y, k3z);
        deriv(x + dt * k3x, y + dt * k3y, z + dt * k3z, k4x, k4y, k4z);
        x += dt / 6.0 * (k1x + 2 * k2x + 2 * k3x + k4x);
        y += dt / 6.0 * (k1y + 2 * k2y + 2 * k3y + k4y);
        z += dt / 6.0 * (k1z + 2 * k2z + 2 * k3z + k4z);
        // numerical safety: the attractor is bounded; reset if a bad dt blew it up
        if (!(std::fabs(x) < 1e3 && std::fabs(y) < 1e3 && std::fabs(z) < 1e3)) { x = 0.1; y = 0; z = 0; }
    }
    float nx() const { return (float) (x / 25.0); }
    float ny() const { return (float) (y / 25.0); }
    float nz() const { return (float) (z / 60.0); }
};

// ---------------------------------------------------------------------------
// LOGISTIC MAP  x(n+1) = r x(n) (1 - x(n)),  r in [2.5, 4.0], x in (0,1)
// r < 3            : stable fixed point
// 3 < r < 3.449    : period 2
// 3.449 < r < 3.544: period 4  ... period-doubling cascade
// r > 3.5699       : chaotic (with periodic windows, e.g. r ~ 3.83 period 3)
// ---------------------------------------------------------------------------
struct LogisticMap {
    double x = 0.4, r = 3.2;
    double iterate() {
        x = r * x * (1.0 - x);
        if (!(x > 1e-12 && x < 1.0 - 1e-12)) x = 0.4123; // escape from 0/1 fixed points
        return x;
    }
    // Lyapunov exponent estimate: mean of ln|r (1 - 2x)|
    static double lyapunov(double r, int n = 20000, double x0 = 0.4) {
        double x = x0, acc = 0;
        for (int i = 0; i < 1000; ++i) x = r * x * (1 - x);
        for (int i = 0; i < n; ++i) { x = r * x * (1 - x); acc += std::log(std::fabs(r * (1 - 2 * x)) + 1e-300); }
        return acc / n;
    }
};

// ---------------------------------------------------------------------------
// JULIA SET  z(n+1) = z(n)^2 + c
// Used as a recursive modulator: a probe point p moves through the complex
// plane; the smooth (continuous) escape-time of p for constant c is a value
// in [0,1] that changes in a fractal way as p or c move.
//   smoothEscape = (n + 1 - log2(log|z|)) / maxIter, 1.0 if p is in the set.
// ---------------------------------------------------------------------------
struct Julia {
    float cr = -0.8f, ci = 0.156f;
    int maxIter = 32;
    // Returns normalised smooth escape time in [0,1]; also outputs orbit trap (min |z|).
    float evaluate(float pr, float pi, float* orbitTrap = nullptr) const {
        float zr = pr, zi = pi, trap = 1e9f;
        int n = 0;
        for (; n < maxIter; ++n) {
            const float zr2 = zr * zr, zi2 = zi * zi;
            if (zr2 + zi2 > 256.0f) break;
            zi = 2.0f * zr * zi + ci;
            zr = zr2 - zi2 + cr;
            trap = std::min(trap, std::sqrt(zr * zr + zi * zi));
        }
        if (orbitTrap) *orbitTrap = clampf(trap, 0.0f, 2.0f) * 0.5f;
        if (n >= maxIter) return 1.0f;
        const float mag = std::sqrt(zr * zr + zi * zi);
        const float smooth = (float) n + 1.0f - std::log2(std::max(1.0001f, std::log(mag) / std::log(2.0f)));
        return clampf(smooth / (float) maxIter, 0.0f, 1.0f);
    }
    bool inSet(float pr, float pi) const { return evaluate(pr, pi) >= 1.0f; }
};

// ---------------------------------------------------------------------------
// CONTROLLED RANDOM WALK on [lo, hi] with reflecting bounds, optional
// mean-reversion (Ornstein–Uhlenbeck-like pull towards 'centre').
// ---------------------------------------------------------------------------
struct RandomWalk {
    float value = 0.5f, lo = 0.0f, hi = 1.0f, centre = 0.5f;
    float step = 0.01f;     // standard step size per update
    float pull = 0.0f;      // 0 = pure walk, 1 = strong mean reversion
    float update(Rng& rng) {
        value += step * rng.bi() + pull * 0.01f * (centre - value);
        if (value > hi) value = hi - (value - hi);
        if (value < lo) value = lo + (lo - value);
        value = clampf(value, lo, hi);
        return value;
    }
};

} // namespace matter
