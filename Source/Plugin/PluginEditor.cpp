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
    content.setBounds(0, 0, kW, kH);
    const int colW = 340, gap = 8, top = 68, h = kH - top - 10;
    for (int e = 0; e < 3; ++e) columns[e]->setBounds(10 + e * (colW + gap), top, colW, h);
    master->setBounds(10 + 3 * (colW + gap), top, kW - 10 - (10 + 3 * (colW + gap)), h);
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
void MatterAudioProcessorEditor::timerCallback() {
    if (!proc.visual.read(state)) return;
    for (auto& c : columns) c->update(state);
    master->update(state);
}

} // namespace matter
