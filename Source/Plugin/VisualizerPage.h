// MATTER — VISUALIZER page: three independent engine visualizers and a combined overview.
// Every element is drawn from DSP / mathematical state published by the audio thread
// (VisualState, ~60 Hz, lock-free). Histories (waterfalls, traces) are accumulated here on the
// message thread from successive snapshots; nothing is decorative animation.
#pragma once
#include "Visualizers.h"
#include "Interaction/InteractionMatrix.h"
#include "Mathematics/GlobalMathematics.h"
#include "Engines/MatterEngine.h"
#include <array>
#include <vector>

namespace matter::ui {

namespace viz {
inline void plate(juce::Graphics& g, juce::Rectangle<float> r) {
    g.setColour(juce::Colours::black.withAlpha(0.4f)); g.fillRoundedRectangle(r.translated(0, 1.5f), 4.0f);
    juce::ColourGradient pg(col::anthraciteHi, r.getX(), r.getY(), col::anthracite, r.getX(), r.getBottom(), false);
    g.setGradientFill(pg); g.fillRoundedRectangle(r, 4.0f);
    g.setColour(col::panelLine); g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
}
inline void caption(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& left, const juce::String& right = {}, juce::Colour c = col::silkDim) {
    g.setColour(c); g.setFont(font(8.5f));
    g.drawText(left, r, juce::Justification::topLeft);
    if (right.isNotEmpty()) { g.setColour(col::silk); g.setFont(font(8.5f, false)); g.drawText(right, r, juce::Justification::topRight); }
}
inline juce::Colour engineColour(int e) { return e == 0 ? col::amber : e == 1 ? col::terracotta : col::petrolGlow; }
inline const char* engineName(int e) { static const char* n[] = {"MATTER", "ORGANISM", "ENTROPY"}; return n[e]; }
inline float dbNorm(float energy, float floorDb = -90.0f) {
    const float db = 10.0f * std::log10(std::max(1e-14f, energy));
    return juce::jlimit(0.0f, 1.0f, (db - floorDb) / -floorDb);
}
template <int N> struct History {   // fixed ring, oldest -> newest via at(i)
    std::array<float, N> v {}; int w = 0;
    void push(float x) { v[(size_t) w] = x; w = (w + 1) % N; }
    float at(int i) const { return v[(size_t) ((w + i) % N)]; }
    static constexpr int size = N;
};
template <int N> void trace(juce::Graphics& g, juce::Rectangle<float> r, const History<N>& h, juce::Colour c, float lo, float hi, float width = 1.2f) {
    juce::Path p;
    for (int i = 0; i < N; ++i) {
        const float x = r.getX() + r.getWidth() * (float) i / (N - 1);
        const float y = r.getBottom() - r.getHeight() * juce::jlimit(0.0f, 1.0f, (h.at(i) - lo) / (hi - lo));
        if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
    }
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(width));
}
} // namespace viz

