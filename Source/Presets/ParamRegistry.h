// MATTER — parameter registry shared by presets, the Random State / Mutation system and the
// plug-in wrapper. Every parameter has one stable text key (the same string the plug-in uses as
// its host parameter ID), so presets survive the addition of parameters and stay readable.
#pragma once
#include "../Core/MatterSynth.h"
#include <map>
#include <string>
#include <vector>
#include <cctype>

namespace matter {

// groups: 0 MATTER, 1 ORGANISM, 2 ENTROPY, 3 INTERACTION, 4 MORPH, 5 MATHEMATICS, 6 BEHAVIOUR, 7 OUTPUT
enum ParamGroup { G_MATTER = 0, G_ORGANISM, G_ENTROPY, G_INTERACTION, G_MORPH, G_MATH, G_BEHAVIOUR, G_OUTPUT, G_FX, kNumGroups };
inline const char* groupKey(int g) { static const char* k[] = {"matter", "organism", "entropy", "interaction", "morph", "math", "behaviour", "output", "fx"}; return k[g]; }
inline const char* groupTitle(int g) { static const char* k[] = {"MATTER", "ORGANISM", "ENTROPY", "INTERACTION", "MORPH", "MATHEMATICS", "BEHAVIOUR", "OUTPUT", "EFFECTS"}; return k[g]; }

// "<group>_<name>" lower case, every non-alphanumeric run -> one '_', no trailing '_'
inline std::string paramKey(int group, const char* name) {
    std::string s = std::string(groupKey(group)) + "_";
    for (const char* p = name; *p; ++p) {
        const unsigned char c = (unsigned char) *p;
        s += std::isalnum(c) ? (char) std::tolower(c) : '_';
    }
    std::string out; out.reserve(s.size());
    for (char c : s) if (!(c == '_' && !out.empty() && out.back() == '_')) out += c;
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out;
}

struct ParamDesc {
    std::string key;
    int group = 0;
    float minV = 0, maxV = 1, defV = 0;
    bool discrete = false;
    std::string name;
};

using Values = std::map<std::string, float>;

// All parameters of the instrument: engine and global parameters from the DSP registries, plus
// the per-engine output section (on / volume / pan / mute) that the plug-in owns.
inline std::vector<ParamDesc> describeParameters(const MatterSynth& s) {
    std::vector<ParamDesc> d;
    auto add = [&](int g, const auto& list) {
        for (int i = 0; i < list.count; ++i) {
            const auto& p = list.items[(size_t) i];
            d.push_back({paramKey(g, p.name), g, p.minV, p.maxV, p.defV, p.discrete, p.name});
        }
    };
    add(G_MATTER, s.matterE.params); add(G_ORGANISM, s.organismE.params); add(G_ENTROPY, s.entropyE.params);
    add(G_INTERACTION, s.interaction.params); add(G_MORPH, s.morph.params); add(G_MATH, s.globalMath.params); add(G_BEHAVIOUR, s.behaviour.params); add(G_FX, s.effects.params);
    for (int e = 0; e < 3; ++e) {
        const std::string k = groupKey(e);
        d.push_back({k + "_on", G_OUTPUT, 0, 1, 1, true, "on"});
        d.push_back({k + "_volume", G_OUTPUT, 0, 1.5f, 1, false, "volume"});
        d.push_back({k + "_pan", G_OUTPUT, 0, 1, 0.5f, false, "pan"});
        d.push_back({k + "_mute", G_OUTPUT, 0, 1, 0, true, "mute"});
    }
    return d;
}

inline Values defaultValues(const std::vector<ParamDesc>& d) { Values v; for (const auto& p : d) v[p.key] = p.defV; return v; }

// which engine an output-section key belongs to (-1: none)
inline int outputEngine(const std::string& key) {
    for (int e = 0; e < 3; ++e) if (key.rfind(std::string(groupKey(e)) + "_", 0) == 0) return e;
    return -1;
}

} // namespace matter
