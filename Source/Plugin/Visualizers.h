// Live state visualizers. Every pixel is driven by DSP / mathematical state read
// from the lock-free VisualState snapshot — nothing here is decorative animation.
#pragma once
#include "MatterLookAndFeel.h"
#include "VisualState.h"
#include <deque>

namespace matter::ui {

// Recessed instrument window with bevel + glass reflection.
inline void drawWindow(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour inner = col::glass) {
    g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillRoundedRectangle(r.translated(0, 1.5f), 4.0f);
    juce::ColourGradient bevel(juce::Colour(0xff111314), r.getX(), r.getY(), juce::Colour(0xff4b5053), r.getRight(), r.getBottom(), false);
    g.setGradientFill(bevel); g.fillRoundedRectangle(r, 4.0f);
    g.setColour(inner); g.fillRoundedRectangle(r.reduced(3.0f), 2.5f);
}
inline void drawGlass(juce::Graphics& g, juce::Rectangle<float> r) {
    juce::ColourGradient refl(juce::Colours::white.withAlpha(0.06f), r.getX(), r.getY(), juce::Colours::transparentWhite, r.getX(), r.getCentreY(), false);
    g.setGradientFill(refl); g.fillRoundedRectangle(r.reduced(3.0f).withHeight(r.getHeight() * 0.45f), 2.5f);
}

// MATTER: modal resonance meter — one bar per vibration mode at its log-frequency position,
// height = mode energy (dB). Shows morphing, damping, deformation glide and coupling directly.
class MatterModesView : public juce::Component {
public:
    void update(const VisualState& s, bool on) {
        for (int k = 0; k < 24; ++k) {
            const float db = 10.0f * std::log10(std::max(1e-12f, s.modeEnergy[k]));
            const float target = juce::jlimit(0.0f, 1.0f, (db + 90.0f) / 90.0f) * (on ? 1.0f : 0.0f);
            level[k] = std::max(target, level[k] * 0.86f);
            freq[k] = s.modeFreq[k];
        }
        repaint();
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        drawWindow(g, r, juce::Colour(0xff0f0d0a));
        auto in = r.reduced(10.0f, 12.0f).withTrimmedBottom(10.0f);
        g.setFont(font(8.5f, false));
        for (float f : {50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f}) {
            const float x = in.getX() + xFor(f) * in.getWidth();
            g.setColour(col::amberDim.withAlpha(0.35f)); g.drawVerticalLine((int) x, in.getY(), in.getBottom());
            g.setColour(col::amberDim);
            g.drawText(f >= 1000 ? juce::String((int) (f / 1000)) + "k" : juce::String((int) f), juce::Rectangle<float>(x - 15, in.getBottom() + 1, 30, 10), juce::Justification::centred);
        }
        for (int k = 0; k < 24; ++k) {
            if (freq[k] <= 0) continue;
            const float x = in.getX() + xFor(freq[k]) * in.getWidth();
            const float hgt = level[k] * in.getHeight();
            g.setColour(col::amber.withAlpha(0.18f)); g.fillRect(x - 3.0f, in.getBottom() - hgt, 6.0f, hgt);
            g.setColour(col::amber.withAlpha(0.55f + 0.45f * level[k])); g.fillRect(x - 1.0f, in.getBottom() - hgt, 2.0f, hgt);
            g.fillEllipse(x - 2.0f, in.getBottom() - hgt - 2.0f, 4.0f, 4.0f);
        }
        g.setColour(col::amber.withAlpha(0.8f)); g.setFont(font(9.0f));
        g.drawText("RESONANT MODES  /  ENERGY dB", r.reduced(10, 4), juce::Justification::topLeft);
        drawGlass(g, r);
    }
private:
    static float xFor(float f) { return juce::jlimit(0.0f, 1.0f, std::log(f / 30.0f) / std::log(14000.0f / 30.0f)); }
    float level[24] {}, freq[24] {};
};

// ORGANISM: 16 x 16 pin matrix showing the live cellular-automaton state; the reaction–diffusion
// field tints the sockets (the field that chooses each event's sound category).
class OrganismMatrixView : public juce::Component {
public:
    void update(const VisualState& s, bool on) { std::memcpy(cells, s.cells, 256); std::memcpy(rd, s.rd, sizeof rd); gen = s.generation; events = s.events; active = on; repaint(); }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        // perforated aluminium plate
        juce::ColourGradient plate(juce::Colour(0xffc9cbcb), r.getX(), r.getY(), juce::Colour(0xff9b9fa1), r.getRight(), r.getBottom(), false);
        g.setGradientFill(plate); g.fillRoundedRectangle(r, 4.0f);
        g.setColour(juce::Colour(0xff6f7375)); g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
        auto grid = r.reduced(16.0f, 14.0f).withTrimmedTop(8.0f);
        const float cell = std::min(grid.getWidth(), grid.getHeight()) / 16.0f;
        grid = grid.withSizeKeepingCentre(cell * 16, cell * 16);
        float vmax = 1e-6f; for (float v : rd) vmax = std::max(vmax, v);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x) {
                const auto c = juce::Point<float>(grid.getX() + (x + 0.5f) * cell, grid.getY() + (y + 0.5f) * cell);
                const float hole = cell * 0.30f;
                const float f = std::sqrt(rd[y * 16 + x] / vmax);
                g.setColour(juce::Colour(0xff1c1e1f).interpolatedWith(col::kashmir, 0.55f * f));
                g.fillEllipse(c.x - hole, c.y - hole, 2 * hole, 2 * hole);
                const uint8_t st = active ? cells[y * 16 + x] : 0;
                if (st == 0) continue;
                juce::Colour pin = st == 1 ? juce::Colour(0xffe9e4da) : st == 2 ? col::amber : st == 3 ? col::terracotta.withAlpha(0.75f) : col::petrolGlow;
                const float pr = cell * (st == 2 ? 0.42f : 0.36f);
                if (st == 2) { g.setColour(col::amber.withAlpha(0.3f)); g.fillEllipse(c.x - pr * 1.5f, c.y - pr * 1.5f, pr * 3, pr * 3); }
                g.setColour(juce::Colours::black.withAlpha(0.35f)); g.fillEllipse(c.x - pr + 1, c.y - pr + 1.5f, 2 * pr, 2 * pr);
                juce::ColourGradient pg(pin.brighter(0.4f), c.x - pr * 0.5f, c.y - pr * 0.6f, pin.darker(0.4f), c.x + pr, c.y + pr, true);
                g.setGradientFill(pg); g.fillEllipse(c.x - pr, c.y - pr, 2 * pr, 2 * pr);
            }
        g.setColour(juce::Colour(0xff2b2e30)); g.setFont(font(9.0f));
        g.drawText("CELL MATRIX  /  GEN " + juce::String((juce::int64) gen) + "  /  EVENTS " + juce::String((juce::int64) events),
                   r.reduced(10, 3), juce::Justification::topLeft);
    }
