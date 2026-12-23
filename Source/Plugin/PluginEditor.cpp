#include "PluginEditor.h"

namespace matter {
using namespace ui;

// "impulse.rate" -> "IMP RATE", "mode(0=phys,1=exp)" -> "MODE"
static juce::String shortLabel(const juce::String& raw) {
    juce::String s = raw.upToFirstOccurrenceOf("(", false, false);
    static const std::pair<const char*, const char*> prefixes[] = {
        {"impact.", ""}, {"friction.", "BOW "}, {"impulse.", "IMP "}, {"continuous.", "NOISE "}, {"exp.", "EXP "},
        {"pressure.", "AT "}, {"sync.", ""}, {"free.", "FREE "}, {"event.", ""}, {"env.", "ENV "}, {"material.", "MATERIAL "}};
    for (auto& [p, r] : prefixes) if (s.startsWith(p)) { s = juce::String(r) + s.fromFirstOccurrenceOf(".", false, false); break; }
    if (s == "tuningEDO") s = "EDO";
    if (s == "BOW pressure") s = "BOW PRESS";
    if (s == "FREE irregularity") s = "IRREGULAR";
    if (s == "FRACTAL DEPTH") s = "FRACTAL";
    if (s == "NOISE color") s = "NOISE COL";
    if (s == "sharedChaos") s = "CHAOS SRC";
    if (s == "AT target") s = "AT TARGET";
    return s.toUpperCase();
}

// ------------------------------------------------------------------------------------ ParamControl
ParamControl::ParamControl(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, const juce::String& label, bool accent) : text(label) {
    auto* p = apvts.getParameter(id);
    jassert(p != nullptr);
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(p)) {
        combo = std::make_unique<juce::ComboBox>();
        combo->addItemList(choice->choices, 1);
        addAndMakeVisible(*combo);
        ca = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(apvts, id, *combo);
    } else if (dynamic_cast<juce::AudioParameterBool*>(p)) {
        toggle = std::make_unique<juce::ToggleButton>(label);
        addAndMakeVisible(*toggle);
        ba = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, id, *toggle);
    } else {
        knob = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
        knob->setRotaryParameters(juce::degreesToRadians(-135.0f) + juce::MathConstants<float>::pi * 0 , juce::degreesToRadians(135.0f), true);
        knob->setPopupDisplayEnabled(true, true, nullptr);
        knob->setTooltip(p->getName(64));
        if (accent) knob->getProperties().set("accent", true);
        addAndMakeVisible(*knob);
        sa = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, id, *knob);
    }
}
void ParamControl::resized() {
    auto r = getLocalBounds();
    if (knob) knob->setBounds(r.withTrimmedBottom(14).reduced(2));
    if (combo) combo->setBounds(r.withTrimmedTop(r.getHeight() / 2 - 8).withHeight(18).reduced(2, 0));
    if (toggle) toggle->setBounds(r.withSizeKeepingCentre(r.getWidth(), 30));
}
void ParamControl::paint(juce::Graphics& g) {
    if (toggle) return;
    g.setColour(col::silk); g.setFont(font(9.0f));
    if (knob) g.drawText(text, getLocalBounds().removeFromBottom(14), juce::Justification::centred, false);
    if (combo) g.drawText(text, getLocalBounds().withBottom(combo->getY() - 2).removeFromBottom(12), juce::Justification::centred, false);
}

// ------------------------------------------------------------------------------------ EngineColumn
EngineColumn::EngineColumn(MatterAudioProcessor& p, int e) : engine(e) {
    static const char* titles[] = {"MATTER", "ORGANISM", "ENTROPY"};
    static const char* subs[] = {"PHYSICAL MATERIAL SYNTHESIS", "GENERATIVE EVENT SYNTHESIS", "NONLINEAR & CHAOTIC SYNTHESIS"};
    title = titles[e]; subtitle = subs[e];
    accent = e == 0 ? col::amber : e == 1 ? col::terracotta : col::petrolGlow;
    addAndMakeVisible(onSwitch);
    onAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, juce::String(MatterAudioProcessor::engineKey(e)) + "_on", onSwitch);
    addAndMakeVisible(voices);
    if (e == 0) view = std::make_unique<MatterModesView>();
    if (e == 1) view = std::make_unique<OrganismMatrixView>();
    if (e == 2) view = std::make_unique<EntropyScopeView>();
    addAndMakeVisible(*view);
    auto& core = p.synth();
    ParamInfo* items = e == 0 ? core.matterE.params.items.data() : e == 1 ? core.organismE.params.items.data() : core.entropyE.params.items.data();
    const int count = e == 0 ? core.matterE.params.count : e == 1 ? core.organismE.params.count : core.entropyE.params.count;
    for (int i = 0; i < count; ++i)
        addAndMakeVisible(controls.add(new ParamControl(p.apvts, MatterAudioProcessor::paramId(e, items[i].name), shortLabel(items[i].name), true)));
    const juce::String k = MatterAudioProcessor::engineKey(e);
    for (auto [id, lab] : {std::pair {"_volume", "VOLUME"}, {"_pan", "PAN"}, {"_voices", "VOICES"}, {"_midich", "MIDI CH"}, {"_mute", "MUTE"}})
        addAndMakeVisible(outputs.add(new ParamControl(p.apvts, k + id, lab, false)));
}

void EngineColumn::resized() {
    auto r = getLocalBounds().reduced(8, 6);
    auto head = r.removeFromTop(40);
    voices.setBounds(head.removeFromRight(30).withSizeKeepingCentre(30, 20));
    onSwitch.setBounds(head.removeFromRight(78).withSizeKeepingCentre(78, 30));
    r.removeFromTop(4);
    view->setBounds(r.removeFromTop(226));
    auto out = r.removeFromBottom(80);
    r.removeFromTop(10);
    const int cols = 5, cw = r.getWidth() / cols, ch = 74;
    for (int i = 0; i < controls.size(); ++i)
        controls[i]->setBounds(r.getX() + (i % cols) * cw, r.getY() + (i / cols) * ch, cw, ch);
    out.removeFromTop(12);
    const int widths[] = {60, 60, 60, 66};   // volume, pan, voices, midi ch; mute takes the rest
    int x = out.getX();
    for (int i = 0; i < outputs.size(); ++i) {
        const int w = i < 4 ? widths[i] : out.getRight() - x;
        outputs[i]->setBounds(x, out.getY(), w, out.getHeight()); x += w;
    }
}

void EngineColumn::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    // raised module plate
    g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(r.translated(0, 2), 5.0f);
    juce::ColourGradient plate(col::anthraciteHi, r.getX(), r.getY(), col::anthracite, r.getX(), r.getBottom(), false);
    g.setGradientFill(plate); g.fillRoundedRectangle(r, 5.0f);
    g.setColour(col::panelLine); g.drawRoundedRectangle(r.reduced(0.5f), 5.0f, 1.0f);
    for (auto pt : {r.getTopLeft() + juce::Point<float>(9, 9), r.getTopRight() + juce::Point<float>(-9, 9),
                    r.getBottomLeft() + juce::Point<float>(9, -9), r.getBottomRight() + juce::Point<float>(-9, -9)})
        drawScrew(g, pt, 4.0f, 0.6f + (float) engine);
    // title block with accent bar
    auto head = getLocalBounds().reduced(8, 6).removeFromTop(40).toFloat().withTrimmedLeft(10);
    g.setColour(accent); g.fillRect(head.getX(), head.getY() + 6, 4.0f, 28.0f);
    g.setColour(col::silk); g.setFont(font(19.0f)); g.drawText(title, head.withTrimmedLeft(12).withHeight(24).translated(0, 3), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(8.5f)); g.drawText(subtitle, head.withTrimmedLeft(12).withTrimmedTop(26), juce::Justification::topLeft);
    // section lines
    auto out = getLocalBounds().reduced(8, 6).removeFromBottom(80).toFloat();
    g.setColour(col::panelLine); g.drawHorizontalLine((int) out.getY() + 4, out.getX() + 4, out.getRight() - 4);
    g.setColour(col::silkDim); g.setFont(font(8.0f));
    g.drawText("OUTPUT", juce::Rectangle<float>(out.getX() + 4, out.getY() - 6, 60, 12), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(7.5f));
    g.drawText("VOICES", voices.getBounds().toFloat().translated(0, -11).withHeight(10).expanded(6, 0), juce::Justification::centred);
}

void EngineColumn::update(const VisualState& s) {
    level = s.level[engine];
    voices.setValue(s.voices[engine]);
    if (auto* m = dynamic_cast<MatterModesView*>(view.get())) m->update(s, s.engineOn[0]);
    if (auto* o = dynamic_cast<OrganismMatrixView*>(view.get())) o->update(s, s.engineOn[1]);
    if (auto* en = dynamic_cast<EntropyScopeView*>(view.get())) en->update(s, s.engineOn[2]);
}

// ------------------------------------------------------------------------------------ MasterColumn
MasterColumn::MasterColumn(MatterAudioProcessor& p, std::function<void(float)> onZoom) : zoomCallback(std::move(onZoom)), presetStrip(p) {
    addAndMakeVisible(presetStrip);
    addAndMakeVisible(vu); addAndMakeVisible(cpu);
    for (auto [id, lab] : {std::pair {"master", "MASTER"}, {"governor", "CPU GUARD"}, {"mpe", "MPE"}, {"bendrange", "BEND RANGE"}})
        addAndMakeVisible(controls.add(new ParamControl(p.apvts, id, lab, true)));
    zoom.addItemList({"50 %", "75 %", "100 %", "125 %", "150 %"}, 1);
    zoom.setSelectedId(3, juce::dontSendNotification);
    zoom.onChange = [this] { static const float z[] = {0.5f, 0.75f, 1.0f, 1.25f, 1.5f}; zoomCallback(z[zoom.getSelectedId() - 1]); };
    addAndMakeVisible(zoom);
}
void MasterColumn::resized() {
    auto r = getLocalBounds().reduced(8, 10);
    r.removeFromTop(26);
    vu.setBounds(r.removeFromTop(84));
    r.removeFromTop(10);
    controls[0]->setBounds(r.removeFromTop(86).withSizeKeepingCentre(80, 86));
    r.removeFromTop(16);
    cpu.setBounds(r.removeFromTop(104).withSizeKeepingCentre(104, 104));
    r.removeFromTop(18);
    controls[1]->setBounds(r.removeFromTop(34));
    controls[2]->setBounds(r.removeFromTop(34));
    r.removeFromTop(6);
    controls[3]->setBounds(r.removeFromTop(46));
    auto zr = r.removeFromBottom(46);
    zoom.setBounds(zr.withTrimmedTop(18).withHeight(20));
    r.removeFromTop(10);
    presetStrip.setBounds(r.reduced(2, 0));
}
void MasterColumn::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(r.translated(0, 2), 5.0f);
    juce::ColourGradient plate(col::anthraciteHi, r.getX(), r.getY(), col::anthracite, r.getX(), r.getBottom(), false);
    g.setGradientFill(plate); g.fillRoundedRectangle(r, 5.0f);
    g.setColour(col::panelLine); g.drawRoundedRectangle(r.reduced(0.5f), 5.0f, 1.0f);
    g.setColour(col::silk); g.setFont(font(12.0f)); g.drawText("MASTER", r.reduced(10).withHeight(20), juce::Justification::centred);
    g.setColour(col::silkDim); g.setFont(font(8.5f));
    g.drawText("ZOOM", zoom.getBounds().toFloat().translated(0, -14).withHeight(12), juce::Justification::centredLeft);
    drawScrew(g, r.getTopLeft() + juce::Point<float>(9, 9), 4.0f, 0.3f);
    drawScrew(g, r.getTopRight() + juce::Point<float>(-9, 9), 4.0f, 1.1f);
    drawScrew(g, r.getBottomLeft() + juce::Point<float>(9, -9), 4.0f, 2.0f);
    drawScrew(g, r.getBottomRight() + juce::Point<float>(-9, -9), 4.0f, 0.9f);
}
void MasterColumn::update(const VisualState& s) { vu.setLevel(s.masterPeak[0]); cpu.setValue(s.cpu); }


// ------------------------------------------------------------------------------------ INTERACTION page
static const char* engineShort(int e) { static const char* n[] = {"MATTER", "ORGANISM", "ENTROPY"}; return n[e]; }
static juce::Colour engineColour(int e) { return e == 0 ? col::amber : e == 1 ? col::terracotta : col::petrolGlow; }
static juce::String rid(int r, const char* what) { return MatterAudioProcessor::paramId(3, (juce::String(routeName(r)) + " " + what).toRawUTF8()); }

static void drawPlate(juce::Graphics& g, juce::Rectangle<float> r) {
    g.setColour(juce::Colours::black.withAlpha(0.4f)); g.fillRoundedRectangle(r.translated(0, 1.5f), 4.0f);
    juce::ColourGradient plate(col::anthraciteHi, r.getX(), r.getY(), col::anthracite, r.getX(), r.getBottom(), false);
    g.setGradientFill(plate); g.fillRoundedRectangle(r, 4.0f);
    g.setColour(col::panelLine); g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
}
static void drawRouteTitle(juce::Graphics& g, juce::Rectangle<float> r, int route, float size) {
    const int s = kRouteSrc[route], d = kRouteDst[route];
    g.setFont(font(size));
    const float ws = juce::GlyphArrangement::getStringWidth(font(size), engineShort(s));
    g.setColour(engineColour(s)); g.drawText(engineShort(s), r, juce::Justification::centredLeft);
    const float ax = r.getX() + ws + 6, ay = r.getCentreY();
    juce::Path arrow; arrow.startNewSubPath(ax, ay); arrow.lineTo(ax + 14, ay);
    g.setColour(col::silkDim); g.strokePath(arrow, juce::PathStrokeType(1.4f));
    juce::Path head; head.addTriangle(ax + 14, ay - 3.5f, ax + 14, ay + 3.5f, ax + 19, ay); g.fillPath(head);
    g.setColour(engineColour(d)); g.drawText(engineShort(d), r.withTrimmedLeft(ws + 28), juce::Justification::centredLeft);
}

ModRouteCard::ModRouteCard(MatterAudioProcessor& p, int r) : route(r) {
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, rid(r, "mod.on"), "ON", false)));
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, rid(r, "mod.amount"), "AMOUNT", true)));
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, rid(r, "mod.smoothing"), "SMOOTH", true)));
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, rid(r, "mod.polarity"), "POLARITY", false)));
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, rid(r, "mod.response"), "RESPONSE", false)));
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, rid(r, "mod.dest"), "DEST", false)));
}
void ModRouteCard::resized() {
    auto r = getLocalBounds().reduced(8, 6);
    auto head = r.removeFromTop(24);
    controls[0]->setBounds(head.removeFromRight(64));
    r.removeFromBottom(16);
    const int w = r.getWidth() / 5;
    for (int i = 1; i < 6; ++i) controls[i]->setBounds(r.getX() + (i - 1) * w, r.getY(), w, r.getHeight());
}
void ModRouteCard::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawPlate(g, r);
    drawRouteTitle(g, r.reduced(10, 6).withHeight(24), route, 11.0f);
    // bipolar meter of the modulation actually delivered
    auto m = r.reduced(12, 0).withTrimmedTop(r.getHeight() - 14).withHeight(6);
    g.setColour(juce::Colour(0xff0a0c0d)); g.fillRoundedRectangle(m, 2.0f);
    const float c = m.getCentreX(), w = m.getWidth() * 0.5f * juce::jlimit(-1.0f, 1.0f, value);
    g.setColour(engineColour(kRouteDst[route]).withAlpha(0.9f));
    g.fillRect(juce::Rectangle<float>(std::min(c, c + w), m.getY() + 1, std::abs(w), m.getHeight() - 2));
    g.setColour(col::silkDim); g.drawVerticalLine((int) c, m.getY() - 1, m.getBottom() + 1);
}
void ModRouteCard::update(const VisualState& s) { if (std::abs(s.routeMod[route] - value) > 1e-4f) { value = s.routeMod[route]; repaint(); } }

