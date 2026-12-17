// MATTER — RANDOM STATE / MUTATION system (specification section 12).
//
// Not independent per-parameter randomisation: every parameter has a musical rule (its useful
// range, a distribution shaped towards the musical centre, its sensitivity) and the generator
// enforces relationships between parameters afterwards, e.g.
//   MATTER    excitation-specific controls are only drawn for the chosen excitation; release follows
//             damping; strong deformation and inverted modes only in EXPERIMENTAL mode; morph only
//             between two different materials
//   ORGANISM  growth x density keeps the automaton alive but not saturated; the explosive Seeds rule
//             gets a low density; mutation stays low when the rule is already chaotic
//   ENTROPY   chaos + feedback + turbulence limited (no harsh runaway); release >= attack
//   INTERACTION a few routes at a time, at most three event routes (loops fade by design, but a
//             full event matrix is noise), audio routes rare and quiet
//   MATHEMATICS / BEHAVIOUR depth and influence moderate; at least one Behaviour target
// The output section (volumes, pans, mutes), Global Morph scenes and the performance mode of
// ORGANISM (GENERATIVE / PLAY) are never changed: they belong to the player.
//
// Everything is derived from a 64-bit seed: the same seed and starting state give the same result.
#pragma once
#include "ParamRegistry.h"
#include <functional>
#include <cmath>
#include <algorithm>

namespace matter {

struct GenScope {
    bool group[kNumGroups] {true, true, true, true, false, true, true, false, false};   // morph, output, effects off
    bool any() const { for (bool b : group) if (b) return true; return false; }
};

class StateGenerator {
public:
    explicit StateGenerator(std::vector<ParamDesc> params) : desc(std::move(params)) { buildRules(); }

    const std::vector<ParamDesc>& params() const { return desc; }

    // A new configuration for every parameter in scope; parameters out of scope keep their values.
    Values randomState(const Values& current, const GenScope& scope, uint64_t seed) const {
        Rng rng(seed * 0x9E3779B97F4A7C15ull + 0x5EEDull);
        Values v = current;
        for (const auto& p : desc) {
            if (!scope.group[p.group]) continue;
            const auto it = rules.find(p.key);
            if (it == rules.end() || !it->second.gen) continue;   // no rule: keep (player-owned)
            v[p.key] = clampTo(p, it->second.gen(rng, v));
        }
        enforce(v, scope, rng, true);
        return v;
    }

    // Changes an existing configuration while keeping its character. intensity 0..1:
    // continuous values move by a gaussian step (sigma = intensity x sensitivity x 30 % of the
    // rule's range); discrete values switch with probability intensity x sensitivity x 0.3.
    Values mutate(const Values& current, const GenScope& scope, float intensity, uint64_t seed) const {
        Rng rng(seed * 0xD1B54A32D192ED03ull + 0x7A7Eull);
        intensity = clampf(intensity, 0.0f, 1.0f);
        Values v = current;
        for (const auto& p : desc) {
            if (!scope.group[p.group]) continue;
            const auto it = rules.find(p.key);
            if (it == rules.end() || !it->second.gen) continue;
            const Rule& r = it->second;
            const float cur = valueOr(v, p);
            if (p.discrete) {
                if (rng.uni() < intensity * r.sensitivity * 0.3f) v[p.key] = clampTo(p, r.gen(rng, v));
            } else {
                const float span = r.hi - r.lo;
                const float step = gauss(rng) * intensity * r.sensitivity * 0.3f * span;
                // stay inside the rule's musical range, unless the current value is already outside it
                const float lo = std::min(r.lo, cur), hi = std::max(r.hi, cur);
                v[p.key] = clampTo(p, clampf(cur + step, lo, hi));
            }
        }
        enforce(v, scope, rng, false);
        return v;
    }

