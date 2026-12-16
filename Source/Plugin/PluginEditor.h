#pragma once
#include "PluginProcessor.h"
#include "MatterLookAndFeel.h"
#include "Visualizers.h"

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
class PageTabs : public juce::Component {
public:
    std::function<void(int)> onSelect;
    int current = 0;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    static constexpr int kTabs = 2;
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
    PageTabs tabs;
    VisualState state;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MatterAudioProcessorEditor)
};

} // namespace matter
