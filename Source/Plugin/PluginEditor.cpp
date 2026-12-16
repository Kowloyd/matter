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
MasterColumn::MasterColumn(MatterAudioProcessor& p, std::function<void(float)> onZoom) : zoomCallback(std::move(onZoom)) {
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
    static const char* names[kTabs] = {"ENGINES", "INTERACTION"};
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
        g.setColour(on ? juce::Colour(0xff1c1e1f) : juce::Colour(0xff34383a)); g.setFont(font(10.5f));
        g.drawText(names[i], r.withTrimmedLeft(22), juce::Justification::centredLeft);
    }
}
void PageTabs::mouseDown(const juce::MouseEvent& e) {
    const int i = juce::jlimit(0, kTabs - 1, (int) (e.position.x / ((float) getWidth() / kTabs)));
    if (onSelect) onSelect(i);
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
    g.setFont(font(10.0f)); g.setColour(juce::Colour(0xff3c4042));
    g.drawText("EXPERIMENTAL GENERATIVE SYNTHESIZER", 186, 22, 320, 16, juce::Justification::centredLeft);
    // accent stripes (terracotta / petrol / kashmir) like instrument identification bands
    const juce::Colour bands[] = {col::terracotta, col::petrol, col::kashmir};
    for (int i = 0; i < 3; ++i) { g.setColour(bands[i]); g.fillRect((float) kW - 190.0f + i * 18.0f, 18.0f, 12.0f, 22.0f); }
    g.setColour(juce::Colour(0xff3c4042)); g.setFont(font(9.0f));
    g.drawText("M-1  /  3 ENGINES  /  96 VOICES", kW - 520, 22, 300, 16, juce::Justification::centredRight);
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
    content.addAndMakeVisible(tabs);
    tabs.setBounds(440, 14, 280, 30);
    tabs.onSelect = [this](int i) { showPage(i); };
    content.setBounds(0, 0, kW, kH);
    const int colW = 340, gap = 8, top = 68, h = kH - top - 10;
    for (int e = 0; e < 3; ++e) columns[e]->setBounds(10 + e * (colW + gap), top, colW, h);
    master->setBounds(10 + 3 * (colW + gap), top, kW - 10 - (10 + 3 * (colW + gap)), h);
    interactionPage->setBounds(14, top, 3 * colW + 2 * gap - 8, h);
    setResizable(true, true);
    setResizeLimits(kW / 2, kH / 2, kW * 3 / 2, kH * 3 / 2);
    getConstrainer()->setFixedAspectRatio((double) kW / kH);
    setSize(kW, kH);
    startTimerHz(30);
}
MatterAudioProcessorEditor::~MatterAudioProcessorEditor() { stopTimer(); setLookAndFeel(nullptr); }

void MatterAudioProcessorEditor::paint(juce::Graphics& g) { g.fillAll(col::anthracite); }
void MatterAudioProcessorEditor::resized() {
    content.setTransform(juce::AffineTransform::scale((float) getWidth() / (float) kW));
}
void MatterAudioProcessorEditor::showPage(int page) {
    tabs.current = page; tabs.repaint();
    for (auto& c : columns) c->setVisible(page == 0);
    interactionPage->setVisible(page == 1);
}
void MatterAudioProcessorEditor::timerCallback() {
    if (!proc.visual.read(state)) return;
    if (tabs.current == 0) for (auto& c : columns) c->update(state);
    else interactionPage->update(state);
    master->update(state);
}

} // namespace matter
