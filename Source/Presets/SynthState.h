// MATTER — read / write a complete parameter state of the DSP core by parameter key (tests,
// offline tools). The plug-in does the same through its host parameters.
#pragma once
#include "ParamRegistry.h"
#include <functional>

namespace matter {

inline void forEachSynthParam(MatterSynth& s, const std::function<void(const std::string&, float*)>& f) {
    auto walk = [&](int g, auto& list) { for (int i = 0; i < list.count; ++i) f(paramKey(g, list.items[(size_t) i].name), list.items[(size_t) i].value); };
    walk(G_MATTER, s.matterE.params); walk(G_ORGANISM, s.organismE.params); walk(G_ENTROPY, s.entropyE.params);
    walk(G_INTERACTION, s.interaction.params); walk(G_MORPH, s.morph.params); walk(G_MATH, s.globalMath.params); walk(G_BEHAVIOUR, s.behaviour.params); walk(G_FX, s.effects.params);
}
inline void applyValuesToSynth(MatterSynth& s, const Values& v) {
    forEachSynthParam(s, [&](const std::string& k, float* p) { auto it = v.find(k); if (it != v.end()) *p = it->second; });
    for (int e = 0; e < 3; ++e) {
        const std::string k = groupKey(e);
        auto get = [&](const char* n, float d) { auto it = v.find(k + n); return it == v.end() ? d : it->second; };
        s.setEnabled(e, get("_on", 1) >= 0.5f);
        s.slots[(size_t) e].volume = get("_volume", 1); s.slots[(size_t) e].pan = get("_pan", 0.5f); s.slots[(size_t) e].mute = get("_mute", 0) >= 0.5f;
    }
}
inline Values readValuesFromSynth(MatterSynth& s) {
    Values v;
    forEachSynthParam(s, [&](const std::string& k, float* p) { v[k] = *p; });
    for (int e = 0; e < 3; ++e) {
        const std::string k = groupKey(e);
        v[k + "_on"] = s.slots[(size_t) e].enabled ? 1.0f : 0.0f; v[k + "_volume"] = s.slots[(size_t) e].volume;
        v[k + "_pan"] = s.slots[(size_t) e].pan; v[k + "_mute"] = s.slots[(size_t) e].mute ? 1.0f : 0.0f;
    }
    return v;
}

} // namespace matter
