// MATTER — presets (specification section 11).
//
// A GLOBAL preset holds every parameter (three engines, on/off, volumes and pans, Global
// Mathematics, Interaction Matrix with modulation / event / audio routing, Behaviour, Global
// Morph with its scenes) plus the relevant random seeds and generative initial conditions (the
// engines' seeds and ORGANISM's starting cell pattern). An ENGINE preset holds one engine's
// parameters and, for ORGANISM, its starting pattern. RANDOM STATE presets are global presets that
// also remember the seed and scope they were generated from, so they can be regenerated.
//
// File format: UTF-8 text, one item per line — readable, diff-able, and tolerant: unknown keys are
// ignored and missing keys keep their default, so presets survive future parameters.
#pragma once
#include "ParamRegistry.h"
#include <array>
#include <sstream>
#include <fstream>
#include <iomanip>
#include <cstring>

namespace matter {

enum PresetKind { PK_GLOBAL = -1, PK_MATTER = 0, PK_ORGANISM = 1, PK_ENTROPY = 2 };
inline const char* presetKindName(int k) { return k < 0 ? "GLOBAL" : groupTitle(k); }

struct Preset {
    std::string name = "Init", category = "", author = "", comment = "";
    int kind = PK_GLOBAL;
    bool factory = false;
    Values values;                                       // by parameter key
    // Global Morph scenes (global presets): per scene the engine-parameter values by key
    bool sceneValid[GlobalMorph::kScenes] {};
    std::array<Values, GlobalMorph::kScenes> scenes;
    // seeds and initial conditions
    bool hasSeeds = false; uint64_t seeds[3] {};
    std::string cells;                                   // 256 chars '0'..'4' (ORGANISM start pattern), empty = none
    // random-state origin
    uint64_t randomSeed = 0; std::string randomScope;    // e.g. "matter organism entropy interaction math behaviour"

    // keys belonging to this preset kind
    static bool keyBelongs(const ParamDesc& p, int kind) {
        if (kind == PK_GLOBAL) return true;
        return p.group == kind;
    }
};

// ---- text serialisation --------------------------------------------------------------------
inline std::string escapeLine(const std::string& s) { std::string o; for (char c : s) o += (c == '\n' || c == '\r') ? ' ' : c; return o; }

inline std::string serialise(const Preset& p) {
    std::ostringstream o;
    o << "MATTER-PRESET 1\n";
    o << "name=" << escapeLine(p.name) << "\n" << "kind=" << (p.kind < 0 ? "global" : groupKey(p.kind)) << "\n";
    if (!p.category.empty()) o << "category=" << escapeLine(p.category) << "\n";
    if (!p.author.empty()) o << "author=" << escapeLine(p.author) << "\n";
    if (!p.comment.empty()) o << "comment=" << escapeLine(p.comment) << "\n";
    if (p.hasSeeds) o << "seeds=" << p.seeds[0] << " " << p.seeds[1] << " " << p.seeds[2] << "\n";
    if (!p.cells.empty()) o << "cells=" << p.cells << "\n";
    if (p.randomSeed) o << "random=" << p.randomSeed << " " << p.randomScope << "\n";
    o << std::setprecision(9);
    for (const auto& [k, v] : p.values) o << "p " << k << " " << v << "\n";
    for (int s = 0; s < GlobalMorph::kScenes; ++s)
        if (p.sceneValid[s]) for (const auto& [k, v] : p.scenes[(size_t) s]) o << "scene " << s << " " << k << " " << v << "\n";
    return o.str();
}

inline bool deserialise(const std::string& text, Preset& p, std::string* error = nullptr) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line.rfind("MATTER-PRESET", 0) != 0) { if (error) *error = "not a MATTER preset"; return false; }
    p = Preset {};
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        auto kv = [&](const char* k) -> const char* { const size_t n = std::strlen(k); return line.compare(0, n, k) == 0 && line.size() > n && line[n] == '=' ? line.c_str() + n + 1 : nullptr; };
        if (const char* v = kv("name")) p.name = v;
        else if (const char* v2 = kv("kind")) { const std::string k = v2; p.kind = PK_GLOBAL; for (int e = 0; e < 3; ++e) if (k == groupKey(e)) p.kind = e; }
        else if (const char* v3 = kv("category")) p.category = v3;
        else if (const char* v4 = kv("author")) p.author = v4;
        else if (const char* v5 = kv("comment")) p.comment = v5;
        else if (const char* v6 = kv("seeds")) { std::istringstream s(v6); p.hasSeeds = (bool) (s >> p.seeds[0] >> p.seeds[1] >> p.seeds[2]); }
        else if (const char* v7 = kv("cells")) { p.cells = v7; if (p.cells.size() != 256) p.cells.clear(); }
        else if (const char* v8 = kv("random")) { std::istringstream s(v8); s >> p.randomSeed; std::getline(s, p.randomScope); if (!p.randomScope.empty() && p.randomScope[0] == ' ') p.randomScope.erase(0, 1); }
        else if (line.rfind("p ", 0) == 0) { std::istringstream s(line.substr(2)); std::string k; float v; if (s >> k >> v && std::isfinite(v)) p.values[k] = v; }
        else if (line.rfind("scene ", 0) == 0) {
            std::istringstream s(line.substr(6)); int idx; std::string k; float v;
            if (s >> idx >> k >> v && idx >= 0 && idx < GlobalMorph::kScenes && std::isfinite(v)) { p.scenes[(size_t) idx][k] = v; p.sceneValid[idx] = true; }
        }
    }
    return true;
}