    // Distance between two states (mean normalised difference over parameters in scope).
    double distance(const Values& a, const Values& b, const GenScope& scope) const {
        double d = 0; int n = 0;
        for (const auto& p : desc) {
            if (!scope.group[p.group] || !rules.count(p.key)) continue;
            const float range = std::max(1e-6f, p.maxV - p.minV);
            d += std::fabs(valueOr(a, p) - valueOr(b, p)) / range; ++n;
        }
        return n ? d / n : 0.0;
    }

    // The relationships every generated state satisfies (also used by the tests).
    bool satisfiesConstraints(const Values& v, std::string* why = nullptr) const {
        auto fail = [&](const char* w) { if (why) *why = w; return false; };
        auto g = [&](const char* k) { auto it = v.find(k); return it == v.end() ? 0.0f : it->second; };
        if (g("entropy_chaos") + g("entropy_feedback") + g("entropy_turbulence") > 1.6f + 1e-4f) return fail("entropy chaos+feedback+turbulence");
        if (g("entropy_env_release") + 1e-4f < g("entropy_env_attack")) return fail("entropy release < attack");
        int ev = 0; for (int r = 0; r < kNumRoutes; ++r) ev += g((std::string("interaction_") + routeKey(r) + "_event_on").c_str()) >= 0.5f;
        if (ev > 3) return fail("more than 3 event routes");
        for (int r = 0; r < kNumRoutes; ++r) if (g((std::string("interaction_") + routeKey(r) + "_audio_on").c_str()) >= 0.5f && g((std::string("interaction_") + routeKey(r) + "_audio_gain").c_str()) > 0.4f + 1e-4f) return fail("loud audio route");
        if (g("behaviour_on") >= 0.5f && g("behaviour_target_matter") + g("behaviour_target_organism") + g("behaviour_target_entropy") < 0.5f) return fail("behaviour without target");
        if (g("organism_growth") * (0.5f + g("organism_density")) < 0.3f - 1e-4f) return fail("organism starved");
        if (g("matter_mode_0_phys_1_exp") < 0.5f && g("matter_exp_invert") > 0.0f) return fail("inverted modes in physical mode");
        return true;
    }

private:
    struct Rule {
        std::function<float(Rng&, const Values&)> gen;   // musical distribution (may read already drawn values)
        float lo = 0, hi = 1;                             // musical range (mutation bounds)
        float sensitivity = 1;                            // how strongly mutation moves it
    };
    std::vector<ParamDesc> desc;
    std::map<std::string, Rule> rules;

    static float gauss(Rng& r) { float s = 0; for (int i = 0; i < 4; ++i) s += r.uni(); return (s - 2.0f) * 1.732f; }   // ~N(0,1)
    static float valueOr(const Values& v, const ParamDesc& p) { auto it = v.find(p.key); return it == v.end() ? p.defV : it->second; }
    static float clampTo(const ParamDesc& p, float x) { x = clampf(x, p.minV, p.maxV); return p.discrete ? std::round(x) : x; }
    static std::string routeKey(int r) {   // "M>O" -> "m_o"
        std::string s = routeName(r); std::string o;
        for (char c : s) o += std::isalnum((unsigned char) c) ? (char) std::tolower((unsigned char) c) : '_';
        return o;
    }
    float get(const Values& v, const std::string& k) const {
        auto it = v.find(k); if (it != v.end()) return it->second;
        for (const auto& p : desc) if (p.key == k) return p.defV;
        return 0.0f;
    }