// ---------------------------------------------------------------------------------- MATTER
class MatterVisualizer : public juce::Component {
public:
    void update(const VisualState& s) {
        st = s;
        float emax = 1e-14f; for (float e : s.modeEnergy) emax = std::max(emax, e);
        ref = std::max(emax, ref * 0.97f);                       // auto-range: 60 dB below the recent peak
        for (int k = 0; k < 24; ++k) {
            const float n = juce::jlimit(0.0f, 1.0f, 1.0f + 10.0f * std::log10(std::max(1e-20f, s.modeEnergy[k] / ref)) / 60.0f);
            level[k] = std::max(n, level[k] * 0.88f);
            water[k].push(n);
        }
        excite.push(viz::dbNorm(s.mExcite * s.mExcite, -80.0f));
        float tot = 0; for (float e : s.modeEnergy) tot += e;
        energy.push(juce::jlimit(0.0f, 1.0f, 1.0f + 10.0f * std::log10(std::max(1e-20f, tot / (24.0f * ref))) / 60.0f));
        repaint();
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        viz::plate(g, r);
        auto in = r.reduced(10, 8);
        static const char* ex[] = {"IMPACT", "FRICTION", "IMPULSES", "CONTINUOUS"};
        g.setColour(col::amber); g.setFont(font(12.0f)); g.drawText("MATTER", in.withHeight(16), juce::Justification::centredLeft);
        g.setColour(col::silkDim); g.setFont(font(8.5f));
        g.drawText(juce::String(materialName(st.mMatA)) + " > " + materialName(st.mMatB) + "   /   " + ex[juce::jlimit(0, 3, st.mExType)] + "   /   VOICES " + juce::String(st.mVoices),
                   in.withHeight(16), juce::Justification::centredRight);
        in.removeFromTop(20);

        // 1. resonant modes at their actual frequencies; ghost = nominal (undeformed) frequency
        auto spec = in.removeFromTop(132);
        drawWindow(g, spec, juce::Colour(0xff0f0d0a));
        auto sp = spec.reduced(10, 16).withTrimmedBottom(4);
        viz::caption(g, spec.reduced(8, 3), "RESONANT MODES  +  DEFORMATION", "TENSION " + juce::String((st.mTension - 1.0f) * 100.0f, 2) + " %", col::amber.withAlpha(0.8f));
        g.setFont(font(7.5f, false));
        for (float f : {50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f}) {
            const float x = sp.getX() + xFor(f) * sp.getWidth();
            g.setColour(col::amberDim.withAlpha(0.3f)); g.drawVerticalLine((int) x, sp.getY(), sp.getBottom());
            g.setColour(col::amberDim); g.drawText(f >= 1000 ? juce::String((int) (f / 1000)) + "k" : juce::String((int) f), juce::Rectangle<float>(x - 12, sp.getBottom(), 24, 9), juce::Justification::centred);
        }
        for (int k = 0; k < 24; ++k) {
            if (st.mFreq[k] <= 0 || level[k] <= 0.001f) continue;
            const float x = sp.getX() + xFor(st.mFreq[k]) * sp.getWidth();
            const float x0 = sp.getX() + xFor(st.mNominal[k]) * sp.getWidth();
            const float h = level[k] * sp.getHeight();
            g.setColour(col::silkDim.withAlpha(0.5f)); g.drawVerticalLine((int) x0, sp.getBottom() - h, sp.getBottom());   // undeformed position
            if (std::abs(x - x0) > 1.5f) { g.setColour(col::terracotta.withAlpha(0.8f)); g.drawLine(x0, sp.getBottom() - h, x, sp.getBottom() - h, 1.0f); }
            g.setColour(col::amber.withAlpha(0.2f)); g.fillRect(x - 3.0f, sp.getBottom() - h, 6.0f, h);
            g.setColour(col::amber.withAlpha(0.55f + 0.45f * level[k])); g.fillRect(x - 1.0f, sp.getBottom() - h, 2.0f, h);
        }
        drawGlass(g, spec);
        in.removeFromTop(6);

        // 2. resonance evolution: waterfall, one row per mode (low modes at the bottom)
        auto wf = in.removeFromTop(118);
        drawWindow(g, wf, juce::Colour(0xff0f0d0a));
        auto wp = wf.reduced(8, 14).withTrimmedBottom(-6);
        viz::caption(g, wf.reduced(8, 3), "RESONANCE EVOLUTION  /  MODE x TIME", "", col::amber.withAlpha(0.8f));
        const float rowH = wp.getHeight() / 24.0f, colW = wp.getWidth() / History<120>::size;
        for (int k = 0; k < 24; ++k)
            for (int i = 0; i < History<120>::size; ++i) {
                const float v = water[k].at(i);
                if (v < 0.05f) continue;
                g.setColour(col::amber.withAlpha(juce::jlimit(0.0f, 1.0f, v * v * 1.3f)));
                g.fillRect(wp.getX() + i * colW, wp.getBottom() - (k + 1) * rowH, colW + 0.4f, rowH - 0.4f);
            }
        drawGlass(g, wf);
        in.removeFromTop(6);

        // 3. modal interaction: energy moved between neighbouring modes by the coupling
        auto cp = in.removeFromTop(64);
        drawWindow(g, cp, juce::Colour(0xff0f0d0a));
        viz::caption(g, cp.reduced(8, 3), "MODAL INTERACTION  /  ENERGY FLOW k > k+1", "COUPLING " + juce::String(st.mTheta * 1000.0f, 2) + " mrad", col::amber.withAlpha(0.8f));
        float flowMax = 0; for (int k = 0; k < 23; ++k) flowMax = std::max(flowMax, std::abs(st.mFlow[k]));
        if (flowMax < 1e-12f || st.mTheta <= 0) { g.setColour(col::silkDim); g.setFont(font(8.0f, false)); g.drawText("NO COUPLED ENERGY", cp, juce::Justification::centred); }
        auto cpp = cp.reduced(10, 14).withTrimmedTop(4);
        float fmax = 1e-9f; for (int k = 0; k < 23; ++k) fmax = std::max(fmax, std::abs(st.mFlow[k]));
        g.setColour(col::amberDim.withAlpha(0.5f)); g.drawHorizontalLine((int) cpp.getCentreY(), cpp.getX(), cpp.getRight());
        for (int k = 0; k < 23; ++k) {
            const float v = st.mFlow[k] / fmax;
            const float x = cpp.getX() + (k + 0.5f) * cpp.getWidth() / 23.0f, w = cpp.getWidth() / 23.0f * 0.6f;
            const float h = std::abs(v) * cpp.getHeight() * 0.5f;
            g.setColour(v >= 0 ? col::amber : col::petrolGlow);
            g.fillRect(x - w * 0.5f, v >= 0 ? cpp.getCentreY() - h : cpp.getCentreY(), w, h);
        }
        drawGlass(g, cp);
        in.removeFromTop(6);

        // 4. excitation and total resonant energy
        auto ex4 = in;
        drawWindow(g, ex4, juce::Colour(0xff0f0d0a));
        viz::caption(g, ex4.reduced(8, 3), "EXCITATION  /  ENERGY", "MORPH " + juce::String(st.mMorph, 2) + "   DEFORM " + juce::String(st.mDeform, 2), col::amber.withAlpha(0.8f));
        auto ep = ex4.reduced(10, 14).withTrimmedTop(2);
        viz::trace(g, ep, energy, col::amber, 0.0f, 1.0f, 1.4f);
        for (int i = 0; i < History<120>::size; ++i) {
            const float v = excite.at(i);
            if (v <= 0.02f) continue;
            const float x = ep.getX() + ep.getWidth() * (float) i / (History<120>::size - 1);
            g.setColour(col::terracotta.withAlpha(0.5f + 0.5f * v)); g.fillRect(x - 1.0f, ep.getBottom() - v * ep.getHeight(), 2.0f, v * ep.getHeight());
        }
        drawGlass(g, ex4);
    }
private:
    template <int N> using History = viz::History<N>;
    static float xFor(float f) { return juce::jlimit(0.0f, 1.0f, std::log(std::max(f, 1.0f) / 30.0f) / std::log(14000.0f / 30.0f)); }
    VisualState st; float level[24] {}, ref = 1e-12f;
    History<120> water[24], excite, energy;
};