SmallRouteCard::SmallRouteCard(MatterAudioProcessor& p, int r, bool a) : route(r), audio(a) {
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, rid(r, a ? "audio.on" : "event.on"), "ON", false)));
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, rid(r, a ? "audio.gain" : "event.amount"), a ? "GAIN" : "PROBABILITY", true)));
}
void SmallRouteCard::resized() {
    auto r = getLocalBounds().reduced(6, 4);
    r.removeFromTop(20);
    controls[0]->setBounds(r.removeFromLeft(r.getWidth() / 2).withSizeKeepingCentre(r.getWidth() / 2 + 6, 30));
    controls[1]->setBounds(r);
}
void SmallRouteCard::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawPlate(g, r);
    drawRouteTitle(g, r.reduced(8, 4).withHeight(18), route, 8.5f);
    // indicator lamp
    const juce::Point<float> c {r.getRight() - 12.0f, r.getY() + 13.0f};
    juce::Colour lc = col::amberDim;
    if (!audio && lamp > 0.05f) lc = col::amber.withAlpha(0.4f + 0.6f * lamp);
    if (audio && safety >= 0) lc = safety > 0.95f ? col::petrolGlow : col::terracotta;
    if ((!audio && lamp > 0.05f) || (audio && safety >= 0)) { g.setColour(lc.withAlpha(0.25f)); g.fillEllipse(c.x - 8, c.y - 8, 16, 16); }
    g.setColour(lc); g.fillEllipse(c.x - 4, c.y - 4, 8, 8);
}
void SmallRouteCard::update(const VisualState& s) {
    if (audio) { if (s.audioSafety[route] != safety) { safety = s.audioSafety[route]; repaint(); } return; }
    const uint64_t n = s.routeEvents[route];
    if (!first && n != lastCount) lamp = 1.0f; else lamp *= 0.8f;
    first = false; lastCount = n; repaint();
}

MorphPanel::MorphPanel(MatterAudioProcessor& p) : proc(p) {
    for (int k = 0; k < 4; ++k) {
        capture[k].setButtonText(juce::String::charToString((juce::juce_wchar) ('A' + k)));
        capture[k].setTooltip("Capture the current engine settings as scene " + capture[k].getButtonText());
        capture[k].onClick = [this, k] { proc.captureScene(k); };
        clear[k].setButtonText("CLR");
        clear[k].onClick = [this, k] { proc.clearScene(k); };
        addAndMakeVisible(capture[k]); addAndMakeVisible(clear[k]);
    }
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, MatterAudioProcessor::paramId(4, "morph.position"), "POSITION", true)));
    addAndMakeVisible(controls.add(new ParamControl(p.apvts, MatterAudioProcessor::paramId(4, "morph.amount"), "AMOUNT", true)));
}
void MorphPanel::resized() {
    auto r = getLocalBounds().reduced(14, 10);
    r.removeFromTop(26);
    auto scenesArea = r.removeFromLeft(300);
    for (int k = 0; k < 4; ++k) {
        auto cell = scenesArea.withWidth(70).translated(k * 76, 0);
        capture[k].setBounds(cell.withHeight(44).reduced(6, 0));
        clear[k].setBounds(cell.withTrimmedTop(64).withHeight(20).reduced(14, 0));
    }
    auto knobs = r.removeFromRight(180);
    controls[0]->setBounds(knobs.removeFromLeft(90).withSizeKeepingCentre(90, 96));
    controls[1]->setBounds(knobs.withSizeKeepingCentre(90, 96));
}
void MorphPanel::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawPlate(g, r);
    g.setColour(col::silk); g.setFont(font(13.0f)); g.drawText("GLOBAL MORPH", r.reduced(14, 8).withHeight(20), juce::Justification::topLeft);
    g.setColour(col::silkDim); g.setFont(font(8.5f));
    g.drawText("CAPTURE SCENES  /  MORPH THROUGH STORED SCENES (ALL THREE ENGINES)", r.reduced(14, 8).withHeight(20).withTrimmedLeft(130), juce::Justification::centredLeft);
    // scene lamps
    for (int k = 0; k < 4; ++k) {
        const auto b = capture[k].getBounds().toFloat();
        const juce::Point<float> c {b.getCentreX(), b.getBottom() + 9.0f};
        g.setColour(valid[k] ? col::amber : col::amberDim); g.fillEllipse(c.x - 4, c.y - 4, 8, 8);
    }
    // morph track: scenes as stations, needle at the current position
    auto track = r.reduced(14, 0).withTrimmedLeft(310).withTrimmedRight(190).withTrimmedTop(48).withHeight(70);
    drawWindow(g, track, juce::Colour(0xff15191a));
    auto line = track.reduced(24, 0).withHeight(2).withY(track.getCentreY());
    g.setColour(col::silkDim.withAlpha(0.6f)); g.fillRect(line);
    int stations[4], m = 0; for (int k = 0; k < 4; ++k) if (valid[k]) stations[m++] = k;
    for (int i = 0; i < m; ++i) {
        const float x = line.getX() + (m == 1 ? 0.5f : (float) i / (float) (m - 1)) * line.getWidth();
        g.setColour(col::amber); g.fillEllipse(x - 5, line.getCentreY() - 5, 10, 10);
        g.setColour(col::silk); g.setFont(font(10.0f));
        g.drawText(juce::String::charToString((juce::juce_wchar) ('A' + stations[i])), juce::Rectangle<float>(x - 10, track.getY() + 6, 20, 14), juce::Justification::centred);
    }
    if (m == 0) { g.setColour(col::silkDim); g.setFont(font(9.0f)); g.drawText("NO SCENES CAPTURED", track, juce::Justification::centred); }
    else {
        const float x = line.getX() + juce::jlimit(0.0f, 1.0f, position / 3.0f) * line.getWidth();
        g.setColour(col::petrolGlow.withAlpha(0.35f + 0.65f * amount)); g.fillRect(x - 1.5f, track.getY() + 22, 3.0f, track.getHeight() - 30);
        g.setColour(col::silkDim); g.setFont(font(8.5f));
        g.drawText("AMOUNT " + juce::String((int) std::round(amount * 100)) + " %", track.reduced(8, 4), juce::Justification::bottomRight);
    }
}
void MorphPanel::update(const VisualState& s) {
    bool changed = std::abs(s.morphPosition - position) > 1e-4f || std::abs(s.morphAmount - amount) > 1e-4f;
    for (int k = 0; k < 4; ++k) { changed |= valid[k] != s.sceneValid[k]; valid[k] = s.sceneValid[k]; }
    position = s.morphPosition; amount = s.morphAmount;
    if (changed) repaint();
}

InteractionPage::InteractionPage(MatterAudioProcessor& p) {
    for (int r = 0; r < kNumRoutes; ++r) {
        addAndMakeVisible(mods.add(new ModRouteCard(p, r)));
        addAndMakeVisible(events.add(new SmallRouteCard(p, r, false)));
        addAndMakeVisible(audios.add(new SmallRouteCard(p, r, true)));
    }
    morph = std::make_unique<MorphPanel>(p); addAndMakeVisible(*morph);
}
void InteractionPage::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(30 + 18);
    const int gap = 8, cw = (r.getWidth() - 2 * gap) / 3;
    for (int i = 0; i < kNumRoutes; ++i) mods[i]->setBounds(r.getX() + (i % 3) * (cw + gap), r.getY() + (i / 3) * 140, cw, 132);
    r.removeFromTop(280 + 18);
    const int sw = (r.getWidth() - 5 * 6) / 6;
    for (int i = 0; i < kNumRoutes; ++i) events[i]->setBounds(r.getX() + i * (sw + 6), r.getY(), sw, 92);
    r.removeFromTop(100 + 18);
    for (int i = 0; i < kNumRoutes; ++i) audios[i]->setBounds(r.getX() + i * (sw + 6), r.getY(), sw, 92);
    r.removeFromTop(100 + 6);
    morph->setBounds(r);
}
void InteractionPage::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(col::silk); g.setFont(font(17.0f)); g.drawText("INTERACTION MATRIX", r.withHeight(28), juce::Justification::centredLeft);
    // live modulation outputs of the three engines
    for (int e = 0; e < 3; ++e) {
        auto m = juce::Rectangle<float>(r.getRight() - 3 * 150.0f + e * 150.0f, 6.0f, 140.0f, 16.0f);
        g.setColour(col::silkDim); g.setFont(font(8.5f)); g.drawText(juce::String(engineShort(e)) + " OUT", m.withWidth(70), juce::Justification::centredLeft);
        auto bar = m.withTrimmedLeft(72).reduced(0, 4);
        g.setColour(juce::Colour(0xff0a0c0d)); g.fillRect(bar);
        g.setColour(engineColour(e)); g.fillRect(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, modOut[e])));
    }
    auto label = [&](const juce::String& t, float y, const juce::String& sub) {
        g.setColour(col::silk); g.setFont(font(10.0f)); g.drawText(t, juce::Rectangle<float>(0, y, 300, 14), juce::Justification::centredLeft);
        g.setColour(col::silkDim); g.setFont(font(8.5f)); g.drawText(sub, juce::Rectangle<float>(160, y, r.getWidth() - 160, 14), juce::Justification::centredLeft);
    };
    label("MODULATION ROUTING", 32, "SOURCE OUTPUT  ->  DESTINATION INPUT  /  MATTER: RESONANT ENERGY  ORGANISM: EVENT PULSES  ENTROPY: LORENZ x");
    label("EVENT ROUTING", 32 + 18 + 280, "MATTER: STRIKE  /  ORGANISM: EVENT  /  ENTROPY: ATTRACTOR KICK   (LOOPS FADE OUT AFTER 6 HOPS)");
    label("AUDIO ROUTING", 32 + 18 + 280 + 118, "64-SAMPLE CAUSAL DELAY, GAIN LIMIT AND STABILITY MONITOR  /  TERRACOTTA LAMP = PROTECTION ACTIVE");
}
void InteractionPage::update(const VisualState& s) {
    for (auto* m : mods) m->update(s);
    for (auto* e : events) e->update(s);
    for (auto* a : audios) a->update(s);
    morph->update(s);
    for (int e = 0; e < 3; ++e) modOut[e] = s.modOut[e];
    repaint(getLocalBounds().withHeight(28));
}

void PageTabs::paint(juce::Graphics& g) {
    static const char* names[kTabs] = {"MAIN", "ENGINES", "INTERACTION", "MATHEMATICS", "BEHAVIOUR", "VISUALIZER", "EFFECTS", "RECORDER", "PRESETS"};
    const float w = (float) getWidth() / kTabs;
    for (int i = 0; i < kTabs; ++i) {
        auto r = juce::Rectangle<float>(i * w, 0, w, (float) getHeight()).reduced(3, 2);
        juce::ColourGradient pg(juce::Colour(0xff9fa3a4), r.getX(), r.getY(), juce::Colour(0xff6f7375), r.getX(), r.getBottom(), false);
        g.setGradientFill(pg); g.fillRoundedRectangle(r, 3.0f);
        g.setColour(juce::Colour(0xff3c4042)); g.drawRoundedRectangle(r, 3.0f, 1.0f);
        const bool on = i == current;
        const juce::Point<float> lc {r.getX() + 12, r.getCentreY()};
        if (on) { g.setColour(col::amber.withAlpha(0.3f)); g.fillEllipse(lc.x - 7, lc.y - 7, 14, 14); }
        g.setColour(on ? col::amber : col::amberDim); g.fillEllipse(lc.x - 3.5f, lc.y - 3.5f, 7, 7);
        g.setColour(on ? juce::Colour(0xff1c1e1f) : juce::Colour(0xff34383a)); g.setFont(font(9.0f));
        g.drawText(names[i], r.withTrimmedLeft(22), juce::Justification::centredLeft);
    }
}
void PageTabs::mouseDown(const juce::MouseEvent& e) {
    const int i = juce::jlimit(0, kTabs - 1, (int) (e.position.x / ((float) getWidth() / kTabs)));
    if (onSelect) onSelect(i);
}


// ------------------------------------------------------------------------------------ MATHEMATICS page
static void drawTraceRow(juce::Graphics& g, juce::Rectangle<float> r, const float* h, juce::Colour c, bool steps) {
    juce::Path p;
    for (int i = 0; i < 128; ++i) {
        const float x = r.getX() + r.getWidth() * (float) i / 127.0f;
        const float y = r.getCentreY() - juce::jlimit(-1.0f, 1.0f, h[i]) * r.getHeight() * 0.45f;
        if (i == 0) p.startNewSubPath(x, y);
        else if (steps) { p.lineTo(x, p.getCurrentPosition().y); p.lineTo(x, y); }
        else p.lineTo(x, y);
    }
    g.setColour(c.withAlpha(0.25f)); g.strokePath(p, juce::PathStrokeType(4.0f));
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.5f));
}

void MathDisplay::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawWindow(g, r, juce::Colour(0xff0c1011));
    auto in = r.reduced(16.0f);
    const auto& s = copy;
    g.setColour(col::petrol.withAlpha(0.18f));
    for (int i = 1; i < 8; ++i) { g.drawVerticalLine((int) (in.getX() + in.getWidth() * i / 8), in.getY(), in.getBottom()); g.drawHorizontalLine((int) (in.getY() + in.getHeight() * i / 8), in.getX(), in.getRight()); }
    g.setFont(font(10.0f)); g.setColour(col::petrolGlow.withAlpha(0.85f));
    juce::String caption;
    switch (s.gmAlgo) {
        case GM_LORENZ: {
            caption = "LORENZ ATTRACTOR  x / z   (CH1 x, CH2 y, CH3 z)";
            for (int i = 1; i < 128; ++i) {
                const float a = (float) i / 128.0f;
                auto P = [&](int k) { return juce::Point<float>(in.getCentreX() + s.gmTrailX[k] / 25.0f * in.getWidth() * 0.45f, in.getBottom() - s.gmTrailZ[k] / 55.0f * in.getHeight()); };
                g.setColour(col::petrolGlow.withAlpha(0.1f + 0.85f * a * a)); g.drawLine({P(i - 1), P(i)}, 1.0f + 1.5f * a);
            }
            break;
        }
        case GM_LOGISTIC: {
            caption = "LOGISTIC MAP  x(n+1) = r x(n) (1 - x(n))   r = " + juce::String(s.gmR, 3) + "   (COBWEB)";
            auto X = [&](float x) { return in.getX() + x * in.getWidth(); };
            auto Y = [&](float y) { return in.getBottom() - y * in.getHeight(); };
            juce::Path para; for (int i = 0; i <= 100; ++i) { const float x = i / 100.0f, y = s.gmR * x * (1 - x); if (i == 0) para.startNewSubPath(X(x), Y(y)); else para.lineTo(X(x), Y(y)); }
            g.setColour(col::amber.withAlpha(0.8f)); g.strokePath(para, juce::PathStrokeType(1.6f));
            g.setColour(col::silkDim.withAlpha(0.6f)); g.drawLine(X(0), Y(0), X(1), Y(1), 1.0f);
            juce::Path web; bool started = false;
            for (int i = 1; i < 64; ++i) {
                const float x0 = s.gmIter[i - 1], x1 = s.gmIter[i];
                if (x0 <= 0 || x1 <= 0) continue;
                if (!started) { web.startNewSubPath(X(x0), Y(x0)); started = true; }
                web.lineTo(X(x0), Y(x1)); web.lineTo(X(x1), Y(x1));
            }
            g.setColour(col::petrolGlow.withAlpha(0.9f)); g.strokePath(web, juce::PathStrokeType(1.2f));
            break;
        }
        case GM_FRACTAL: case GM_WALK: {
            caption = s.gmAlgo == GM_FRACTAL ? "FRACTAL SEQUENCES   RULER  /  THUE-MORSE  /  FIBONACCI WORD" : "COUPLED RANDOM WALKS";
            const juce::Colour cc[3] = {col::amber, col::terracotta, col::petrolGlow};
            for (int c = 0; c < 3; ++c) drawTraceRow(g, in.withHeight(in.getHeight() / 3).translated(0, c * in.getHeight() / 3).reduced(0, 10), s.gmHist[c], cc[c], s.gmAlgo == GM_FRACTAL);
            break;
        }
        default: {
            caption = s.gmAlgo == GM_REACTION ? "GRAY-SCOTT REACTION-DIFFUSION   (BANDS: MATTER / ORGANISM / ENTROPY)" : "CELLULAR AUTOMATON   (BANDS: MATTER / ORGANISM / ENTROPY)";
            const float cell = std::min(in.getWidth(), in.getHeight() - 10) / 16.0f;
            auto grid = in.withSizeKeepingCentre(cell * 16, cell * 16);
            float vmax = 1e-6f; for (float v : s.gmGrid) vmax = std::max(vmax, v);
            for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) {
                const float v = s.gmGrid[y * 16 + x] / vmax;
                const int band = std::min(2, x * 3 / 16);
                const juce::Colour c = band == 0 ? col::amber : band == 1 ? col::terracotta : col::petrolGlow;
                g.setColour(juce::Colour(0xff15191a).interpolatedWith(c, juce::jlimit(0.0f, 1.0f, v)));
                g.fillRoundedRectangle(juce::Rectangle<float>(grid.getX() + x * cell, grid.getY() + y * cell, cell, cell).reduced(1.5f), 2.0f);
            }
            g.setColour(col::silkDim.withAlpha(0.5f));
            for (int b = 1; b < 3; ++b) { const float x = grid.getX() + (float) (b * 16 / 3) * cell; g.drawVerticalLine((int) x, grid.getY(), grid.getBottom()); }
        }
    }
    g.setColour(col::petrolGlow.withAlpha(0.85f)); g.setFont(font(10.0f));
    g.drawText(caption, r.reduced(14, 8), juce::Justification::topLeft);
    if (s.gmFrozen) { g.setColour(col::terracotta); g.setFont(font(12.0f)); g.drawText("FROZEN", r.reduced(14, 8), juce::Justification::topRight); }
    drawGlass(g, r);
}

