// MATTER — preset library, A/B comparison, Random State / Mutation, capture slots and history
// (message thread). All recalls go through MatterAudioProcessor::recallState (glitch-free).
#pragma once
#include "PluginProcessor.h"

namespace matter {

class PresetManager : public juce::ChangeBroadcaster {
public:
    struct Entry { Preset preset; juce::File file; };   // file empty = factory
    enum Source { SRC_ALL = 0, SRC_FACTORY, SRC_USER };

    explicit PresetManager(MatterAudioProcessor& p) : proc(p), gen(p.registry()) {
        root = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("MATTER").getChildFile("Presets");
        rescan();
        currentName = "Init";
        slots[0] = slots[1] = defaultValues(proc.registry());
    }

    // ---------------------------------------------------------------- library
    void setRoot(const juce::File& dir) { root = dir; rescan(); }
    juce::File folderFor(int kind) const { return root.getChildFile(juce::String(presetKindName(kind)).toLowerCase()); }
    void rescan() {
        entries.clear();
        for (auto& p : factoryPresets()) entries.push_back({p, {}});
        for (int kind = PK_GLOBAL; kind <= PK_ENTROPY; ++kind) {
            auto dir = folderFor(kind);
            if (!dir.isDirectory()) continue;
            auto files = dir.findChildFiles(juce::File::findFiles, false, "*.matterpreset");
            files.sort();
            for (auto& f : files) {
                Preset p;
                if (!deserialise(f.loadFileAsString().toStdString(), p)) continue;
                p.factory = false; p.kind = kind; if (p.name.empty()) p.name = f.getFileNameWithoutExtension().toStdString();
                entries.push_back({p, f});
            }
        }
        sendChangeMessage();
    }
    const std::vector<Entry>& all() const { return entries; }
    std::vector<int> filtered(int kind, int source) const {
        std::vector<int> r;
        for (int i = 0; i < (int) entries.size(); ++i) {
            const auto& e = entries[(size_t) i];
            if (e.preset.kind != kind) continue;
            if (source == SRC_FACTORY && !e.preset.factory) continue;
            if (source == SRC_USER && e.preset.factory) continue;
            r.push_back(i);
        }
        return r;
    }

    bool load(int index) {
        if (index < 0 || index >= (int) entries.size()) return false;
        const Preset& p = entries[(size_t) index].preset;
        const Values v = applyPresetValues(p, proc.captureValues(), proc.registry());
        MatterAudioProcessor::RecallExtras x;
        if (p.kind == PK_GLOBAL) {
            x.scenes = true;
            for (int k = 0; k < GlobalMorph::kScenes; ++k) { x.sceneValid[k] = p.sceneValid[k]; x.sceneValues[k] = p.scenes[(size_t) k]; }
            x.restartMath = true;
        }
        if (p.hasSeeds) {
            x.seeds = true; x.engineMask = p.kind == PK_GLOBAL ? 7u : (1u << p.kind);
            for (int e = 0; e < 3; ++e) x.seedValues[e] = p.seeds[e];
            if (p.kind != PK_GLOBAL) { const auto cur = currentSeeds(); for (int e = 0; e < 3; ++e) if (e != p.kind) x.seedValues[e] = cur[(size_t) e]; }
        }
        if (p.cells.size() == 256 && (p.kind == PK_GLOBAL || p.kind == PK_ORGANISM)) {
            x.cells = true; for (int i = 0; i < 256; ++i) x.cellValues[i] = (uint8_t) juce::jlimit(0, 4, p.cells[(size_t) i] - '0');
            if (!x.seeds) { x.seeds = true; x.engineMask = 2u; const auto cur = currentSeeds(); for (int e = 0; e < 3; ++e) x.seedValues[e] = cur[(size_t) e]; }
        }
        proc.recallState(v, &x);
        if (p.kind == PK_GLOBAL) { currentName = p.name; currentIndex = index; }
        else engineName[p.kind] = p.name;
        lastLoaded = index;
        history.push("PRESET  " + p.name, v);
        sendChangeMessage();
        return true;
    }
    // next / previous global preset (preset strip)
    void step(int dir) {
        const auto list = filtered(PK_GLOBAL, SRC_ALL);
        if (list.empty()) return;
        int pos = 0; for (int i = 0; i < (int) list.size(); ++i) if (list[(size_t) i] == currentIndex) pos = i;
        load(list[(size_t) ((pos + dir + (int) list.size()) % (int) list.size())]);
    }