// ---------------------------------------------------------------------------------- ORGANISM
class OrganismVisualizer : public juce::Component {
public:
    void update(const VisualState& s) {
        st = s;
        int pop[4] {}; for (uint8_t c : s.cells) if (c >= 1 && c <= 3) ++pop[c];
        for (int k = 1; k < 4; ++k) population[k - 1].push((float) pop[k] / 256.0f);
        const double dt = s.audioTime - lastT;
        const float rate = (lastT > 0 && dt > 1e-4) ? (float) ((double) (s.events - std::min(s.events, lastEvents)) / dt) : 0.0f;
        const double now = s.audioTime;
        density.push(rate); lastEvents = s.events; lastT = now;
        rateSmoothed = 0.85f * rateSmoothed + 0.15f * rate;
        if (s.generation != lastGen) { genTrail.push((float) s.oShift); lastGen = s.generation; }
        repaint();
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        viz::plate(g, r);
        auto in = r.reduced(10, 8);
        g.setColour(col::terracotta); g.setFont(font(12.0f)); g.drawText("ORGANISM", in.withHeight(16), juce::Justification::centredLeft);
        g.setColour(col::silkDim); g.setFont(font(8.5f));
        g.drawText("GEN " + juce::String((juce::int64) st.generation) + "   /   " + juce::String(rateSmoothed, 1) + " EVENTS/s   /   SHIFT " + juce::String(st.oShift),
                   in.withHeight(16), juce::Justification::centredRight);
        in.removeFromTop(20);

        // 1. matrix: cell states over the reaction-diffusion field, events flash at their cell
        auto top = in.removeFromTop(220);
        auto mat = top.removeFromLeft(220);
        drawWindow(g, mat, juce::Colour(0xff0d0f10));
        auto grid = mat.reduced(10);
        const float c = grid.getWidth() / 16.0f;
        float vmax = 1e-6f; for (float v : st.rd) vmax = std::max(vmax, v);
        for (int i = 0; i < 256; ++i) {
            auto cell = juce::Rectangle<float>(grid.getX() + (i % 16) * c, grid.getY() + (i / 16) * c, c, c);
            g.setColour(juce::Colour(0xff121617).interpolatedWith(col::kashmir, 0.6f * std::sqrt(st.rd[i] / vmax)));
            g.fillRect(cell.reduced(0.5f));
            const int s = st.cells[i];
            if (s == 0) continue;
            const juce::Colour pin = s == 1 ? juce::Colour(0xffe9e4da) : s == 2 ? col::amber : s == 3 ? col::terracotta.withAlpha(0.7f) : col::petrolGlow;
            g.setColour(pin); g.fillEllipse(cell.reduced(c * (s == 2 ? 0.14f : 0.24f)));
        }
        // events of the last moments: rings at their cells, newest brightest, coloured by category
        const juce::Colour catCol[4] = {col::amber, juce::Colour(0xffd9d4ca), col::petrolGlow, col::kashmir.brighter(0.4f)};
        const int n = (int) std::min<uint64_t>(24, st.oEvWrite);
        for (int a = n - 1; a >= 0; --a) {
            const uint64_t idx = st.oEvWrite - 1 - (uint64_t) a;
            const int j = (int) (idx & 63);
            const float age = (float) a / 24.0f;
            const auto ctr = juce::Point<float>(grid.getX() + (st.oEvX[j] + 0.5f) * c, grid.getY() + ((st.oEvY[j] % 16) + 0.5f) * c);
            const float rad = c * (0.45f + 0.6f * age);
            g.setColour(catCol[st.oEvCat[j] & 3].withAlpha(0.9f * (1.0f - age)));
            g.drawEllipse(ctr.x - rad, ctr.y - rad, 2 * rad, 2 * rad, st.oEvSrc[j] == 3 ? 1.8f : 1.1f);
        }
        drawGlass(g, mat);
        // legend and category totals
        auto side = top.reduced(8, 0).withTrimmedLeft(4);
        static const char* catName[4] = {"IMPULSE", "NOISE", "RESONANT", "MICROTONAL"};
        uint64_t tot = 1; for (auto v : st.oCat) tot += v;
        viz::caption(g, side.withHeight(12), "EVENTS");
        for (int k = 0; k < 4; ++k) {
            auto row = side.withTrimmedTop(16 + k * 34.0f).withHeight(30);
            g.setColour(catCol[k]); g.drawEllipse(row.getX() + 1, row.getY() + 2, 9, 9, 1.4f);
            g.setColour(col::silk); g.setFont(font(7.5f)); g.drawText(catName[k], row.withTrimmedLeft(13).withHeight(13), juce::Justification::centredLeft);
            auto bar = row.withTrimmedTop(16).withHeight(8);
            g.setColour(juce::Colour(0xff0a0c0d)); g.fillRect(bar);
            g.setColour(catCol[k].withAlpha(0.8f)); g.fillRect(bar.withWidth(bar.getWidth() * (float) st.oCat[k] / (float) tot));
        }
        auto states = side.withTrimmedTop(16 + 4 * 34.0f + 6);
        viz::caption(g, states.withHeight(12), "CELLS");
        const juce::Colour stCol[3] = {juce::Colour(0xffe9e4da), col::amber, col::terracotta};
        static const char* stName[3] = {"ACTIVE", "BORN", "DECAY"};
        for (int k = 0; k < 3; ++k) {
            auto row = states.withTrimmedTop(15 + k * 14.0f).withHeight(12);
            g.setColour(stCol[k]); g.fillEllipse(row.getX() + 1, row.getY() + 2, 8, 8);
            g.setColour(col::silk); g.setFont(font(7.5f, false)); g.drawText(stName[k], row.withTrimmedLeft(13), juce::Justification::centredLeft);
        }
        in.removeFromTop(6);

        // 2. generative evolution: population of each state over time
        auto popArea = in.removeFromTop(86);
        drawWindow(g, popArea, juce::Colour(0xff0d0f10));
        viz::caption(g, popArea.reduced(8, 3), "GENERATIVE EVOLUTION  /  POPULATION PER STATE", "", col::terracotta.brighter(0.3f));
        auto pp = popArea.reduced(10, 14).withTrimmedTop(2);
        float pmax = 0.05f; for (auto& h : population) for (int i = 0; i < History<120>::size; ++i) pmax = std::max(pmax, h.at(i));
        for (int k = 0; k < 3; ++k) viz::trace(g, pp, population[k], stCol[k].withAlpha(0.9f), 0.0f, pmax * 1.1f, 1.3f);
        drawGlass(g, popArea);
        in.removeFromTop(6);

        // 3. pulse density + movement through the matrix (row shift per generation)
        auto dens = in;
        drawWindow(g, dens, juce::Colour(0xff0d0f10));
        viz::caption(g, dens.reduced(8, 3), "PULSE DENSITY  /  EVENTS/s", "ROW SHIFT", col::terracotta.brighter(0.3f));
        auto dp = dens.reduced(10, 14).withTrimmedTop(2);
        float dmax = 4.0f; for (int i = 0; i < History<120>::size; ++i) dmax = std::max(dmax, density.at(i));
        const float bw = dp.getWidth() / History<120>::size;
        for (int i = 0; i < History<120>::size; ++i) {
            const float v = density.at(i) / dmax;
            g.setColour(col::terracotta.withAlpha(0.45f + 0.55f * v)); g.fillRect(dp.getX() + i * bw, dp.getBottom() - v * dp.getHeight(), bw - 0.4f, v * dp.getHeight());
        }
        viz::trace(g, dp, genTrail, col::kashmir.brighter(0.3f), 0.0f, 32.0f, 1.2f);
        g.setColour(col::silkDim); g.setFont(font(8.0f, false)); g.drawText(juce::String((int) dmax) + "/s", dp.withHeight(10), juce::Justification::topRight);
        drawGlass(g, dens);
    }
private:
    template <int N> using History = viz::History<N>;
    VisualState st;
    History<120> population[3], density, genTrail;
    uint64_t lastEvents = 0, lastGen = 0; double lastT = 0; float rateSmoothed = 0;
};

