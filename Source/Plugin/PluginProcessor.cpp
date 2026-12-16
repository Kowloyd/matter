#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace matter {

juce::String MatterAudioProcessor::paramId(int engine, const char* name) {
    juce::String s = juce::String(engineKey(engine)) + "_";
    for (auto c : juce::String(name).toLowerCase()) s << (juce::CharacterFunctions::isLetterOrDigit(c) ? juce::String::charToString(c) : "_");
    while (s.contains("__")) s = s.replace("__", "_");
    return s.trimCharactersAtEnd("_");
}

juce::StringArray MatterAudioProcessor::choicesFor(int engine, const juce::String& n) {
    if (engine == 0) {
        if (n.startsWith("material")) return {"METAL", "GLASS", "WOOD", "STONE", "MEMBRANE", "LIQUID", "CRYSTAL", "HYBRID"};
        if (n == "excitation") return {"IMPACT", "FRICTION", "IMPULSE", "CONTINUOUS"};
        if (n.startsWith("mode")) return {"PHYSICAL", "EXPERIMENTAL"};
        if (n == "pressure.target") return {"DEFORM", "RESONANCE", "COUPLING", "POSITION"};
    }
    if (engine == 1) {
        if (n == "rule") { juce::StringArray a; for (auto& r : kRules) a.add(r.name); return a; }
        if (n.startsWith("clock")) return {"SYNC", "FREE"};
        if (n == "sync.division") return {"1/4", "1/8", "1/16", "1/32", "1/8T", "1/16 Q5"};
        if (n.startsWith("mode")) return {"GENERATIVE", "PLAY"};
        if (n == "FREEZE") return {"OFF", "FROZEN"};
        if (n.startsWith("event.category")) return {"IMPULSE", "NOISE", "RESONANT", "MICROTONAL", "RD FIELD"};
    }
    if (engine == 2) {
        if (n == "mono") return {"POLY", "MONO"};
        if (n == "sharedChaos") return {"PER VOICE", "SHARED"};
    }
    return {};
}