private:
    uint8_t cells[256] {}; float rd[256] {}; uint64_t gen = 0, events = 0; bool active = true;
};

// ENTROPY: round CRT oscilloscope plotting the Lorenz attractor trajectory (x–z plane) of the
// most recent voice, plus logistic-map and Julia read-outs.
class EntropyScopeView : public juce::Component {
public:
    void update(const VisualState& s, bool on) {
        live = on && s.voices[2] > 0;
        fade = live ? 1.0f : fade * 0.9f;
        for (int i = 0; i < 128; ++i) pts[i] = {s.scopeX[384 + i], s.scopeZ[384 + i]};
        lx = s.scopeX[511]; logi = s.logistic; julia = s.julia; repaint();
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        drawWindow(g, r, juce::Colour(0xff15191a));
        auto scope = r.reduced(8.0f).withWidth(r.getHeight() - 16.0f);
        g.setColour(juce::Colour(0xff050909)); g.fillEllipse(scope);
        g.setColour(col::petrol.withAlpha(0.25f));
        const auto c = scope.getCentre(); const float rad = scope.getWidth() * 0.5f;
        for (int i = 1; i < 4; ++i) g.drawEllipse(c.x - rad * i / 4, c.y - rad * i / 4, rad * i / 2, rad * i / 2, 0.6f);
        g.drawHorizontalLine((int) c.y, scope.getX(), scope.getRight()); g.drawVerticalLine((int) c.x, scope.getY(), scope.getBottom());
        juce::Path lens; lens.addEllipse(scope.reduced(2.0f));
        juce::Graphics::ScopedSaveState keep(g); g.reduceClipRegion(lens);   // the trace stays on the tube face
        if (fade > 0.02f)
            for (int i = 1; i < 128; ++i) {
                const float a = (float) i / 128.0f;
                auto p0 = toScreen(pts[i - 1], c, rad), p1 = toScreen(pts[i], c, rad);
                g.setColour(col::petrolGlow.withAlpha((0.10f + 0.85f * a * a) * fade));
                g.drawLine(p0.x, p0.y, p1.x, p1.y, 0.9f + 1.3f * a);
            }
        g.setColour(juce::Colours::white.withAlpha(0.05f)); g.fillEllipse(scope.reduced(rad * 0.2f).translated(-rad * 0.15f, -rad * 0.25f).withHeight(rad * 0.5f));
        g.setColour(col::petrol.darker(0.3f)); g.drawEllipse(scope, 2.0f);
        // read-outs
        auto info = r.withTrimmedLeft(scope.getRight() - r.getX() + 8).reduced(4, 10).withTrimmedRight(6);
        auto line = [&](const juce::String& k, float v, int row) {
            auto rr = info.withHeight(34.0f).translated(0, row * 40.0f);
            g.setColour(col::silkDim); g.setFont(font(8.5f)); g.drawText(k, rr.withHeight(12), juce::Justification::topLeft);
            g.setColour(col::silk); g.setFont(font(9.0f, false)); g.drawText(juce::String(v, 3), rr.withHeight(12), juce::Justification::topRight);
            g.setColour(juce::Colour(0xff0a0c0d)); g.fillRect(rr.withTrimmedTop(14).withHeight(10));
            g.setColour(col::petrolGlow); g.fillRect(rr.withTrimmedTop(14).withHeight(10).withWidth(rr.getWidth() * juce::jlimit(0.0f, 1.0f, v)).reduced(0, 2));
        };
        line("LORENZ x", juce::jlimit(0.0f, 1.0f, 0.5f + lx / 50.0f), 0);
        line("LOGISTIC x(n)", logi, 1);
        line("JULIA ESCAPE", julia, 2);
        g.setColour(col::petrolGlow.withAlpha(0.8f)); g.setFont(font(9.0f));
        g.drawText("LORENZ  x / z", scope.reduced(0, 6), juce::Justification::centredTop);
    }
private:
    static juce::Point<float> toScreen(juce::Point<float> p, juce::Point<float> c, float rad) {
        return {c.x + p.x / 25.0f * rad * 0.85f, c.y + rad * 0.85f - p.y / 55.0f * rad * 1.7f};
    }
    juce::Point<float> pts[128];
    float logi = 0, julia = 0, lx = 0, fade = 0; bool live = false;
};

