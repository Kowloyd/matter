#pragma once
#include "PluginProcessor.h"
#include "MatterLookAndFeel.h"
#include "Visualizers.h"
#include "VisualizerPage.h"
#include "PresetManager.h"

namespace matter {

// One control cell bound to one host parameter: knob, selector or switch.
class ParamControl : public juce::Component {
public:
    ParamControl(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, const juce::String& label, bool accent);
    void resized() override;
    void paint(juce::Graphics& g) override;
private:
    juce::String text;
    std::unique_ptr<juce::Slider> knob;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<juce::ToggleButton> toggle;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sa;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> ca;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> ba;
};

class EngineColumn : public juce::Component {
public:
    EngineColumn(MatterAudioProcessor& p, int engine);
    void resized() override;
    void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    int engine;
    juce::String title, subtitle;
    juce::Colour accent;
    juce::ToggleButton onSwitch {"ON"};
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> onAttach;
    ui::DrumCounter voices;
    std::unique_ptr<juce::Component> view;
    juce::OwnedArray<ParamControl> controls, outputs;
    float level = 0;
};

// A plain scrolling list of rows (preset browser, history).
class RowList : public juce::Component {
public:
    std::function<int()> count;
    std::function<void(juce::Graphics&, int row, juce::Rectangle<float> r, bool selected)> paintRow;
    std::function<void(int)> onSelect, onDouble;
    int selected = -1; float rowH = 22;
    void ensureVisible(int row) { const int vis = (int) (getHeight() / rowH); if (row < first) first = row; else if (row >= first + vis) first = row - vis + 1; clampFirst(); repaint(); }
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override { const int r = rowAt(e.position.y); if (r >= 0) { selected = r; if (onSelect) onSelect(r); repaint(); } }
    void mouseDoubleClick(const juce::MouseEvent& e) override { const int r = rowAt(e.position.y); if (r >= 0 && onDouble) onDouble(r); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { first -= (int) std::round(w.deltaY * 8.0f); clampFirst(); repaint(); }
private:
    int first = 0;
    int rowAt(float y) const { const int r = first + (int) (y / rowH); return count && r < count() ? r : -1; }
    void clampFirst() { const int n = count ? count() : 0; first = juce::jlimit(0, std::max(0, n - (int) (getHeight() / rowH)), first); }
};

// Preset strip in the master column: name, previous / next, A/B, RANDOM, MUTATE, undo / redo.
class PresetStrip : public juce::Component, private juce::ChangeListener {
public:
    explicit PresetStrip(MatterAudioProcessor& p);
    ~PresetStrip() override;
    void resized() override; void paint(juce::Graphics& g) override;
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    PresetManager& pm;
    juce::TextButton prev {"<"}, next {">"}, a {"A"}, b {"B"}, rnd {"RANDOM"}, mut {"MUTATE"}, undo {"UNDO"}, redo {"REDO"};
};

class MasterColumn : public juce::Component {
public:
    explicit MasterColumn(MatterAudioProcessor& p, std::function<void(float)> onZoom);
    void resized() override;
    void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    ui::VuMeter vu;
    ui::RoundGauge cpu {"CPU %"};
    juce::OwnedArray<ParamControl> controls;
    juce::ComboBox zoom;
    std::function<void(float)> zoomCallback;
    PresetStrip presetStrip;
};

// ---- INTERACTION page --------------------------------------------------------------
// Modulation route card: ON, AMOUNT, SMOOTHING, POLARITY, RESPONSE, DEST + live modulation meter.
class ModRouteCard : public juce::Component {
public:
    ModRouteCard(MatterAudioProcessor& p, int route);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    int route; float value = 0;
    juce::OwnedArray<ParamControl> controls;
};
// Event or audio route cell: ON + one knob + live indicator (routed-event lamp / safety lamp).
class SmallRouteCard : public juce::Component {
public:
    SmallRouteCard(MatterAudioProcessor& p, int route, bool audio);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    int route; bool audio; float lamp = 0; float safety = -1; uint64_t lastCount = 0; bool first = true;
    juce::OwnedArray<ParamControl> controls;
};
class MorphPanel : public juce::Component {
public:
    explicit MorphPanel(MatterAudioProcessor& p);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    MatterAudioProcessor& proc;
    juce::TextButton capture[4], clear[4];
    juce::OwnedArray<ParamControl> controls;
    bool valid[4] {}; float position = 0, amount = 0;
};
class InteractionPage : public juce::Component {
public:
    explicit InteractionPage(MatterAudioProcessor& p);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    juce::OwnedArray<ModRouteCard> mods;
    juce::OwnedArray<SmallRouteCard> events, audios;
    std::unique_ptr<MorphPanel> morph;
    float modOut[3] {};
};
// ---- MATHEMATICS page ---------------------------------------------------------------
class MathDisplay : public juce::Component {           // algorithm-specific live view
public:
    void update(const VisualState& s) { st = &s; std::memcpy(&copy, &s, sizeof(VisualState)); repaint(); }
    void paint(juce::Graphics& g) override;
private:
    const VisualState* st = nullptr; VisualState copy;
};
class TraceScopes : public juce::Component {           // three scrolling channel traces (one per engine)
public:
    juce::String title;
    void setData(const float (*h)[128], const uint64_t* events, int nEvents) {
        for (int c = 0; c < 3; ++c) { std::memcpy(hist[c], h[c], sizeof hist[c]); }
        for (int c = 0; c < 3 && c < nEvents; ++c) { if (events && events[c] != lastEv[c]) lamp[c] = 1.0f; else lamp[c] *= 0.8f; if (events) lastEv[c] = events[c]; }
        repaint();
    }
    void paint(juce::Graphics& g) override;
private:
    float hist[3][128] {}; float lamp[3] {}; uint64_t lastEv[3] {};
};
class MomentaryParamButton : public juce::TextButton {  // RESET: true while pressed
public:
    MomentaryParamButton(juce::AudioProcessorValueTreeState& a, const juce::String& id, const juce::String& label);
    void buttonStateChanged() override;
private:
    juce::RangedAudioParameter* param = nullptr; bool down = false;
};
class MathPage : public juce::Component {
public:
    explicit MathPage(MatterAudioProcessor& p);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    MathDisplay display; TraceScopes scopes;
    juce::OwnedArray<ParamControl> controls;
    std::unique_ptr<MomentaryParamButton> resetButton;
    int algo = 0;
};
// ---- BEHAVIOUR page -----------------------------------------------------------------
class BehaviourSelector : public juce::Component, private juce::AudioProcessorParameter::Listener {
public:
    explicit BehaviourSelector(juce::AudioProcessorValueTreeState& a);
    ~BehaviourSelector() override;
    void paint(juce::Graphics& g) override; void mouseDown(const juce::MouseEvent& e) override;
private:
    void parameterValueChanged(int, float) override { juce::MessageManager::callAsync([sp = juce::Component::SafePointer<BehaviourSelector>(this)] { if (sp) sp->repaint(); }); }
    void parameterGestureChanged(int, bool) override {}
    juce::RangedAudioParameter* param = nullptr;
};
class BehaviourPage : public juce::Component {
public:
    explicit BehaviourPage(MatterAudioProcessor& p);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    BehaviourSelector selector; TraceScopes scopes;
    juce::OwnedArray<ParamControl> controls;
    float phase = 0; int type = 0; bool on = false; uint64_t lastTrig = 0, lastPeriods = 0; float lamp = 0, periodLamp = 0;
};

// ---- RECORDER page ---------------------------------------------------------------------
// Aluminium transport key with an engraved symbol and an indicator lamp.
class TransportKey : public juce::Button {
public:
    enum Symbol { Rec, Stop, Play, Pause, Loop, Freeze, Text };
    TransportKey(Symbol s, const juce::String& label, juce::Colour lampColour) : juce::Button(label), sym(s), lampCol(lampColour) {}
    void setLamp(float v) { if (std::abs(v - lamp) > 0.01f) { lamp = v; repaint(); } }
    void paintButton(juce::Graphics& g, bool hover, bool down) override;
private:
    Symbol sym; juce::Colour lampCol; float lamp = 0;
};
// What the recording holds, drawn once per recording: MIDI per engine, input activity,
// chaotic / mathematical trajectories, plus the playhead.
struct TapeCache {
    bool valid = false; uint32_t key = 0;
    double length = 0; unsigned scope = 15;
    std::vector<std::pair<float, int>> notes[3];          // (seconds, note)
    float triggers[3][200] {}, params[200] {}, maxTrig = 1, maxParam = 1;
    std::vector<float> lorenzX, gmOut, morph, obsT;
    std::vector<std::array<uint8_t, 256>> cells; std::vector<float> cellT;
    size_t inputs = 0, audioFrames = 0, observations = 0; uint64_t dropped = 0, seeds[3] {};
    void build(const Recording& r);
};
class TapeView : public juce::Component {
public:
    void paint(juce::Graphics& g) override;
    const TapeCache* cache = nullptr;
    int state = 0; float recSeconds = 0, playSeconds = 0;
};
class RecorderPage : public juce::Component {
public:
    explicit RecorderPage(MatterAudioProcessor& p);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    MatterAudioProcessor& proc;
    TransportKey rec {TransportKey::Rec, "RECORD", ui::col::terracotta}, stop {TransportKey::Stop, "STOP", ui::col::amber},
                 play {TransportKey::Play, "PLAYBACK", ui::col::petrolGlow}, pause {TransportKey::Pause, "PAUSE", ui::col::amber},
                 loop {TransportKey::Loop, "LOOP", ui::col::kashmir}, freeze {TransportKey::Freeze, "FREEZE", ui::col::petrolGlow};
    juce::OwnedArray<TransportKey> scopeKeys, modeKeys, captureKeys, recallKeys;
    TransportKey exportKey {TransportKey::Text, "EXPORT", ui::col::amber};
    TapeView tape;
    TapeCache cache;
    std::unique_ptr<juce::FileChooser> chooser;
    unsigned scope = MatterSynth::kAllState; int mode = 0;
    VisualState last;
    juce::String status;
    void doExport();
};

// ---- EFFECTS page ----------------------------------------------------------------------
// One rack module: ON switch in the header, knobs in a grid, an optional live display.
class FxModule : public juce::Component {
public:
    FxModule(juce::AudioProcessorValueTreeState& a, const juce::String& title, const juce::String& subtitle, juce::Colour c, const juce::String& onId,
             std::vector<std::pair<juce::String, juce::String>> controls, int cols, int displayHeight);
    void resized() override; void paint(juce::Graphics& g) override;
    std::function<void(juce::Graphics&, juce::Rectangle<float>)> display;
    bool lit = false;
private:
    juce::String title, subtitle; juce::Colour colour; int cols, displayH;
    std::unique_ptr<ParamControl> onSwitch;
    juce::OwnedArray<ParamControl> knobs;
};
class EffectsPage : public juce::Component {
public:
    explicit EffectsPage(MatterAudioProcessor& p);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
private:
    MatterAudioProcessor& proc;
    juce::OwnedArray<FxModule> modules;
    VisualState st; float inLvl = 0, outLvl = 0, gr = 0;
    float param(const char* key) const;
    void drawCurve(juce::Graphics& g, juce::Rectangle<float> r, int mode, float drive, bool on, juce::Colour c, float makeup);
};

// ---- PRESETS page ----------------------------------------------------------------------
class PresetsPage : public juce::Component, private juce::ChangeListener {
public:
    explicit PresetsPage(MatterAudioProcessor& p);
    ~PresetsPage() override;
    void resized() override; void paint(juce::Graphics& g) override;
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    void refresh();
    int selectedEntry() const { return list.selected >= 0 && list.selected < (int) shown.size() ? shown[(size_t) list.selected] : -1; }
    MatterAudioProcessor& proc; PresetManager& pm;
    int kind = PK_GLOBAL, source = PresetManager::SRC_ALL;
    std::vector<int> shown;
    RowList list, historyList;
    juce::OwnedArray<TransportKey> kindKeys, sourceKeys, freezeKeys, captureKeys, recallKeys;
    TransportKey loadKey {TransportKey::Text, "LOAD", ui::col::amber}, saveKey {TransportKey::Text, "SAVE", ui::col::amber},
                 renameKey {TransportKey::Text, "RENAME", ui::col::amber}, deleteKey {TransportKey::Text, "DELETE", ui::col::terracotta},
                 randomKey {TransportKey::Text, "RANDOM STATE", ui::col::petrolGlow}, mutateKey {TransportKey::Text, "MUTATE", ui::col::petrolGlow},
                 resetKey {TransportKey::Text, "RESET", ui::col::terracotta}, undoKey {TransportKey::Text, "UNDO", ui::col::amber}, redoKey {TransportKey::Text, "REDO", ui::col::amber},
                 aKey {TransportKey::Text, "A", ui::col::amber}, bKey {TransportKey::Text, "B", ui::col::amber}, copyKey {TransportKey::Text, "COPY A > B", ui::col::amber};
    juce::TextEditor nameEdit, categoryEdit, seedEdit;
    juce::Slider intensity;
    juce::String status;
};

// ---- MAIN page: the whole instrument at a glance -------------------------------------
class MainEngineCard : public juce::Component {
public:
    MainEngineCard(MatterAudioProcessor& p, int engine);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
    std::function<void()> onOpen;
    void mouseDown(const juce::MouseEvent& e) override { if (e.y < 44 && onOpen) onOpen(); }
private:
    int engine; float level = 0; bool on = true;
    std::unique_ptr<juce::Component> view;
    juce::OwnedArray<ParamControl> controls;
    ui::DrumCounter voices;
};
class MainPage : public juce::Component {
public:
    MainPage(MatterAudioProcessor& p, std::function<void(int)> goTo);
    void resized() override; void paint(juce::Graphics& g) override;
    void update(const VisualState& s);
    void mouseDown(const juce::MouseEvent& e) override;
private:
    MatterAudioProcessor& proc; std::function<void(int)> go;
    juce::OwnedArray<MainEngineCard> cards;
    ui::CombinedOverview combined;
    VisualState st;
    struct Card { juce::Rectangle<float> r; int page; };
    std::vector<Card> cardsArea;
    juce::Rectangle<float> area(int i) const;
};

class PageTabs : public juce::Component {
public:
    std::function<void(int)> onSelect;
    int current = 0;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    static constexpr int kTabs = 9;
};

class MatterAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit MatterAudioProcessorEditor(MatterAudioProcessor&);
    ~MatterAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    static constexpr int kW = 1200, kH = 850;
    void refreshNow() { timerCallback(); }   // used by the snapshot tool
    void showPage(int page);
private:
    void timerCallback() override;
    MatterAudioProcessor& proc;
    ui::MatterLookAndFeel lnf;
    struct Content : juce::Component {
        void paint(juce::Graphics& g) override;
        juce::Image texture, brushed;
    } content;
    std::unique_ptr<EngineColumn> columns[3];
    std::unique_ptr<MasterColumn> master;
    std::unique_ptr<InteractionPage> interactionPage;
    std::unique_ptr<MathPage> mathPage;
    std::unique_ptr<BehaviourPage> behaviourPage;
    std::unique_ptr<ui::VisualizerPage> visualizerPage;
    std::unique_ptr<RecorderPage> recorderPage;
    std::unique_ptr<PresetsPage> presetsPage;
    std::unique_ptr<EffectsPage> effectsPage;
    std::unique_ptr<MainPage> mainPage;
    juce::TooltipWindow tooltips {this, 700};
    PageTabs tabs;
    VisualState state;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MatterAudioProcessorEditor)
};

} // namespace matter