void TraceScopes::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawWindow(g, r, juce::Colour(0xff0c1011));
    auto in = r.reduced(12.0f).withTrimmedTop(16);
    g.setColour(col::petrolGlow.withAlpha(0.85f)); g.setFont(font(10.0f)); g.drawText(title, r.reduced(12, 7), juce::Justification::topLeft);
    const char* names[3] = {"MATTER", "ORGANISM", "ENTROPY"};
    const juce::Colour cc[3] = {col::amber, col::terracotta, col::petrolGlow};
    for (int c = 0; c < 3; ++c) {
        auto row = in.withHeight(in.getHeight() / 3).translated(0, c * in.getHeight() / 3).reduced(0, 6);
        g.setColour(col::petrol.withAlpha(0.2f)); g.drawHorizontalLine((int) row.getCentreY(), row.getX(), row.getRight());
        drawTraceRow(g, row.withTrimmedLeft(70), hist[c], cc[c], false);
        g.setColour(cc[c]); g.setFont(font(9.0f)); g.drawText(names[c], row.withWidth(66), juce::Justification::centredLeft);
        const juce::Point<float> lc {row.getX() + 56, row.getCentreY() + 12};
        g.setColour(lamp[c] > 0.05f ? cc[c].withAlpha(0.3f + 0.7f * lamp[c]) : col::amberDim); g.fillEllipse(lc.x - 3.5f, lc.y - 3.5f, 7, 7);
    }
    drawGlass(g, r);
}

MomentaryParamButton::MomentaryParamButton(juce::AudioProcessorValueTreeState& a, const juce::String& id, const juce::String& label) : juce::TextButton(label) {
    param = a.getParameter(id);
}
void MomentaryParamButton::buttonStateChanged() {
    const bool d = isDown();
    if (d != down && param) { down = d; param->beginChangeGesture(); param->setValueNotifyingHost(d ? 1.0f : 0.0f); param->endChangeGesture(); }
}

MathPage::MathPage(MatterAudioProcessor& p) {
    addAndMakeVisible(display); addAndMakeVisible(scopes);
    scopes.title = "CONTROL CHANNELS  ->  ENGINES   (LAMP = EVENT)";
    for (auto [n, lab] : {std::pair {"ALGORITHM", "ALGORITHM"}, {"ITERATION", "ITERATION"}, {"COMPLEXITY", "COMPLEXITY"}, {"EVOLUTION", "EVOLUTION"},
                          {"DEPTH", "DEPTH"}, {"INFLUENCE", "INFLUENCE"}, {"SEED", "SEED"}, {"FREEZE", "FREEZE"}})
        addAndMakeVisible(controls.add(new ParamControl(p.apvts, MatterAudioProcessor::paramId(5, n), lab, true)));
    resetButton = std::make_unique<MomentaryParamButton>(p.apvts, MatterAudioProcessor::paramId(5, "RESET"), "RESET");
    resetButton->setTooltip("Restart the algorithm from its SEED");
    addAndMakeVisible(*resetButton);
}
void MathPage::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(36);
    auto top = r.removeFromTop(430);
    display.setBounds(top.removeFromLeft(620));
    top.removeFromLeft(10);
    scopes.setBounds(top);
    r.removeFromTop(26);
    auto row = r.removeFromTop(96);
    controls[0]->setBounds(row.removeFromLeft(170).withSizeKeepingCentre(160, 60));
    for (int i = 1; i <= 6; ++i) controls[i]->setBounds(row.removeFromLeft(96));
    resetButton->setBounds(row.removeFromLeft(110).withSizeKeepingCentre(80, 36));
    controls[7]->setBounds(row.removeFromLeft(130).withSizeKeepingCentre(120, 32));
}
void MathPage::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(col::silk); g.setFont(font(17.0f)); g.drawText("GLOBAL MATHEMATICS", r.withHeight(28), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(9.0f));
    g.drawText("CONTROLS ALL THREE ENGINES AT ONCE  /  NO AUDIO  /  SUPPLEMENTS EACH ENGINE'S OWN MATHEMATICS", r.withHeight(28).withTrimmedLeft(230), juce::Justification::centredLeft);
    auto info = r.withTrimmedTop(36 + 430 + 26 + 96 + 12).withHeight(88).reduced(4, 0);
    drawPlate(g, info);
    g.setFont(font(9.5f, false)); g.setColour(col::silk);
    const char* lines[] = {
        "CHANNEL 1 -> MATTER (MORPH), CHANNEL 2 -> ORGANISM (DENSITY), CHANNEL 3 -> ENTROPY (CHAOS)  /  EACH ENGINE ALSO RECEIVES THE NEXT CHANNEL AT HALF DEPTH ON ITS SECOND INPUT",
        "DEPTH = HOW FAR THE CHANNELS MOVE THE ENGINES     INFLUENCE = PROBABILITY THAT AN ALGORITHM EVENT TRIGGERS ITS ENGINE",
        "ITERATION = SPEED     COMPLEXITY = REGIME (RHO, r, SCALES, COUPLING, FEED/KILL, RULE)     EVOLUTION = SLOW SELF-DRIFT     SEED / RESET = REPEATABLE START"};
    for (int i = 0; i < 3; ++i) g.drawText(lines[i], info.reduced(14, 10).withHeight(18).translated(0, i * 22.0f), juce::Justification::centredLeft);
}
void MathPage::update(const VisualState& s) {
    display.update(s);
    scopes.setData(s.gmHist, s.gmEvents, 3);
}

// ------------------------------------------------------------------------------------ BEHAVIOUR page
static const char* behaviourBlurb(int b) {
    static const char* t[] = {
        "THE SAME MOTIF EVERY PERIOD: FOUR STRIKES WITH A FIXED ACCENT PATTERN AND AN IDENTICAL MODULATION CONTOUR",
        "SLOW, SMOOTH WANDER OF ALL MODULATION INPUTS (ORNSTEIN-UHLENBECK PROCESS, TIME CONSTANT = ONE PERIOD)",
        "AT EVERY PERIOD BOUNDARY THE SETTINGS JUMP TO NEW VALUES (30 MS GLIDE); DEPTH = CHANCE THE JUMP IS STRUCK",
        "TWO PARTICLES BOUNCE WITH GOLDEN-RATIO SPEEDS; EVERY COLLISION STRIKES THE TARGETS AND SENDS A SPIKE",
        "A BURST OF 2 TO 12 STRIKES, 25 MS APART, AT THE START OF EVERY PERIOD (COUNT = DEPTH)",
        "THE TARGETS DISSOLVE THROUGH EACH PERIOD: MORE DAMPING, LESS DENSITY AND ENERGY, MORE CHAOS - THEN SNAP BACK"};
    return t[b % 6];
}
BehaviourSelector::BehaviourSelector(juce::AudioProcessorValueTreeState& a) {
    param = a.getParameter(MatterAudioProcessor::paramId(6, "TYPE"));
    if (param) param->addListener(this);
}
BehaviourSelector::~BehaviourSelector() { if (param) param->removeListener(this); }
void BehaviourSelector::paint(juce::Graphics& g) {
    const int cur = param ? (int) std::round(param->convertFrom0to1(param->getValue())) : 0;
    const float w = (float) getWidth() / kNumBehaviours;
    for (int i = 0; i < kNumBehaviours; ++i) {
        auto r = juce::Rectangle<float>(i * w, 0, w, (float) getHeight()).reduced(4, 2);
        drawPlate(g, r);
        const bool on = i == cur;
        if (on) { g.setColour(col::amber.withAlpha(0.12f)); g.fillRoundedRectangle(r, 4.0f); g.setColour(col::amber); g.drawRoundedRectangle(r, 4.0f, 1.5f); }
        // glyph
        auto gl = r.reduced(14, 10).withHeight(34);
        g.setColour(on ? col::amber : col::silkDim);
        juce::Path p;
        switch (i) {
            case BH_REPEAT: for (int k = 0; k < 8; ++k) p.addRectangle(gl.getX() + k * gl.getWidth() / 8 + 2, gl.getY() + (k % 4 == 0 ? 0 : 12), 4, k % 4 == 0 ? 34.f : 22.f); break;
            case BH_DRIFT: p.startNewSubPath(gl.getX(), gl.getCentreY()); for (int k = 1; k <= 40; ++k) { const float t = k / 40.0f; p.lineTo(gl.getX() + t * gl.getWidth(), gl.getCentreY() + 12 * std::sin(t * 5.3f) * std::cos(t * 2.1f)); } break;
            case BH_MUTATE: { float y = gl.getCentreY(); p.startNewSubPath(gl.getX(), y); const float ys[] = {-10, 12, -4, 14, -14}; for (int k = 0; k < 5; ++k) { const float x = gl.getX() + (k + 1) * gl.getWidth() / 5; p.lineTo(x - gl.getWidth() / 5, gl.getCentreY() + ys[k]); p.lineTo(x, gl.getCentreY() + ys[k]); } break; }
            case BH_COLLISION: p.addEllipse(gl.getCentreX() - 22, gl.getCentreY() - 7, 14, 14); p.addEllipse(gl.getCentreX() + 8, gl.getCentreY() - 7, 14, 14);
                               p.addRectangle(gl.getCentreX() - 1, gl.getY(), 2, 34); break;
            case BH_BURST: for (int k = 0; k < 6; ++k) p.addRectangle(gl.getX() + k * 7.0f, gl.getY() + k * 4.0f, 3, 34.0f - k * 4.0f); break;
            default: for (int k = 0; k < 24; ++k) { const float t = k / 24.0f; p.addEllipse(gl.getX() + t * gl.getWidth(), gl.getCentreY() + (k % 3 - 1) * 8.0f * t, 4.0f * (1 - t) + 1, 4.0f * (1 - t) + 1); }
        }
        if (i == BH_DRIFT || i == BH_MUTATE) g.strokePath(p, juce::PathStrokeType(1.8f)); else g.fillPath(p);
        g.setColour(on ? col::silk : col::silkDim); g.setFont(font(11.0f));
        g.drawText(behaviourName(i), r.withTrimmedTop(r.getHeight() - 26), juce::Justification::centred);
    }
}
void BehaviourSelector::mouseDown(const juce::MouseEvent& e) {
    if (!param) return;
    const int i = juce::jlimit(0, kNumBehaviours - 1, (int) (e.position.x / ((float) getWidth() / kNumBehaviours)));
    param->beginChangeGesture(); param->setValueNotifyingHost(param->convertTo0to1((float) i)); param->endChangeGesture();
}

BehaviourPage::BehaviourPage(MatterAudioProcessor& p) : selector(p.apvts) {
    addAndMakeVisible(selector); addAndMakeVisible(scopes);
    scopes.title = "BEHAVIOUR OUTPUT PER ENGINE   (LAMP = STRIKE)";
    for (auto [n, lab] : {std::pair {"ON", "BEHAVIOUR"}, {"RATE", "RATE"}, {"SYNC", "DAW SYNC"}, {"DIVISION", "DIVISION"}, {"DEPTH", "DEPTH"},
                          {"TARGET MATTER", "MATTER"}, {"TARGET ORGANISM", "ORGANISM"}, {"TARGET ENTROPY", "ENTROPY"}})
        addAndMakeVisible(controls.add(new ParamControl(p.apvts, MatterAudioProcessor::paramId(6, n), lab, true)));
}
void BehaviourPage::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(36);
    selector.setBounds(r.removeFromTop(96));
    r.removeFromTop(12);
    auto mid = r.removeFromTop(330);
    mid.removeFromLeft(330);
    scopes.setBounds(mid);
    r.removeFromTop(30);
    auto row = r.removeFromTop(96);
    controls[0]->setBounds(row.removeFromLeft(140).withSizeKeepingCentre(130, 32));
    controls[1]->setBounds(row.removeFromLeft(96));
    controls[2]->setBounds(row.removeFromLeft(130).withSizeKeepingCentre(124, 32));
    controls[3]->setBounds(row.removeFromLeft(110).withSizeKeepingCentre(100, 60));
    controls[4]->setBounds(row.removeFromLeft(96));
    row.removeFromLeft(30);
    for (int i = 5; i < 8; ++i) controls[i]->setBounds(row.removeFromLeft(130).withSizeKeepingCentre(124, 32));
}
void BehaviourPage::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(col::silk); g.setFont(font(17.0f)); g.drawText("BEHAVIOUR", r.withHeight(28), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(9.0f));
    g.drawText("GLOBAL EVOLUTION SYSTEM  /  NOT A SOUND ENGINE  /  CHANGES HOW THE ENGINES EVOLVE OVER TIME", r.withHeight(28).withTrimmedLeft(130), juce::Justification::centredLeft);
    // period dial
    auto dialArea = juce::Rectangle<float>(0, 36 + 96 + 12, 320, 330);
    drawWindow(g, dialArea, juce::Colour(0xff0c1011));
    const auto c = dialArea.getCentre(); const float rad = 120;
    g.setColour(col::petrol.withAlpha(0.3f)); g.drawEllipse(c.x - rad, c.y - rad, 2 * rad, 2 * rad, 1.0f);
    for (int k = 0; k < 16; ++k) {
        const float a = k / 16.0f * juce::MathConstants<float>::twoPi;
        g.drawLine(c.x + std::sin(a) * rad * 0.92f, c.y - std::cos(a) * rad * 0.92f, c.x + std::sin(a) * rad, c.y - std::cos(a) * rad, k % 4 ? 1.0f : 2.0f);
    }
    if (on) {
        juce::Path arc; arc.addCentredArc(c.x, c.y, rad * 0.8f, rad * 0.8f, 0, 0, phase * juce::MathConstants<float>::twoPi, true);
        g.setColour(col::amber.withAlpha(0.8f)); g.strokePath(arc, juce::PathStrokeType(6.0f));
        const float a = phase * juce::MathConstants<float>::twoPi;
        g.setColour(juce::Colour(0xfff4f1ea)); g.drawLine(c.x, c.y, c.x + std::sin(a) * rad * 0.95f, c.y - std::cos(a) * rad * 0.95f, 2.0f);
    }
    g.setColour(periodLamp > 0.05f ? col::amber.withAlpha(0.4f + 0.6f * periodLamp) : col::amberDim); g.fillEllipse(c.x - 9, c.y - 9, 18, 18);
    g.setColour(col::silk); g.setFont(font(13.0f)); g.drawText(on ? behaviourName(type) : "OFF", dialArea.withTrimmedTop(dialArea.getHeight() * 0.62f).withHeight(18), juce::Justification::centred);
    g.setColour(col::silkDim); g.setFont(font(9.0f)); g.drawText("PERIOD PHASE", dialArea.reduced(12, 10), juce::Justification::topLeft);
    drawGlass(g, dialArea);
    // description
    auto info = juce::Rectangle<float>(0, 36 + 96 + 12 + 330 + 30 + 96 + 14, r.getWidth(), 60).reduced(4, 0);
    drawPlate(g, info);
    g.setColour(col::silk); g.setFont(font(10.0f, false));
    g.drawText(juce::String(behaviourName(type)) + ":  " + behaviourBlurb(type), info.reduced(16, 0), juce::Justification::centredLeft);
}
void BehaviourPage::update(const VisualState& s) {
    phase = s.bhPhase; type = s.bhType; on = s.bhOn;
    if (s.bhPeriods != lastPeriods) periodLamp = 1.0f; else periodLamp *= 0.85f;
    lastPeriods = s.bhPeriods;
    uint64_t trig[3] = {s.bhTriggers, s.bhTriggers, s.bhTriggers};
    float h[3][128]; for (int e = 0; e < 3; ++e) for (int i = 0; i < 128; ++i) h[e][i] = s.bhTarget[e] ? s.bhHist[e][i] : 0.0f;
    uint64_t perEngine[3]; for (int e = 0; e < 3; ++e) perEngine[e] = s.bhTarget[e] ? trig[e] : lastTrig;
    scopes.setData(h, perEngine, 3);
    lastTrig = s.bhTriggers;
    repaint(getLocalBounds().withTrimmedTop(36 + 96 + 12).withHeight(330).withWidth(330));
    repaint(getLocalBounds().withTrimmedTop(36 + 96 + 12 + 330 + 30 + 96).withHeight(80));
}

