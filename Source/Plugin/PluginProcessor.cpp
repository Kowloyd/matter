#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "PresetManager.h"

namespace matter {

juce::String MatterAudioProcessor::paramId(int engine, const char* name) {
    return juce::String(paramKey(engine, name));   // the same key presets and the random generator use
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
    if (engine == 8) {
        if (n == "dist.mode") return {"CLIP", "FOLD", "DIODE"};
        if (n == "delay.division") return {"1/32", "1/16", "1/8T", "1/8", "1/8D", "1/4", "1/2"};
    }
    if (engine == 5 && n == "ALGORITHM") { juce::StringArray a; for (int i = 0; i < kNumGlobalAlgorithms; ++i) a.add(globalAlgorithmName(i)); return a; }
    if (engine == 6) {
        if (n == "TYPE") { juce::StringArray a; for (int i = 0; i < kNumBehaviours; ++i) a.add(behaviourName(i)); return a; }
        if (n == "DIVISION") return {"4 BARS", "2 BARS", "1 BAR", "1/2", "1/4", "1/8", "1/16"};
    }
    if (engine == 3) {
        if (n.endsWith("mod.polarity")) return {"+", "-", "+/-"};
        if (n.endsWith("mod.response")) return {"LINEAR", "EXP", "LOG", "STEP"};
        if (n.endsWith("mod.dest")) {
            for (int r = 0; r < kNumRoutes; ++r)
                if (n.startsWith(routeName(r))) {
                    static const char* d[3][3] = {{"MORPH", "DEFORM", "DAMPING"}, {"DENSITY", "ENERGY", "MUTATION"}, {"CHAOS", "FRACTAL", "FEEDBACK"}};
                    const int dst = kRouteDst[r];
                    return {d[dst][0], d[dst][1], d[dst][2]};
                }
        }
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
            else if (p.discrete && p.minV == 0.0f && p.maxV == 1.0f && e >= 3)
                group->addChild(std::make_unique<AudioParameterBool>(ParameterID {id, 1}, label, p.defV >= 0.5f));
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
    addList(3, engines->interaction.params.items.data(), engines->interaction.params.count);
    addList(4, engines->morph.params.items.data(), engines->morph.params.count);
    addList(5, engines->globalMath.params.items.data(), engines->globalMath.params.count);
    addList(6, engines->behaviour.params.items.data(), engines->behaviour.params.count);
    addList(8, engines->effects.params.items.data(), engines->effects.params.count);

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
    reg = describeParameters(core);
    for (const auto& d : reg)
        if (auto* p = apvts.getParameter(juce::String(d.key))) paramByKey[d.key] = p;
    presets = std::make_unique<PresetManager>(*this);
}
MatterAudioProcessor::~MatterAudioProcessor() { stopTimer(); }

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
    numEngineParams = bound.size();
    bind(3, core.interaction.params.items.data(), core.interaction.params.count);
    bind(4, core.morph.params.items.data(), core.morph.params.count);
    bind(5, core.globalMath.params.items.data(), core.globalMath.params.count);
    bind(8, core.effects.params.items.data(), core.effects.params.count);
    bind(6, core.behaviour.params.items.data(), core.behaviour.params.count);
    core.managedParams = true;     // engine parameters go through Global Morph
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
    core.applyParamsNow();
    core.prepare((float) sampleRate, kChunk);         // the processor feeds the core in chunks of <= kChunk
    core.setSeed(0x4D415454ull);                      // deterministic; user seeds arrive with Global Mathematics
    core.reset();
    recorder.prepare(core, (float) sampleRate, kChunk);   // snapshot memory; nothing is allocated later on the audio thread
    if (!isTimerRunning()) startTimerHz(25);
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
    for (size_t i = 0; i < bound.size(); ++i) {
        auto& b = bound[i];
        const float v = b.source->load();
        if (b.discrete) b.smoothed = v; else b.smoothed += a * (v - b.smoothed);
        if (i < numEngineParams) core.setBase((int) i, b.smoothed);   // morph is applied by the core per control frame
        else if (!recorder.engineControlledByPlayback(3)) *b.target = b.smoothed;   // during a full playback the recording owns them
    }
    for (int e = 0; e < 3; ++e) {
        if (recorder.engineControlledByPlayback(e)) continue;   // mixer, polyphony and expression come from the recording
        const bool on = pOn[e]->load() >= 0.5f;
        if (on != lastEnabled[e]) { core.setEnabled(e, on); lastEnabled[e] = on; }
        core.slots[e].volume = pVol[e]->load();
        core.slots[e].pan = pPan[e]->load();
        core.slots[e].mute = pMute[e]->load() >= 0.5f;
        core.slots[e].midiChannel = (int) pChan[e]->load() - 1;
        const int poly = (int) pPoly[e]->load();
        if (poly != lastPoly[e]) { core.setUserVoiceLimit(e, poly); lastPoly[e] = poly; }
    }
    if (!recorder.engineControlledByPlayback(3)) core.masterGain = pMaster->load();
    core.governorEnabled = pGovernor->load() >= 0.5f;
    static const float bendRanges[4] = {2, 12, 24, 48};
    const bool mpe = pMpe->load() >= 0.5f;
    const float br = bendRanges[juce::jlimit(0, 3, (int) pBend->load())];
    ExpressionState* ex[3] = {&core.matterE.expr, &core.organismE.expr, &core.entropyE.expr};
    for (int e = 0; e < 3; ++e) if (!recorder.engineControlledByPlayback(e)) { ex[e]->mpe = mpe; ex[e]->bendRangeSemis = br; }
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
    if (scenesPending.exchange(false)) {
        for (int k = 0; k < GlobalMorph::kScenes; ++k) {
            if (pendingScenes.valid[k]) core.morph.capture(k, pendingScenes.values[k], pendingScenes.count);
            else core.morph.clear(k);
        }
    }
    float* L = buffer.getWritePointer(0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
    auto it = midi.cbegin();
    // a recall was requested: fade out first, parameters stay as they are until the output is silent
    if (recallPhase == 0 && recallRequested.load(std::memory_order_acquire) != appliedRecall.load(std::memory_order_relaxed)) recallPhase = 1;
    for (int start = 0; start < n; start += kChunk) {
        const int len = std::min(kChunk, n - start);
        if (recallPhase != 1) pushParameters(len);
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
        if (recallPhase != 0) applyRecallFade(L + start, R ? R + start : nullptr, len);
        cpuSmoothed = 0.95f * cpuSmoothed + 0.05f * (float) core.lastLoad;
        for (int e = 0; e < 3; ++e) levelHold[e] = std::max(levelHold[e], core.slots[e].peak);
    }
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear(ch, 0, n);
    midi.clear();
    outPeak = std::max(outPeak * 0.5f, buffer.getMagnitude(0, n));
    // the GUI reads at 30 Hz: publish at most ~60 times per second whatever the host block size
    samplesSincePublish += n;
    if (samplesSincePublish >= (int) (sr / 60.0)) { samplesSincePublish = 0; publishVisualState(); outPeak = 0; }
}

// ---- glitch-free recall --------------------------------------------------------------------
void MatterAudioProcessor::applyRecallFade(float* L, float* R, int n) {
    const float step = 1.0f / (0.010f * (float) sr);          // 10 ms ramps
    for (int i = 0; i < n; ++i) {
        if (recallPhase == 1) recallGain = std::max(0.0f, recallGain - step);
        else if (recallPhase == 2) recallGain = std::min(1.0f, recallGain + step);
        L[i] *= recallGain; if (R) R[i] *= recallGain;
    }
    if (recallPhase == 1 && recallGain <= 0.0f && tryApplyRecall()) recallPhase = 2;   // silent: switch
    else if (recallPhase == 2 && recallGain >= 1.0f) {
        recallPhase = 0;
        if (recallRequested.load() != appliedRecall.load()) recallPhase = 1;          // another recall arrived meanwhile
    }
}
bool MatterAudioProcessor::tryApplyRecall() {
    const uint32_t committed = recallCommitted.load(std::memory_order_acquire);
    if (committed != recallRequested.load(std::memory_order_acquire)) return false;     // message thread still writing
    std::unique_lock<std::mutex> lock(recallLock, std::try_to_lock);
    if (!lock.owns_lock()) return false;                                                  // never wait on the audio thread
    pushParameters(0);                                                                    // all values at once, no smoothing
    if (pending.scenes)
        for (int k = 0; k < GlobalMorph::kScenes; ++k) {
            if (pending.valid[k]) core.morph.capture(k, pending.values[k], core.engineParamCount());
            else core.morph.clear(k);
        }
    // seeds / initial conditions would make a running state recording or playback inexact: kept
    // out while the recorder is busy (the parameters themselves are recorded as usual)
    const int rs = recorder.currentState();
    const bool recorderBusy = rs == REC_RECORDING || rs == REC_PLAYING || rs == REC_PAUSED || rs == REC_FINALIZING;
    if (pending.seeds && !recorderBusy)
        core.applyInitialConditions(pending.seedValues, pending.cells ? pending.cellValues : nullptr, pending.restartMath, pending.engineMask);
    core.applyParamsNow();
    pending.scenes = pending.seeds = pending.cells = pending.restartMath = false;
    appliedRecall.store(committed, std::memory_order_release);
    return true;
}

Values MatterAudioProcessor::captureValues() const {
    Values v;
    for (const auto& d : reg) {
        auto it = paramByKey.find(d.key);
        v[d.key] = it != paramByKey.end() ? it->second->convertFrom0to1(it->second->getValue()) : d.defV;
    }
    return v;
}
void MatterAudioProcessor::recallState(const Values& v, const RecallExtras* x) {
    const uint32_t id = recallRequested.fetch_add(1) + 1;     // the audio thread starts fading out now
    for (const auto& [k, value] : v) {
        auto it = paramByKey.find(k);
        if (it == paramByKey.end()) continue;
        auto* p = it->second;
        const float norm = p->convertTo0to1(value);
        if (std::abs(p->getValue() - norm) > 1e-7f) { p->beginChangeGesture(); p->setValueNotifyingHost(norm); p->endChangeGesture(); }
    }
    {
        std::lock_guard<std::mutex> lock(recallLock);
        if (x) {
            pending.scenes = x->scenes;
            if (x->scenes)
                for (int k = 0; k < GlobalMorph::kScenes; ++k) {
                    pending.valid[k] = x->sceneValid[k];
                    for (int i = 0; i < core.engineParamCount(); ++i) {
                        const std::string key = paramKey(core.engineOfParam(i), core.engineParam(i).name);
                        auto it = x->sceneValues[k].find(key);
                        pending.values[k][i] = it != x->sceneValues[k].end() ? it->second : core.engineParam(i).defV;
                    }
                }
            pending.seeds = x->seeds; pending.engineMask = x->engineMask; pending.restartMath = x->restartMath;
            for (int e = 0; e < 3; ++e) pending.seedValues[e] = x->seedValues[e];
            pending.cells = x->cells; std::memcpy(pending.cellValues, x->cellValues, 256);
        }
    }
    recallCommitted.store(id, std::memory_order_release);
    if (!isTimerRunning()) { /* no audio running yet (e.g. before prepareToPlay): applied at the first block */ }
}
void MatterAudioProcessor::fillScenes(Preset& p) const {
    for (int k = 0; k < GlobalMorph::kScenes; ++k) {
        p.sceneValid[k] = core.morph.hasScene(k);
        p.scenes[(size_t) k].clear();
        if (!p.sceneValid[k]) continue;
        const float* v = core.morph.sceneValues(k);
        for (int i = 0; i < core.engineParamCount(); ++i) p.scenes[(size_t) k][paramKey(core.engineOfParam(i), core.engineParam(i).name)] = v[i];
    }
}
void MatterAudioProcessor::fillInitialConditions(Preset& p) const {
    p.hasSeeds = true;
    for (int e = 0; e < 3; ++e) p.seeds[e] = core.engineSeed(e);
    p.cells.resize(256);
    for (int i = 0; i < 256; ++i) p.cells[(size_t) i] = (char) ('0' + std::min<int>(4, core.organismE.ca.cells[(size_t) i]));
}

void MatterAudioProcessor::publishVisualState() {
    VisualState s;
    for (int e = 0; e < 3; ++e) {
        s.level[e] = levelHold[e]; levelHold[e] = 0;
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
        s.scopeX[i] = core.entropyE.scopeX[k]; s.scopeY[i] = core.entropyE.scopeY[k]; s.scopeZ[i] = core.entropyE.scopeZ[k];
    }
    {   // VISUALIZER page
        auto& mv = core.matterE.viz;
        for (int k = 0; k < kModes; ++k) { s.modeEnergy[k] = mv.energy[k]; s.mFlow[k] = mv.flow[k]; s.mNominal[k] = mv.nominal[k]; s.mFreq[k] = mv.freq[k]; }
        s.mTension = mv.tension; s.mTheta = mv.theta; s.mExcite = mv.excitePeak; mv.excitePeak = 0; s.mExType = mv.exType; s.mVoices = mv.voices;
        s.mMorph = core.matterE.morph; s.mDeform = core.matterE.deform; s.mMatA = (int) core.matterE.materialA; s.mMatB = (int) core.matterE.materialB;
        auto& ov = core.organismE.viz;
        for (int i = 0; i < 64; ++i) { s.oEvX[i] = ov.ev[i].x; s.oEvY[i] = ov.ev[i].y; s.oEvCat[i] = ov.ev[i].cat; s.oEvSrc[i] = ov.ev[i].source; }
        s.oEvWrite = ov.write; s.oShift = ov.shift;
        for (int c = 0; c < 4; ++c) s.oCat[c] = core.organismE.categoryCount[c];
        auto& ev = core.entropyE.viz;
        for (int k = 0; k < 3; ++k) { s.ePhase[k] = ev.phase[k]; s.eOut[k] = ev.out[k]; s.eRatio[k] = ev.ratio[k]; }
        s.ePm = ev.pm; s.eFbAmt = ev.fbAmt; s.eFbPeak = ev.fbPeak; ev.fbPeak = 0; s.eRho = ev.rho; s.eR = ev.r; s.eW[0] = ev.w1; s.eW[1] = ev.w2; s.eNOsc = ev.nOsc;
        for (int e = 0; e < 3; ++e) s.engineEvents[e] = core.engineEvents[e];
        s.audioTime = (double) core.sampleClock() / sr;
        auto& fxp = core.effects;
        const float on[7] = {fxp.filterOn, fxp.satOn, fxp.distOn, fxp.grainOn, fxp.delayOn, fxp.reverbOn, fxp.stereoOn};
        for (int k = 0; k < 7; ++k) s.fxOn[k] = on[k] >= 0.5f;
        s.fxIn = fxp.meterIn; s.fxOut = fxp.meterOut; fxp.meterIn = fxp.meterOut = 0;
        s.fxSatGain = fxp.satGain; s.fxDistGain = fxp.distGain; s.fxGrains = fxp.activeGrains; s.fxProtections = fxp.protections;
        s.limGain = core.limiterMinGain; core.limiterMinGain = 1.0f;
        s.gmDepth = core.globalMath.depth; s.bhDepth = core.behaviour.on >= 0.5f ? core.behaviour.depth : 0.0f;
    }
    s.masterPeak[0] = s.masterPeak[1] = outPeak;
    for (int e = 0; e < 3; ++e) s.modOut[e] = core.slots[e].engine->io.modOut;
    for (int r = 0; r < kNumRoutes; ++r) {
        s.routeMod[r] = core.interaction.lastModValue[r];
        s.routeEvents[r] = core.interaction.eventsRouted[r];
        s.audioSafety[r] = core.interaction.audio[r].on >= 0.5f ? core.interaction.audio[r].safety : -1.0f;
    }
    for (int k = 0; k < GlobalMorph::kScenes; ++k) s.sceneValid[k] = core.morph.hasScene(k);
    s.morphPosition = core.morph.position; s.morphAmount = core.morph.amount;
    auto& gm = core.globalMath;
    s.gmAlgo = (int) gm.algorithm; s.gmFrozen = gm.freeze >= 0.5f; s.gmR = clampf(2.9f + 1.1f * gm.complexity, 2.5f, 4.0f);
    for (int c = 0; c < 3; ++c) {
        s.gmOut[c] = gm.out[c]; s.gmEvents[c] = gm.totalEvents[c];
        for (int i = 0; i < GlobalMathematics::kHist; ++i) s.gmHist[c][i] = gm.hist[c][(gm.histWrite + i) % GlobalMathematics::kHist];
    }
    for (int i = 0; i < GlobalMathematics::kHist; ++i) { s.gmTrailX[i] = gm.trailX[(gm.trailWrite() + i) % GlobalMathematics::kHist]; s.gmTrailZ[i] = gm.trailZ[(gm.trailWrite() + i) % GlobalMathematics::kHist]; }
    for (int i = 0; i < 64; ++i) s.gmIter[i] = gm.iterates[(gm.iterWrite + i) % 64];
    std::memcpy(s.gmGrid, gm.grid, sizeof s.gmGrid);
    auto& bh = core.behaviour;
    s.bhType = (int) bh.type; s.bhOn = bh.on >= 0.5f; s.bhPhase = bh.phase; s.bhTriggers = bh.triggerCount; s.bhPeriods = bh.periods;
    for (int e = 0; e < 3; ++e) {
        s.bhTarget[e] = bh.target[e] >= 0.5f;
        for (int i = 0; i < Behaviour::kHist; ++i) s.bhHist[e][i] = bh.hist[e][(bh.histWrite + i) % Behaviour::kHist];
    }
    // STATE RECORDING
    s.recState = recorder.currentState(); s.recSeconds = (float) recorder.recordedSeconds(); s.playSeconds = (float) recorder.playbackSeconds();
    s.recLoop = recorder.isLooping(); s.recFreeze = core.freezeAll; s.recMode = (int) recorder.playMode(); s.recScope = (int) recorder.recording().scope;
    for (int k = 0; k < StateRecorder::kCaptureSlots; ++k) s.recCaptured[k] = recorder.captured(k);
    visual.publish(s);
}

void MatterAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    state.setProperty("formatVersion", 2, nullptr);
    state.setProperty("presetName", presets->presetName(), nullptr);
    // Global Morph scenes: stored by parameter id so they survive future parameter additions
    juce::ValueTree scenes("MorphScenes");
    for (int k = 0; k < GlobalMorph::kScenes; ++k) {
        if (!core.morph.hasScene(k)) continue;
        juce::ValueTree sc("Scene"); sc.setProperty("index", k, nullptr);
        const float* v = core.morph.sceneValues(k);
        for (int i = 0; i < core.engineParamCount(); ++i) {
            const int e = i < core.matterE.params.count ? 0 : i < core.matterE.params.count + core.organismE.params.count ? 1 : 2;
            sc.setProperty(paramId(e, core.engineParam(i).name), v[i], nullptr);
        }
        scenes.appendChild(sc, nullptr);
    }
    state.removeChild(state.getChildWithName("MorphScenes"), nullptr);
    state.appendChild(scenes, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void MatterAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType())) {
            auto tree = juce::ValueTree::fromXml(*xml);
            auto scenes = tree.getChildWithName("MorphScenes");
            SceneTransfer t;
            t.count = core.engineParamCount();
            for (int k = 0; k < scenes.getNumChildren(); ++k) {
                auto sc = scenes.getChild(k);
                const int idx = sc.getProperty("index", -1);
                if (idx < 0 || idx >= GlobalMorph::kScenes) continue;
                for (int i = 0; i < t.count; ++i) {
                    const int e = i < core.matterE.params.count ? 0 : i < core.matterE.params.count + core.organismE.params.count ? 1 : 2;
                    t.values[idx][i] = (float) sc.getProperty(paramId(e, core.engineParam(i).name), core.engineParam(i).defV);
                }
                t.valid[idx] = true;
            }
            tree.removeChild(scenes, nullptr);
            presets->setPresetName(tree.getProperty("presetName", "Init").toString());
            apvts.replaceState(tree);
            pendingScenes = t;            // hosts restore state before (or between) process calls
            scenesPending.store(true);
        }
}

juce::AudioProcessorEditor* MatterAudioProcessor::createEditor() { return new MatterAudioProcessorEditor(*this); }

} // namespace matter

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new matter::MatterAudioProcessor(); }