// Analog VU-style meter with amber backlight (needle ballistics ~300 ms).
class VuMeter : public juce::Component {
public:
    void setLevel(float peak) {
        const float db = 20.0f * std::log10(std::max(1e-5f, peak));
        const float t = juce::jlimit(0.0f, 1.0f, (db + 40.0f) / 43.0f);
        needle += (t - needle) * 0.18f; repaint();
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        drawWindow(g, r, juce::Colour(0xff2a1d0d));
        auto face = r.reduced(6.0f);
        juce::ColourGradient lamp(juce::Colour(0xfff6c46d), face.getCentreX(), face.getBottom(), juce::Colour(0xffb5741f), face.getCentreX(), face.getY(), true);
        g.setGradientFill(lamp); g.fillRoundedRectangle(face, 2.0f);
        const juce::Point<float> pivot {face.getCentreX(), face.getBottom() + face.getHeight() * 0.35f};
        const float len = face.getHeight() * 1.05f;
        g.setFont(font(8.0f));
        const int marks[] = {-40, -30, -20, -10, -5, 0, 3};
        for (int m : marks) {
            const float t = (m + 40.0f) / 43.0f, ang = juce::jmap(t, -0.78f, 0.78f);
            const auto p0 = pivot + juce::Point<float>(std::sin(ang), -std::cos(ang)) * (len * 0.82f);
            const auto p1 = pivot + juce::Point<float>(std::sin(ang), -std::cos(ang)) * (len * 0.92f);
            g.setColour(m > 0 ? juce::Colour(0xffa3301a) : juce::Colour(0xff2b1a08)); g.drawLine({p0, p1}, 1.3f);
            const auto pt = pivot + juce::Point<float>(std::sin(ang), -std::cos(ang)) * (len * 0.70f);
            if (m == -20 || m == -10 || m == 0 || m == 3)
                g.drawText(m > 0 ? "+" + juce::String(m) : juce::String(m), juce::Rectangle<float>(pt.x - 12, pt.y - 5, 24, 10), juce::Justification::centred);
        }
        g.setColour(juce::Colour(0xff2b1a08)); g.setFont(font(10.0f)); g.drawText("VU", face.withTrimmedTop(face.getHeight() * 0.70f), juce::Justification::centredTop);
        const float ang = juce::jmap(needle, -0.78f, 0.78f);
        g.setColour(juce::Colour(0xff1a1410));
        g.drawLine({pivot + juce::Point<float>(std::sin(ang), -std::cos(ang)) * (len * 0.3f), pivot + juce::Point<float>(std::sin(ang), -std::cos(ang)) * (len * 0.96f)}, 1.4f);
        drawGlass(g, r);
    }
private:
    float needle = 0;
};