// ------------------------------------------------------------------------------------ RECORDER page
void TransportKey::paintButton(juce::Graphics& g, bool hover, bool down) {
    auto r = getLocalBounds().toFloat();
    auto face = (sym == Text ? r : r.removeFromTop(r.getHeight() - 16)).reduced(2.0f);
    // key: aluminium cap in a dark bezel
    g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillRoundedRectangle(face.expanded(2.0f).translated(0, 1.5f), 4.0f);
    g.setColour(juce::Colour(0xff17191a)); g.fillRoundedRectangle(face.expanded(2.0f), 4.0f);
    auto cap = face.reduced(down ? 2.5f : 1.5f);
    juce::ColourGradient pg(down ? col::aluminiumDk : col::aluminium, cap.getX(), cap.getY(), down ? col::aluminium : col::aluminiumDk, cap.getX(), cap.getBottom(), false);
    g.setGradientFill(pg); g.fillRoundedRectangle(cap, 3.0f);
    g.setColour(hover ? col::amber : juce::Colour(0xff3c4042)); g.drawRoundedRectangle(cap, 3.0f, 1.0f);
    // lamp (top-right of the cap)
    const juce::Point<float> lc = sym == Text ? juce::Point<float> {cap.getX() + 11, cap.getCentreY()} : juce::Point<float> {cap.getRight() - 9, cap.getY() + 9};
    if (lamp > 0.02f) { g.setColour(lampCol.withAlpha(0.35f * lamp)); g.fillEllipse(lc.x - 8, lc.y - 8, 16, 16); }
    g.setColour(lamp > 0.02f ? lampCol.interpolatedWith(juce::Colours::white, 0.25f * lamp) : lampCol.withBrightness(0.28f));
    g.fillEllipse(lc.x - 3.5f, lc.y - 3.5f, 7, 7);
    // engraved symbol
    const auto c = cap.getCentre().translated(0, 2); const float s = std::min(cap.getWidth(), cap.getHeight()) * 0.22f;
    auto ink = [&](juce::Path p, bool fill) {
        g.setColour(juce::Colours::white.withAlpha(0.45f));
        if (fill) g.fillPath(p, juce::AffineTransform::translation(0, 1)); else g.strokePath(p, juce::PathStrokeType(2.2f), juce::AffineTransform::translation(0, 1));
        g.setColour(sym == Rec ? col::terracotta.darker(0.2f) : juce::Colour(0xff222527));
        if (fill) g.fillPath(p); else g.strokePath(p, juce::PathStrokeType(2.2f));
    };
    juce::Path p;
    switch (sym) {
        case Rec: p.addEllipse(c.x - s, c.y - s, 2 * s, 2 * s); ink(p, true); break;
        case Stop: p.addRectangle(c.x - s * 0.85f, c.y - s * 0.85f, 1.7f * s, 1.7f * s); ink(p, true); break;
        case Play: p.addTriangle(c.x - s * 0.8f, c.y - s, c.x - s * 0.8f, c.y + s, c.x + s * 1.1f, c.y); ink(p, true); break;
        case Pause: p.addRectangle(c.x - s * 0.8f, c.y - s, s * 0.55f, 2 * s); p.addRectangle(c.x + s * 0.25f, c.y - s, s * 0.55f, 2 * s); ink(p, true); break;
        case Loop: {
            p.addCentredArc(c.x, c.y, s, s * 0.8f, 0, 0.5f, juce::MathConstants<float>::twoPi - 0.2f, true); ink(p, false);
            juce::Path a; a.addTriangle(c.x + s * 0.45f, c.y - s * 1.15f, c.x + s * 0.45f, c.y - s * 0.45f, c.x + s * 0.95f, c.y - s * 0.8f); ink(a, true);
            break;
        }
        case Freeze:
            for (int k = 0; k < 3; ++k) {
                const float a = k * juce::MathConstants<float>::pi / 3.0f;
                p.startNewSubPath(c.x - std::cos(a) * s * 1.1f, c.y - std::sin(a) * s * 1.1f); p.lineTo(c.x + std::cos(a) * s * 1.1f, c.y + std::sin(a) * s * 1.1f);
            }
            ink(p, false); break;
        case Text:
            g.setColour(juce::Colour(0xff222527));
            g.setFont(font(std::min({13.0f, cap.getHeight() * 0.42f, (cap.getWidth() - 30.0f) / (0.72f * (float) std::max(5, getButtonText().length()))})));
            g.drawText(getButtonText(), cap.withTrimmedLeft(14), juce::Justification::centred); break;
    }
    if (sym != Text) {
        g.setColour(col::silk); g.setFont(font(9.0f));
        g.drawText(getButtonText(), r, juce::Justification::centred);
    }
}

void TapeCache::build(const Recording& r) {
    *this = TapeCache {};
    valid = true; length = (double) r.length / r.sampleRate; scope = r.scope;
    inputs = r.events.size(); audioFrames = r.audio.size(); observations = r.obs.size(); dropped = r.dropped;
    for (int e = 0; e < 3; ++e) seeds[e] = r.seeds[e];
    const double sr = r.sampleRate, len = std::max(1e-6, (double) r.length);
    for (const auto& ev : r.events) {
        const int bin = juce::jlimit(0, 199, (int) (200.0 * (double) ev.sample / len));
        if (ev.kind == REC_MIDI && ev.midi.type == MidiType::NoteOn && ev.midi.value > 0) notes[ev.engine].push_back({(float) (ev.sample / sr), ev.midi.note});
        else if (ev.kind == REC_IO && ev.index > 0) triggers[ev.engine][bin] += (float) ev.index;
        else if ((ev.kind == REC_PARAM || ev.kind == REC_GPARAM || ev.kind == REC_SLOT || ev.kind == REC_MASTER) && ev.d[0] != 1) params[bin] += 1.0f;
    }
    for (int e = 0; e < 3; ++e) for (float v : triggers[e]) maxTrig = std::max(maxTrig, v);
    for (float v : params) maxParam = std::max(maxParam, v);
    const size_t stride = std::max<size_t>(1, r.obs.size() / 400);
    for (size_t i = 0; i < r.obs.size(); i += stride) {
        const auto& o = r.obs[i];
        obsT.push_back((float) (o.sample / sr)); lorenzX.push_back(o.lorenz[0]); gmOut.push_back(o.gmOut[0]); morph.push_back(o.morphPos / 3.0f);
    }
    const int nThumbs = 12;
    for (int k = 0; k < nThumbs && !r.obs.empty(); ++k) {
        const auto& o = r.obs[std::min(r.obs.size() - 1, (size_t) ((double) k / (nThumbs - 1) * (double) (r.obs.size() - 1)))];
        std::array<uint8_t, 256> c {}; std::memcpy(c.data(), o.cells, 256); cells.push_back(c); cellT.push_back((float) (o.sample / sr));
    }
}

void TapeView::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawWindow(g, r, juce::Colour(0xff0c1011));
    auto in = r.reduced(14, 10);
    auto ruler = in.removeFromTop(16);
    const bool have = cache && cache->valid && cache->length > 0;
    const double len = have ? cache->length : 1.0;
    const float labelW = 92;
    auto lanesArea = in.withTrimmedLeft(labelW);
    auto xOf = [&](double t) { return lanesArea.getX() + (float) (t / len) * lanesArea.getWidth(); };
    // ruler
    g.setFont(font(8.5f)); g.setColour(col::silkDim);
    if (have) {
        const double step = len > 60 ? 10 : len > 20 ? 5 : len > 8 ? 1 : 0.5;
        for (double t = 0; t <= len + 1e-9; t += step) {
            const float x = xOf(t);
            g.drawVerticalLine((int) x, ruler.getBottom() - 4, ruler.getBottom());
            g.drawText(juce::String(t, step < 1 ? 1 : 0) + "s", juce::Rectangle<float>(x - 20, ruler.getY(), 40, 10), juce::Justification::centred);
        }
    }
    static const char* laneName[] = {"MATTER", "ORGANISM", "ENTROPY", "INPUTS", "CHAOS / MATH"};
    const juce::Colour laneCol[] = {col::amber, col::terracotta, col::petrolGlow, col::kashmir, col::petrolGlow};
    const float laneH = in.getHeight() / 5.0f;
    for (int l = 0; l < 5; ++l) {
        auto lane = juce::Rectangle<float>(in.getX(), in.getY() + l * laneH, in.getWidth(), laneH).reduced(0, 3);
        auto plot = lane.withTrimmedLeft(labelW);
        g.setColour(juce::Colour(0xff151b1c)); g.fillRect(plot);
        g.setColour(col::panelLine.withAlpha(0.5f)); g.drawRect(plot, 0.6f);
        const bool inScope = !have || l >= 3 || (cache->scope & (1u << l));
        g.setColour(inScope ? laneCol[l] : col::silkDim.withAlpha(0.5f)); g.setFont(font(9.0f));
        g.drawText(laneName[l], lane.withWidth(labelW - 6), juce::Justification::centredLeft);
        if (!have) continue;
        if (l < 3) {
            if (!inScope) { g.setColour(col::silkDim.withAlpha(0.4f)); g.drawText("LIVE  (NOT IN THIS RECORDING)", plot, juce::Justification::centred); continue; }
            for (int b = 0; b < 200; ++b) {   // routed triggers as a faint density
                const float v = cache->triggers[l][b] / cache->maxTrig;
                if (v <= 0) continue;
                const float x0 = plot.getX() + plot.getWidth() * b / 200.0f;
                g.setColour(laneCol[l].withAlpha(0.10f + 0.25f * v)); g.fillRect(x0, plot.getBottom() - plot.getHeight() * v, plot.getWidth() / 200.0f + 0.5f, plot.getHeight() * v);
            }
            g.setColour(laneCol[l]);
            for (auto [t, n] : cache->notes[l]) {
                const float y = plot.getBottom() - 3 - (plot.getHeight() - 6) * juce::jlimit(0.0f, 1.0f, (n - 24) / 72.0f);
                g.fillRect(xOf(t) - 0.75f, y - 3.0f, 2.0f, 6.0f);
            }
        } else if (l == 3) {
            for (int b = 0; b < 200; ++b) {
                const float v = std::sqrt(cache->params[b] / cache->maxParam);
                const float x0 = plot.getX() + plot.getWidth() * b / 200.0f;
                g.setColour(col::kashmir.withAlpha(0.35f + 0.5f * v)); g.fillRect(x0, plot.getBottom() - plot.getHeight() * v, plot.getWidth() / 200.0f + 0.5f, plot.getHeight() * v);
            }
        } else {
            auto trace = [&](const std::vector<float>& v, float scale, float offset, juce::Colour c) {
                if (v.size() < 2) return;
                juce::Path p;
                for (size_t i = 0; i < v.size(); ++i) {
                    const float x = xOf(cache->obsT[i]);
                    const float y = plot.getCentreY() - juce::jlimit(-1.0f, 1.0f, v[i] * scale + offset) * plot.getHeight() * 0.45f;
                    if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
                }
                g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.2f));
            };
            trace(cache->morph, 2.0f, -1.0f, col::kashmir.withAlpha(0.7f));
            trace(cache->gmOut, 1.0f, 0.0f, col::amber.withAlpha(0.8f));
            trace(cache->lorenzX, 1.0f / 20.0f, 0.0f, col::petrolGlow);
        }
    }
    // playhead / record head
    if (state == REC_RECORDING) {
        g.setColour(col::terracotta); g.setFont(font(15.0f));
        g.drawText(juce::String::fromUTF8("\xe2\x97\x8f  RECORDING  ") + juce::String(recSeconds, 2) + " s", lanesArea, juce::Justification::centred);
    } else if (have && (state == REC_PLAYING || state == REC_PAUSED)) {
        const float x = xOf(juce::jlimit(0.0, len, (double) playSeconds));
        g.setColour(col::amber.withAlpha(0.15f)); g.fillRect(lanesArea.getX(), lanesArea.getY(), x - lanesArea.getX(), lanesArea.getHeight());
        g.setColour(col::amber); g.drawLine(x, ruler.getY(), x, lanesArea.getBottom(), 1.6f);
    } else if (!have) {
        g.setColour(col::silkDim); g.setFont(font(12.0f));
        g.drawText(state == REC_FINALIZING ? "FINALISING..." : "NO RECORDING  /  PRESS RECORD", lanesArea, juce::Justification::centred);
    }
    drawGlass(g, r);
}