    // Saves the current state as a preset of the given kind; a global preset also stores the
    // Morph scenes, the engines' seeds and ORGANISM's current pattern (initial condition). A state
    // produced by RANDOM STATE keeps its seed and scope (RANDOM STATE preset).
    bool save(const juce::String& name, const juce::String& category, int kind, juce::String& error, bool overwrite = false) {
        const auto clean = juce::File::createLegalFileName(name.trim());
        if (clean.isEmpty()) { error = "ENTER A NAME"; return false; }
        auto dir = folderFor(kind);
        if (!dir.createDirectory()) { error = "CANNOT CREATE " + dir.getFullPathName(); return false; }
        auto file = dir.getChildFile(clean + ".matterpreset");
        if (file.existsAsFile() && !overwrite) { error = "EXISTS: " + clean; return false; }
        Preset p; p.name = name.trim().toStdString(); p.category = category.trim().toStdString(); p.kind = kind; p.author = "user";
        p.values = presetValuesFromState(proc.captureValues(), proc.registry(), kind);
        if (kind == PK_GLOBAL) { proc.fillScenes(p); proc.fillInitialConditions(p); }
        else if (kind == PK_ORGANISM) { proc.fillInitialConditions(p); p.hasSeeds = false; }
        if (randomOrigin != 0 && kind == PK_GLOBAL) { p.randomSeed = randomOrigin; p.randomScope = scopeText().toStdString(); if (p.category.empty()) p.category = "Random"; }
        if (!savePresetFile(p, file.getFullPathName().toStdString())) { error = "WRITE FAILED"; return false; }
        rescan();
        for (int i = 0; i < (int) entries.size(); ++i) if (entries[(size_t) i].file == file) { lastLoaded = i; if (kind == PK_GLOBAL) { currentIndex = i; currentName = p.name; } }
        sendChangeMessage();
        return true;
    }
    bool rename(int index, const juce::String& newName, juce::String& error) {
        if (index < 0 || index >= (int) entries.size() || entries[(size_t) index].preset.factory) { error = "FACTORY PRESETS ARE READ-ONLY"; return false; }
        const auto clean = juce::File::createLegalFileName(newName.trim());
        if (clean.isEmpty()) { error = "ENTER A NAME"; return false; }
        auto old = entries[(size_t) index].file;
        auto target = old.getSiblingFile(clean + ".matterpreset");
        if (target.existsAsFile() && target != old) { error = "EXISTS: " + clean; return false; }
        Preset p = entries[(size_t) index].preset; p.name = newName.trim().toStdString();
        if (!savePresetFile(p, target.getFullPathName().toStdString())) { error = "WRITE FAILED"; return false; }
        if (target != old) old.deleteFile();
        if (currentIndex == index) currentName = p.name;
        rescan();
        return true;
    }
    bool remove(int index, juce::String& error) {
        if (index < 0 || index >= (int) entries.size() || entries[(size_t) index].preset.factory) { error = "FACTORY PRESETS ARE READ-ONLY"; return false; }
        if (!entries[(size_t) index].file.deleteFile()) { error = "DELETE FAILED"; return false; }
        if (currentIndex == index) currentIndex = -1;
        rescan();
        return true;
    }
    juce::String presetName() const { return currentName; }
    void setPresetName(const juce::String& n) { currentName = n; sendChangeMessage(); }
    int currentGlobal() const { return currentIndex; }
    int lastLoadedIndex() const { return lastLoaded; }

    // ---------------------------------------------------------------- A / B
    int activeSlot() const { return ab; }
    void selectSlot(int s) {
        if (s == ab) return;
        slots[ab] = proc.captureValues(); slotName[ab] = currentName;
        ab = s;
        proc.recallState(slots[ab]); currentName = slotName[ab];
        sendChangeMessage();
    }
    void copyActiveToOther() { slots[1 - ab] = proc.captureValues(); slotName[1 - ab] = currentName; sendChangeMessage(); }