    // ---- distributions --------------------------------------------------------------------
    static Rule uni(float lo, float hi, float sens = 1) { return {[=](Rng& r, const Values&) { return lo + (hi - lo) * r.uni(); }, lo, hi, sens}; }
    static Rule tri(float lo, float hi, float sens = 1) { return {[=](Rng& r, const Values&) { return lo + (hi - lo) * 0.5f * (r.uni() + r.uni()); }, lo, hi, sens}; }   // centre-weighted
    static Rule low(float lo, float hi, float sens = 1) { return {[=](Rng& r, const Values&) { const float u = r.uni(); return lo + (hi - lo) * u * u; }, lo, hi, sens}; }   // biased low
    static Rule choice(std::vector<float> weights, float sens = 1) {
        return {[=](Rng& r, const Values&) {
            float tot = 0; for (float w : weights) tot += w;
            float x = r.uni() * tot;
            for (size_t i = 0; i < weights.size(); ++i) { x -= weights[i]; if (x <= 0) return (float) i; }
            return (float) (weights.size() - 1);
        }, 0, (float) weights.size() - 1, sens};
    }
    static Rule flag(float p, float sens = 1) { return {[=](Rng& r, const Values&) { return r.uni() < p ? 1.0f : 0.0f; }, 0, 1, sens}; }
    static Rule fixed(float v) { return {[=](Rng&, const Values&) { return v; }, v, v, 0}; }