RecorderPage::RecorderPage(MatterAudioProcessor& p) : proc(p) {
    for (auto* k : {&rec, &stop, &play, &pause, &loop, &freeze, &exportKey}) addAndMakeVisible(k);
    auto& R = proc.stateRecorder();
    rec.onClick = [this] { proc.stateRecorder().record(scope); status = {}; };
    stop.onClick = [&R] { R.stop(); };
    play.onClick = [this] { proc.stateRecorder().play((PlayMode) mode); };
    pause.onClick = [&R] { R.pause(); };
    loop.onClick = [&R] { R.setLoop(!R.isLooping()); };
    freeze.onClick = [this] { proc.stateRecorder().setFreeze(!last.recFreeze); };
    exportKey.onClick = [this] { doExport(); };
    static const char* scopeNames[] = {"ALL", "MATTER", "ORGANISM", "ENTROPY"};
    static const unsigned scopeMasks[] = {MatterSynth::kAllState, 1u, 2u, 4u};
    for (int i = 0; i < 4; ++i) {
        auto* k = scopeKeys.add(new TransportKey(TransportKey::Text, scopeNames[i], i == 0 ? col::amber : engineColour(i - 1)));
        k->onClick = [this, i] { scope = scopeMasks[i]; };
        addAndMakeVisible(k);
    }
    for (int i = 0; i < 2; ++i) {
        auto* k = modeKeys.add(new TransportKey(TransportKey::Text, i == 0 ? "EXACT" : "REGENERATE", i == 0 ? col::amber : col::petrolGlow));
        k->onClick = [this, i] { mode = i; if (last.recState == REC_PLAYING) proc.stateRecorder().play((PlayMode) mode); };
        addAndMakeVisible(k);
    }
    for (int i = 0; i < StateRecorder::kCaptureSlots; ++i) {
        auto* c = captureKeys.add(new TransportKey(TransportKey::Text, "CAPTURE", col::amber));
        c->onClick = [&R, i] { R.capture(i); };
        auto* r = recallKeys.add(new TransportKey(TransportKey::Text, "RECALL", col::petrolGlow));
        r->onClick = [&R, i] { R.recall(i); };
        addAndMakeVisible(c); addAndMakeVisible(r);
    }
    addAndMakeVisible(tape);
    tape.cache = &cache;
}
void RecorderPage::doExport() {
    auto& R = proc.stateRecorder();
    if (!R.hasRecording()) { status = "NOTHING TO EXPORT YET  /  RECORD FIRST"; repaint(); return; }
    chooser = std::make_unique<juce::FileChooser>("Export MATTER state recording",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("MATTER_recording.json"), "*.json");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this, sp = juce::Component::SafePointer<RecorderPage>(this)](const juce::FileChooser& fc) {
            if (!sp) return;
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            const bool ok = proc.stateRecorder().exportJson(f.getFullPathName().toStdString());
            status = ok ? "EXPORTED  " + juce::File::descriptionOfSizeInBytes(f.getSize()) + "  ->  " + f.getFileName() : "EXPORT FAILED";
            repaint();
        });
}
void RecorderPage::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(36);
    auto deck = r.removeFromTop(150).reduced(10, 12);
    deck.removeFromLeft(300);                                         // counter window (painted)
    deck.removeFromLeft(14);
    auto keys = deck.removeFromLeft(6 * 70);
    for (auto* k : {&rec, &stop, &play, &pause, &loop, &freeze}) k->setBounds(keys.removeFromLeft(70).reduced(5, 0));
    deck.removeFromLeft(18);
    deck.removeFromTop(12);
    for (int row = 0; row < 2; ++row) {
        auto rr = deck.removeFromTop(32);
        for (int i = 0; i < 2; ++i) scopeKeys[row * 2 + i]->setBounds(rr.removeFromLeft(rr.getWidth() / (2 - i)).reduced(2, 1));
    }
    deck.removeFromTop(14);
    auto mr = deck.removeFromTop(32);
    for (int i = 0; i < 2; ++i) modeKeys[i]->setBounds(mr.removeFromLeft(mr.getWidth() / (2 - i)).reduced(2, 1));
    r.removeFromTop(4);
    tape.setBounds(r.removeFromTop(300));
    r.removeFromTop(8);
    r.removeFromTop(86);                                               // CA thumbnails (painted)
    r.removeFromTop(10);
    auto slots = r.removeFromTop(92);
    auto exp = slots.removeFromRight(150);
    exportKey.setBounds(exp.reduced(10, 20).withTrimmedBottom(-16));
    for (int i = 0; i < StateRecorder::kCaptureSlots; ++i) {
        auto card = slots.removeFromLeft(slots.getWidth() / (StateRecorder::kCaptureSlots - i)).reduced(5, 0);
        card.removeFromTop(26);
        auto b = card.reduced(10, 6);
        captureKeys[i]->setBounds(b.removeFromLeft(b.getWidth() / 2).reduced(3, 0));
        recallKeys[i]->setBounds(b.reduced(3, 0));
    }
}
void RecorderPage::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(col::silk); g.setFont(font(17.0f)); g.drawText("STATE RECORDER", r.withHeight(28), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(9.0f));
    g.drawText("RECORDS THE BEHAVIOUR OF THE SYSTEM  /  INITIAL STATE + EVERY INPUT, SAMPLE-ACCURATE  /  EXACT REPLAY OR REGENERATION FROM SEEDS",
               r.withHeight(28).withTrimmedLeft(180), juce::Justification::centredLeft);
    // deck plate
    auto deck = juce::Rectangle<float>(0, 36, r.getWidth(), 150);
    drawPlate(g, deck);
    // counter window
    auto win = juce::Rectangle<float>(10, 48, 300, 126);
    drawWindow(g, win, juce::Colour(0xff0f0d0a));
    static const char* stateName[] = {"IDLE", "RECORDING", "FINALISING", "READY", "PLAYING", "PAUSED"};
    const int st = juce::jlimit(0, 5, last.recState);
    const juce::Colour stCol = st == REC_RECORDING ? col::terracotta : st == REC_PLAYING ? col::petrolGlow : st == REC_PAUSED ? col::amber : col::silkDim;
    const double shown = (st == REC_PLAYING || st == REC_PAUSED) ? last.playSeconds : st == REC_RECORDING ? last.recSeconds : cache.valid ? cache.length : 0.0;
    const int mins = (int) (shown / 60.0); const double secs = shown - 60.0 * mins;
    const juce::String t = juce::String(mins).paddedLeft('0', 2) + ":" + juce::String(secs, 3).paddedLeft('0', 6);
    g.setColour(col::amber.withAlpha(0.12f)); g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 40.0f, juce::Font::bold)));
    g.drawText("88:88.888", win.withTrimmedTop(26).withHeight(48), juce::Justification::centred);
    g.setColour(col::amber); g.drawText(t, win.withTrimmedTop(26).withHeight(48), juce::Justification::centred);
    g.setColour(stCol); g.fillEllipse(win.getX() + 14, win.getY() + 12, 8, 8);
    g.setFont(font(11.0f)); g.drawText(stateName[st], win.withTrimmedLeft(30).withHeight(32), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(9.0f));
    juce::String sub = cache.valid ? "LENGTH " + juce::String(cache.length, 2) + " s" : "NO RECORDING";
    if (cache.valid) {
        juce::String sc; for (int e = 0; e < 3; ++e) if (cache.scope & (1u << e)) sc << (sc.isEmpty() ? "" : " + ") << engineShort(e);
        sub << "   /   " << ((cache.scope & 8u) ? "ALL ENGINES + MATHEMATICS" : sc);
    }
    g.drawText(sub, win.withTrimmedTop(80).reduced(14, 0).withHeight(18), juce::Justification::centredLeft);
    g.drawText(juce::String("MODE ") + (mode == 0 ? "EXACT" : "REGENERATE") + (last.recLoop ? "   /   LOOP" : "") + (last.recFreeze ? "   /   FROZEN" : ""),
               win.withTrimmedTop(98).reduced(14, 0).withHeight(18), juce::Justification::centredLeft);
    drawGlass(g, win);
    // labels over the selector groups
    const float gx = 10 + 300 + 14 + 6 * 70 + 18 + 10;
    g.setColour(col::silkDim); g.setFont(font(9.0f));
    g.drawText("RECORD SCOPE", juce::Rectangle<float>(gx, 47, 300, 12), juce::Justification::centredLeft);
    g.drawText("PLAYBACK", juce::Rectangle<float>(gx, 48 + 12 + 64 + 1, 300, 12), juce::Justification::centredLeft);
    // CA thumbnails across the recording
    auto strip = juce::Rectangle<float>(0, 36 + 150 + 4 + 300 + 8, r.getWidth(), 86);
    drawPlate(g, strip);
    g.setColour(col::silkDim); g.setFont(font(9.0f));
    g.drawText("ORGANISM CELLULAR AUTOMATON AS RECORDED", strip.reduced(12, 4).withHeight(14), juce::Justification::centredLeft);
    if (!cache.cells.empty()) {
        auto row = strip.reduced(12, 6).withTrimmedTop(14);
        const int n = (int) cache.cells.size(); const float w = row.getWidth() / n;
        for (int k = 0; k < n; ++k) {
            auto cell = juce::Rectangle<float>(row.getX() + k * w, row.getY(), w, row.getHeight()).reduced(4, 2);
            auto sq = cell.withSizeKeepingCentre(std::min(cell.getWidth(), cell.getHeight() - 10), std::min(cell.getWidth(), cell.getHeight() - 10)).withY(cell.getY());
            g.setColour(juce::Colour(0xff0c1011)); g.fillRect(sq);
            const float c = sq.getWidth() / 16.0f;
            for (int i = 0; i < 256; ++i) {
                const int v = cache.cells[(size_t) k][(size_t) i];
                if (!v) continue;
                g.setColour(v == 1 ? col::terracotta : v == 2 ? col::amber : col::kashmir.withAlpha(0.7f));
                g.fillRect(sq.getX() + (i % 16) * c, sq.getY() + (i / 16) * c, c - 0.5f, c - 0.5f);
            }
            g.setColour(col::silkDim); g.setFont(font(8.0f));
            g.drawText(juce::String(cache.cellT[(size_t) k], 1) + "s", juce::Rectangle<float>(sq.getX() - 10, sq.getBottom(), sq.getWidth() + 20, 10), juce::Justification::centred);
        }
    } else {
        g.drawText("(AFTER A RECORDING)", strip.reduced(12, 4), juce::Justification::centred);
    }
    // capture slots
    auto slots = juce::Rectangle<float>(0, strip.getBottom() + 10, r.getWidth(), 92);
    auto exp = slots.removeFromRight(150);
    drawPlate(g, exp.reduced(5, 0));
    for (int i = 0; i < StateRecorder::kCaptureSlots; ++i) {
        auto card = slots.removeFromLeft(slots.getWidth() / (StateRecorder::kCaptureSlots - i)).reduced(5, 0);
        drawPlate(g, card);
        g.setColour(last.recCaptured[i] ? col::amber : col::amberDim); g.fillEllipse(card.getX() + 12, card.getY() + 9, 8, 8);
        g.setColour(col::silk); g.setFont(font(10.0f));
        g.drawText("SNAPSHOT " + juce::String(i + 1) + (last.recCaptured[i] ? "" : "   (EMPTY)"), card.withTrimmedLeft(28).withHeight(26), juce::Justification::centredLeft);
    }
    // info plate
    auto info = juce::Rectangle<float>(0, slots.getBottom() + 10, r.getWidth(), r.getHeight() - (slots.getBottom() + 10)).reduced(0, 2);
    if (info.getHeight() > 20) {
        drawPlate(g, info);
        g.setColour(col::silk); g.setFont(font(9.5f, false));
        juce::String s;
        if (status.isNotEmpty()) s = status;
        else if (cache.valid)
            s << "INITIAL SNAPSHOT " << juce::String(sizeof(MatterSynth) / 1024) << " kB   /   INPUTS " << (int) cache.inputs << "   /   ROUTED AUDIO " << (int) cache.audioFrames
              << " FRAMES   /   OBSERVATIONS " << (int) cache.observations << "   /   SEEDS " << juce::String::toHexString((juce::int64) cache.seeds[0]) << " "
              << juce::String::toHexString((juce::int64) cache.seeds[1]) << " " << juce::String::toHexString((juce::int64) cache.seeds[2]) << "   /   DROPPED " << (int) cache.dropped;
        else s = "EXACT: INITIAL SNAPSHOT + EVERY RECORDED INPUT, BIT-IDENTICAL   /   REGENERATE: SEEDS + INITIAL CONDITIONS, SYSTEMS EVOLVE AGAIN";
        g.drawText(s, info.reduced(16, 0), juce::Justification::centredLeft);
    }
}
void RecorderPage::update(const VisualState& s) {
    last = s;
    auto& R = proc.stateRecorder();
    const int st = s.recState;
    // the tape is rebuilt once per finished recording (message thread, outside the audio thread)
    if (R.hasRecording()) {
        const auto& rr = R.recording();
        const uint32_t key = (uint32_t) rr.events.size() * 2654435761u ^ (uint32_t) rr.length;
        if (!cache.valid || cache.key != key) { cache.build(rr); cache.key = key; }
    } else if (st == REC_RECORDING || st == REC_IDLE) cache.valid = false;
    tape.state = st; tape.recSeconds = s.recSeconds; tape.playSeconds = s.playSeconds;
    const float blink = (juce::Time::getMillisecondCounter() / 400) % 2 ? 1.0f : 0.35f;
    rec.setLamp(st == REC_RECORDING ? blink : 0.0f);
    play.setLamp(st == REC_PLAYING ? 1.0f : 0.0f);
    pause.setLamp(st == REC_PAUSED ? blink : 0.0f);
    stop.setLamp(st == REC_READY ? 0.6f : 0.0f);
    loop.setLamp(s.recLoop ? 1.0f : 0.0f);
    freeze.setLamp(s.recFreeze ? 1.0f : 0.0f);
    static const unsigned masks[] = {MatterSynth::kAllState, 1u, 2u, 4u};
    for (int i = 0; i < 4; ++i) scopeKeys[i]->setLamp(scope == masks[i] ? 1.0f : 0.0f);
    for (int i = 0; i < 2; ++i) modeKeys[i]->setLamp(mode == i ? 1.0f : 0.0f);
    for (int i = 0; i < StateRecorder::kCaptureSlots; ++i) recallKeys[i]->setLamp(s.recCaptured[i] ? 0.5f : 0.0f);
    tape.repaint();
    repaint(getLocalBounds().withHeight(186));
    repaint(getLocalBounds().withTrimmedTop(36 + 150 + 4 + 300 + 8));
}

// ------------------------------------------------------------------------------------ MAIN page
MainEngineCard::MainEngineCard(MatterAudioProcessor& p, int e) : engine(e) {
    const juce::String k = MatterAudioProcessor::engineKey(e);
    for (auto [id, lab] : {std::pair {"_on", "ON"}, {"_volume", "VOLUME"}, {"_pan", "PAN"}, {"_mute", "MUTE"}})
        addAndMakeVisible(controls.add(new ParamControl(p.apvts, k + id, lab, true)));
    if (e == 0) view = std::make_unique<MatterModesView>();
    if (e == 1) view = std::make_unique<OrganismMatrixView>();
    if (e == 2) view = std::make_unique<EntropyScopeView>();
    addAndMakeVisible(*view); addAndMakeVisible(voices);
}
void MainEngineCard::resized() {
    auto r = getLocalBounds().reduced(10, 8);
    auto head = r.removeFromTop(36);
    voices.setBounds(head.removeFromRight(30).withSizeKeepingCentre(30, 20));
    controls[0]->setBounds(head.removeFromRight(76));
    r.removeFromTop(4);
    view->setBounds(r.removeFromTop(166));
    r.removeFromTop(6);
    auto row = r.removeFromTop(74);
    controls[1]->setBounds(row.removeFromLeft(70)); controls[2]->setBounds(row.removeFromLeft(70));
    controls[3]->setBounds(row.removeFromLeft(96).withSizeKeepingCentre(96, 30));
}
void MainEngineCard::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawPlate(g, r);
    static const char* sub[] = {"PHYSICAL MATERIAL SYNTHESIS", "GENERATIVE EVENT SYNTHESIS", "NONLINEAR & CHAOTIC SYNTHESIS"};
    g.setColour(engineColour(engine)); g.fillRect(r.getX() + 10, r.getY() + 10, 4.0f, 26.0f);
    g.setColour(col::silk); g.setFont(font(15.0f)); g.drawText(engineShort(engine), r.reduced(20, 8).withHeight(18), juce::Justification::topLeft);
    g.setColour(col::silkDim); g.setFont(font(8.0f)); g.drawText(sub[engine], r.reduced(20, 8).withTrimmedTop(19).withHeight(11), juce::Justification::topLeft);
    // output level bar beside the controls
    auto bar = juce::Rectangle<float>(r.getRight() - 26, r.getBottom() - 86, 12, 74);
    g.setColour(juce::Colour(0xff0a0c0d)); g.fillRect(bar);
    const float v = juce::jlimit(0.0f, 1.0f, (20.0f * std::log10(std::max(level, 1e-5f)) + 60.0f) / 60.0f);
    g.setColour(on ? engineColour(engine) : col::silkDim); g.fillRect(bar.withTrimmedTop(bar.getHeight() * (1 - v)));
    g.setColour(col::silkDim); g.setFont(font(7.5f)); g.drawText("OUT", bar.translated(0, -12).withHeight(10).expanded(6, 0), juce::Justification::centred);
}
void MainEngineCard::update(const VisualState& s) {
    level = std::max(s.level[engine], level * 0.85f); on = s.engineOn[engine];
    voices.setValue(s.voices[engine]);
    if (auto* m = dynamic_cast<MatterModesView*>(view.get())) m->update(s, on);
    if (auto* o = dynamic_cast<OrganismMatrixView*>(view.get())) o->update(s, on);
    if (auto* en = dynamic_cast<EntropyScopeView*>(view.get())) en->update(s, on);
    repaint(getLocalBounds().withTrimmedTop(getHeight() - 100));
}

