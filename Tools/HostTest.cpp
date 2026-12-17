// Loads the built MATTER.vst3 through JUCE's VST3 hosting layer and exercises it
// the way a DAW does. usage: MatterHostTest <path/to/MATTER.vst3>
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

static int passCount = 0, failCount = 0;
static void check(bool ok, const juce::String& name, const juce::String& detail) {
    (ok ? passCount : failCount)++;
    std::printf("%s  %-44s %s\n", ok ? "PASS" : "FAIL", name.toRawUTF8(), detail.toRawUTF8());
}

struct Render { std::vector<float> L, R; bool finite = true; };

static Render render(juce::AudioPluginInstance& p, double sr, std::function<int(int)> blockSize, double seconds,
                     std::function<void(juce::MidiBuffer&, int64_t, int)> midiAt) {
    Render r; const int64_t total = (int64_t) (seconds * sr); int64_t pos = 0; int bi = 0;
    juce::AudioBuffer<float> buf(2, 4096);
    while (pos < total) {
        const int n = (int) std::min<int64_t>(blockSize(bi++), total - pos);
        buf.setSize(2, n, false, false, true); buf.clear();
        juce::MidiBuffer midi; midiAt(midi, pos, n);
        p.processBlock(buf, midi);
        for (int i = 0; i < n; ++i) {
            const float l = buf.getSample(0, i), rr = buf.getSample(1, i);
            if (!std::isfinite(l) || !std::isfinite(rr)) r.finite = false;
            r.L.push_back(l); r.R.push_back(rr);
        }
        pos += n;
    }
    return r;
}
static double rms(const std::vector<float>& x, size_t a = 0, size_t b = 0) {
    if (!b) b = x.size(); double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i]; return std::sqrt(s / std::max<size_t>(1, b - a));
}
static void chord(juce::MidiBuffer& m, int64_t pos, int n, double sr, double onAt, double offAt) {
    for (int note : {48, 55, 60, 64}) {
        const int64_t on = (int64_t) (onAt * sr), off = (int64_t) (offAt * sr);
        if (on >= pos && on < pos + n) m.addEvent(juce::MidiMessage::noteOn(1, note, (juce::uint8) 100), (int) (on - pos));
        if (off >= pos && off < pos + n) m.addEvent(juce::MidiMessage::noteOff(1, note), (int) (off - pos));
    }
}
static juce::AudioProcessorParameter* findParam(juce::AudioPluginInstance& p, const juce::String& name) {
    for (auto* prm : p.getParameters()) if (prm->getName(128) == name) return prm;
    return nullptr;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // (MSVC rejects _IOLBF with size 0 and aborts)
    if (argc < 2) { std::printf("usage: MatterHostTest <MATTER.vst3>\n"); return 2; }
    juce::VST3PluginFormat fmt;
    juce::OwnedArray<juce::PluginDescription> found;
    fmt.findAllTypesForFile(found, juce::File(juce::String(argv[1])).getFullPathName());
    check(found.size() == 1, "VST3 scan finds one plug-in", found.size() ? found[0]->name + " / " + found[0]->category + (found[0]->isInstrument ? " / instrument" : "") : "none");
    if (found.isEmpty()) return 1;

    auto make = [&](double sr, int bs) {
        juce::String err;
        auto inst = fmt.createInstanceFromDescription(*found[0], sr, bs, err);
        if (!inst) std::printf("create error: %s\n", err.toRawUTF8());
        return inst;
    };
    auto plug = make(48000, 512);
    check(plug != nullptr, "instantiate", plug ? plug->getName() : "failed");
    if (!plug) return 1;
    check(plug->acceptsMidi() && plug->getTotalNumOutputChannels() == 2, "MIDI in, stereo out", juce::String(plug->getTotalNumOutputChannels()) + " outputs");
    check(plug->getParameters().size() > 60, "parameters exposed to host", juce::String(plug->getParameters().size()));
    check(plug->hasEditor(), "has editor", "");

    // 1) sound at every supported sample rate, with fixed and irregular block sizes
    juce::Random rnd(7);
    for (double sr : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0}) {
        for (int mode = 0; mode < 2; ++mode) {
            const int maxBlock = mode == 0 ? 512 : 2048;   // a host never exceeds the block size it prepared with
            plug->releaseResources(); plug->setRateAndBufferSizeDetails(sr, maxBlock); plug->prepareToPlay(sr, maxBlock);
            auto r = render(*plug, sr, [&](int) { return mode == 0 ? 512 : 1 + rnd.nextInt(2048); }, 2.0,
                            [&](juce::MidiBuffer& m, int64_t pos, int n) { chord(m, pos, n, sr, 0.05, 1.0); });
            const double on = rms(r.L, (size_t) (0.1 * sr), (size_t) (0.9 * sr));
            check(r.finite && on > 1e-3, juce::String(sr / 1000.0, 1) + " kHz, " + (mode ? "random blocks 1..2048" : "block 512"),
                  "RMS " + juce::String(on, 4) + (r.finite ? "" : " NaN!"));
        }
    }
    // 2) each engine alone (via host parameters) and all off
    plug->releaseResources(); plug->prepareToPlay(48000, 512);
    const char* names[] = {"MATTER ON", "ORGANISM ON", "ENTROPY ON"};
    juce::AudioProcessorParameter* onP[3];
    for (int e = 0; e < 3; ++e) onP[e] = findParam(*plug, names[e]);
    check(onP[0] && onP[1] && onP[2], "engine ON parameters found", "");
    check(findParam(*plug, "MATH ALGORITHM") && findParam(*plug, "BEHAVIOUR TYPE") && findParam(*plug, "INTERACTION M>O mod.amount") && findParam(*plug, "MORPH morph.position"),
          "Global Mathematics, Behaviour, Interaction, Morph parameters exposed", "");
    // Global Mathematics + Behaviour driven only by host parameters change the rendered audio
    {
        auto renderWith = [&](bool on) {
            if (auto* p = findParam(*plug, "MATH DEPTH")) p->setValueNotifyingHost(on ? 1.0f : 0.0f);
            if (auto* p = findParam(*plug, "MATH INFLUENCE")) p->setValueNotifyingHost(on ? 1.0f : 0.0f);
            if (auto* p = findParam(*plug, "BEHAVIOUR ON")) p->setValueNotifyingHost(on ? 1.0f : 0.0f);
            render(*plug, 48000, [](int) { return 64; }, 64.0 / 48000.0, [](juce::MidiBuffer&, int64_t, int) {});   // deliver the edits
            plug->releaseResources(); plug->prepareToPlay(48000, 512);
            return render(*plug, 48000, [](int) { return 512; }, 3.0, [&](juce::MidiBuffer& m, int64_t pos, int n) { chord(m, pos, n, 48000, 0.0, 2.5); });
        };
        auto a = renderWith(false), b = renderWith(true);
        double num = 0, den = 0; for (size_t i = 0; i < a.L.size(); ++i) { num += std::pow(a.L[i] - b.L[i], 2); den += (double) a.L[i] * a.L[i]; }
        check(std::sqrt(num / (den + 1e-30)) > 0.1, "MATH + BEHAVIOUR via host parameters change the sound", "difference " + juce::String(std::sqrt(num / (den + 1e-30)) * 100, 0) + " %");
        renderWith(false);
    }
    if (auto* mode = findParam(*plug, "ORGANISM mode(0=gen,1=play)")) mode->setValueNotifyingHost(1.0f);
    for (int solo = -1; solo < 3; ++solo) {
        for (int e = 0; e < 3; ++e) onP[e]->setValueNotifyingHost(e == solo ? 1.0f : 0.0f);
        plug->reset();
        auto r = render(*plug, 48000, [](int) { return 256; }, 1.2, [&](juce::MidiBuffer& m, int64_t pos, int n) { chord(m, pos, n, 48000, 0.1, 0.9); });
        const double v = rms(r.L, 9600, 43200);
        if (solo < 0) check(v == 0.0, "all engines OFF -> silent", "RMS " + juce::String(v));
        else check(v > 1e-3, juce::String(names[solo]).upToFirstOccurrenceOf(" ", false, false) + " alone produces sound", "RMS " + juce::String(v, 4));
    }
    for (int e = 0; e < 3; ++e) onP[e]->setValueNotifyingHost(1.0f);

    // 3) state save / restore: a second instance restored from the state renders bit-identically
    if (auto* p = findParam(*plug, "MATTER morph")) p->setValueNotifyingHost(0.73f);
    if (auto* p = findParam(*plug, "ENTROPY CHAOS")) p->setValueNotifyingHost(0.21f);
    if (auto* p = findParam(*plug, "MATTER material.A")) p->setValueNotifyingHost(5.0f / 7.0f);
    // VST3 delivers host-side parameter edits with the next process call: flush them first
    render(*plug, 48000, [](int) { return 64; }, 64.0 / 48000.0, [](juce::MidiBuffer&, int64_t, int) {});
    juce::MemoryBlock state; plug->getStateInformation(state);
    auto second = make(48000, 512);
    second->setStateInformation(state.getData(), (int) state.getSize());
    bool sameParams = true;
    for (int i = 0; i < plug->getParameters().size(); ++i)
        if (std::abs(plug->getParameters()[i]->getValue() - second->getParameters()[i]->getValue()) > 1e-6f) sameParams = false;
    check(sameParams, "state restore: all parameters equal", juce::String(state.getSize()) + " bytes of state");
    plug->releaseResources(); plug->prepareToPlay(48000, 512); second->prepareToPlay(48000, 512);
    auto midiFn = [&](juce::MidiBuffer& m, int64_t pos, int n) { chord(m, pos, n, 48000, 0.0, 1.0); };
    auto a = render(*plug, 48000, [](int) { return 512; }, 1.5, midiFn);
    auto b = render(*second, 48000, [](int) { return 512; }, 1.5, midiFn);
    size_t firstDiff = a.L.size(); double maxDiff = 0;
    for (size_t i = 0; i < a.L.size(); ++i) { const double d = std::abs(a.L[i] - b.L[i]); if (d > 0 && firstDiff == a.L.size()) firstDiff = i; maxDiff = std::max(maxDiff, d); }
    check(a.L == b.L && a.R == b.R, "restored instance renders identically", "1.5 s, sample by sample; first diff at " + juce::String((juce::int64) firstDiff) + ", max " + juce::String(maxDiff, 6));

    // 4) no hanging notes after note-off (tail decays to silence)
    plug->reset();
    auto t = render(*plug, 48000, [](int) { return 512; }, 9.0, [&](juce::MidiBuffer& m, int64_t pos, int n) { chord(m, pos, n, 48000, 0.0, 0.5); });
    const double tail = rms(t.L, (size_t) (8.0 * 48000), t.L.size());
    check(tail < 1e-4, "silence after release (no hanging notes)", "RMS in last second " + juce::String(tail, 7) + " (ORGANISM generative mode off)");

    // 5) editor opens and closes
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed(plug->createEditorIfNeeded());
        check(ed != nullptr && ed->getWidth() == 1200 && ed->getHeight() == 850, "editor opens at 1200 x 850",
              ed ? juce::String(ed->getWidth()) + " x " + juce::String(ed->getHeight()) : "none");
        if (ed) plug->editorBeingDeleted(ed.get());
    }
    plug.reset(); second.reset();
    std::printf("\nHOST TEST: %d passed, %d failed\n", passCount, failCount);
    return failCount ? 1 : 0;
}