// ---------------------------------------------------------------------------------- ENTROPY
class EntropyVisualizer : public juce::Component {
public:
    void update(const VisualState& s) {
        st = s;
        live = s.voices[2] > 0;
        fade = live ? 1.0f : fade * 0.92f;
        if (live) { logistic.push(s.logistic); julia.push(s.julia); }
        float mx = 1, mz = 1;   // attractor auto-fit (grows at once, shrinks slowly)
        for (int i = 0; i < 512; ++i) { mx = std::max(mx, std::abs(s.scopeX[i])); mz = std::max(mz, s.scopeZ[i]); }
        spanX = std::max(mx * 1.1f, spanX * 0.98f); spanZ = std::max(mz * 1.08f, spanZ * 0.98f);
        fb.push(viz::dbNorm(s.eFbPeak * s.eFbPeak, -60.0f));
        repaint();
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        viz::plate(g, r);
        auto in = r.reduced(10, 8);
        g.setColour(col::petrolGlow); g.setFont(font(12.0f)); g.drawText("ENTROPY", in.withHeight(16), juce::Justification::centredLeft);
        g.setColour(col::silkDim); g.setFont(font(8.5f));
        const bool chaotic = st.eRho > 24.74f;
        g.drawText(juce::String::fromUTF8("\xcf\x81 = ") + juce::String(st.eRho, 1) + (chaotic ? "  CHAOTIC" : "  FIXED POINT") + "   /   r = " + juce::String(st.eR, 3),
                   in.withHeight(16), juce::Justification::centredRight);
        in.removeFromTop(20);

        // 1. attractor: x-z projection, brightness = y (depth), newest points brightest
        auto att = in.removeFromTop(200);
        {
        drawWindow(g, att, juce::Colour(0xff050909));
        viz::caption(g, att.reduced(8, 3), "LORENZ ATTRACTOR  /  x-z, DEPTH = y", "", col::petrolGlow.withAlpha(0.8f));
        auto ap = att.reduced(12, 16);
        const auto toS = [&](int i) { return juce::Point<float>(ap.getCentreX() + st.scopeX[i] / spanX * ap.getWidth() * 0.5f, ap.getBottom() - st.scopeZ[i] / spanZ * ap.getHeight()); };
        juce::Graphics::ScopedSaveState clip(g); g.reduceClipRegion(att.reduced(3).toNearestInt());
        g.setColour(col::petrol.withAlpha(0.25f));
        g.drawHorizontalLine((int) ap.getBottom(), ap.getX(), ap.getRight()); g.drawVerticalLine((int) ap.getCentreX(), ap.getY(), ap.getBottom());
        if (fade > 0.02f)
            for (int i = 1; i < 512; ++i) {
                const float a = (float) i / 512.0f, depth = juce::jlimit(0.0f, 1.0f, 0.5f + st.scopeY[i] / 60.0f);
                const auto p0 = toS(i - 1), p1 = toS(i);
                if (p0.getDistanceFrom(p1) > ap.getWidth() * 0.5f) continue;   // kicked by an event: no streak
                g.setColour(col::petrolGlow.interpolatedWith(juce::Colours::white, 0.5f * depth).withAlpha((0.08f + 0.9f * a * a) * fade));
                g.drawLine(p0.x, p0.y, p1.x, p1.y, 0.6f + 1.4f * a);
            }
        if (fade > 0.02f) { const auto h = toS(511); g.setColour(juce::Colours::white.withAlpha(fade)); g.fillEllipse(h.x - 2.5f, h.y - 2.5f, 5, 5); }
        drawGlass(g, att);
        }
        in.removeFromTop(6);

        // 2. oscillator network: phasors of the cross-phase-modulated ring, links = PM index
        auto net = in.removeFromTop(104);
        drawWindow(g, net, juce::Colour(0xff050909));
        viz::caption(g, net.reduced(8, 3), "OSCILLATOR NETWORK  /  RING CROSS-PM", "PM " + juce::String(st.ePm, 2), col::petrolGlow.withAlpha(0.8f));
        auto np = net.reduced(14, 18).withTrimmedTop(2);
        const int nOsc = juce::jlimit(1, 3, st.eNOsc);
        juce::Point<float> ctr[3];
        const float rad = std::min(np.getHeight() * 0.5f, np.getWidth() / 7.0f);
        for (int k = 0; k < 3; ++k) ctr[k] = {np.getX() + np.getWidth() * (k + 0.5f) / 3.0f, np.getCentreY()};
        for (int k = 0; k < nOsc && nOsc > 1; ++k) {
            const int j = (k + 1) % nOsc;
            g.setColour(col::petrol.withAlpha(0.35f + 0.5f * juce::jlimit(0.0f, 1.0f, st.ePm / 3.0f) * fade));
            g.drawLine(ctr[k].x + rad, ctr[k].y, ctr[j].x - rad, ctr[j].y, 1.0f + 2.5f * juce::jlimit(0.0f, 1.0f, st.ePm / 3.0f));
        }
        for (int k = 0; k < 3; ++k) {
            const bool on = k < nOsc;
            g.setColour(on ? col::petrol.withAlpha(0.6f) : col::panelLine); g.drawEllipse(ctr[k].x - rad, ctr[k].y - rad, 2 * rad, 2 * rad, 1.2f);
            if (on && fade > 0.02f) {
                const float a = st.ePhase[k];
                g.setColour(col::petrolGlow.withAlpha(fade)); g.drawLine(ctr[k].x, ctr[k].y, ctr[k].x + std::cos(a) * rad * 0.9f, ctr[k].y - std::sin(a) * rad * 0.9f, 1.8f);
                g.setColour(col::amber.withAlpha(fade)); const float y = st.eOut[k] * rad;
                g.fillEllipse(ctr[k].x + rad + 3, ctr[k].y - y - 2, 4, 4);
            }
            g.setColour(on ? col::silk : col::silkDim); g.setFont(font(8.0f, false));
            g.drawText(juce::String::fromUTF8("\xc3\x97") + juce::String(st.eRatio[k], 2), juce::Rectangle<float>(ctr[k].x - 30, ctr[k].y + rad + 1, 60, 10), juce::Justification::centred);
        }
        drawGlass(g, net);
        in.removeFromTop(6);

        // 3. feedback network activity
        auto fbA = in.removeFromTop(64);
        drawWindow(g, fbA, juce::Colour(0xff050909));
        viz::caption(g, fbA.reduced(8, 3), "FEEDBACK NETWORK  /  OUTPUT LEVEL", "AMOUNT " + juce::String(st.eFbAmt, 2), col::petrolGlow.withAlpha(0.8f));
        auto fp = fbA.reduced(10, 14).withTrimmedTop(2);
        for (int i = 0; i < History<120>::size; ++i) {
            const float v = fb.at(i), bw = fp.getWidth() / History<120>::size;
            if (v <= 0.01f) continue;
            g.setColour(col::petrolGlow.withAlpha(0.3f + 0.6f * v)); g.fillRect(fp.getX() + i * bw, fp.getBottom() - v * fp.getHeight(), bw - 0.4f, v * fp.getHeight());
        }
        drawGlass(g, fbA);
        in.removeFromTop(6);

        // 4. mathematical evolution: logistic orbit (dots reveal period-2/4/chaos) and Julia escape
        auto me = in;
        drawWindow(g, me, juce::Colour(0xff050909));
        viz::caption(g, me.reduced(8, 3), "LOGISTIC ORBIT (AMBER)  /  JULIA ESCAPE (KASHMIR)", "", col::petrolGlow.withAlpha(0.8f));
        auto mp = me.reduced(10, 14).withTrimmedTop(2);
        viz::trace(g, mp, julia, col::kashmir.brighter(0.3f), 0.0f, 1.0f, 1.0f);
        for (int i = 0; i < History<160>::size; ++i) {
            const float x = mp.getX() + mp.getWidth() * (float) i / (History<160>::size - 1), y = mp.getBottom() - logistic.at(i) * mp.getHeight();
            g.setColour(col::amber); g.fillEllipse(x - 1.3f, y - 1.3f, 2.6f, 2.6f);
        }
        drawGlass(g, me);
    }
private:
    template <int N> using History = viz::History<N>;
    VisualState st; bool live = false; float fade = 0, spanX = 24, spanZ = 52;
    History<160> logistic, julia; History<120> fb;
};