MainPage::MainPage(MatterAudioProcessor& p, std::function<void(int)> goTo) : proc(p), go(std::move(goTo)) {
    for (int e = 0; e < 3; ++e) { auto* c = cards.add(new MainEngineCard(p, e)); c->onOpen = [this] { go(1); }; addAndMakeVisible(c); }
    addAndMakeVisible(combined);
    combined.setInterceptsMouseClicks(false, false);
}
// status cards: 0 MATHEMATICS, 1 BEHAVIOUR, 2 EFFECTS, 3 RECORDER, 4 PRESET, 5 SYSTEM
juce::Rectangle<float> MainPage::area(int i) const {
    const float top = 32 + 300 + 8;
    const float rightX = 620 + 8, rightW = (float) getWidth() - rightX;
    if (i < 2) return {rightX, top + i * 120.0f, rightW, 112};
    const float y = top + 240 + 8, w = ((float) getWidth() - 24) / 4.0f;
    return {(i - 2) * (w + 8), y, w, (float) getHeight() - y};
}
void MainPage::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(32);
    auto row = r.removeFromTop(300);
    const int w = (row.getWidth() - 16) / 3;
    for (int e = 0; e < 3; ++e) { cards[e]->setBounds(row.removeFromLeft(w)); row.removeFromLeft(8); }
    combined.setBounds(0, 32 + 300 + 8, 620, 232);
}
void MainPage::mouseDown(const juce::MouseEvent& e) {
    static const int pages[6] = {3, 4, 6, 7, 8, 5};
    for (int i = 0; i < 6; ++i) if (area(i).contains(e.position)) { go(pages[i]); return; }
    if (combined.getBounds().toFloat().contains(e.position)) go(2);
}
void MainPage::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(col::silk); g.setFont(font(17.0f)); g.drawText("MAIN", r.withHeight(28), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(9.0f));
    g.drawText("THE WHOLE INSTRUMENT AT A GLANCE  /  CLICK A PANEL TO OPEN ITS PAGE", r.withHeight(28).withTrimmedLeft(80), juce::Justification::centredLeft);
    auto title = [&](juce::Rectangle<float> a, const juce::String& t, const juce::String& right = {}) {
        drawPlate(g, a);
        g.setColour(col::silk); g.setFont(font(11.0f)); g.drawText(t, a.reduced(12, 8).withHeight(14), juce::Justification::topLeft);
        if (right.isNotEmpty()) { g.setColour(col::silkDim); g.setFont(font(8.5f)); g.drawText(right, a.reduced(12, 8).withHeight(14), juce::Justification::topRight); }
        return a.reduced(12, 8).withTrimmedTop(20);
    };
    // MATHEMATICS
    {
        auto in = title(area(0), "MATHEMATICS", juce::String(globalAlgorithmName(st.gmAlgo)) + (st.gmFrozen ? "  /  FROZEN" : ""));
        for (int c = 0; c < 3; ++c) {
            auto lane = in.withTrimmedRight(110).withHeight(in.getHeight() / 3).translated(0, c * in.getHeight() / 3).reduced(0, 3);
            g.setColour(juce::Colour(0xff0f1213)); g.fillRect(lane);
            juce::Path p;
            for (int i = 0; i < 128; ++i) { const float x = lane.getX() + lane.getWidth() * i / 127.0f, y = lane.getCentreY() - juce::jlimit(-1.0f, 1.0f, st.gmHist[c][i]) * lane.getHeight() * 0.45f; if (i) p.lineTo(x, y); else p.startNewSubPath(x, y); }
            g.setColour(engineColour(c)); g.strokePath(p, juce::PathStrokeType(1.1f));
        }
        g.setColour(col::silkDim); g.setFont(font(8.5f));
        g.drawText("DEPTH " + juce::String((int) std::lround(st.gmDepth * 100)) + " %", in.withTrimmedLeft(in.getWidth() - 100).withHeight(14), juce::Justification::centredRight);
        g.drawText("EVENTS " + juce::String((juce::int64) (st.gmEvents[0] + st.gmEvents[1] + st.gmEvents[2])), in.withTrimmedLeft(in.getWidth() - 100).withTrimmedTop(18).withHeight(14), juce::Justification::centredRight);
    }
    // BEHAVIOUR
    {
        auto in = title(area(1), "BEHAVIOUR", st.bhOn ? juce::String(behaviourName(st.bhType)) : juce::String("OFF"));
        const auto c = juce::Point<float>(in.getX() + 40, in.getCentreY()); const float rad = 30;
        g.setColour(col::petrol.withAlpha(0.35f)); g.drawEllipse(c.x - rad, c.y - rad, 2 * rad, 2 * rad, 1.2f);
        if (st.bhOn) { juce::Path arc; arc.addCentredArc(c.x, c.y, rad, rad, 0, 0, st.bhPhase * juce::MathConstants<float>::twoPi, true); g.setColour(col::amber); g.strokePath(arc, juce::PathStrokeType(4.0f)); }
        auto lanes = in.withTrimmedLeft(90);
        for (int e = 0; e < 3; ++e) {
            auto lane = lanes.withHeight(lanes.getHeight() / 3).translated(0, e * lanes.getHeight() / 3).reduced(0, 3);
            g.setColour(juce::Colour(0xff0f1213)); g.fillRect(lane);
            if (!st.bhTarget[e]) continue;
            juce::Path p;
            for (int i = 0; i < 128; ++i) { const float x = lane.getX() + lane.getWidth() * i / 127.0f, y = lane.getCentreY() - juce::jlimit(-1.0f, 1.0f, st.bhHist[e][i]) * lane.getHeight() * 0.45f; if (i) p.lineTo(x, y); else p.startNewSubPath(x, y); }
            g.setColour(engineColour(e)); g.strokePath(p, juce::PathStrokeType(1.1f));
        }
    }
    // EFFECTS
    {
        auto in = title(area(2), "EFFECTS");
        static const char* fx[] = {"MULTIBAND", "SATURATION", "DISTORTION", "GRANULAR", "DELAY", "REVERB", "STEREO"};
        for (int i = 0; i < 7; ++i) {
            auto row = in.withHeight(in.getHeight() / 7).translated(0, i * in.getHeight() / 7);
            g.setColour(st.fxOn[i] ? col::amber : col::amberDim); g.fillEllipse(row.getX(), row.getCentreY() - 3, 6, 6);
            g.setColour(st.fxOn[i] ? col::silk : col::silkDim); g.setFont(font(8.5f)); g.drawText(fx[i], row.withTrimmedLeft(12), juce::Justification::centredLeft);
        }
        const float grDb = -20.0f * std::log10(std::max(1e-4f, st.limGain));
        g.setColour(grDb > 0.5f ? col::terracotta : col::silkDim); g.setFont(font(8.5f));
        g.drawText("LIMITER " + (grDb > 0.05f ? "-" + juce::String(grDb, 1) + " dB" : juce::String("0 dB")), in, juce::Justification::bottomRight);
    }
    // RECORDER
    {
        static const char* names[] = {"IDLE", "RECORDING", "FINALISING", "READY", "PLAYING", "PAUSED"};
        const int rs = juce::jlimit(0, 5, st.recState);
        auto in = title(area(3), "STATE RECORDER", names[rs]);
        const float sec = rs == REC_RECORDING ? st.recSeconds : (rs == REC_PLAYING || rs == REC_PAUSED) ? st.playSeconds : 0.0f;
        g.setColour(rs == REC_RECORDING ? col::terracotta : rs == REC_PLAYING ? col::petrolGlow : col::amber);
        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 26.0f, juce::Font::bold)));
        g.drawText(juce::String(sec, 2) + " s", in.withHeight(40), juce::Justification::centredLeft);
        g.setColour(col::silkDim); g.setFont(font(8.5f));
        int snaps = 0; for (bool b : st.recCaptured) snaps += b;
        g.drawText((st.recLoop ? "LOOP  /  " : "") + juce::String(st.recFreeze ? "FROZEN  /  " : "") + juce::String(snaps) + " SNAPSHOTS", in.withTrimmedTop(46).withHeight(14), juce::Justification::centredLeft);
    }
    // PRESET
    {
        auto& pm = proc.presetManager();
        auto in = title(area(4), "PRESET", pm.activeSlot() == 0 ? "SLOT A" : "SLOT B");
        g.setColour(col::amber); g.setFont(font(14.0f));
        g.drawFittedText(pm.presetName().toUpperCase(), in.withHeight(40).toNearestInt(), juce::Justification::centredLeft, 2);
        g.setColour(col::silkDim); g.setFont(font(8.5f));
        g.drawText(juce::String((int) pm.history.list().size()) + " HISTORY STEPS", in.withTrimmedTop(46).withHeight(14), juce::Justification::centredLeft);
    }
    // SYSTEM
    {
        auto in = title(area(5), "SYSTEM", "VISUALIZER >");
        g.setColour(col::silk); g.setFont(font(9.0f, false));
        const int voicesTotal = st.voices[0] + st.voices[1] + st.voices[2];
        g.drawText("CPU  " + juce::String(st.cpu * 100.0f, 1) + " %", in.withHeight(16), juce::Justification::centredLeft);
        g.drawText("VOICES  " + juce::String(voicesTotal), in.withTrimmedTop(18).withHeight(16), juce::Justification::centredLeft);
        g.drawText("ORGANISM GEN  " + juce::String((juce::int64) st.generation), in.withTrimmedTop(36).withHeight(16), juce::Justification::centredLeft);
        g.drawText(juce::String::fromUTF8("ENTROPY \xcf\x81  ") + juce::String(st.eRho, 1), in.withTrimmedTop(54).withHeight(16), juce::Justification::centredLeft);
    }
}
void MainPage::update(const VisualState& s) {
    st = s;
    for (auto* c : cards) c->update(s);
    combined.update(s);
    for (int i = 0; i < 6; ++i) repaint(area(i).toNearestInt());
}

// ------------------------------------------------------------------------------------ EFFECTS page
FxModule::FxModule(juce::AudioProcessorValueTreeState& a, const juce::String& t, const juce::String& sub, juce::Colour c, const juce::String& onId,
                   std::vector<std::pair<juce::String, juce::String>> controls, int columns, int displayHeight)
    : title(t), subtitle(sub), colour(c), cols(columns), displayH(displayHeight) {
    if (onId.isNotEmpty()) { onSwitch = std::make_unique<ParamControl>(a, onId, "ON", true); addAndMakeVisible(*onSwitch); }
    for (auto& [id, label] : controls) addAndMakeVisible(knobs.add(new ParamControl(a, id, label, true)));
}
void FxModule::resized() {
    auto r = getLocalBounds().reduced(8, 6);
    auto head = r.removeFromTop(30);
    if (onSwitch) onSwitch->setBounds(head.removeFromRight(70));
    r.removeFromTop(4);
    if (displayH > 0) r.removeFromTop(displayH + 6);
    const int cw = r.getWidth() / cols, ch = 74;
    for (int i = 0; i < knobs.size(); ++i) knobs[i]->setBounds(r.getX() + (i % cols) * cw, r.getY() + (i / cols) * ch, cw, ch);
}
void FxModule::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawPlate(g, r);
    g.setColour(colour); g.fillRect(r.getX() + 8, r.getY() + 10, 4.0f, 22.0f);
    g.setColour(col::silk); g.setFont(font(12.0f)); g.drawText(title, r.reduced(18, 8).withHeight(14), juce::Justification::topLeft);
    g.setColour(col::silkDim); g.setFont(font(7.5f)); g.drawFittedText(subtitle, r.reduced(18, 8).withTrimmedTop(15).withHeight(11).withTrimmedRight(onSwitch ? 96.0f : 0.0f).toNearestInt(), juce::Justification::topLeft, 1, 0.85f);
    const juce::Point<float> lc {r.getRight() - (onSwitch ? 86.0f : 16.0f), r.getY() + 14};
    if (lit) { g.setColour(colour.withAlpha(0.35f)); g.fillEllipse(lc.x - 7, lc.y - 7, 14, 14); }
    g.setColour(lit ? colour : colour.withBrightness(0.25f)); g.fillEllipse(lc.x - 3.5f, lc.y - 3.5f, 7, 7);
    if (displayH > 0 && display) {
        auto d = r.reduced(8, 6).withTrimmedTop(34).withHeight((float) displayH);
        drawWindow(g, d, juce::Colour(0xff0f0d0a));
        juce::Graphics::ScopedSaveState keep(g); g.reduceClipRegion(d.reduced(3).toNearestInt());
        display(g, d.reduced(8, 6));
        drawGlass(g, d);
    }
}

static juce::String fxId(const char* name) { return MatterAudioProcessor::paramId(8, name); }
float EffectsPage::param(const char* name) const {
    if (auto* p = proc.apvts.getParameter(fxId(name))) return p->convertFrom0to1(p->getValue());
    return 0.0f;
}
EffectsPage::EffectsPage(MatterAudioProcessor& p) : proc(p) {
    auto& a = p.apvts;
    auto I = [](const char* n) { return fxId(n); };
    auto* mb = modules.add(new FxModule(a, "MULTIBAND FILTER", "3 BANDS / LINKWITZ-RILEY 24 dB", col::kashmir, I("filter.on"),
        {{I("filter.low"), "LOW"}, {I("filter.mid"), "MID"}, {I("filter.high"), "HIGH"}, {I("filter.lowXover"), "LOW X"}, {I("filter.highXover"), "HIGH X"}}, 3, 92));
    mb->display = [this](juce::Graphics& g, juce::Rectangle<float> r) {   // magnitude of the 3-band split from the current settings
        const float gl = std::pow(10.0f, param("filter.low") / 20), gm = std::pow(10.0f, param("filter.mid") / 20), gh = std::pow(10.0f, param("filter.high") / 20);
        const float f1 = param("filter.lowXover"), f2 = param("filter.highXover");
        auto xOf = [&](float f) { return r.getX() + r.getWidth() * std::log(f / 20.0f) / std::log(1000.0f); };
        auto yOf = [&](float dbv) { return r.getCentreY() - dbv / 30.0f * r.getHeight() * 0.5f * 1.4f; };
        g.setColour(col::amberDim.withAlpha(0.35f)); for (float f : {100.f, 1000.f, 10000.f}) g.drawVerticalLine((int) xOf(f), r.getY(), r.getBottom());
        g.drawHorizontalLine((int) yOf(0), r.getX(), r.getRight());
        juce::Path pth;
        for (int i = 0; i <= 120; ++i) {
            const float f = 20.0f * std::pow(1000.0f, i / 120.0f);
            const float a1 = std::pow(f / f1, 4.0f), a2 = std::pow(f / f2, 4.0f);
            const float lo = 1 / (1 + a1), hiRest = a1 / (1 + a1), mid = hiRest / (1 + a2), hi = hiRest * a2 / (1 + a2);
            const float m = gl * lo + gm * mid + gh * hi;
            const auto pt = juce::Point<float>(xOf(f), yOf(20 * std::log10(std::max(m, 1e-4f))));
            if (i == 0) pth.startNewSubPath(pt); else pth.lineTo(pt);
        }
        g.setColour(st.fxOn[0] ? col::kashmir.brighter(0.4f) : col::silkDim); g.strokePath(pth, juce::PathStrokeType(1.8f));
    };
    auto* sat = modules.add(new FxModule(a, "SATURATION", "TAPE-LIKE / ANTI-ALIASED / AUTO GAIN", col::amber, I("sat.on"),
        {{I("sat.drive"), "DRIVE"}, {I("sat.tone"), "TONE"}, {I("sat.mix"), "MIX"}}, 3, 92));
    sat->display = [this](juce::Graphics& g, juce::Rectangle<float> r) { drawCurve(g, r, 0, std::pow(10.0f, param("sat.drive") / 20), st.fxOn[1], col::amber, st.fxSatGain); };
    auto* dist = modules.add(new FxModule(a, "DISTORTION", "CLIP / FOLD / DIODE / AUTO GAIN", col::terracotta, I("dist.on"),
        {{I("dist.mode"), "MODE"}, {I("dist.drive"), "DRIVE"}, {I("dist.tone"), "TONE"}, {I("dist.mix"), "MIX"}}, 3, 92));
    dist->display = [this](juce::Graphics& g, juce::Rectangle<float> r) { drawCurve(g, r, 1 + (int) param("dist.mode"), std::pow(10.0f, param("dist.drive") / 20), st.fxOn[2], col::terracotta, st.fxDistGain); };
    auto* grain = modules.add(new FxModule(a, "GRANULAR", "UP TO 32 GRAINS / 2.5 s BUFFER", col::petrolGlow, I("grain.on"),
        {{I("grain.density"), "DENSITY"}, {I("grain.size"), "SIZE"}, {I("grain.pitch"), "PITCH"}, {I("grain.scatter"), "SCATTER"}, {I("grain.spread"), "SPREAD"}, {I("grain.mix"), "MIX"}}, 3, 44));
    grain->display = [this](juce::Graphics& g, juce::Rectangle<float> r) {
        const float w = r.getWidth() / 32.0f;
        for (int i = 0; i < 32; ++i) { g.setColour(i < st.fxGrains ? col::petrolGlow : col::petrol.withAlpha(0.25f)); g.fillRect(r.getX() + i * w + 1, r.getY() + 4, w - 2, r.getHeight() - 16); }
        g.setColour(col::silkDim); g.setFont(font(8.0f)); g.drawText("ACTIVE GRAINS " + juce::String(st.fxGrains), r, juce::Justification::bottomLeft);
    };
    modules.add(new FxModule(a, "DELAY", "FREE / TEMPO SYNC / PING-PONG / BOUNDED FEEDBACK", col::amber, I("delay.on"),
        {{I("delay.time"), "TIME"}, {I("delay.feedback"), "FEEDBACK"}, {I("delay.damp"), "DAMP"}, {I("delay.mix"), "MIX"}, {I("delay.division"), "DIVISION"}, {I("delay.sync"), "SYNC"}, {I("delay.pingpong"), "P-PONG"}}, 4, 0));
    auto* rv = modules.add(new FxModule(a, "REVERB", "8-LINE FEEDBACK DELAY NETWORK", col::kashmir, I("reverb.on"),
        {{I("reverb.size"), "SIZE"}, {I("reverb.decay"), "DECAY"}, {I("reverb.damp"), "DAMP"}, {I("reverb.predelay"), "PRE-DELAY"}, {I("reverb.mod"), "MOD"}, {I("reverb.mix"), "MIX"}}, 3, 26));
    rv->display = [this](juce::Graphics& g, juce::Rectangle<float> r) {
        const float rt = 0.3f * std::pow(20.0f / 0.3f, param("reverb.decay"));
        g.setColour(col::silk); g.setFont(font(9.0f));
        g.drawText("RT60 " + juce::String(rt, rt < 10 ? 2 : 1) + " s   /   PRE-DELAY " + juce::String((int) (param("reverb.predelay") * 200)) + " ms", r, juce::Justification::centredLeft);
    };
    modules.add(new FxModule(a, "STEREO SPATIAL", "WIDTH / HAAS / BASS MONO / BALANCE", col::petrolGlow, I("stereo.on"),
        {{I("stereo.width"), "WIDTH"}, {I("stereo.haas"), "HAAS"}, {I("stereo.bassMono"), "BASS MONO"}, {I("stereo.balance"), "BALANCE"}}, 4, 0));
    auto* outM = modules.add(new FxModule(a, "OUTPUT", "FX OUTPUT / LIMITER / PROTECTION", col::silk, {}, {{I("output"), "FX OUT"}}, 1, 150));
    outM->display = [this](juce::Graphics& g, juce::Rectangle<float> r) {
        auto bar = [&](int i, const juce::String& name, float v, juce::Colour c, const juce::String& txt) {
            auto b = juce::Rectangle<float>(r.getX(), r.getY() + i * 34.0f, r.getWidth(), 30);
            g.setColour(col::silkDim); g.setFont(font(8.0f)); g.drawText(name, b.withHeight(11), juce::Justification::topLeft);
            g.setColour(col::silk); g.setFont(font(8.0f, false)); g.drawText(txt, b.withHeight(11), juce::Justification::topRight);
            auto m = b.withTrimmedTop(14).withHeight(10);
            g.setColour(juce::Colour(0xff0a0c0d)); g.fillRect(m); g.setColour(c); g.fillRect(m.withWidth(m.getWidth() * juce::jlimit(0.0f, 1.0f, v)));
        };
        auto lv = [](float x) { return juce::jlimit(0.0f, 1.0f, (20 * std::log10(std::max(x, 1e-5f)) + 60) / 60); };
        auto dbs = [](float x) { return x > 1e-5f ? juce::String(20 * std::log10(x), 1) + " dB" : juce::String("-inf"); };
        bar(0, "FX IN", lv(inLvl), col::amber, dbs(inLvl));
        bar(1, "FX OUT", lv(outLvl), col::amber, dbs(outLvl));
        bar(2, "LIMITER", juce::jlimit(0.0f, 1.0f, gr / 12.0f), col::terracotta, gr > 0.05f ? "-" + juce::String(gr, 1) + " dB" : juce::String("0 dB"));
        g.setColour(st.fxProtections ? col::terracotta : col::amberDim); g.fillEllipse(r.getX(), r.getBottom() - 14, 9, 9);
        g.setColour(col::silkDim); g.setFont(font(8.0f)); g.drawText("PROTECTION EVENTS " + juce::String((juce::int64) st.fxProtections), r.withTrimmedLeft(14).withTrimmedTop(r.getHeight() - 16), juce::Justification::centredLeft);
    };
    for (auto* m : modules) addAndMakeVisible(m);
}
// static transfer curve of a saturation / distortion stage at its drive (what the DSP applies)
void EffectsPage::drawCurve(juce::Graphics& g, juce::Rectangle<float> r, int mode, float drive, bool on, juce::Colour c, float makeup) {
    g.setColour(col::amberDim.withAlpha(0.35f)); g.drawHorizontalLine((int) r.getCentreY(), r.getX(), r.getRight()); g.drawVerticalLine((int) r.getCentreX(), r.getY(), r.getBottom());
    juce::Path pth;
    for (int i = 0; i <= 100; ++i) {
        const float x = -1.0f + 2.0f * i / 100.0f, v = x * drive;
        float y = mode == 0 ? std::tanh(v) : mode == 1 ? juce::jlimit(-1.0f, 1.0f, v) : mode == 2 ? std::sin(v) : std::tanh(v + 0.35f) - 0.33638f;
        const auto pt = juce::Point<float>(r.getCentreX() + x * r.getWidth() * 0.45f, r.getCentreY() - juce::jlimit(-1.2f, 1.2f, y) * r.getHeight() * 0.42f);
        if (i == 0) pth.startNewSubPath(pt); else pth.lineTo(pt);
    }
    g.setColour(on ? c : col::silkDim); g.strokePath(pth, juce::PathStrokeType(1.8f));
    g.setColour(col::silkDim); g.setFont(font(8.0f));
    g.drawText("TRANSFER", r, juce::Justification::topLeft);
    g.drawText("MAKE-UP " + juce::String(20 * std::log10(std::max(1e-4f, makeup)), 1) + " dB", r, juce::Justification::bottomRight);
}
void EffectsPage::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(36);
    r.removeFromTop(46);                                   // signal-flow strip (painted)
    auto row1 = r.removeFromTop((r.getHeight() - 8) / 2), row2 = r.withTrimmedTop(8);
    const int w1 = (row1.getWidth() - 24) / 4;
    for (int i = 0; i < 4; ++i) { modules[i]->setBounds(row1.removeFromLeft(w1)); row1.removeFromLeft(8); }
    const int w2[4] = {352, 252, 252, 0};
    for (int i = 4; i < 8; ++i) { modules[i]->setBounds(i < 7 ? row2.removeFromLeft(w2[i - 4]) : row2); row2.removeFromLeft(8); }
}
void EffectsPage::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(col::silk); g.setFont(font(17.0f)); g.drawText("EFFECTS", r.withHeight(28), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(9.0f));
    g.drawText("GLOBAL CHAIN AFTER THE ENGINE MIX  /  GAIN-STAGED, BOUNDED FEEDBACK, PROTECTED  /  ALL OFF = EXACT BYPASS", r.withHeight(28).withTrimmedLeft(110), juce::Justification::centredLeft);
    // signal flow
    auto flow = juce::Rectangle<float>(0, 36, r.getWidth(), 38);
    static const char* names[] = {"ENGINES", "MULTIBAND", "SATURATION", "DISTORTION", "GRANULAR", "DELAY", "REVERB", "STEREO", "LIMITER"};
    const float w = flow.getWidth() / 9.0f;
    for (int i = 0; i < 9; ++i) {
        auto b = juce::Rectangle<float>(flow.getX() + i * w, flow.getY(), w - 18, flow.getHeight()).reduced(0, 4);
        const bool on = i == 0 || i == 8 || st.fxOn[i - 1];
        g.setColour(on ? juce::Colour(0xff1a1f20) : juce::Colour(0xff15181a)); g.fillRoundedRectangle(b, 3);
        g.setColour(on ? (i == 0 || i == 8 ? col::silk : col::amber) : col::panelLine); g.drawRoundedRectangle(b, 3, 1.2f);
        g.setFont(font(8.5f)); g.setColour(on ? col::silk : col::silkDim); g.drawText(names[i], b, juce::Justification::centred);
        if (i < 8) {
            const float y = b.getCentreY(), x0 = b.getRight() + 3, x1 = b.getRight() + 15;
            g.setColour(col::silkDim); g.drawLine(x0, y, x1, y, 1.2f);
            juce::Path head; head.addTriangle(x1, y, x1 - 5, y - 3, x1 - 5, y + 3); g.fillPath(head);
        }
    }
}
void EffectsPage::update(const VisualState& s) {
    st = s;
    inLvl = std::max(s.fxIn, inLvl * 0.85f); outLvl = std::max(s.fxOut, outLvl * 0.85f);
    gr = std::max(-20.0f * std::log10(std::max(1e-4f, s.limGain)), gr * 0.9f);
    for (int i = 0; i < 7; ++i) modules[i]->lit = s.fxOn[i];
    modules[7]->lit = true;
    for (auto* m : modules) m->repaint();
    repaint(getLocalBounds().withTrimmedTop(36).withHeight(40));
}