inline bool savePresetFile(const Preset& p, const std::string& path) { std::ofstream f(path, std::ios::binary); f << serialise(p); return (bool) f; }
inline bool loadPresetFile(const std::string& path, Preset& p, std::string* error = nullptr) {
    std::ifstream f(path, std::ios::binary); if (!f) { if (error) *error = "cannot open"; return false; }
    std::stringstream b; b << f.rdbuf(); return deserialise(b.str(), p, error);
}

// Merge a preset over a full state: only keys of the preset's kind that the instrument knows;
// a global preset first resets everything it does not mention to the default (so an old preset
// recalls the same sound after new parameters were added).
inline Values applyPresetValues(const Preset& p, const Values& current, const std::vector<ParamDesc>& desc) {
    Values v = current;
    for (const auto& d : desc) {
        if (!Preset::keyBelongs(d, p.kind)) continue;
        auto it = p.values.find(d.key);
        float x = it != p.values.end() ? it->second : d.defV;
        x = clampf(x, d.minV, d.maxV);
        v[d.key] = d.discrete ? std::round(x) : x;
    }
    return v;
}
inline Values presetValuesFromState(const Values& state, const std::vector<ParamDesc>& desc, int kind) {
    Values v;
    for (const auto& d : desc) if (Preset::keyBelongs(d, kind)) { auto it = state.find(d.key); v[d.key] = it != state.end() ? it->second : d.defV; }
    return v;
}

// ---- A/B, history and capture slots ----------------------------------------------------------
// Mutation History: every RANDOM / MUTATE / preset recall / RESET / RECALL step is kept with a label
// and the seed that produced it; undo and redo walk the list; a new step after an undo cuts the
// redo branch (like an editor). Capacity 64 steps.
class StateHistory {
public:
    struct Entry { std::string label; Values values; uint64_t seed = 0; };
    void push(const std::string& label, const Values& v, uint64_t seed = 0) {
        if (cursor + 1 < (int) entries.size()) entries.resize((size_t) cursor + 1);
        entries.push_back({label, v, seed});
        if (entries.size() > kCapacity) entries.erase(entries.begin());
        cursor = (int) entries.size() - 1;
    }
    bool canUndo() const { return cursor > 0; }
    bool canRedo() const { return cursor + 1 < (int) entries.size(); }
    const Entry* undo() { if (!canUndo()) return nullptr; return &entries[(size_t) --cursor]; }
    const Entry* redo() { if (!canRedo()) return nullptr; return &entries[(size_t) ++cursor]; }
    const Entry* jump(int i) { if (i < 0 || i >= (int) entries.size()) return nullptr; cursor = i; return &entries[(size_t) i]; }
    const std::vector<Entry>& list() const { return entries; }
    int position() const { return cursor; }
    void clear() { entries.clear(); cursor = -1; }
    static constexpr size_t kCapacity = 64;
private:
    std::vector<Entry> entries; int cursor = -1;
};

} // namespace matter