// Cockpit-style round gauge (CPU load).
class RoundGauge : public juce::Component {
public:
    explicit RoundGauge(juce::String t) : title(std::move(t)) {}
    void setValue(float v) { value += (v - value) * 0.25f; repaint(); }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat(); const float s = std::min(r.getWidth(), r.getHeight());
        auto d = r.withSizeKeepingCentre(s, s).reduced(2.0f);
        g.setColour(juce::Colour(0xff5d6163)); g.fillEllipse(d);
        g.setColour(juce::Colour(0xff0c0d0e)); g.fillEllipse(d.reduced(4.0f));
        const auto c = d.getCentre(); const float rad = d.getWidth() * 0.5f - 6.0f;
        g.setFont(font(8.0f));
        for (int i = 0; i <= 10; ++i) {
            const float ang = juce::jmap((float) i / 10.0f, -2.35f, 2.35f);
            const juce::Point<float> u {std::sin(ang), -std::cos(ang)};
            g.setColour(i >= 8 ? col::terracotta : col::silk);
            g.drawLine({c + u * (rad * (i % 5 ? 0.86f : 0.78f)), c + u * rad}, i % 5 ? 1.0f : 1.6f);
            if (i % 5 == 0) { g.setColour(col::silk); auto pt = c + u * (rad * 0.62f); g.drawText(juce::String(i * 10), juce::Rectangle<float>(pt.x - 12, pt.y - 6, 24, 12), juce::Justification::centred); }
        }
        g.setColour(col::silkDim); g.drawText(title, d.withTrimmedTop(d.getHeight() * 0.27f).withHeight(12), juce::Justification::centred);
        const float ang = juce::jmap(juce::jlimit(0.0f, 1.0f, value), -2.35f, 2.35f);
        const juce::Point<float> u {std::sin(ang), -std::cos(ang)};
        g.setColour(juce::Colour(0xfff4f1ea)); g.drawLine({c - u * (rad * 0.15f), c + u * (rad * 0.9f)}, 2.0f);
        g.setColour(juce::Colour(0xff3a3d3f)); g.fillEllipse(c.x - 4, c.y - 4, 8, 8);
    }
private:
    juce::String title; float value = 0;
};

// Mechanical drum counter (voices).
class DrumCounter : public juce::Component {
public:
    void setValue(int v) { if (v != value) { value = v; repaint(); } }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff0b0c0d)); g.fillRoundedRectangle(r, 2.0f);
        const juce::String s = juce::String(value).paddedLeft('0', 2);
        const float w = r.getWidth() / 2.0f;
        for (int i = 0; i < 2; ++i) {
            auto cell = juce::Rectangle<float>(r.getX() + i * w, r.getY(), w, r.getHeight()).reduced(1.5f);
            juce::ColourGradient dg(juce::Colour(0xff3c3f41), cell.getX(), cell.getY(), juce::Colour(0xff1c1e1f), cell.getX(), cell.getCentreY(), false);
            dg.addColour(1.0, juce::Colour(0xff3c3f41)); g.setGradientFill(dg); g.fillRect(cell);
            g.setColour(col::silk); g.setFont(font(r.getHeight() * 0.7f)); g.drawText(s.substring(i, i + 1), cell, juce::Justification::centred);
        }
    }
private:
    int value = 0;
};

} // namespace matter::ui