    void buildRules() {
        auto& R = rules;
        // ---------------- MATTER
        R["matter_material_a"] = choice({1, 1, 1, 1, 1, 0.8f, 1, 0.8f});
        R["matter_material_b"] = choice({1, 1, 1, 1, 1, 0.8f, 1, 0.8f});
        R["matter_morph"] = tri(0.0f, 1.0f, 0.8f);
        R["matter_mode_0_phys_1_exp"] = flag(0.2f, 0.5f);
        R["matter_excitation"] = choice({0.4f, 0.25f, 0.2f, 0.15f}, 0.6f);
        R["matter_damping"] = tri(0.15f, 0.85f);
        R["matter_position"] = tri(0.05f, 0.45f);
        R["matter_stretch"] = tri(0.2f, 0.8f, 0.7f);
        R["matter_deform"] = low(0.0f, 0.7f);
        R["matter_coupling"] = low(0.0f, 0.75f);
        R["matter_release"] = tri(0.2f, 0.9f);
        R["matter_impact_hardness"] = tri(0.2f, 0.95f);
        R["matter_friction_pressure"] = tri(0.25f, 0.85f);
        R["matter_friction_speed"] = tri(0.2f, 0.8f);
        R["matter_impulse_rate"] = tri(0.1f, 0.7f);
        R["matter_impulse_jitter"] = low(0.0f, 0.7f);
        R["matter_continuous_color"] = uni(0.1f, 0.9f);
        R["matter_exp_invert"] = low(0.0f, 0.8f, 0.6f);
        R["matter_pressure_target"] = choice({1, 1, 1, 1}, 0.3f);
        // ---------------- ORGANISM (mode, freeze: player-owned)
        R["organism_growth"] = tri(0.55f, 1.0f);
        R["organism_density"] = tri(0.25f, 0.85f);
        R["organism_mutation"] = low(0.0f, 0.25f);
        R["organism_energy"] = tri(0.45f, 0.95f);
        R["organism_decay"] = tri(0.1f, 0.75f);
        R["organism_interaction"] = low(0.0f, 0.7f);
        R["organism_movement"] = low(0.0f, 0.7f);
        R["organism_complexity"] = low(0.0f, 0.7f);
        R["organism_rule"] = choice({1.0f, 0.9f, 0.25f, 0.6f, 0.4f, 0.7f}, 0.5f);
        R["organism_sync_division"] = choice({0.2f, 1.0f, 1.0f, 0.3f, 0.4f, 0.2f}, 0.5f);
        R["organism_sync_swing"] = low(0.0f, 0.4f);
        R["organism_sync_humanize"] = low(0.0f, 0.4f);
        R["organism_free_rate"] = tri(0.25f, 0.8f);
        R["organism_free_irregularity"] = low(0.0f, 0.6f);
        R["organism_event_frequency"] = tri(0.15f, 0.75f);
        R["organism_event_tuningedo"] = {[](Rng& r, const Values&) { static const float e[] = {12, 12, 19, 19, 22, 24, 31, 17, 7, 5}; return e[r.below(10)]; }, 5, 31, 0.4f};
        R["organism_event_spectral"] = tri(0.15f, 0.85f);
        R["organism_event_variation"] = low(0.0f, 0.5f);
        R["organism_event_category_4_rd"] = choice({0.5f, 0.4f, 0.5f, 0.4f, 2.2f}, 0.5f);
        // ---------------- ENTROPY
        R["entropy_chaos"] = tri(0.15f, 0.95f);
        R["entropy_complexity"] = uni(0.0f, 1.0f);
        R["entropy_feedback"] = low(0.0f, 0.75f);
        R["entropy_turbulence"] = low(0.0f, 0.45f);
        R["entropy_evolution"] = tri(0.0f, 0.7f);
        R["entropy_coupling"] = tri(0.1f, 0.85f);
        R["entropy_fractal_depth"] = tri(0.0f, 0.85f);
        R["entropy_density"] = tri(0.15f, 0.85f);
        R["entropy_mono"] = flag(0.15f, 0.4f);
        R["entropy_sharedchaos"] = flag(0.25f, 0.4f);
        R["entropy_env_attack"] = low(0.0f, 0.5f);
        R["entropy_env_release"] = tri(0.1f, 0.75f);
        // ---------------- INTERACTION: on/off drawn in enforce(), values here
        for (int r = 0; r < kNumRoutes; ++r) {
            const std::string k = "interaction_" + routeKey(r) + "_";
            R[k + "mod_on"] = flag(0.3f, 0.6f);
            R[k + "mod_amount"] = tri(0.2f, 0.8f);
            R[k + "mod_polarity"] = choice({1, 0.6f, 0.8f}, 0.5f);
            R[k + "mod_response"] = choice({1, 0.6f, 0.6f, 0.3f}, 0.5f);
            R[k + "mod_smoothing"] = tri(0.15f, 0.7f);
            R[k + "mod_dest"] = choice({1, 1, 1}, 0.5f);
            R[k + "event_on"] = flag(0.3f, 0.6f);
            R[k + "event_amount"] = tri(0.3f, 1.0f);
            R[k + "audio_on"] = flag(0.1f, 0.4f);
            R[k + "audio_gain"] = low(0.08f, 0.35f);
        }
        // ---------------- MATHEMATICS (RESET / FREEZE stay off)
        R["math_algorithm"] = choice({1, 1, 1, 1, 1, 1}, 0.4f);
        R["math_iteration"] = tri(0.15f, 0.85f);
        R["math_complexity"] = uni(0.0f, 1.0f);
        R["math_evolution"] = low(0.0f, 0.7f);
        R["math_depth"] = low(0.0f, 0.6f);
        R["math_influence"] = low(0.0f, 0.5f);
        R["math_seed"] = {[](Rng& r, const Values&) { return (float) (1 + r.below(9999)); }, 1, 9999, 0.2f};
        R["math_reset"] = fixed(0); R["math_freeze"] = fixed(0);
        // ---------------- BEHAVIOUR (SYNC follows the player)
        R["behaviour_on"] = flag(0.6f, 0.5f);
        R["behaviour_type"] = choice({1, 1, 1, 1, 1, 1}, 0.5f);
        R["behaviour_rate"] = tri(0.05f, 0.65f);
        R["behaviour_division"] = choice({0.6f, 1, 1, 1, 0.8f, 0.5f, 0.2f}, 0.5f);
        R["behaviour_depth"] = tri(0.15f, 0.75f);
        R["behaviour_target_matter"] = flag(0.6f, 0.5f);
        R["behaviour_target_organism"] = flag(0.6f, 0.5f);
        R["behaviour_target_entropy"] = flag(0.6f, 0.5f);
        // MORPH / OUTPUT / organism mode, clock, freeze: no rule -> never generated
        for (auto it = R.begin(); it != R.end();) {   // drop rules for keys the instrument does not have
            bool known = false; for (const auto& p : desc) if (p.key == it->first) { known = true; break; }
            it = known ? std::next(it) : R.erase(it);
        }
    }