// ---------------------------------------------------------------------------------- COMBINED
// System graph (engines, routes, Global Mathematics, Behaviour) + a synchronized timeline of
// all three engines (output level, modulation output, events).
class CombinedOverview : public juce::Component {
public:
    void update(const VisualState& s) {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        const float dt = lastT > 0 ? (float) std::min(0.2, now - lastT) : 1.0f / 30.0f; lastT = now;
        st = s;
        for (int e = 0; e < 3; ++e) {
            lvl[e].push(viz::dbNorm(s.level[e] * s.level[e], -60.0f));
            mod[e].push(s.modOut[e]);
            const uint64_t d = first ? 0 : s.engineEvents[e] - std::min(s.engineEvents[e], lastEv[e]);
            evs[e].push((float) d); lastEv[e] = s.engineEvents[e];
            if (d > 0) pulse[e] = 1.0f; else pulse[e] *= 0.85f;
        }
        for (int r = 0; r < kNumRoutes; ++r) {
            const uint64_t d = first ? 0 : s.routeEvents[r] - std::min(s.routeEvents[r], lastRoute[r]);
            for (uint64_t k = 0; k < std::min<uint64_t>(d, 3); ++k) if (particles.size() < 120) particles.push_back({r, -0.15f * (float) k});
            lastRoute[r] = s.routeEvents[r];
        }
        for (auto& p : particles) p.t += dt / 0.45f;
        particles.erase(std::remove_if(particles.begin(), particles.end(), [](const Particle& p) { return p.t >= 1.0f; }), particles.end());
        first = false;
        repaint();
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        viz::plate(g, r);
        auto in = r.reduced(10, 8);
        g.setColour(col::silk); g.setFont(font(12.0f)); g.drawText("COMBINED OVERVIEW", in.withHeight(16), juce::Justification::centredLeft);
        g.setColour(col::silkDim); g.setFont(font(8.5f));
        g.drawFittedText(in.getWidth() > 800 ? "ROUTE WIDTH = MODULATION  /  PARTICLES = ROUTED EVENTS  /  DASHED = AUDIO ROUTE  /  CENTRE = GLOBAL MATHEMATICS + BEHAVIOUR"
                                             : "WIDTH = MODULATION  /  PARTICLES = EVENTS  /  DASHED = AUDIO",
                         in.withHeight(16).withTrimmedLeft(170).toNearestInt(), juce::Justification::centredLeft, 1, 0.9f);
        in.removeFromTop(20);
        auto graph = in.removeFromLeft(std::min(400.0f, in.getWidth() * 0.6f));
        drawWindow(g, graph, juce::Colour(0xff0c1011));
        drawGraph(g, graph.reduced(12));
        drawGlass(g, graph);
        in.removeFromLeft(8);
        drawWindow(g, in, juce::Colour(0xff0c1011));
        drawTimeline(g, in.reduced(10, 8));
        drawGlass(g, in);
    }
private:
    struct Particle { int route; float t; };
    template <int N> using History = viz::History<N>;
    VisualState st; double lastT = 0; bool first = true;
    History<180> lvl[3], mod[3], evs[3];
    uint64_t lastEv[3] {}, lastRoute[kNumRoutes] {}; float pulse[3] {};
    std::vector<Particle> particles;

