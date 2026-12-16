// Renders the MATTER editor with live engine state into a PNG (GUI review without a DAW).
// usage: MatterSnapshot <out.png> [scale]
#include <juce_gui_basics/juce_gui_basics.h>
#include "Plugin/PluginProcessor.h"
#include "Plugin/PluginEditor.h"

class SnapshotApp : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "MatterSnapshot"; }
    const juce::String getApplicationVersion() override { return "1.0"; }
    void initialise(const juce::String& cmd) override {
        auto args = juce::StringArray::fromTokens(cmd, true);
        const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(args.size() > 0 ? args[0].unquoted() : "matter_gui.png");
        const float scale = args.size() > 1 ? args[1].getFloatValue() : 1.0f;

        matter::MatterAudioProcessor proc;
        proc.setPlayConfigDetails(0, 2, 48000.0, 512);
        proc.prepareToPlay(48000.0, 512);
        // a playable state: ORGANISM in PLAY mode so all three engines answer the same chord
        proc.apvts.getParameter("organism_mode_0_gen_1_play")->setValueNotifyingHost(1.0f);
        proc.apvts.getParameter("matter_material_a")->setValueNotifyingHost(4.0f / 7.0f);   // MEMBRANE
        proc.apvts.getParameter("matter_morph")->setValueNotifyingHost(0.35f);
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
        auto* editor = dynamic_cast<matter::MatterAudioProcessorEditor*>(ed.get());
        editor->setSize((int) (1200 * scale), (int) (850 * scale));

        juce::AudioBuffer<float> buf(2, 512);
        const int notes[] = {43, 50, 55, 58, 62};
        for (int b = 0; b < 160; ++b) {           // ~1.7 s of audio
            juce::MidiBuffer midi;
            if (b == 0) for (int n : notes) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 100), 0);
            if (b % 40 == 20) midi.addEvent(juce::MidiMessage::noteOn(1, 74 + (b / 40), (juce::uint8) 110), 0);
            proc.processBlock(buf, midi);
            editor->refreshNow();
        }
        auto img = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream os(out); os.setPosition(0); os.truncate();
        juce::PNGImageFormat().writeImageToStream(img, os);
        os.flush();
        std::printf("wrote %s (%dx%d)\n", out.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
        ed.reset();
        quit();
    }
    void shutdown() override {}
};

START_JUCE_APPLICATION(SnapshotApp)
