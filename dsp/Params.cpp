/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#include "Params.h"
#include <cstdio>
#include <cstring>

namespace am
{
const int RANGE_OCTAVES[NRANGE] = {-3, -2, -1, 0, 1, 2};
const int POLY_VOICES[NVOICES] = {4, 8, 12, 16, 20, 24};

static const char *const ONOFF[] = {"OFF", "ON"};
static const char *const LFOWAVE[NLFOWAVE] = {"SAW", "REV SAW", "TRIANGLE", "SQUARE", "RANDOM", "NOISE"};
static const char *const LFOMODE[] = {"ORIGINAL", "ADVANCED"};
static const char *const RANGE[NRANGE] = {"64'", "32'", "16'", "8'", "4'", "2'"};
static const char *const PWMSRC[NPWMSOURCE] = {"ENV", "MAN", "LFO"};
static const char *const SUBTYPE[NSUBTYPE] = {"2 OCT PULSE", "2 OCT DOWN", "1 OCT DOWN"};
static const char *const VCAMODE[NVCAMODE] = {"GATE", "ENV"};
static const char *const ENVTRIG[NENVTRIG] = {"LFO", "GATE", "GATE+TRIG"};
static const char *const PORTAMODE[NPORTAMODE] = {"OFF", "ON", "AUTO"};
static const char *const ASSIGN[NASSIGN] = {"MONO", "UNISON", "POLY", "CHORD"};
static const char *const NOISEMODE[] = {"ORIGINAL", "VARIATION"};
static const char *const ARP[NARP] = {"OFF", "UP", "U&D", "DOWN"};
static const char *const ARPRANGE[] = {"1 OCT", "2 OCT"};
static const char *const SCALE[NSCALE] = {"1/4", "1/8", "1/8 T", "1/16", "1/16 T", "1/32"};
static const char *const OCTAVE[NOCTAVE] = {"L", "M", "H"};
static const char *const QUALITY[] = {"ECO", "HIGH"};
static const char *const VOICES[NVOICES] = {"4 VOICES", "8 VOICES", "12 VOICES", "16 VOICES", "20 VOICES", "24 VOICES"};
static const char *const UNISONMODE[] = {"MONO", "POLY"};

#define N(id, name, prm, def) {id, name, prm, 0, 255, def, K_NUM, nullptr}
#define C(id, name, prm, n, def, list) {id, name, prm, 0, (n) - 1, def, K_CHOICE, list}

const ParamDef PARAMS[NPARAM] = {
    N("lfo_rate", "LFO Rate", "LfoRate", 128),
    C("lfo_mode", "LFO Mode", "LfoMode", 2, 0, LFOMODE),
    C("lfo_wave", "LFO Wave", "LfoWaveform", NLFOWAVE, LW_TRI, LFOWAVE),
    N("vco_mod", "VCO Mod", "VcoModDepth", 0),
    C("vco_range", "VCO Range", "VcoRange", NRANGE, 3, RANGE),
    N("vco_pw", "Pulse Width", "VcoPulseWidth", 0),
    C("vco_pwm_src", "PWM Source", "VcoPwmSource", NPWMSOURCE, PS_MAN, PWMSRC),
    N("mix_pulse", "Pulse Level", "MixPwmLevel", 0),
    N("mix_saw", "Saw Level", "MixSawLevel", 255),
    N("mix_sub", "Sub Osc Level", "MixSubLevel", 0),
    C("mix_sub_type", "Sub Osc Type", "MixSubType", NSUBTYPE, ST_1OCT, SUBTYPE),
    N("mix_noise", "Noise Level", "MixNoiseLevel", 0),
    N("vcf_freq", "VCF Freq", "VcfCutoff", 255),
    N("vcf_res", "VCF Res", "VcfResonance", 0),
    N("vcf_env", "VCF Env", "VcfEnvDepth", 0),
    N("vcf_mod", "VCF Mod", "VcfModDepth", 0),
    N("vcf_kybd", "VCF Kybd", "VcfKeyFollow", 0),
    C("vca_mode", "VCA Mode", "VcaEnvMode", NVCAMODE, VM_ENV, VCAMODE),
    C("env_trig", "Env Trigger", "EnvTrgMode", NENVTRIG, ET_GATE_TRIG, ENVTRIG),
    N("env_a", "Env Attack", "EnvAttack", 0),
    N("env_d", "Env Decay", "EnvDecay", 100),
    N("env_s", "Env Sustain", "EnvSustain", 255),
    N("env_r", "Env Release", "EnvRelease", 30),
    C("assign", "Assign Mode", "AsgnMode", NASSIGN, AS_POLY, ASSIGN),
    N("bend_vco", "Bender VCO", "BendDepthVco", 40),
    N("bend_vcf", "Bender VCF", "BendDepthVcf", 0),
    N("mod_depth", "Mod Depth", "ModDepth", 60),
    C("porta_mode", "Portamento Mode", "PortamentoMode", NPORTAMODE, PM_OFF, PORTAMODE),
    N("porta_time", "Portamento Time", "PortamentoTime", 30),
    C("noise_mode", "Noise Mode", "NoiseMode", 2, 0, NOISEMODE),
    C("chord2", "Chord Voice 2", "AsgnChord 2", 2, 0, ONOFF),
    {"shift2", "Chord Shift 2", "AsgnChord 2", -24, 24, 0, K_SIGNED, nullptr},
    C("chord3", "Chord Voice 3", "AsgnChord 3", 2, 0, ONOFF),
    {"shift3", "Chord Shift 3", "AsgnChord 3", -24, 24, 0, K_SIGNED, nullptr},
    C("chord4", "Chord Voice 4", "AsgnChord 4", 2, 0, ONOFF),
    {"shift4", "Chord Shift 4", "AsgnChord 4", -24, 24, 0, K_SIGNED, nullptr},
    C("arp", "Arpeggio", nullptr, NARP, ARP_OFF, ARP),
    C("arp_range", "Arpeggio Range", nullptr, 2, 0, ARPRANGE),
    C("arp_scale", "Arpeggio Scale", nullptr, NSCALE, SC_16, SCALE),
    {"tempo", "Tempo", nullptr, 40, 300, 120, K_BPM, nullptr},
    C("hold", "Hold", nullptr, 2, 0, ONOFF),
    C("seq_play", "Sequencer Play", nullptr, 2, 0, ONOFF),
    C("octave", "Transpose", nullptr, NOCTAVE, OCT_M, OCTAVE),
    {"tune", "Tune", nullptr, -50, 50, 0, K_CENTS, nullptr},
    C("voices", "Voices", nullptr, NVOICES, NVOICES - 1, VOICES),
    C("host_sync", "Host Sync", nullptr, 2, 1, ONOFF),
    C("quality", "Quality", nullptr, 2, 1, QUALITY),
    {"unison_voices", "Unison Voices", nullptr, 2, 24, 4, K_NUM, nullptr},
    {"unison_detune", "Unison Detune", nullptr, 0, 50, 10, K_CENTS, nullptr},
    C("unison_poly", "Unison Mode", nullptr, 2, 0, UNISONMODE),
    {"unison_spread", "Unison Spread", nullptr, 0, 100, 0, K_PCT, nullptr},
    N("vcf_hpf", "VCF HPF", nullptr, 0),
};

void paramText(int p, int v, char *out, int n)
{
    const ParamDef &d = PARAMS[p];
    switch (d.kind) {
    case K_SIGNED: std::snprintf(out, (size_t)n, v > 0 ? "+%d" : "%d", v); break;
    case K_CHOICE: std::snprintf(out, (size_t)n, "%s", d.choice[v < d.lo ? d.lo : v > d.hi ? d.hi : v]); break;
    case K_BPM: std::snprintf(out, (size_t)n, "%d BPM", v); break;
    case K_CENTS: std::snprintf(out, (size_t)n, d.lo < 0 ? (v > 0 ? "+%d CENT" : "%d CENT") : "%d CT", v); break;
    case K_PCT: std::snprintf(out, (size_t)n, "%d%%", v); break;
    case K_NUM:
    default: std::snprintf(out, (size_t)n, "%d", v);
    }
}

void programInit(Program &p)
{
    std::memset(&p, 0, sizeof p);
    std::snprintf(p.name, NAME_LEN, "INIT");
    for (int i = 0; i < NPATCH; i++)
        p.p[i] = (int16_t)PARAMS[i].def;
}

void seqClear(SeqData &s) { std::memset(&s, 0, sizeof s); }
} // namespace am