    juce::Point<float> node(int e, juce::Rectangle<float> a) const {
        const juce::Point<float> p[3] = {{0.16f, 0.78f}, {0.5f, 0.16f}, {0.84f, 0.78f}};
        return {a.getX() + a.getWidth() * p[e].x, a.getY() + a.getHeight() * p[e].y};
    }
    // quadratic route curve; the two directions bow to opposite sides
    void routeCurve(int r, juce::Rectangle<float> a, juce::Point<float>& p0, juce::Point<float>& c, juce::Point<float>& p1) const {
        p0 = node(kRouteSrc[r], a); p1 = node(kRouteDst[r], a);
        const auto m = (p0 + p1) * 0.5f; const auto d = p1 - p0;
        const juce::Point<float> n {-d.y, d.x}; const float len = std::max(1.0f, d.getDistanceFromOrigin());
        c = m + n * (26.0f / len);
    }
    static juce::Point<float> bez(juce::Point<float> a, juce::Point<float> c, juce::Point<float> b, float t) {
        const float u = 1 - t; return a * (u * u) + c * (2 * u * t) + b * (t * t);
    }
    void drawGraph(juce::Graphics& g, juce::Rectangle<float> a) {
        const float nodeR = 26.0f;
        // Global Mathematics + Behaviour in the centre, spokes = their modulation of each engine
        const auto centre = juce::Point<float>(a.getCentreX(), a.getY() + a.getHeight() * 0.58f);
        for (int e = 0; e < 3; ++e) {
            const float w = std::abs(st.gmOut[e]) * st.gmDepth;
            g.setColour(col::silkDim.withAlpha(0.15f + 0.6f * std::min(1.0f, w)));
            const auto p = node(e, a);
            juce::Path dash; dash.startNewSubPath(centre); dash.lineTo(p);
            const float pat[2] = {2.0f, 3.0f};
            juce::PathStrokeType(0.8f + 3.0f * std::min(1.0f, w)).createDashedStroke(dash, dash, pat, 2);
            g.fillPath(dash);
        }
        g.setColour(juce::Colour(0xff1a1f20)); g.fillEllipse(centre.x - 22, centre.y - 22, 44, 44);
        if (st.bhOn) {
            juce::Path arc; arc.addCentredArc(centre.x, centre.y, 25, 25, 0, 0, st.bhPhase * juce::MathConstants<float>::twoPi, true);
            g.setColour(col::amber.withAlpha(0.8f)); g.strokePath(arc, juce::PathStrokeType(2.5f));
        }
        g.setColour(col::silkDim); g.drawEllipse(centre.x - 22, centre.y - 22, 44, 44, 1.0f);
        g.setColour(col::silk); g.setFont(font(7.5f));
        g.drawText("MATH", juce::Rectangle<float>(centre.x - 22, centre.y - 12, 44, 10), juce::Justification::centred);
        g.setFont(font(7.0f, false)); g.setColour(col::silkDim);
        g.drawText(globalAlgorithmName(st.gmAlgo), juce::Rectangle<float>(centre.x - 30, centre.y - 1, 60, 10), juce::Justification::centred);
        // routes
        for (int rt = 0; rt < kNumRoutes; ++rt) {
            juce::Point<float> p0, c, p1; routeCurve(rt, a, p0, c, p1);
            // trim to node rims
            juce::Path path; path.startNewSubPath(bez(p0, c, p1, 0.14f));
            for (int i = 1; i <= 20; ++i) path.lineTo(bez(p0, c, p1, 0.14f + 0.72f * i / 20.0f));
            const juce::Colour src = viz::engineColour(kRouteSrc[rt]);
            const float m = std::abs(st.routeMod[rt]);
            if (st.audioSafety[rt] >= 0) {   // audio route on: dashed, terracotta when the stability monitor reduced its gain
                juce::Path d; const float pat[2] = {5.0f, 4.0f};
                juce::PathStrokeType(1.4f).createDashedStroke(d, path, pat, 2);
                g.setColour((st.audioSafety[rt] < 0.99f ? col::terracotta : src).withAlpha(0.7f)); g.fillPath(d);
            }
            g.setColour(src.withAlpha(0.18f + 0.7f * std::min(1.0f, m)));
            g.strokePath(path, juce::PathStrokeType(0.8f + 5.0f * std::min(1.0f, m)));
            // arrow head
            const auto tip = bez(p0, c, p1, 0.86f), before = bez(p0, c, p1, 0.80f);
            const auto dir = (tip - before) / std::max(0.001f, tip.getDistanceFrom(before));
            juce::Path head; head.addTriangle(tip, tip - dir * 8 + juce::Point<float>(-dir.y, dir.x) * 4, tip - dir * 8 - juce::Point<float>(-dir.y, dir.x) * 4);
            g.fillPath(head);
        }
        for (const auto& p : particles) {
            if (p.t < 0) continue;
            juce::Point<float> p0, c, p1; routeCurve(p.route, a, p0, c, p1);
            const auto q = bez(p0, c, p1, 0.14f + 0.72f * p.t);
            g.setColour(juce::Colours::white.withAlpha(0.9f)); g.fillEllipse(q.x - 2.5f, q.y - 2.5f, 5, 5);
            g.setColour(viz::engineColour(kRouteSrc[p.route]).withAlpha(0.4f)); g.fillEllipse(q.x - 5, q.y - 5, 10, 10);
        }
        // engine nodes: fill = output level, ring flash = events emitted
        for (int e = 0; e < 3; ++e) {
            const auto p = node(e, a); const juce::Colour ec = viz::engineColour(e);
            const float lv = viz::dbNorm(st.level[e] * st.level[e], -60.0f);
            if (pulse[e] > 0.05f) { g.setColour(ec.withAlpha(0.5f * pulse[e])); g.drawEllipse(p.x - nodeR - 6 * (1 - pulse[e]) - 3, p.y - nodeR - 6 * (1 - pulse[e]) - 3, 2 * (nodeR + 6 * (1 - pulse[e]) + 3), 2 * (nodeR + 6 * (1 - pulse[e]) + 3), 2.0f); }
            g.setColour(juce::Colour(0xff141819)); g.fillEllipse(p.x - nodeR, p.y - nodeR, 2 * nodeR, 2 * nodeR);
            g.setColour(ec.withAlpha(st.engineOn[e] ? 0.25f + 0.75f * lv : 0.1f)); g.fillEllipse(p.x - nodeR * lv, p.y - nodeR * lv, 2 * nodeR * lv, 2 * nodeR * lv);
            g.setColour(st.engineOn[e] ? ec : col::silkDim); g.drawEllipse(p.x - nodeR, p.y - nodeR, 2 * nodeR, 2 * nodeR, 1.6f);
            g.setColour(col::silk); g.setFont(font(8.0f));
            g.drawText(viz::engineName(e), juce::Rectangle<float>(p.x - 40, p.y + nodeR + 2, 80, 11), juce::Justification::centred);
        }
    }
    void drawTimeline(juce::Graphics& g, juce::Rectangle<float> a) {
        if (a.getWidth() > 400) viz::caption(g, a.withHeight(12), "SYNCHRONISED TIMELINE  /  LAST 6 s", "OUTPUT LEVEL  /  MODULATION OUTPUT (WHITE)  /  EVENTS");
        else viz::caption(g, a.withHeight(12), "TIMELINE  /  6 s");
        a.removeFromTop(14);
        const float laneH = a.getHeight() / 3.0f;
        for (int e = 0; e < 3; ++e) {
            auto lane = juce::Rectangle<float>(a.getX(), a.getY() + e * laneH, a.getWidth(), laneH).reduced(0, 3);
            const juce::Colour ec = viz::engineColour(e);
            const float labelW = a.getWidth() > 400 ? 72.0f : 16.0f;
            g.setColour(ec); g.setFont(font(8.0f)); g.drawText(a.getWidth() > 400 ? juce::String(viz::engineName(e)) : juce::String(viz::engineName(e)).substring(0, 1), lane.withWidth(labelW - 2), juce::Justification::centredLeft);
            auto plot = lane.withTrimmedLeft(labelW);
            g.setColour(juce::Colour(0xff141a1b)); g.fillRect(plot);
            const int N = History<180>::size; const float bw = plot.getWidth() / N;
            juce::Path area; area.startNewSubPath(plot.getX(), plot.getBottom());
            for (int i = 0; i < N; ++i) area.lineTo(plot.getX() + i * bw, plot.getBottom() - lvl[e].at(i) * plot.getHeight());
            area.lineTo(plot.getRight(), plot.getBottom()); area.closeSubPath();
            g.setColour(ec.withAlpha(0.35f)); g.fillPath(area);
            viz::trace(g, plot, mod[e], juce::Colours::white.withAlpha(0.55f), 0.0f, 1.0f, 1.0f);
            for (int i = 0; i < N; ++i) {
                const float v = evs[e].at(i);
                if (v <= 0) continue;
                g.setColour(ec); g.fillRect(plot.getX() + i * bw, plot.getY(), std::max(1.5f, bw - 0.3f), std::min(plot.getHeight() * 0.35f, 4.0f + 2.0f * v));
            }
        }
    }
};