juce::AudioProcessorValueTreeState::ParameterLayout MatterAudioProcessor::createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto engines = std::make_unique<MatterSynth>();   // only to read the parameter registries
    auto addList = [&](int e, ParamInfo* items, int count) {
        auto group = std::make_unique<AudioProcessorParameterGroup>(engineKey(e), String(engineKey(e)).toUpperCase(), "|");
        for (int i = 0; i < count; ++i) {
            const auto& p = items[i];
            const String id = paramId(e, p.name);
            const String label = String(engineKey(e)).toUpperCase() + " " + String(p.name);
            const auto choices = choicesFor(e, p.name);
            if (choices.size() > 0)
                group->addChild(std::make_unique<AudioParameterChoice>(ParameterID {id, 1}, label, choices, (int) p.defV));
            else if (p.discrete)
                group->addChild(std::make_unique<AudioParameterInt>(ParameterID {id, 1}, label, (int) p.minV, (int) p.maxV, (int) p.defV));
            else
                group->addChild(std::make_unique<AudioParameterFloat>(ParameterID {id, 1}, label, NormalisableRange<float>(p.minV, p.maxV), p.defV));
        }
        layout.add(std::move(group));
    };
    addList(0, engines->matterE.params.items.data(), engines->matterE.params.count);
    addList(1, engines->organismE.params.items.data(), engines->organismE.params.count);
    addList(2, engines->entropyE.params.items.data(), engines->entropyE.params.count);

    auto out = std::make_unique<AudioProcessorParameterGroup>("output", "OUTPUT", "|");
    for (int e = 0; e < 3; ++e) {
        const String k = engineKey(e), K = k.toUpperCase();
        out->addChild(std::make_unique<AudioParameterBool>(ParameterID {k + "_on", 1}, K + " ON", true));
        out->addChild(std::make_unique<AudioParameterFloat>(ParameterID {k + "_volume", 1}, K + " VOLUME", NormalisableRange<float>(0.0f, 1.5f), 1.0f));
        out->addChild(std::make_unique<AudioParameterFloat>(ParameterID {k + "_pan", 1}, K + " PAN", NormalisableRange<float>(0.0f, 1.0f), 0.5f));
        out->addChild(std::make_unique<AudioParameterBool>(ParameterID {k + "_mute", 1}, K + " MUTE", false));
        out->addChild(std::make_unique<AudioParameterInt>(ParameterID {k + "_voices", 1}, K + " VOICES", 1, kMaxVoices, kMaxVoices));
        out->addChild(std::make_unique<AudioParameterChoice>(ParameterID {k + "_midich", 1}, K + " MIDI CH",
            StringArray {"OMNI", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"}, 0));
    }
    out->addChild(std::make_unique<AudioParameterFloat>(ParameterID {"master", 1}, "MASTER", NormalisableRange<float>(0.0f, 1.25f), 0.8f));
    out->addChild(std::make_unique<AudioParameterBool>(ParameterID {"mpe", 1}, "MPE", false));
    out->addChild(std::make_unique<AudioParameterChoice>(ParameterID {"bendrange", 1}, "BEND RANGE", StringArray {"2", "12", "24", "48"}, 0));
    out->addChild(std::make_unique<AudioParameterBool>(ParameterID {"governor", 1}, "CPU GOVERNOR", true));
    layout.add(std::move(out));
    return layout;
}

MatterAudioProcessor::MatterAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "MATTER", createLayout()) {
    bindParameters();
}

void MatterAudioProcessor::bindParameters() {
    bound.clear();
    auto bind = [&](int e, ParamInfo* items, int count) {
        for (int i = 0; i < count; ++i) {
            BoundParam b;
            b.source = apvts.getRawParameterValue(paramId(e, items[i].name));
            b.target = items[i].value;
            b.discrete = items[i].discrete || choicesFor(e, items[i].name).size() > 0;
            jassert(b.source != nullptr);
            b.smoothed = b.source ? b.source->load() : items[i].defV;
            bound.push_back(b);
        }
    };
    bind(0, core.matterE.params.items.data(), core.matterE.params.count);
    bind(1, core.organismE.params.items.data(), core.organismE.params.count);
    bind(2, core.entropyE.params.items.data(), core.entropyE.params.count);
    for (int e = 0; e < 3; ++e) {
        const juce::String k = engineKey(e);
        pOn[e] = apvts.getRawParameterValue(k + "_on");      pVol[e] = apvts.getRawParameterValue(k + "_volume");
        pPan[e] = apvts.getRawParameterValue(k + "_pan");    pMute[e] = apvts.getRawParameterValue(k + "_mute");
        pPoly[e] = apvts.getRawParameterValue(k + "_voices"); pChan[e] = apvts.getRawParameterValue(k + "_midich");
    }
    pMaster = apvts.getRawParameterValue("master"); pMpe = apvts.getRawParameterValue("mpe");
    pBend = apvts.getRawParameterValue("bendrange"); pGovernor = apvts.getRawParameterValue("governor");
}

bool MatterAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void MatterAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sr = sampleRate;
    // engines must see the current (restored) parameter values before they reset their smoothers
    for (auto& b : bound) b.smoothed = b.source->load();
    pushParameters(0);
    core.prepare((float) sampleRate, kChunk);         // the processor feeds the core in chunks of <= kChunk
    core.setSeed(0x4D415454ull);                      // deterministic; user seeds arrive with Global Mathematics
    core.reset();
    events.clear();
    events.reserve((size_t) std::max(4096, samplesPerBlock * 2));
    for (auto& b : bound) b.smoothed = b.source->load();
    for (int e = 0; e < 3; ++e) lastPoly[e] = -1;
    pushParameters(0);
}

// Parameters are copied into the engines once per chunk. Continuous values are smoothed
// (one-pole, ~15 ms) so automation and knob moves cannot step DSP coefficients abruptly.
void MatterAudioProcessor::pushParameters(int numSamples) {
    const float a = numSamples > 0 ? 1.0f - std::exp(-(float) numSamples / (0.015f * (float) sr)) : 1.0f;
    for (auto& b : bound) {
        const float v = b.source->load();
        if (b.discrete) b.smoothed = v; else b.smoothed += a * (v - b.smoothed);
        *b.target = b.smoothed;
    }
    for (int e = 0; e < 3; ++e) {
        const bool on = pOn[e]->load() >= 0.5f;
        if (on != lastEnabled[e]) { core.setEnabled(e, on); lastEnabled[e] = on; }
        core.slots[e].volume = pVol[e]->load();
        core.slots[e].pan = pPan[e]->load();
        core.slots[e].mute = pMute[e]->load() >= 0.5f;
        core.slots[e].midiChannel = (int) pChan[e]->load() - 1;
        const int poly = (int) pPoly[e]->load();
        if (poly != lastPoly[e]) { core.setUserVoiceLimit(e, poly); lastPoly[e] = poly; }
    }
    core.masterGain = pMaster->load();
    core.governorEnabled = pGovernor->load() >= 0.5f;
    static const float bendRanges[4] = {2, 12, 24, 48};
    const bool mpe = pMpe->load() >= 0.5f;
    const float br = bendRanges[juce::jlimit(0, 3, (int) pBend->load())];
    for (auto* ex : {&core.matterE.expr, &core.organismE.expr, &core.entropyE.expr}) { ex->mpe = mpe; ex->bendRangeSemis = br; }
}