    // ---------------------------------------------------------------- Random State / Mutation
    GenScope scope;               // scope.group[g] == false  <=>  system FROZEN (excluded)
    float intensity = 0.3f;
    uint64_t lastSeed = 0;
    bool useTypedSeed = false; uint64_t typedSeed = 1;
    void randomState() {
        const uint64_t seed = nextSeed();
        const Values v = gen.randomState(proc.captureValues(), scope, seed);
        proc.recallState(v); randomOrigin = seed;
        currentName = "Random " + juce::String((juce::int64) seed);
        history.push(("RANDOM  #" + juce::String((juce::int64) seed)).toStdString(), v, seed);
        sendChangeMessage();
    }
    void mutate() {
        const uint64_t seed = nextSeed();
        const Values v = gen.mutate(proc.captureValues(), scope, intensity, seed);
        proc.recallState(v);
        if (!currentName.endsWith("*")) currentName << " *";
        history.push(("MUTATE " + juce::String((int) std::lround(intensity * 100)) + "%  #" + juce::String((juce::int64) seed)).toStdString(), v, seed);
        sendChangeMessage();
    }
    void reset() {   // the systems that are not frozen go back to their defaults
        Values v = proc.captureValues();
        for (const auto& d : proc.registry()) if (scope.group[d.group] && d.group != G_OUTPUT && d.group != G_MORPH) v[d.key] = d.defV;
        proc.recallState(v); randomOrigin = 0; currentName = "Init";
        history.push("RESET", v);
        sendChangeMessage();
    }
    static constexpr int kCaptureSlots = 4;
    bool captured(int i) const { return i >= 0 && i < kCaptureSlots && capValid[i]; }
    void capture(int i) { if (i < 0 || i >= kCaptureSlots) return; capSlot[i] = proc.captureValues(); capValid[i] = true; capName[i] = currentName; sendChangeMessage(); }
    void recall(int i) {
        if (!captured(i)) return;
        proc.recallState(capSlot[i]); currentName = capName[i];
        history.push(("RECALL " + juce::String(i + 1)).toStdString(), capSlot[i]);
        sendChangeMessage();
    }
    StateHistory history;
    void undo() { if (auto* e = history.undo()) { proc.recallState(e->values); sendChangeMessage(); } }
    void redo() { if (auto* e = history.redo()) { proc.recallState(e->values); sendChangeMessage(); } }
    void jump(int i) { if (auto* e = history.jump(i)) { proc.recallState(e->values); sendChangeMessage(); } }
    void noteEdited() { randomOrigin = 0; }

    juce::String scopeText() const {
        juce::String s; for (int g = 0; g < kNumGroups; ++g) if (scope.group[g]) s << (s.isEmpty() ? "" : " ") << groupKey(g);
        return s;
    }

private:
    MatterAudioProcessor& proc;
    StateGenerator gen;
    juce::File root;
    std::vector<Entry> entries;
    juce::String currentName; int currentIndex = 0, lastLoaded = -1;
    juce::String engineName[3];
    Values slots[2]; juce::String slotName[2] {"Init", "Init"}; int ab = 0;
    Values capSlot[kCaptureSlots]; bool capValid[kCaptureSlots] {}; juce::String capName[kCaptureSlots];
    uint64_t randomOrigin = 0, seedCounter = (uint64_t) juce::Time::currentTimeMillis();
    uint64_t nextSeed() {
        if (useTypedSeed) { lastSeed = typedSeed; useTypedSeed = false; return lastSeed; }
        seedCounter = seedCounter * 6364136223846793005ull + 1442695040888963407ull;
        lastSeed = 1 + (seedCounter >> 33) % 999999999ull;
        return lastSeed;
    }
    std::array<uint64_t, 3> currentSeeds() const { return {proc.synthConst().engineSeed(0), proc.synthConst().engineSeed(1), proc.synthConst().engineSeed(2)}; }
};

} // namespace matter