// ------------------------------------------------------------------------------------ preset UI
void RowList::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawWindow(g, r, juce::Colour(0xff0f1213));
    const int n = count ? count() : 0;
    auto in = r.reduced(4, 4);
    juce::Graphics::ScopedSaveState keep(g); g.reduceClipRegion(in.toNearestInt());
    for (int i = first; i < n; ++i) {
        auto row = juce::Rectangle<float>(in.getX(), in.getY() + (i - first) * rowH, in.getWidth(), rowH);
        if (row.getY() > in.getBottom()) break;
        if (i == selected) { g.setColour(col::amber.withAlpha(0.16f)); g.fillRect(row); }
        if (paintRow) paintRow(g, i, row.reduced(6, 0), i == selected);
    }
    if (n > (int) (in.getHeight() / rowH)) {   // scroll indicator
        const float vis = in.getHeight() / rowH, h = in.getHeight() * vis / n;
        g.setColour(col::silkDim.withAlpha(0.4f)); g.fillRoundedRectangle(in.getRight() - 3, in.getY() + in.getHeight() * first / n, 2.5f, h, 1.0f);
    }
}

PresetStrip::PresetStrip(MatterAudioProcessor& p) : pm(p.presetManager()) {
    for (auto* btn : {&prev, &next, &a, &b, &rnd, &mut, &undo, &redo}) addAndMakeVisible(btn);
    prev.onClick = [this] { pm.step(-1); };
    next.onClick = [this] { pm.step(1); };
    a.onClick = [this] { pm.selectSlot(0); };
    b.onClick = [this] { pm.selectSlot(1); };
    rnd.onClick = [this] { pm.randomState(); };
    mut.onClick = [this] { pm.mutate(); };
    undo.onClick = [this] { pm.undo(); };
    redo.onClick = [this] { pm.redo(); };
    pm.addChangeListener(this);
}
PresetStrip::~PresetStrip() { pm.removeChangeListener(this); }
void PresetStrip::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(14 + 46 + 6);
    auto row = [&](int h) { auto x = r.removeFromTop(h); r.removeFromTop(5); return x; };
    auto r1 = row(24); prev.setBounds(r1.removeFromLeft(r1.getWidth() / 2).reduced(1, 0)); next.setBounds(r1.reduced(1, 0));
    auto r2 = row(24); a.setBounds(r2.removeFromLeft(r2.getWidth() / 2).reduced(1, 0)); b.setBounds(r2.reduced(1, 0));
    rnd.setBounds(row(24).reduced(1, 0));
    mut.setBounds(row(24).reduced(1, 0));
    auto r5 = row(22); undo.setBounds(r5.removeFromLeft(r5.getWidth() / 2).reduced(1, 0)); redo.setBounds(r5.reduced(1, 0));
}
void PresetStrip::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(col::silkDim); g.setFont(font(8.5f)); g.drawText("PRESET", r.withHeight(12), juce::Justification::centredLeft);
    g.drawText(pm.activeSlot() == 0 ? "SLOT A" : "SLOT B", r.withHeight(12), juce::Justification::centredRight);
    auto win = r.withTrimmedTop(14).withHeight(46);
    drawWindow(g, win, juce::Colour(0xff0f0d0a));
    g.setColour(col::amber); g.setFont(font(10.5f));
    g.drawFittedText(pm.presetName().toUpperCase(), win.reduced(7, 5).toNearestInt(), juce::Justification::centred, 2, 0.8f);
    drawGlass(g, win);
    // A / B lamps
    g.setColour(pm.activeSlot() == 0 ? col::amber : col::amberDim); g.fillEllipse((float) a.getRight() - 12, (float) a.getY() + 4, 6, 6);
    g.setColour(pm.activeSlot() == 1 ? col::amber : col::amberDim); g.fillEllipse((float) b.getRight() - 12, (float) b.getY() + 4, 6, 6);
}

