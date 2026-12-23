// MATTER — factory presets. Each preset is written as the parameters that differ from the
// defaults; everything else is the default value (so a global preset is a complete state).
#pragma once
#include "Preset.h"
#include <initializer_list>
#include <utility>

namespace matter {

namespace factory_detail {
using KV = std::initializer_list<std::pair<const char*, float>>;
inline Preset make(const char* name, const char* category, int kind, KV kv, const char* comment, uint64_t seed = 0) {
    Preset p; p.name = name; p.category = category; p.kind = kind; p.factory = true; p.author = "MATTER"; p.comment = comment;
    for (const auto& [k, v] : kv) p.values[k] = v;
    if (seed) { p.hasSeeds = true; p.seeds[0] = seed * 3; p.seeds[1] = seed * 3 + 1; p.seeds[2] = seed * 3 + 2; }
    return p;
}
} // namespace factory_detail

// material: METAL 0 GLASS 1 WOOD 2 STONE 3 MEMBRANE 4 LIQUID 5 CRYSTAL 6 HYBRID 7
// excitation: IMPACT 0 FRICTION 1 IMPULSE 2 CONTINUOUS 3   rule: Conway 0 HighLife 1 Seeds 2 Day&Night 3 Replicator 4 Maze 5
// math: LORENZ 0 LOGISTIC 1 FRACTAL 2 RANDOM WALK 3 REACTION-DIFFUSION 4 CELLULAR AUTOMATA 5
// behaviour: REPEAT 0 DRIFT 1 MUTATE 2 COLLISION 3 BURST 4 DISSOLVE 5
inline std::vector<Preset> factoryPresets() {
    using factory_detail::make;
    std::vector<Preset> v;
    // ------------------------------------------------------------------ GLOBAL
    v.push_back(make("Init", "Init", PK_GLOBAL, {}, "Default state: all three engines, no routing.", 1));
    v.push_back(make("Bronze Bells", "Resonant", PK_GLOBAL, {
        {"organism_on", 0}, {"entropy_on", 0},
        {"matter_material_a", 0}, {"matter_material_b", 6}, {"matter_morph", 0.3f}, {"matter_damping", 0.3f}, {"matter_release", 0.8f},
        {"matter_impact_hardness", 0.75f}, {"matter_deform", 0.15f}, {"matter_coupling", 0.25f}, {"matter_position", 0.18f},
    }, "Struck bronze between metal and crystal; long, slightly beating tails.", 11));
    v.push_back(make("Glass Harmonica", "Resonant", PK_GLOBAL, {
        {"organism_on", 0}, {"entropy_on", 0},
        {"matter_material_a", 1}, {"matter_material_b", 1}, {"matter_excitation", 1}, {"matter_friction_pressure", 0.45f}, {"matter_friction_speed", 0.35f},
        {"matter_damping", 0.25f}, {"matter_release", 0.75f}, {"matter_coupling", 0.1f}, {"matter_position", 0.12f},
    }, "Bowed glass: stick-slip friction on glass modes.", 12));
    v.push_back(make("Wooden Rain", "Generative", PK_GLOBAL, {
        {"entropy_on", 0}, {"organism_volume", 0.7f},
        {"matter_material_a", 2}, {"matter_material_b", 3}, {"matter_morph", 0.25f}, {"matter_damping", 0.55f}, {"matter_impact_hardness", 0.55f},
        {"organism_density", 0.45f}, {"organism_decay", 0.25f}, {"organism_event_category_4_rd", 0}, {"organism_free_rate", 0.55f}, {"organism_free_irregularity", 0.5f},
        {"interaction_o_m_event_on", 1}, {"interaction_o_m_event_amount", 0.8f},
    }, "ORGANISM rains impulses that strike held wooden notes (O>M events). Hold a chord.", 13));
    v.push_back(make("Membrane Chorus", "Evolving", PK_GLOBAL, {
        {"entropy_on", 0},
        {"matter_material_a", 4}, {"matter_material_b", 7}, {"matter_morph", 0.4f}, {"matter_deform", 0.55f}, {"matter_damping", 0.4f},
        {"organism_mode_0_gen_1_play", 1}, {"organism_event_category_4_rd", 2}, {"organism_volume", 0.6f},
        {"behaviour_on", 1}, {"behaviour_type", 1}, {"behaviour_rate", 0.25f}, {"behaviour_depth", 0.45f},
    }, "Membrane / hybrid modes with tension glide; ORGANISM plays along, Behaviour DRIFT.", 14));
    v.push_back(make("Strange Attractor Pad", "Chaotic", PK_GLOBAL, {
        {"matter_on", 0}, {"organism_on", 0},
        {"entropy_chaos", 0.55f}, {"entropy_feedback", 0.4f}, {"entropy_turbulence", 0.05f}, {"entropy_env_attack", 0.4f}, {"entropy_env_release", 0.65f},
        {"entropy_fractal_depth", 0.3f}, {"entropy_coupling", 0.35f}, {"entropy_evolution", 0.45f},
        {"math_algorithm", 0}, {"math_depth", 0.3f}, {"math_iteration", 0.3f},
    }, "Slow chaotic pad; Global Mathematics LORENZ drifts the chaos.", 15));
    v.push_back(make("Logistic Clockwork", "Rhythmic", PK_GLOBAL, {
        {"matter_on", 0}, {"entropy_volume", 0.5f},
        {"organism_clock_0_sync_1_free", 0}, {"organism_sync_division", 2}, {"organism_rule", 0}, {"organism_density", 0.55f}, {"organism_decay", 0.2f},
        {"entropy_chaos", 0.45f}, {"entropy_density", 0.65f}, {"entropy_feedback", 0.15f},
        {"math_algorithm", 1}, {"math_complexity", 0.85f}, {"math_depth", 0.5f}, {"math_influence", 0.3f}, {"math_iteration", 0.6f},
    }, "Tempo-synced ORGANISM; the logistic canon offsets the engines by one iteration.", 16));
    v.push_back(make("Cellular Gamelan", "Generative", PK_GLOBAL, {
        {"entropy_on", 0},
        {"matter_material_a", 0}, {"matter_material_b", 6}, {"matter_morph", 0.6f}, {"matter_damping", 0.35f}, {"matter_stretch", 0.7f},
        {"organism_event_tuningedo", 5}, {"organism_event_category_4_rd", 2}, {"organism_rule", 1}, {"organism_event_frequency", 0.5f}, {"organism_density", 0.5f},
        {"interaction_o_m_event_on", 1}, {"interaction_o_m_event_amount", 0.6f},
    }, "Five-tone equal temperament; HighLife births ring metal-crystal bars.", 17));
    v.push_back(make("Chaotic Bowed Steel", "Interaction", PK_GLOBAL, {
        {"organism_on", 0}, {"entropy_volume", 0.35f},
        {"matter_material_a", 0}, {"matter_material_b", 0}, {"matter_excitation", 1}, {"matter_coupling", 0.6f}, {"matter_friction_pressure", 0.6f},
        {"entropy_chaos", 0.7f}, {"entropy_feedback", 0.2f},
        {"interaction_e_m_mod_on", 1}, {"interaction_e_m_mod_amount", 0.6f}, {"interaction_e_m_mod_dest", 1}, {"interaction_e_m_mod_polarity", 2},
    }, "Bowed steel whose deformation follows ENTROPY's Lorenz x (E>M modulation).", 18));
    v.push_back(make("Reaction Field", "Evolving", PK_GLOBAL, {
        {"organism_event_category_4_rd", 4}, {"organism_interaction", 0.6f}, {"organism_density", 0.5f},
        {"matter_material_a", 3}, {"matter_material_b", 5}, {"matter_morph", 0.4f}, {"entropy_volume", 0.45f}, {"entropy_chaos", 0.35f},
        {"math_algorithm", 4}, {"math_depth", 0.45f}, {"math_influence", 0.25f},
        {"behaviour_on", 1}, {"behaviour_type", 3}, {"behaviour_rate", 0.3f}, {"behaviour_depth", 0.5f},
    }, "Reaction-diffusion bands drive all engines; COLLISION behaviour.", 19));
    v.push_back(make("Fractal Percussion", "Rhythmic", PK_GLOBAL, {
        {"entropy_on", 0},
        {"matter_material_a", 3}, {"matter_material_b", 2}, {"matter_morph", 0.5f}, {"matter_damping", 0.65f}, {"matter_impact_hardness", 0.85f},
        {"organism_rule", 2}, {"organism_density", 0.3f}, {"organism_event_category_4_rd", 0}, {"organism_decay", 0.15f},
        {"math_algorithm", 2}, {"math_depth", 0.4f}, {"math_influence", 0.45f}, {"math_complexity", 0.7f},
        {"interaction_o_m_event_on", 1},
    }, "Seeds rule + fractal sequences: self-similar stone and wood hits.", 20));
    v.push_back(make("Turbulent Feedback", "Chaotic", PK_GLOBAL, {
        {"organism_on", 0}, {"matter_volume", 0.6f},
        {"entropy_chaos", 0.6f}, {"entropy_feedback", 0.7f}, {"entropy_turbulence", 0.2f}, {"entropy_complexity", 0.8f},
        {"matter_material_a", 5}, {"matter_material_b", 5},
        {"interaction_e_m_audio_on", 1}, {"interaction_e_m_audio_gain", 0.2f},
    }, "Feedback network near its limit; ENTROPY's audio excites liquid modes.", 21));
    v.push_back(make("Crystal Lattice", "Resonant", PK_GLOBAL, {
        {"entropy_on", 0}, {"organism_volume", 0.5f},
        {"matter_material_a", 6}, {"matter_material_b", 6}, {"matter_excitation", 2}, {"matter_impulse_rate", 0.35f}, {"matter_impulse_jitter", 0.4f}, {"matter_damping", 0.3f},
        {"organism_rule", 4}, {"organism_event_category_4_rd", 2}, {"organism_event_frequency", 0.65f},
        {"interaction_o_m_event_on", 1}, {"interaction_o_m_event_amount", 0.5f},
    }, "Impulse trains on crystal; the replicator rule adds glints.", 22));
    v.push_back(make("Dissolving Choir", "Evolving", PK_GLOBAL, {
        {"organism_on", 0},
        {"matter_material_a", 7}, {"matter_material_b", 4}, {"matter_excitation", 3}, {"matter_continuous_color", 0.35f}, {"matter_volume", 0.7f},
        {"entropy_complexity", 1}, {"entropy_fractal_depth", 0.6f}, {"entropy_chaos", 0.35f}, {"entropy_env_attack", 0.3f}, {"entropy_env_release", 0.6f},
        {"behaviour_on", 1}, {"behaviour_type", 5}, {"behaviour_rate", 0.15f}, {"behaviour_depth", 0.6f},
    }, "Sustained hybrid modes and fractal ENTROPY slowly dissolving (DISSOLVE).", 23));
    v.push_back(make("Burst Machine", "Rhythmic", PK_GLOBAL, {
        {"entropy_volume", 0.5f},
        {"organism_clock_0_sync_1_free", 0}, {"organism_sync_division", 3}, {"organism_density", 0.35f},
        {"matter_material_a", 0}, {"matter_damping", 0.7f},
        {"behaviour_on", 1}, {"behaviour_type", 4}, {"behaviour_sync", 1}, {"behaviour_division", 3}, {"behaviour_depth", 0.7f},
    }, "BURST behaviour locked to the host tempo.", 24));
    v.push_back(make("Three-Body Problem", "Interaction", PK_GLOBAL, {
        {"matter_volume", 0.8f}, {"organism_volume", 0.7f}, {"entropy_volume", 0.6f},
        {"interaction_m_o_mod_on", 1}, {"interaction_o_e_mod_on", 1}, {"interaction_e_m_mod_on", 1},
        {"interaction_o_m_event_on", 1}, {"interaction_e_o_event_on", 1}, {"interaction_e_o_event_amount", 0.5f},
        {"math_algorithm", 3}, {"math_depth", 0.35f}, {"math_influence", 0.2f},
    }, "Modulation ring M>O>E>M plus two event routes; the engines steer each other.", 25));
    // gain staging: every global preset peaks around -3 dBFS before the output limiter for a
    // four-note chord at velocity 0.85 (measured by Tests/preset_tests.cpp); trims in dB
    static const std::pair<const char*, float> kTrim[] = {
        {"Init", -5.8f},
        {"Bronze Bells", -5.2f},
        {"Glass Harmonica", 3.0f},
        {"Wooden Rain", -7.8f},
        {"Membrane Chorus", -10.5f},
        {"Strange Attractor Pad", 3.0f},
        {"Logistic Clockwork", 1.3f},
        {"Cellular Gamelan", -16.7f},
        {"Chaotic Bowed Steel", 2.6f},
        {"Reaction Field", -9.4f},
        {"Fractal Percussion", -17.2f},
        {"Turbulent Feedback", 3.0f},
        {"Crystal Lattice", -16.8f},
        {"Dissolving Choir", 1.7f},
        {"Burst Machine", -12.7f},
        {"Three-Body Problem", -18.1f},
    };
    for (auto& p : v)
        for (const auto& [n, trimDb] : kTrim)
            if (p.name == n)
                for (int e = 0; e < 3; ++e) {
                    const std::string k = std::string(groupKey(e)) + "_volume";
                    const float cur = p.values.count(k) ? p.values[k] : 1.0f;
                    p.values[k] = std::min(1.5f, cur * std::pow(10.0f, trimDb / 20.0f));
                }
    // master effects per global preset (the space each sound was voiced in); appended after the
    // gain trims, so a preset still recalls every effect parameter (unlisted ones are defaults)
    using FX = std::vector<std::pair<const char*, float>>;          // owns its values (an initializer_list here would dangle)
    static const std::pair<const char*, FX> kFx[] = {
        {"Bronze Bells",          {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.28f}, {"fx_reverb_decay", 0.6f}, {"fx_reverb_size", 0.8f}}},
        {"Glass Harmonica",       {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.3f}, {"fx_reverb_decay", 0.65f}}},
        {"Wooden Rain",           {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.2f}, {"fx_stereo_on", 1}, {"fx_stereo_width", 1.4f}, {"fx_filter_on", 1}, {"fx_filter_low", -6}, {"fx_filter_lowxover", 80}}},
        {"Membrane Chorus",       {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.22f}, {"fx_stereo_on", 1}, {"fx_stereo_width", 1.25f}}},
        {"Strange Attractor Pad", {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.32f}, {"fx_reverb_decay", 0.7f}, {"fx_filter_on", 1}, {"fx_filter_low", -9}, {"fx_filter_lowxover", 90}, {"fx_filter_high", -4}}},
        {"Logistic Clockwork",    {{"fx_delay_on", 1}, {"fx_delay_sync", 1}, {"fx_delay_division", 3}, {"fx_delay_mix", 0.22f}, {"fx_delay_feedback", 0.35f}, {"fx_reverb_on", 1}, {"fx_reverb_mix", 0.15f},
                                   {"fx_filter_on", 1}, {"fx_filter_low", -6}, {"fx_filter_lowxover", 80}, {"fx_filter_high", -6}, {"fx_filter_highxover", 6000}}},
        {"Cellular Gamelan",      {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.22f}, {"fx_delay_on", 1}, {"fx_delay_sync", 1}, {"fx_delay_division", 4}, {"fx_delay_mix", 0.2f}, {"fx_delay_pingpong", 1}}},
        {"Chaotic Bowed Steel",   {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.25f}, {"fx_sat_on", 1}, {"fx_sat_drive", 5}}},
        {"Reaction Field",        {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.25f}, {"fx_stereo_on", 1}, {"fx_stereo_width", 1.3f}}},
        {"Fractal Percussion",    {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.14f}, {"fx_reverb_size", 0.45f}}},
        {"Turbulent Feedback",    {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.2f}, {"fx_filter_on", 1}, {"fx_filter_low", -6}, {"fx_filter_lowxover", 90}}},
        {"Crystal Lattice",       {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.3f}, {"fx_grain_on", 1}, {"fx_grain_mix", 0.18f}, {"fx_grain_pitch", 12}}},
        {"Dissolving Choir",      {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.35f}, {"fx_reverb_decay", 0.75f}, {"fx_reverb_size", 0.9f}}},
        {"Burst Machine",         {{"fx_delay_on", 1}, {"fx_delay_sync", 1}, {"fx_delay_division", 3}, {"fx_delay_mix", 0.18f}, {"fx_reverb_on", 1}, {"fx_reverb_mix", 0.12f}}},
        {"Three-Body Problem",    {{"fx_reverb_on", 1}, {"fx_reverb_mix", 0.22f}, {"fx_stereo_on", 1}, {"fx_stereo_width", 1.3f}}},
    };
    for (auto& p : v)
        for (const auto& [n, kv] : kFx)
            if (p.name == n) for (const auto& [k, x] : kv) p.values[k] = x;
    // ------------------------------------------------------------------ MATTER
    v.push_back(make("Tubular Bell", "Resonant", PK_MATTER, {{"matter_material_a", 0}, {"matter_material_b", 0}, {"matter_damping", 0.2f}, {"matter_release", 0.85f}, {"matter_position", 0.1f}, {"matter_impact_hardness", 0.8f}}, "Long metal ring."));
    v.push_back(make("Bowed Glass", "Resonant", PK_MATTER, {{"matter_material_a", 1}, {"matter_material_b", 1}, {"matter_excitation", 1}, {"matter_friction_pressure", 0.5f}, {"matter_friction_speed", 0.3f}, {"matter_damping", 0.3f}}, "Friction on glass."));
    v.push_back(make("Liquid Drops", "Textural", PK_MATTER, {{"matter_material_a", 5}, {"matter_material_b", 5}, {"matter_excitation", 2}, {"matter_impulse_rate", 0.25f}, {"matter_impulse_jitter", 0.7f}}, "Minnaert bubbles, random impulses."));
    v.push_back(make("Experimental Membrane", "Experimental", PK_MATTER, {{"matter_material_a", 4}, {"matter_material_b", 7}, {"matter_mode_0_phys_1_exp", 1}, {"matter_morph", 0.5f}, {"matter_deform", 0.8f}, {"matter_exp_invert", 0.4f}, {"matter_coupling", 0.6f}}, "Unphysical: folded modes, strong tension glide."));
    // ------------------------------------------------------------------ ORGANISM
    v.push_back(make("Slow Garden", "Generative", PK_ORGANISM, {{"organism_free_rate", 0.3f}, {"organism_decay", 0.6f}, {"organism_density", 0.4f}, {"organism_event_category_4_rd", 2}}, "Sparse resonant events, long decays."));
    v.push_back(make("Sixteenth Machine", "Rhythmic", PK_ORGANISM, {{"organism_clock_0_sync_1_free", 0}, {"organism_sync_division", 2}, {"organism_decay", 0.15f}, {"organism_event_category_4_rd", 0}, {"organism_sync_swing", 0.2f}}, "Host-synced sixteenths with swing."));
    v.push_back(make("Microtonal Swarm", "Generative", PK_ORGANISM, {{"organism_event_tuningedo", 31}, {"organism_density", 0.7f}, {"organism_event_category_4_rd", 3}, {"organism_movement", 0.5f}}, "Dense 31-EDO swarm moving through the matrix."));
    v.push_back(make("Seeds Rain", "Generative", PK_ORGANISM, {{"organism_rule", 2}, {"organism_density", 0.3f}, {"organism_event_category_4_rd", 1}, {"organism_decay", 0.2f}}, "Explosive Seeds rule, short noise grains."));
    // ------------------------------------------------------------------ ENTROPY
    v.push_back(make("Calm Orbit", "Chaotic", PK_ENTROPY, {{"entropy_chaos", 0.2f}, {"entropy_feedback", 0.2f}, {"entropy_env_attack", 0.2f}, {"entropy_env_release", 0.5f}}, "Below the chaotic threshold: a stable orbit."));
    v.push_back(make("Edge of Chaos", "Chaotic", PK_ENTROPY, {{"entropy_chaos", 0.5f}, {"entropy_density", 0.7f}, {"entropy_fractal_depth", 0.2f}}, "Logistic map near the onset of chaos."));
    v.push_back(make("Feedback Storm", "Chaotic", PK_ENTROPY, {{"entropy_chaos", 0.65f}, {"entropy_feedback", 0.75f}, {"entropy_turbulence", 0.15f}, {"entropy_complexity", 0.9f}}, "Hadamard feedback network close to its limit."));
    v.push_back(make("Mono Fractal Lead", "Lead", PK_ENTROPY, {{"entropy_mono", 1}, {"entropy_fractal_depth", 0.65f}, {"entropy_chaos", 0.4f}, {"entropy_env_attack", 0.05f}}, "Monophonic, Julia-folded lead."));
    return v;
}

} // namespace matter
