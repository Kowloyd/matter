// Renders the MATTER editor with live engine state into a PNG (GUI review without a DAW).
// usage: MatterSnapshot <out.png> [scale]
#include <juce_gui_basics/juce_gui_basics.h>
#include "Plugin/PluginProcessor.h"
#include "Plugin/PluginEditor.h"
#include "Plugin/PresetManager.h"
#include <map>
#include <cstdio>
#include <cstdlib>

class SnapshotApp : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "MatterSnapshot"; }
    const juce::String getApplicationVersion() override { return "1.0"; }
    void initialise(const juce::String& cmd) override {
        // CI: GUI-subsystem executables may have no console; MATTER_SNAPSHOT_LOG sends the report to a file
        if (const char* logPath = std::getenv("MATTER_SNAPSHOT_LOG")) std::freopen(logPath, "w", stdout);
        std::setvbuf(stdout, nullptr, _IONBF, 0);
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
        editor->showPage(1);   // ENGINES first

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
        editor->showPage(2);
        for (int b = 0; b < 120; ++b) {
            juce::MidiBuffer midi;
            if (b == 0) for (int n : {45, 52, 57}) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 100), 0);
            proc.processBlock(buf, midi);
            editor->refreshNow();
        }
        save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_interaction.png"));

        // MATHEMATICS page: logistic map in its chaotic band, driving the engines
        set("math_algorithm", 1); set("math_iteration", 0.75f); set("math_complexity", 0.93f); set("math_depth", 0.6f); set("math_influence", 0.5f);
        editor->showPage(3);
        for (int b = 0; b < 200; ++b) { juce::MidiBuffer m; proc.processBlock(buf, m); editor->refreshNow(); }
        save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_math.png"));
        set("math_algorithm", 0); set("math_iteration", 0.6f);
        for (int b = 0; b < 200; ++b) { juce::MidiBuffer m; proc.processBlock(buf, m); editor->refreshNow(); }
        save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_math_lorenz.png"));
        // BEHAVIOUR page: collisions on MATTER + ENTROPY
        set("behaviour_on", 1); set("behaviour_type", 3); set("behaviour_rate", 0.5f); set("behaviour_depth", 0.8f); set("behaviour_target_organism", 0);
        editor->showPage(4);
        for (int b = 0; b < 260; ++b) { juce::MidiBuffer m; proc.processBlock(buf, m); editor->refreshNow(); }
        save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_behaviour.png"));

        // VISUALIZER page: all three engines sounding with routes, mathematics and behaviour active
        {
            set("matter_excitation", 1); set("matter_coupling", 0.75f); set("matter_deform", 0.8f); set("matter_material_a", 4); set("matter_material_b", 0);
            set("entropy_chaos", 0.8f); set("entropy_feedback", 0.5f); set("entropy_complexity", 1.0f);
            set("organism_mode_0_gen_1_play", 0);
            set("interaction_m_o_event_on", 1); set("interaction_o_e_event_on", 1); set("interaction_e_m_audio_on", 1);
            set("math_algorithm", 0); set("math_depth", 0.5f);
            editor->showPage(5);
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
            editor->showPage(7);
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

        // EFFECTS page: a factory preset through the full chain
        {
            for (const char* id : {"fx_filter_on", "fx_sat_on", "fx_dist_on", "fx_grain_on", "fx_delay_on", "fx_reverb_on", "fx_stereo_on"}) set(id, 1);
            set("fx_filter_low", 4); set("fx_filter_high", -4); set("fx_sat_drive", 14); set("fx_dist_mode", 1); set("fx_dist_drive", 20); set("fx_dist_mix", 0.3f);
            set("fx_grain_mix", 0.35f); set("fx_grain_pitch", 7); set("fx_delay_sync", 1); set("fx_delay_mix", 0.3f); set("fx_reverb_mix", 0.3f); set("fx_stereo_width", 1.4f);
            editor->showPage(6);
            for (int b = 0; b < 200; ++b) {
                juce::MidiBuffer midi;
                if (b % 50 == 0) for (int n : {45, 52, 57, 64}) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 110), 0);
                proc.processBlock(buf, midi); editor->refreshNow();
            }
            save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_effects.png"));
            for (const char* id : {"fx_filter_on", "fx_sat_on", "fx_dist_on", "fx_grain_on", "fx_delay_on", "fx_reverb_on", "fx_stereo_on"}) set(id, 0);
        }

        // PRESETS: library operations, glitch-free recall, random state / mutation, A/B, history
        {
            auto& pm = proc.presetManager();
            auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("matter_preset_test");
            tmp.deleteRecursively(); pm.setRoot(tmp);
            auto check = [](bool ok, const char* what, const juce::String& detail = {}) { std::printf("%s  %s %s\n", ok ? "PASS" : "FAIL", what, detail.toRawUTF8()); };
            auto run = [&](int blocks, juce::MidiBuffer* first = nullptr, float* maxJump = nullptr, float* lastSample = nullptr) {
                for (int b = 0; b < blocks; ++b) {
                    juce::MidiBuffer m; if (b == 0 && first) m = *first;
                    proc.processBlock(buf, m); editor->refreshNow();
                    if (maxJump && lastSample) for (int i = 0; i < buf.getNumSamples(); ++i) { const float x = buf.getSample(0, i); *maxJump = std::max(*maxJump, std::abs(x - *lastSample)); *lastSample = x; }
                }
            };
            // 1. load every factory global preset while a chord sounds; the largest sample-to-sample
            //    step during recall must stay at the level of the music itself (no clicks)
            juce::MidiBuffer chord; for (int n : {48, 55, 60, 64}) chord.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 100), 0);
            float jumpRecall = 0, last = 0, jumpMusic = 0;
            const auto globals = pm.filtered(matter::PK_GLOBAL, matter::PresetManager::SRC_FACTORY);
            run(40, &chord, &jumpMusic, &last);
            for (int i : globals) { pm.load(i); run(24, nullptr, &jumpRecall, &last); }
            check(jumpRecall <= std::max(0.25f, 1.5f * jumpMusic), "every factory global preset recalled while playing, no clicks",
                  juce::String::formatted("(largest step %.3f during recalls, %.3f in the music itself, %d presets)", jumpRecall, jumpMusic, (int) globals.size()));
            const auto v = proc.captureValues();
            const auto& lastPreset = pm.all()[(size_t) globals.back()].preset;
            const auto want = matter::applyPresetValues(lastPreset, v, proc.registry());
            int diff = 0; for (const auto& d : proc.registry()) if (std::abs(v.at(d.key) - want.at(d.key)) > 1e-4f * (d.maxV - d.minV)) ++diff;
            check(diff == 0 && pm.presetName() == juce::String(lastPreset.name), "host parameters equal the recalled preset", juce::String(lastPreset.name));
            // 2. save / rename / delete in a temporary library
            juce::String err;
            proc.synth().morph.position = 1.2f;
            const bool saved = pm.save("My Patch", "Test", matter::PK_GLOBAL, err);
            const auto f = tmp.getChildFile("global").getChildFile("My Patch.matterpreset");
            matter::Preset back; const bool parsed = matter::loadPresetFile(f.getFullPathName().toStdString(), back);
            check(saved && f.existsAsFile() && parsed && back.hasSeeds && back.cells.size() == 256 && back.values.size() == proc.registry().size(), "SAVE writes a complete global preset",
                  juce::String((int) back.values.size()) + " values + seeds + ORGANISM pattern");
            int idx = -1; for (int i = 0; i < (int) pm.all().size(); ++i) if (pm.all()[(size_t) i].preset.name == "My Patch") idx = i;
            const bool renamed = pm.rename(idx, "Renamed Patch", err) && tmp.getChildFile("global").getChildFile("Renamed Patch.matterpreset").existsAsFile() && !f.existsAsFile();
            check(renamed, "RENAME moves the file");
            idx = -1; for (int i = 0; i < (int) pm.all().size(); ++i) if (pm.all()[(size_t) i].preset.name == "Renamed Patch") idx = i;
            juce::String err2; const bool roFactory = !pm.remove(globals[0], err2);
            const bool removed = pm.remove(idx, err) && !tmp.getChildFile("global").getChildFile("Renamed Patch.matterpreset").existsAsFile();
            check(removed && roFactory, "DELETE removes user presets, factory presets are read-only");
            // engine preset touches only its engine
            pm.load(globals[1]); run(6);
            const auto before = proc.captureValues();
            int eidx = -1; for (int i = 0; i < (int) pm.all().size(); ++i) if (pm.all()[(size_t) i].preset.kind == matter::PK_ENTROPY) { eidx = i; break; }
            pm.load(eidx); run(6);
            const auto after = proc.captureValues(); int outside = 0, inside = 0;
            for (const auto& d : proc.registry()) { const bool ch = std::abs(after.at(d.key) - before.at(d.key)) > 1e-6f; if (d.group == matter::G_ENTROPY) inside += ch; else outside += ch; }
            check(outside == 0 && inside > 0, "ENTROPY engine preset changes only ENTROPY", juce::String(inside) + " ENTROPY parameters changed");
            // 3. random state / mutation / history / A-B
            const auto s0 = proc.captureValues();
            pm.typedSeed = 777; pm.useTypedSeed = true; pm.randomState(); run(6);
            const auto r1 = proc.captureValues();
            pm.undo(); run(6);
            const auto u = proc.captureValues();
            pm.typedSeed = 777; pm.useTypedSeed = true; pm.randomState(); run(6);
            const auto r2 = proc.captureValues();
            int same = 0; for (const auto& d : proc.registry()) same += std::abs(r1.at(d.key) - r2.at(d.key)) < 1e-4f;
            int back0 = 0; for (const auto& d : proc.registry()) back0 += std::abs(u.at(d.key) - s0.at(d.key)) < 1e-4f;
            check(same == (int) proc.registry().size() && back0 == (int) proc.registry().size(), "RANDOM STATE repeatable by seed, UNDO restores", "seed 777");
            pm.selectSlot(1); run(6); pm.mutate(); run(6); const auto bState = proc.captureValues();
            pm.selectSlot(0); run(6); const auto aState = proc.captureValues();
            int aEq = 0; for (const auto& d : proc.registry()) aEq += std::abs(aState.at(d.key) - r2.at(d.key)) < 1e-4f;
            pm.selectSlot(1); run(6); const auto b2 = proc.captureValues(); int bEq = 0; for (const auto& d : proc.registry()) bEq += std::abs(b2.at(d.key) - bState.at(d.key)) < 1e-4f;
            check(aEq == (int) proc.registry().size() && bEq == (int) proc.registry().size(), "A/B keeps two independent states", juce::String((int) pm.history.list().size()) + " history steps");
            pm.capture(0); pm.intensity = 0.8f; pm.mutate(); pm.mutate(); run(6);
            editor->showPage(8); pm.dispatchPendingMessages(); run(4);
            save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_presets.png"));
            tmp.deleteRecursively();
        }

        // MAIN page with everything running
        {
            set("fx_reverb_on", 1); set("fx_delay_on", 1); set("behaviour_on", 1);
            editor->showPage(0);
            for (int b = 0; b < 160; ++b) { juce::MidiBuffer m; if (b % 40 == 0) for (int n : {43, 50, 55, 62}) m.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 100), 0); proc.processBlock(buf, m); editor->refreshNow(); }
            save(out.getSiblingFile(out.getFileNameWithoutExtension() + "_main.png"));
        }
        // (the global presets above replaced the scenes: capture two again)
        proc.captureScene(0); { juce::MidiBuffer m; proc.processBlock(buf, m); }
        set("matter_morph", 0.9f); { juce::MidiBuffer m; proc.processBlock(buf, m); proc.processBlock(buf, m); }
        proc.captureScene(2); { juce::MidiBuffer m; proc.processBlock(buf, m); }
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