static bool toEvent(const juce::MidiMessage& m, int offset, MidiEvent& e) {
    e.sampleOffset = offset;
    e.channel = (uint8_t) juce::jlimit(0, 15, m.getChannel() - 1);
    if (m.isNoteOn()) { e.type = MidiType::NoteOn; e.note = (uint8_t) m.getNoteNumber(); e.value = m.getFloatVelocity(); return true; }
    if (m.isNoteOff()) { e.type = MidiType::NoteOff; e.note = (uint8_t) m.getNoteNumber(); e.value = 0; return true; }
    if (m.isPitchWheel()) { e.type = MidiType::PitchBend; e.value = (float) (m.getPitchWheelValue() - 8192) / 8192.0f; return true; }
    if (m.isChannelPressure()) { e.type = MidiType::ChannelPressure; e.value = (float) m.getChannelPressureValue() / 127.0f; return true; }
    if (m.isAftertouch()) { e.type = MidiType::PolyPressure; e.note = (uint8_t) m.getNoteNumber(); e.value = (float) m.getAfterTouchValue() / 127.0f; return true; }
    if (m.isAllNotesOff() || m.isAllSoundOff()) { e.type = MidiType::AllNotesOff; return true; }
    if (m.isController()) { e.type = MidiType::CC; e.note = (uint8_t) m.getControllerNumber(); e.value = (float) m.getControllerValue() / 127.0f; return true; }
    return false;
}

void MatterAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    // host transport -> ORGANISM sync
    if (auto* ph = getPlayHead()) {
        if (auto pos = ph->getPosition()) {
            const double bpm = pos->getBpm().orFallback(120.0);
            const double ppq = pos->getPpqPosition().orFallback(0.0);
            core.setTransport(bpm, ppq, pos->getIsPlaying());
        }
    }
    float* L = buffer.getWritePointer(0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
    auto it = midi.cbegin();
    for (int start = 0; start < n; start += kChunk) {
        const int len = std::min(kChunk, n - start);
        pushParameters(len);
        events.clear();
        for (; it != midi.cend() && (*it).samplePosition < start + len; ++it) {
            MidiEvent e;
            if (!toEvent((*it).getMessage(), (*it).samplePosition - start, e)) continue;
            if (events.size() < events.capacity()) events.push_back(e); else ++dropped;   // never reallocate here
        }
        float* r = R ? R + start : L + start;   // mono bus: process stereo into L then fold below
        if (R) core.process(L + start, r, len, events.data(), (int) events.size());
        else {
            float tmp[kChunk];
            core.process(L + start, tmp, len, events.data(), (int) events.size());
            for (int i = 0; i < len; ++i) L[start + i] = 0.5f * (L[start + i] + tmp[i]);
        }
        cpuSmoothed = 0.95f * cpuSmoothed + 0.05f * (float) core.lastLoad;
    }
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear(ch, 0, n);
    midi.clear();
    outPeak = buffer.getMagnitude(0, n);
    publishVisualState();
}

void MatterAudioProcessor::publishVisualState() {
    VisualState s;
    for (int e = 0; e < 3; ++e) {
        s.level[e] = core.slots[e].peak;
        s.voices[e] = core.slots[e].engine->activeVoices();
        s.engineOn[e] = core.slots[e].enabled;
    }
    s.cpu = cpuSmoothed;
    for (int k = 0; k < kModes; ++k) { s.modeEnergy[k] = core.matterE.lastModeEnergy[k]; s.modeFreq[k] = core.matterE.lastModeFreq[k]; }
    std::memcpy(s.cells, core.organismE.ca.cells.data(), 256);
    std::memcpy(s.rd, core.organismE.rd.v.data(), sizeof(float) * 256);
    s.generation = core.organismE.ca.generation;
    s.events = core.organismE.eventsEmitted;
    for (int k = 0; k < 3; ++k) s.lorenz[k] = (float) core.entropyE.lastLorenz[k];
    s.logistic = core.entropyE.lastLogistic;
    s.julia = core.entropyE.lastJulia;
    for (int i = 0; i < EntropyEngine::kScope; ++i) {
        const int k = (core.entropyE.scopeWrite + i) % EntropyEngine::kScope;
        s.scopeX[i] = core.entropyE.scopeX[k]; s.scopeZ[i] = core.entropyE.scopeZ[k];
    }
    s.masterPeak[0] = s.masterPeak[1] = outPeak;
    visual.publish(s);
}

void MatterAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    state.setProperty("formatVersion", 1, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void MatterAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType())) apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessorEditor* MatterAudioProcessor::createEditor() { return new MatterAudioProcessorEditor(*this); }

} // namespace matter

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new matter::MatterAudioProcessor(); }
