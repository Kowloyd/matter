// MATTER visual identity: retro-industrial laboratory instrument.
// Anthracite enclosure, brushed-aluminium header, black bakelite knobs with a
// knurled skirt and white index line, metal bat switches, amber indicators,
// accents in terracotta, petrol blue and kashmir blue.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace matter::ui {

namespace col {
    const juce::Colour anthracite   {0xff25282a};
    const juce::Colour anthraciteHi {0xff303437};
    const juce::Colour panelLine    {0xff44494c};
    const juce::Colour silk         {0xffd9d4ca};   // silkscreen print
    const juce::Colour silkDim      {0xff8d8a84};
    const juce::Colour aluminium    {0xffb8bbbc};
    const juce::Colour aluminiumDk  {0xff7d8183};
    const juce::Colour bakelite     {0xff141516};
    const juce::Colour amber        {0xfff2a23c};
    const juce::Colour amberDim     {0xff6b4a1f};
    const juce::Colour terracotta   {0xffc4623f};
    const juce::Colour petrol       {0xff2f8088};
    const juce::Colour petrolGlow   {0xff5fd0c8};
    const juce::Colour kashmir      {0xff5a7699};
    const juce::Colour glass        {0xff0d1112};
}

inline juce::Font font(float h, bool bold = true) {
    return juce::Font(juce::FontOptions(h, bold ? juce::Font::bold : juce::Font::plain)).withExtraKerningFactor(0.06f);
}

inline void drawScrew(juce::Graphics& g, juce::Point<float> c, float r, float angle) {
    juce::ColourGradient grad(juce::Colour(0xffd0d2d2), c.x - r, c.y - r, juce::Colour(0xff6c7072), c.x + r, c.y + r, false);
    g.setGradientFill(grad); g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r);
    g.setColour(juce::Colour(0xff3a3d3f)); g.drawEllipse(c.x - r, c.y - r, 2 * r, 2 * r, 0.8f);
    g.setColour(juce::Colour(0xff2c2f30));
    const float dx = std::cos(angle) * r * 0.75f, dy = std::sin(angle) * r * 0.75f;
    g.drawLine(c.x - dx, c.y - dy, c.x + dx, c.y + dy, 1.4f);
}