    // ---- relationships between parameters ---------------------------------------------------
    // fresh = a new random state: musical couplings are shaped as well; on a mutation only
    // violated constraints are repaired, so a mutation of intensity 0 changes nothing.
    void enforce(Values& v, const GenScope& s, Rng& rng, bool fresh) const {
        auto set = [&](const std::string& k, float x) { for (const auto& p : desc) if (p.key == k) { v[k] = clampTo(p, x); return; } };
        auto g = [&](const std::string& k) { return get(v, k); };
        if (s.group[G_MATTER]) {
            const bool exp = g("matter_mode_0_phys_1_exp") >= 0.5f;
            if (fresh && g("matter_material_a") == g("matter_material_b")) set("matter_morph", 0.0f);
            if (!exp) set("matter_exp_invert", 0.0f);
            if (fresh && !exp) { set("matter_deform", std::min(g("matter_deform"), 0.6f)); set("matter_stretch", clampf(g("matter_stretch"), 0.2f, 0.8f)); }
            // long ring needs a matching release: low damping -> longer release
            if (fresh) set("matter_release", clampf(0.5f * g("matter_release") + 0.5f * (1.0f - g("matter_damping")), 0.15f, 0.95f));
        }
        if (s.group[G_ORGANISM]) {
            if (fresh && (int) g("organism_rule") == 2) set("organism_density", std::min(g("organism_density"), 0.45f));   // Seeds explodes
            if (g("organism_growth") * (0.5f + g("organism_density")) < 0.3f) set("organism_density", 0.3f / std::max(0.05f, g("organism_growth")) - 0.5f + 0.01f);
            if (fresh && ((int) g("organism_rule") == 3 || (int) g("organism_rule") == 4)) set("organism_mutation", std::min(g("organism_mutation"), 0.1f));
        }
        if (s.group[G_ENTROPY]) {
            const float sum = g("entropy_chaos") + g("entropy_feedback") + g("entropy_turbulence");
            if (sum > 1.6f) { const float k = 1.6f / sum; for (const char* key : {"entropy_feedback", "entropy_turbulence"}) set(key, g(key) * k); set("entropy_chaos", 1.6f - g("entropy_feedback") - g("entropy_turbulence")); }
            if (g("entropy_env_release") < g("entropy_env_attack")) set("entropy_env_release", g("entropy_env_attack"));
        }
        if (s.group[G_INTERACTION]) {
            // a few routes: 0..2 modulation, 0..2 event (never more than 3), audio rarely and quiet
            auto pick = [&](const char* what, int count) {
                std::vector<int> routes {0, 1, 2, 3, 4, 5};
                for (int i = 5; i > 0; --i) std::swap(routes[(size_t) i], routes[(size_t) rng.below(i + 1)]);
                for (int i = 0; i < kNumRoutes; ++i) set("interaction_" + routeKey(routes[(size_t) i]) + "_" + what + "_on", i < count ? 1.0f : 0.0f);
            };
            int nMod = 0, nEv = 0, nAud = 0;
            for (int r = 0; r < kNumRoutes; ++r) {
                nMod += g("interaction_" + routeKey(r) + "_mod_on") >= 0.5f;
                nEv += g("interaction_" + routeKey(r) + "_event_on") >= 0.5f;
                nAud += g("interaction_" + routeKey(r) + "_audio_on") >= 0.5f;
            }
            if (nEv > 3) pick("event", 3);
            if (fresh && nAud > 1) pick("audio", 1);
            (void) nMod;
            for (int r = 0; r < kNumRoutes; ++r) set("interaction_" + routeKey(r) + "_audio_gain", std::min(g("interaction_" + routeKey(r) + "_audio_gain"), 0.4f));
        }
        if (s.group[G_BEHAVIOUR] && g("behaviour_on") >= 0.5f
            && g("behaviour_target_matter") + g("behaviour_target_organism") + g("behaviour_target_entropy") < 0.5f) {
            static const char* t[] = {"behaviour_target_matter", "behaviour_target_organism", "behaviour_target_entropy"};
            set(t[rng.below(3)], 1.0f);
        }
    }
};

} // namespace matter
