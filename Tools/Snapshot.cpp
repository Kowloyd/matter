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
        auto save = [&](const juce::File& f) {
            auto img = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
            juce::FileOutputStream os(f); os.setPosition(0); os.truncate();
            juce::PNGImageFormat().writeImageToStream(img, os); os.flush();
            std::printf("wrote %s (%dx%d)\n", f.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
        };
        save(out);

        // INTERACTION page: a few live routes and two captured scenes
        auto set = [&](const juce::String& id, float v) { if (auto* p = proc.apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(v)); };
        set("interaction_o_m_mod_on", 1); set("interaction_o_m_mod_amount", 0.8f); set("interaction_o_m_mod_polarity", 2);
        set("interaction_e_o_mod_on", 1); set("interaction_e_o_mod_amount", 0.6f);
        set("interaction_m_e_mod_on", 1); set("interaction_m_e_mod_dest", 2);
        set("interaction_o_m_event_on", 1); set("interaction_e_o_event_on", 1); set("interaction_e_o_event_amount", 0.5f);
        set("interaction_m_e_audio_on", 1); set("interaction_m_e_audio_gain", 0.5f);
        set("organism_mode_0_gen_1_play", 0);
        proc.captureScene(0);
        for (int b = 0; b < 4; ++b) { juce::MidiBuffer m; proc.processBlock(buf, m); }
        set("matter_material_a", 1); set("entropy_chaos", 0.95f);
        proc.captureScene(2);
        set("morph_morph_amount", 0.7f); set("morph_morph_position", 1.3f);
        editor->showPage(1);
        for (int b = 0; b < 120; ++b) {
            juce::MidiBuffer midi;
            if (b == 0) for (int n : {45, 52, 57}) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 100), 0);
            proc.processBlock(buf, midi);
            editor->refreshNow();
        }
        save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_interaction.png"));

        // processor-level check: morph scenes are saved with the project and restored into a new instance
        juce::MemoryBlock st; proc.getStateInformation(st);
        matter::MatterAudioProcessor other;
        other.setPlayConfigDetails(0, 2, 48000.0, 512);
        other.setStateInformation(st.getData(), (int) st.getSize());
        other.prepareToPlay(48000.0, 512);
        { juce::MidiBuffer m; other.processBlock(buf, m); }
        bool same = true; int scenes = 0;
        for (int k = 0; k < matter::GlobalMorph::kScenes; ++k) {
            const bool a = proc.synth().morph.hasScene(k), b = other.synth().morph.hasScene(k);
            same &= a == b; scenes += a ? 1 : 0;
            if (a && b) for (int i = 0; i < proc.synth().engineParamCount(); ++i)
                same &= std::abs(proc.synth().morph.sceneValues(k)[i] - other.synth().morph.sceneValues(k)[i]) < 1e-6f;
        }
        std::printf("%s  morph scenes saved/restored with the project (%d scenes, all values equal: %s)\n",
                    same && scenes == 2 ? "PASS" : "FAIL", scenes, same ? "yes" : "no");
        ed.reset();
        quit();
    }
    void shutdown() override {}
};

START_JUCE_APPLICATION(SnapshotApp)