PresetsPage::PresetsPage(MatterAudioProcessor& p) : proc(p), pm(p.presetManager()) {
    static const char* kinds[] = {"GLOBAL", "MATTER", "ORGANISM", "ENTROPY"};
    for (int i = 0; i < 4; ++i) {
        auto* k = kindKeys.add(new TransportKey(TransportKey::Text, kinds[i], i == 0 ? col::amber : engineColour(i - 1)));
        k->onClick = [this, i] { kind = i - 1; list.selected = -1; refresh(); };
        addAndMakeVisible(k);
    }
    static const char* sources[] = {"ALL", "FACTORY", "USER"};
    for (int i = 0; i < 3; ++i) {
        auto* k = sourceKeys.add(new TransportKey(TransportKey::Text, sources[i], col::kashmir));
        k->onClick = [this, i] { source = i; list.selected = -1; refresh(); };
        addAndMakeVisible(k);
    }
    static const char* systems[] = {"MATTER", "ORGANISM", "ENTROPY", "INTERACTION", "MATHEMATICS", "BEHAVIOUR"};
    static const int sysGroup[] = {G_MATTER, G_ORGANISM, G_ENTROPY, G_INTERACTION, G_MATH, G_BEHAVIOUR};
    for (int i = 0; i < 6; ++i) {
        auto* k = freezeKeys.add(new TransportKey(TransportKey::Text, systems[i], col::petrolGlow));
        k->onClick = [this, i] { const int g = sysGroup[i]; pm.scope.group[g] = !pm.scope.group[g]; refresh(); };
        addAndMakeVisible(k);
    }
    for (int i = 0; i < PresetManager::kCaptureSlots; ++i) {
        auto* c = captureKeys.add(new TransportKey(TransportKey::Text, "CAPTURE " + juce::String(i + 1), col::amber));
        c->onClick = [this, i] { pm.capture(i); };
        auto* r = recallKeys.add(new TransportKey(TransportKey::Text, "RECALL " + juce::String(i + 1), col::petrolGlow));
        r->onClick = [this, i] { pm.recall(i); };
        addAndMakeVisible(c); addAndMakeVisible(r);
    }
    for (auto* k : {&loadKey, &saveKey, &renameKey, &deleteKey, &randomKey, &mutateKey, &resetKey, &undoKey, &redoKey, &aKey, &bKey, &copyKey}) addAndMakeVisible(k);
    for (auto* e : {&nameEdit, &categoryEdit, &seedEdit}) {
        e->setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0f1213)); e->setColour(juce::TextEditor::textColourId, col::amber);
        e->setColour(juce::TextEditor::outlineColourId, col::panelLine); e->setColour(juce::TextEditor::focusedOutlineColourId, col::amber);
        e->setFont(font(12.0f, false)); addAndMakeVisible(e);
    }
    nameEdit.setTextToShowWhenEmpty("NAME", col::silkDim); categoryEdit.setTextToShowWhenEmpty("CATEGORY", col::silkDim);
    seedEdit.setTextToShowWhenEmpty("SEED", col::silkDim); seedEdit.setInputRestrictions(10, "0123456789");
    seedEdit.onReturnKey = [this] { const auto t = seedEdit.getText().getLargeIntValue(); if (t > 0) { pm.typedSeed = (uint64_t) t; pm.useTypedSeed = true; status = "NEXT RANDOM / MUTATE USES SEED " + juce::String(t); repaint(); } };
    intensity.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag); intensity.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    intensity.setRange(0.0, 1.0); intensity.setValue(pm.intensity, juce::dontSendNotification);
    intensity.onValueChange = [this] { pm.intensity = (float) intensity.getValue(); repaint(); };
    addAndMakeVisible(intensity);

    list.rowH = 24;
    list.count = [this] { return (int) shown.size(); };
    list.paintRow = [this](juce::Graphics& g, int row, juce::Rectangle<float> r, bool sel) {
        const auto& e = pm.all()[(size_t) shown[(size_t) row]];
        const bool current = shown[(size_t) row] == pm.lastLoadedIndex();
        g.setColour(current ? col::amber : sel ? col::silk : col::silk.withAlpha(0.85f)); g.setFont(font(11.0f, current));
        g.drawText(juce::String(e.preset.name), r.withTrimmedRight(170), juce::Justification::centredLeft);
        g.setColour(col::silkDim); g.setFont(font(9.0f, false));
        g.drawText(juce::String(e.preset.category).toUpperCase(), r.withTrimmedLeft(r.getWidth() - 170).withWidth(100), juce::Justification::centredLeft);
        g.setColour(e.preset.factory ? col::kashmir.brighter(0.3f) : col::petrolGlow);
        g.drawText(e.preset.factory ? "FACTORY" : (e.preset.randomSeed ? "USER RND" : "USER"), r.withTrimmedLeft(r.getWidth() - 66), juce::Justification::centredRight);
    };
    list.onSelect = [this](int row) { const int i = shown[(size_t) row]; nameEdit.setText(pm.all()[(size_t) i].preset.name, false); categoryEdit.setText(pm.all()[(size_t) i].preset.category, false); repaint(); };
    list.onDouble = [this](int row) { pm.load(shown[(size_t) row]); };
    addAndMakeVisible(list);
    loadKey.onClick = [this] { if (selectedEntry() >= 0) pm.load(selectedEntry()); };
    saveKey.onClick = [this] {
        juce::String err;
        const bool overwrite = selectedEntry() >= 0 && !pm.all()[(size_t) selectedEntry()].preset.factory && pm.all()[(size_t) selectedEntry()].preset.name == nameEdit.getText().trim().toStdString();
        status = pm.save(nameEdit.getText(), categoryEdit.getText(), kind, err, overwrite) ? "SAVED  " + nameEdit.getText().trim().toUpperCase() + "  (" + presetKindName(kind) + ")" : err;
        refresh();
    };
    renameKey.onClick = [this] { juce::String err; status = pm.rename(selectedEntry(), nameEdit.getText(), err) ? "RENAMED" : err; refresh(); };
    deleteKey.onClick = [this] {
        const int i = selectedEntry(); if (i < 0) return;
        if (pm.all()[(size_t) i].preset.factory) { status = "FACTORY PRESETS ARE READ-ONLY"; repaint(); return; }
        const juce::String name = pm.all()[(size_t) i].preset.name;
        auto opts = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle("Delete preset")
                        .withMessage("Delete \"" + name + "\"? This removes the file.").withButton("Delete").withButton("Cancel").withAssociatedComponent(this);
        juce::Component::SafePointer<PresetsPage> sp(this);
        juce::AlertWindow::showAsync(opts, [sp, i, name](int result) {
            if (sp == nullptr || result != 1) return;
            juce::String err; sp->status = sp->pm.remove(i, err) ? "DELETED  " + name.toUpperCase() : err; sp->list.selected = -1; sp->refresh();
        });
    };
    randomKey.onClick = [this] { pm.randomState(); };
    mutateKey.onClick = [this] { pm.mutate(); };
    resetKey.onClick = [this] { pm.reset(); };
    undoKey.onClick = [this] { pm.undo(); };
    redoKey.onClick = [this] { pm.redo(); };
    aKey.onClick = [this] { pm.selectSlot(0); };
    bKey.onClick = [this] { pm.selectSlot(1); };
    copyKey.onClick = [this] { pm.copyActiveToOther(); status = pm.activeSlot() == 0 ? "A COPIED TO B" : "B COPIED TO A"; repaint(); };
    historyList.rowH = 20;
    historyList.count = [this] { return (int) pm.history.list().size(); };
    historyList.paintRow = [this](juce::Graphics& g, int row, juce::Rectangle<float> r, bool) {
        const bool cur = row == pm.history.position();
        g.setColour(cur ? col::amber : row > pm.history.position() ? col::silkDim.withAlpha(0.6f) : col::silk); g.setFont(font(9.5f, cur));
        g.drawText(juce::String(row + 1).paddedLeft('0', 2) + "   " + juce::String(pm.history.list()[(size_t) row].label), r, juce::Justification::centredLeft);
    };
    historyList.onSelect = [this](int row) { pm.jump(row); };
    addAndMakeVisible(historyList);
    pm.addChangeListener(this);
    refresh();
}
PresetsPage::~PresetsPage() { pm.removeChangeListener(this); }
void PresetsPage::refresh() {
    shown = pm.filtered(kind, source);
    if (list.selected >= (int) shown.size()) list.selected = -1;
    for (int i = 0; i < 4; ++i) kindKeys[i]->setLamp(kind == i - 1 ? 1.0f : 0.0f);
    for (int i = 0; i < 3; ++i) sourceKeys[i]->setLamp(source == i ? 1.0f : 0.0f);
    static const int sysGroup[] = {G_MATTER, G_ORGANISM, G_ENTROPY, G_INTERACTION, G_MATH, G_BEHAVIOUR};
    for (int i = 0; i < 6; ++i) freezeKeys[i]->setLamp(pm.scope.group[sysGroup[i]] ? 0.0f : 1.0f);   // lit = frozen
    for (int i = 0; i < PresetManager::kCaptureSlots; ++i) recallKeys[i]->setLamp(pm.captured(i) ? 0.6f : 0.0f);
    aKey.setLamp(pm.activeSlot() == 0 ? 1.0f : 0.0f); bKey.setLamp(pm.activeSlot() == 1 ? 1.0f : 0.0f);
    if (pm.lastSeed) seedEdit.setText(juce::String((juce::int64) pm.lastSeed), false);
    historyList.selected = pm.history.position(); historyList.ensureVisible(std::max(0, pm.history.position()));
    list.repaint(); historyList.repaint(); repaint();
}
void PresetsPage::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(36);
    auto left = r.removeFromLeft(560).withTrimmedRight(10);
    auto right = r;
    // browser
    auto kr = left.removeFromTop(34);
    for (int i = 0; i < 4; ++i) kindKeys[i]->setBounds(kr.removeFromLeft(kr.getWidth() / (4 - i)).reduced(2, 1));
    left.removeFromTop(6);
    auto sr = left.removeFromTop(28);
    for (int i = 0; i < 3; ++i) sourceKeys[i]->setBounds(sr.removeFromLeft(sr.getWidth() / (3 - i)).reduced(2, 1));
    left.removeFromTop(8);
    auto bottom = left.removeFromBottom(150);
    list.setBounds(left);
    bottom.removeFromTop(64);                                     // info plate (painted)
    auto er = bottom.removeFromTop(30);
    nameEdit.setBounds(er.removeFromLeft(er.getWidth() * 3 / 5).reduced(2, 2)); categoryEdit.setBounds(er.reduced(2, 2));
    bottom.removeFromTop(6);
    auto br = bottom.removeFromTop(34);
    for (auto* k : {&loadKey, &saveKey, &renameKey, &deleteKey}) k->setBounds(br.removeFromLeft(br.getWidth() / (k == &loadKey ? 4 : k == &saveKey ? 3 : k == &renameKey ? 2 : 1)).reduced(2, 1));
    // random / mutation panel
    auto rp = right.removeFromTop(262).reduced(12, 30);
    auto big = rp.removeFromTop(44);
    randomKey.setBounds(big.removeFromLeft(big.getWidth() / 2).reduced(3, 0)); mutateKey.setBounds(big.reduced(3, 0));
    rp.removeFromTop(8);
    auto ir = rp.removeFromTop(78);
    intensity.setBounds(ir.removeFromLeft(90).withSizeKeepingCentre(64, 64));
    auto seedArea = ir.removeFromLeft(150).reduced(6, 20);
    seedEdit.setBounds(seedArea.withHeight(26));
    resetKey.setBounds(ir.reduced(6, 18));
    rp.removeFromTop(18);
    auto fr1 = rp.removeFromTop(30), fr2 = rp.withHeight(30).translated(0, 4);
    for (int i = 0; i < 3; ++i) freezeKeys[i]->setBounds(fr1.removeFromLeft(fr1.getWidth() / (3 - i)).reduced(2, 1));
    for (int i = 3; i < 6; ++i) freezeKeys[i]->setBounds(fr2.removeFromLeft(fr2.getWidth() / (6 - i)).reduced(2, 1));
    // A/B + capture / recall
    auto ab = right.removeFromTop(156).reduced(12, 26);
    auto abr = ab.removeFromTop(30);
    aKey.setBounds(abr.removeFromLeft(70).reduced(2, 0)); bKey.setBounds(abr.removeFromLeft(70).reduced(2, 0)); copyKey.setBounds(abr.removeFromLeft(140).reduced(2, 0));
    ab.removeFromTop(8);
    auto cr = ab.removeFromTop(28); ab.removeFromTop(6); auto rr = ab.removeFromTop(28);
    for (int i = 0; i < 4; ++i) {
        captureKeys[i]->setBounds(cr.removeFromLeft(cr.getWidth() / (4 - i)).reduced(2, 0));
        recallKeys[i]->setBounds(rr.removeFromLeft(rr.getWidth() / (4 - i)).reduced(2, 0));
    }
    // history
    auto hr = right.reduced(12, 0).withTrimmedTop(22);
    auto ur = hr.removeFromBottom(32);
    undoKey.setBounds(ur.removeFromLeft(ur.getWidth() / 2).reduced(2, 2)); redoKey.setBounds(ur.reduced(2, 2));
    historyList.setBounds(hr.withTrimmedBottom(6));
}
void PresetsPage::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(col::silk); g.setFont(font(17.0f)); g.drawText("PRESETS", r.withHeight(28), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(9.0f));
    g.drawText("GLOBAL AND ENGINE LIBRARIES  /  RANDOM STATE AND MUTATION  /  A-B  /  HISTORY  /  RECALL IS CROSS-FADED (NO GLITCHES)", r.withHeight(28).withTrimmedLeft(110), juce::Justification::centredLeft);
    // info plate under the list
    const int i = selectedEntry() >= 0 ? selectedEntry() : -1;
    auto info = juce::Rectangle<float>(0, (float) list.getBottom() + 4, 550, 58);
    drawPlate(g, info);
    g.setColour(col::silk); g.setFont(font(9.5f, false));
    juce::String t;
    if (status.isNotEmpty()) t = status;
    else if (i >= 0) {
        const auto& p = pm.all()[(size_t) i].preset;
        t = juce::String(p.comment.empty() ? "-" : p.comment);
        if (p.randomSeed) t << "   /   RANDOM #" << juce::String((juce::int64) p.randomSeed) << " (" << juce::String(p.randomScope).toUpperCase() << ")";
        if (p.hasSeeds) t << "   /   SEEDS + INITIAL CONDITIONS STORED";
    } else t = "DOUBLE-CLICK TO LOAD  /  SAVE STORES THE CURRENT STATE IN THE SELECTED LIBRARY (" + juce::String(presetKindName(kind)) + ")";
    g.drawFittedText(t, info.reduced(14, 6).toNearestInt(), juce::Justification::centredLeft, 3);
    // right panels
    auto right = juce::Rectangle<float>(560, 36, r.getWidth() - 560, r.getHeight() - 36);
    auto rp = right.removeFromTop(262);
    drawPlate(g, rp.reduced(4, 2));
    g.setColour(col::silk); g.setFont(font(11.0f)); g.drawText("RANDOM STATE / MUTATION", rp.reduced(16, 8).withHeight(16), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(8.5f));
    g.drawText("MUSICAL RULES + RELATIONSHIPS  /  REPEATABLE BY SEED", rp.reduced(16, 8).withHeight(16), juce::Justification::centredRight);
    g.drawText("INTENSITY " + juce::String((int) std::lround(pm.intensity * 100)) + " %", intensity.getBounds().toFloat().translated(0, 34).withSizeKeepingCentre(90, 12), juce::Justification::centred);
    g.drawText("SEED  (ENTER = REUSE)", seedEdit.getBounds().toFloat().translated(0, -14).withHeight(12), juce::Justification::centredLeft);
    g.drawText("FREEZE  (LIT = KEPT AS IT IS)", freezeKeys[0]->getBounds().toFloat().translated(0, -14).withHeight(12), juce::Justification::centredLeft);
    auto ab = right.removeFromTop(156);
    drawPlate(g, ab.reduced(4, 2));
    g.setColour(col::silk); g.setFont(font(11.0f)); g.drawText("A / B  +  CAPTURE / RECALL", ab.reduced(16, 6).withHeight(16), juce::Justification::centredLeft);
    auto hist = right;
    drawPlate(g, hist.reduced(4, 2));
    g.setColour(col::silk); g.setFont(font(11.0f)); g.drawText("MUTATION HISTORY", hist.reduced(16, 4).withHeight(16), juce::Justification::centredLeft);
    g.setColour(col::silkDim); g.setFont(font(8.5f)); g.drawText("CLICK A STEP TO GO BACK TO IT", hist.reduced(16, 4).withHeight(16), juce::Justification::centredRight);
}

// ------------------------------------------------------------------------------------ Editor
static juce::Image makeTexture(int w, int h) {   // fine powder-coat grain, generated once
    juce::Image img(juce::Image::RGB, w, h, false);
    juce::Random rnd(1234);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int n = rnd.nextInt(7) - 3;
            bd.setPixelColour(x, y, juce::Colour((juce::uint8) (0x1f + n), (juce::uint8) (0x22 + n), (juce::uint8) (0x24 + n)));
        }
    return img;
}
static juce::Image makeBrushed(int w, int h) {   // brushed aluminium: long horizontal streaks
    juce::Image img(juce::Image::RGB, w, h, false);
    juce::Random rnd(99);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y) {
        const float rowTone = 172.0f + rnd.nextFloat() * 14.0f - 0.25f * (float) y;
        float streak = 0;
        for (int x = 0; x < w; ++x) {
            if (rnd.nextInt(40) == 0) streak = rnd.nextFloat() * 10.0f - 5.0f;
            streak *= 0.995f;
            const int v = juce::jlimit(0, 255, (int) (rowTone + streak + rnd.nextFloat() * 4.0f));
            bd.setPixelColour(x, y, juce::Colour((juce::uint8) v, (juce::uint8) (v + 2 > 255 ? 255 : v + 2), (juce::uint8) (v + 3 > 255 ? 255 : v + 3)));
        }
    }
    return img;
}

void MatterAudioProcessorEditor::Content::paint(juce::Graphics& g) {
    g.drawImageAt(texture, 0, 0);
    // header: brushed aluminium strip with engraved lettering
    g.drawImageAt(brushed, 0, 0);
    g.setColour(juce::Colour(0xff55595b)); g.drawHorizontalLine(57, 0.0f, (float) kW);
    g.setColour(juce::Colours::black.withAlpha(0.35f)); g.drawHorizontalLine(58, 0.0f, (float) kW);
    for (float x : {14.0f, (float) kW - 14.0f}) drawScrew(g, {x, 29.0f}, 5.5f, x * 0.01f);
    g.setFont(font(30.0f));
    g.setColour(juce::Colours::white.withAlpha(0.55f)); g.drawText("MATTER", 37, 12, 300, 36, juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff2a2d2f)); g.drawText("MATTER", 36, 11, 300, 36, juce::Justification::centredLeft);

    // accent stripes (terracotta / petrol / kashmir) like instrument identification bands
    const juce::Colour bands[] = {col::terracotta, col::petrol, col::kashmir};
    for (int i = 0; i < 3; ++i) { g.setColour(bands[i]); g.fillRect((float) kW - 76.0f + i * 15.0f, 18.0f, 10.0f, 22.0f); }

}

MatterAudioProcessorEditor::MatterAudioProcessorEditor(MatterAudioProcessor& p) : AudioProcessorEditor(&p), proc(p) {
    setLookAndFeel(&lnf);
    content.texture = makeTexture(kW, kH);
    content.brushed = makeBrushed(kW, 58);
    addAndMakeVisible(content);
    for (int e = 0; e < 3; ++e) { columns[e] = std::make_unique<EngineColumn>(p, e); content.addAndMakeVisible(*columns[e]); }
    master = std::make_unique<MasterColumn>(p, [this](float z) { setSize((int) (kW * z), (int) (kH * z)); });
    content.addAndMakeVisible(*master);
    interactionPage = std::make_unique<InteractionPage>(p);
    content.addChildComponent(*interactionPage);
    mathPage = std::make_unique<MathPage>(p); content.addChildComponent(*mathPage);
    behaviourPage = std::make_unique<BehaviourPage>(p); content.addChildComponent(*behaviourPage);
    visualizerPage = std::make_unique<ui::VisualizerPage>(); content.addChildComponent(*visualizerPage);
    recorderPage = std::make_unique<RecorderPage>(p); content.addChildComponent(*recorderPage);
    presetsPage = std::make_unique<PresetsPage>(p); content.addChildComponent(*presetsPage);
    effectsPage = std::make_unique<EffectsPage>(p); content.addChildComponent(*effectsPage);
    mainPage = std::make_unique<MainPage>(p, [this](int pg) { showPage(pg); }); content.addChildComponent(*mainPage);
    content.addAndMakeVisible(tabs);
    tabs.setBounds(196, 14, 920, 30);
    tabs.onSelect = [this](int i) { showPage(i); };
    content.setBounds(0, 0, kW, kH);
    const int colW = 340, gap = 8, top = 68, h = kH - top - 10;
    for (int e = 0; e < 3; ++e) columns[e]->setBounds(10 + e * (colW + gap), top, colW, h);
    master->setBounds(10 + 3 * (colW + gap), top, kW - 10 - (10 + 3 * (colW + gap)), h);
    interactionPage->setBounds(14, top, 3 * colW + 2 * gap - 8, h);
    mathPage->setBounds(interactionPage->getBounds());
    behaviourPage->setBounds(interactionPage->getBounds());
    visualizerPage->setBounds(interactionPage->getBounds());
    recorderPage->setBounds(interactionPage->getBounds());
    presetsPage->setBounds(interactionPage->getBounds());
    effectsPage->setBounds(interactionPage->getBounds());
    mainPage->setBounds(interactionPage->getBounds());
    setResizable(true, true);
    setResizeLimits(kW / 2, kH / 2, kW * 3 / 2, kH * 3 / 2);
    getConstrainer()->setFixedAspectRatio((double) kW / kH);
    setSize(kW, kH);
    showPage(juce::jlimit(0, PageTabs::kTabs - 1, p.editorPage));
    startTimerHz(30);
}
MatterAudioProcessorEditor::~MatterAudioProcessorEditor() { stopTimer(); setLookAndFeel(nullptr); }

void MatterAudioProcessorEditor::paint(juce::Graphics& g) { g.fillAll(col::anthracite); }
void MatterAudioProcessorEditor::resized() {
    content.setTransform(juce::AffineTransform::scale((float) getWidth() / (float) kW));
}
void MatterAudioProcessorEditor::showPage(int page) {
    tabs.current = page; tabs.repaint(); proc.editorPage = page;
    mainPage->setVisible(page == 0);
    for (auto& c : columns) c->setVisible(page == 1);
    interactionPage->setVisible(page == 2);
    mathPage->setVisible(page == 3);
    behaviourPage->setVisible(page == 4);
    visualizerPage->setVisible(page == 5);
    effectsPage->setVisible(page == 6);
    recorderPage->setVisible(page == 7);
    presetsPage->setVisible(page == 8);
    if (page == 0) mainPage->repaint();
}
void MatterAudioProcessorEditor::timerCallback() {
    if (!proc.visual.read(state)) return;
    switch (tabs.current) {
        case 0: mainPage->update(state); break;
        case 1: for (auto& c : columns) c->update(state); break;
        case 2: interactionPage->update(state); break;
        case 3: mathPage->update(state); break;
        case 4: behaviourPage->update(state); break;
        case 5: visualizerPage->update(state); break;
        case 6: effectsPage->update(state); break;
        case 7: recorderPage->update(state); break;
        default: break;   // PRESETS: updated by the preset manager's change messages
    }
    master->update(state);
}

} // namespace matter
