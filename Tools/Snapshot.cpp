// Renders the MATTER editor with live engine state into a PNG (GUI review without a DAW).
// usage: MatterSnapshot <out.png> [scale]
#include <juce_gui_basics/juce_gui_basics.h>
#include "Plugin/PluginProcessor.h"
#include "Plugin/PluginEditor.h"
#include <map>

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

        // MATHEMATICS page: logistic map in its chaotic band, driving the engines
        set("math_algorithm", 1); set("math_iteration", 0.75f); set("math_complexity", 0.93f); set("math_depth", 0.6f); set("math_influence", 0.5f);
        editor->showPage(2);
        for (int b = 0; b < 200; ++b) { juce::MidiBuffer m; proc.processBlock(buf, m); editor->refreshNow(); }
        save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_math.png"));
        set("math_algorithm", 0); set("math_iteration", 0.6f);
        for (int b = 0; b < 200; ++b) { juce::MidiBuffer m; proc.processBlock(buf, m); editor->refreshNow(); }
        save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_math_lorenz.png"));
        // BEHAVIOUR page: collisions on MATTER + ENTROPY
        set("behaviour_on", 1); set("behaviour_type", 3); set("behaviour_rate", 0.5f); set("behaviour_depth", 0.8f); set("behaviour_target_organism", 0);
        editor->showPage(3);
        for (int b = 0; b < 260; ++b) { juce::MidiBuffer m; proc.processBlock(buf, m); editor->refreshNow(); }
        save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_behaviour.png"));

        // VISUALIZER page: all three engines sounding with routes, mathematics and behaviour active
        {
            set("matter_excitation", 1); set("matter_coupling", 0.75f); set("matter_deform", 0.8f); set("matter_material_a", 4); set("matter_material_b", 0);
            set("entropy_chaos", 0.8f); set("entropy_feedback", 0.5f); set("entropy_complexity", 1.0f);
            set("organism_mode_0_gen_1_play", 0);
            set("interaction_m_o_event_on", 1); set("interaction_o_e_event_on", 1); set("interaction_e_m_audio_on", 1);
            set("math_algorithm", 0); set("math_depth", 0.5f);
            editor->showPage(4);
            for (int b = 0; b < 260; ++b) {
                juce::MidiBuffer midi;
                if (b % 60 == 0) for (int n : {36 + (b / 60) * 2, 48, 55}) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 110), 0);
                if (b % 60 == 50) midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
                if (b == 255) for (int n : {40, 52, 59, 64}) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 120), 0);
                proc.processBlock(buf, midi); editor->refreshNow();
            }
            save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_visualizer.png"));
        }

        // RECORDER page: record ~3 s of the whole system through the plugin wrapper, then play it back.
        // Also checks, at plugin level, that EXACT playback reproduces the recorded output bit for bit.
        {
            auto& R = proc.stateRecorder();
            editor->showPage(5);
            std::map<uint64_t, float> live, played;
            auto block = [&](juce::MidiBuffer& m, std::map<uint64_t, float>* store) {
                const uint64_t c0 = proc.synth().sampleClock();
                proc.processBlock(buf, m);
                if (store) for (int i = 0; i < buf.getNumSamples(); ++i) (*store)[c0 + (uint64_t) i] = buf.getSample(0, i);
                proc.drainRecorder(); editor->refreshNow();
            };
            set("behaviour_on", 1); set("behaviour_target_organism", 1); set("organism_mode_0_gen_1_play", 1);
            R.record();
            for (int b = 0; b < 290; ++b) {
                juce::MidiBuffer midi;
                if (b % 24 == 0) for (int n : {40 + (b / 24) % 5, 52 + (b / 24) % 7, 64 + (b / 12) % 9}) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 96), b % 3 * 37);
                if (b % 24 == 18) midi.addEvent(juce::MidiMessage::allNotesOff(1), 5);
                if (b == 100) set("math_algorithm", 4);
                if (b == 180) set("morph_morph_position", 2.6f);
                block(midi, &live);
            }
            R.stop();
            for (int b = 0; b < 6 && R.currentState() != matter::REC_READY; ++b) { juce::MidiBuffer m; block(m, nullptr); }
            R.capture(0); { juce::MidiBuffer m; block(m, nullptr); }
            R.capture(2); { juce::MidiBuffer m; block(m, nullptr); }
            set("math_algorithm", 0); set("morph_morph_position", 0.4f);      // the live knobs move on: playback must not care
            R.play(matter::PlayMode::Exact);
            { juce::MidiBuffer m; block(m, &played); }
            const uint64_t a = R.recordingStartSample(), b0 = R.playbackStartSample(), n = R.recording().length;
            for (int b = 0; b < 300; ++b) { juce::MidiBuffer m; block(m, &played); if (b == 170) { R.setLoop(true); save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_recorder.png")); } }
            uint64_t same = 0, compared = 0;
            for (uint64_t i = 0; i < n; ++i) {
                auto x = live.find(a + i), y = played.find(b0 + i);
                if (x == live.end() || y == played.end()) continue;
                ++compared; if (x->second == y->second) ++same; else break;
            }
            std::printf("%s  plugin-level EXACT playback: %llu of %llu recorded samples identical (knobs moved meanwhile)\n",
                        compared == n && same == n ? "PASS" : "FAIL", (unsigned long long) same, (unsigned long long) n);
            R.stop(); { juce::MidiBuffer m; block(m, nullptr); }
        }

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
