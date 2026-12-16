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

class MatterAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit MatterAudioProcessorEditor(MatterAudioProcessor&);
    ~MatterAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    static constexpr int kW = 1200, kH = 850;
    void refreshNow() { timerCallback(); }   // used by the snapshot tool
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
    VisualState state;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MatterAudioProcessorEditor)
};

} // namespace matter