class MatterLookAndFeel : public juce::LookAndFeel_V4 {
public:
    MatterLookAndFeel() {
        setColour(juce::ComboBox::backgroundColourId, col::glass);
        setColour(juce::ComboBox::textColourId, col::amber);
        setColour(juce::ComboBox::outlineColourId, col::panelLine);
        setColour(juce::ComboBox::arrowColourId, col::amber);
        setColour(juce::PopupMenu::backgroundColourId, col::anthracite);
        setColour(juce::PopupMenu::textColourId, col::silk);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, col::terracotta);
        setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour(juce::Slider::textBoxTextColourId, col::silk);
        setColour(juce::TooltipWindow::backgroundColourId, col::anthraciteHi);
        setColour(juce::TooltipWindow::textColourId, col::silk);
    }

    // Bakelite knob: printed 0..10 scale on the panel, knurled skirt, domed cap, white index.
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override {
        auto b = juce::Rectangle<float>((float) x, (float) y, (float) w, (float) h).reduced(2.0f);
        const float size = std::min(b.getWidth(), b.getHeight());
        const auto c = b.getCentre();
        const float rScale = size * 0.5f, rSkirt = size * 0.37f, rCap = size * 0.27f;
        // scale ticks
        const bool accent = s.getProperties().contains("accent");
        for (int i = 0; i <= 10; ++i) {
            const float t = (float) i / 10.0f, ang = a0 + t * (a1 - a0) - juce::MathConstants<float>::halfPi;
            const float r0 = rScale * (i % 5 == 0 ? 0.80f : 0.84f), r1 = rScale * 0.95f;
            g.setColour(t <= pos + 1e-4f && accent ? col::amber.withAlpha(0.9f) : col::silkDim);
            g.drawLine(c.x + r0 * std::cos(ang), c.y + r0 * std::sin(ang), c.x + r1 * std::cos(ang), c.y + r1 * std::sin(ang), i % 5 == 0 ? 1.4f : 0.9f);
        }
        // shadow
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillEllipse(c.x - rSkirt + 1.5f, c.y - rSkirt + 2.5f, 2 * rSkirt, 2 * rSkirt);
        // knurled skirt
        g.setColour(col::bakelite); g.fillEllipse(c.x - rSkirt, c.y - rSkirt, 2 * rSkirt, 2 * rSkirt);
        g.setColour(juce::Colour(0xff2a2c2e));
        const int ridges = 28;
        for (int i = 0; i < ridges; ++i) {
            const float ang = (float) i / ridges * juce::MathConstants<float>::twoPi + pos * 2.0f;
            g.drawLine(c.x + rCap * 1.02f * std::cos(ang), c.y + rCap * 1.02f * std::sin(ang),
                       c.x + rSkirt * 0.97f * std::cos(ang), c.y + rSkirt * 0.97f * std::sin(ang), 1.0f);
        }
        // domed cap
        juce::ColourGradient cap(juce::Colour(0xff4a4d50), c.x - rCap * 0.6f, c.y - rCap * 0.8f, col::bakelite, c.x + rCap * 0.5f, c.y + rCap * 0.9f, true);
        g.setGradientFill(cap); g.fillEllipse(c.x - rCap, c.y - rCap, 2 * rCap, 2 * rCap);
        g.setColour(juce::Colours::black); g.drawEllipse(c.x - rCap, c.y - rCap, 2 * rCap, 2 * rCap, 1.0f);
        // index line
        const float ang = a0 + pos * (a1 - a0) - juce::MathConstants<float>::halfPi;
        g.setColour(s.isEnabled() ? juce::Colour(0xfff4f1ea) : col::silkDim);
        g.drawLine(c.x + rCap * 0.25f * std::cos(ang), c.y + rCap * 0.25f * std::sin(ang),
                   c.x + rSkirt * 0.92f * std::cos(ang), c.y + rSkirt * 0.92f * std::sin(ang), 2.2f);
    }

    // Metal bat-handle toggle switch with an amber lamp beside it.
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool hover, bool) override {
        auto r = b.getLocalBounds().toFloat();
        const bool on = b.getToggleState();
        const float plate = std::min(r.getHeight() - 4.0f, 24.0f);
        auto base = juce::Rectangle<float>(plate * 0.8f, plate).withCentre({r.getX() + plate * 0.5f + 2.0f, r.getCentreY()});
        juce::ColourGradient pg(col::aluminium, base.getX(), base.getY(), col::aluminiumDk, base.getRight(), base.getBottom(), false);
        g.setGradientFill(pg); g.fillRoundedRectangle(base, 2.5f);
        g.setColour(juce::Colour(0xff3c4042)); g.drawRoundedRectangle(base, 2.5f, 0.8f);
        const auto c = base.getCentre();
        g.setColour(juce::Colour(0xff2a2d2f)); g.fillEllipse(c.x - plate * 0.22f, c.y - plate * 0.22f, plate * 0.44f, plate * 0.44f);
        // lever
        const float dir = on ? -1.0f : 1.0f, len = plate * 0.62f;
        juce::Path lever;
        lever.addRoundedRectangle(c.x - plate * 0.09f, c.y + (dir < 0 ? -len : 0), plate * 0.18f, len, plate * 0.09f);
        juce::ColourGradient lg(juce::Colour(0xfff0f0ee), c.x - 3, c.y, juce::Colour(0xff8f9395), c.x + 3, c.y, false);
        g.setGradientFill(lg); g.fillPath(lever);
        g.setColour(juce::Colour(0xffe8e8e6)); g.fillEllipse(c.x - plate * 0.13f, c.y + dir * len - plate * 0.13f, plate * 0.26f, plate * 0.26f);
        // lamp
        const float lr = plate * 0.2f; const juce::Point<float> lc {base.getRight() + lr + 6.0f, c.y};
        if (on) { g.setColour(col::amber.withAlpha(0.25f)); g.fillEllipse(lc.x - lr * 2, lc.y - lr * 2, lr * 4, lr * 4); }
        g.setColour(on ? col::amber : col::amberDim); g.fillEllipse(lc.x - lr, lc.y - lr, 2 * lr, 2 * lr);
        g.setColour(juce::Colours::black.withAlpha(0.6f)); g.drawEllipse(lc.x - lr, lc.y - lr, 2 * lr, 2 * lr, 0.8f);
        // label
        g.setColour(hover ? juce::Colours::white : col::silk); g.setFont(font(10.5f));
        g.drawText(b.getButtonText(), juce::Rectangle<float>(lc.x + lr + 5, r.getY(), r.getRight() - lc.x - lr - 5, r.getHeight()), juce::Justification::centredLeft);
    }

    void drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override {
        auto r = juce::Rectangle<float>(0, 0, (float) w, (float) h).reduced(0.5f);
        g.setColour(col::glass); g.fillRoundedRectangle(r, 2.0f);
        g.setColour(box.hasKeyboardFocus(true) ? col::amber : col::panelLine); g.drawRoundedRectangle(r, 2.0f, 1.0f);
        juce::Path tri; const float ax = (float) w - 8.0f, ay = (float) h * 0.5f;
        tri.addTriangle(ax - 3.0f + 2, ay - 2.0f, ax + 3.0f + 2, ay - 2.0f, ax + 2, ay + 2.5f);
        g.setColour(col::amber.withAlpha(0.8f)); g.fillPath(tri);
    }
    juce::Font getComboBoxFont(juce::ComboBox&) override { return font(9.0f, false); }
    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override {
        label.setBounds(1, 0, box.getWidth() - 10, box.getHeight());
        label.setFont(font(9.0f, false)); label.setMinimumHorizontalScale(0.7f);
        label.setJustificationType(juce::Justification::centredLeft);
    }
    juce::Font getPopupMenuFont() override { return font(12.0f, false); }

    // aluminium push button (scene capture etc.)
    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hover, bool down) override {
        auto r = b.getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(r.translated(0, down ? 0.5f : 1.5f), 3.0f);
        juce::ColourGradient pg(down ? col::aluminiumDk : col::aluminium, r.getX(), r.getY(), down ? col::aluminium : col::aluminiumDk, r.getX(), r.getBottom(), false);
        g.setGradientFill(pg); g.fillRoundedRectangle(r, 3.0f);
        g.setColour(hover ? col::amber : juce::Colour(0xff3c4042)); g.drawRoundedRectangle(r, 3.0f, 1.0f);
    }
    juce::Font getTextButtonFont(juce::TextButton&, int h) override { return font(std::min(16.0f, (float) h * 0.45f)); }
    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override {
        g.setColour(juce::Colour(0xff1f2224)); g.setFont(getTextButtonFont(b, b.getHeight()));
        g.drawText(b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }
};

} // namespace matter::ui