// ---------------------------------------------------------------------------------- page
class VisualizerPage : public juce::Component {
public:
    VisualizerPage() { for (auto* c : std::initializer_list<juce::Component*> {&matterV, &organismV, &entropyV, &combined}) addAndMakeVisible(c); }
    void resized() override {
        auto r = getLocalBounds();
        r.removeFromTop(32);
        auto top = r.removeFromTop(512);
        const int w = (top.getWidth() - 16) / 3;
        matterV.setBounds(top.removeFromLeft(w)); top.removeFromLeft(8);
        organismV.setBounds(top.removeFromLeft(w)); top.removeFromLeft(8);
        entropyV.setBounds(top);
        r.removeFromTop(8);
        combined.setBounds(r);
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat().withHeight(28);
        g.setColour(col::silk); g.setFont(font(17.0f)); g.drawText("LIVE STATE VISUALIZER", r, juce::Justification::centredLeft);
        g.setColour(col::silkDim); g.setFont(font(9.0f));
        g.drawText("EVERY TRACE IS ACTUAL DSP / MATHEMATICAL STATE  /  LOCK-FREE, ~60 Hz FROM THE AUDIO THREAD", r.withTrimmedLeft(240), juce::Justification::centredLeft);
    }
    void update(const VisualState& s) { matterV.update(s); organismV.update(s); entropyV.update(s); combined.update(s); }
private:
    MatterVisualizer matterV; OrganismVisualizer organismV; EntropyVisualizer entropyV; CombinedOverview combined;
};

} // namespace matter::ui
