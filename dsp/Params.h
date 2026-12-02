/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
/* AM-01's parameters. The patch is the Roland SH-01A's, in its backup file's order and units: every slider 0..255,
 * every switch its stored position, so a .PRM file reads in and writes out unchanged. The performance controls
 * (arpeggio, sequencer, tempo, transpose, tune) come after the patch: the SH-01A keeps them outside a patch too. */
#pragma once
#include <cstdint>

namespace am
{
/* ------------------------------------------------------------------ choices --- */
/* the switches' values in the backup file and the SH-01A's CCs.
 * The panel order differs: PORTAMENTO reads AUTO OFF ON */
enum LfoWave { LW_SAW, LW_REVSAW, LW_TRI, LW_SQUARE, LW_RANDOM, LW_NOISE, NLFOWAVE };
enum PwmSource { PS_ENV, PS_MAN, PS_LFO, NPWMSOURCE };
enum SubType { ST_2OCT_PULSE, ST_2OCT, ST_1OCT, NSUBTYPE };
enum VcaMode { VM_GATE, VM_ENV, NVCAMODE };
enum EnvTrig { ET_LFO, ET_GATE, ET_GATE_TRIG, NENVTRIG };
enum PortaMode { PM_OFF, PM_ON, PM_AUTO, NPORTAMODE };
enum Assign { AS_MONO, AS_UNISON, AS_POLY, AS_CHORD, NASSIGN };
constexpr int NRANGE = 6;                            /* RANGE: 64' to 2' */
extern const int RANGE_OCTAVES[NRANGE];              /* each footage's octave against 8' */
/* the performance */
enum Arp { ARP_OFF, ARP_UP, ARP_UD, ARP_DOWN, NARP };
enum ArpScale { SC_4, SC_8, SC_8T, SC_16, SC_16T, SC_32, NSCALE };
enum Octave { OCT_L, OCT_M, OCT_H, NOCTAVE };
constexpr int NVOICES = 6;
extern const int POLY_VOICES[NVOICES];              /* VOICES: 4 to 24 in fours (the SH-01A has 4) */

/* ------------------------------------------------------------- the parameters --- */
enum Param {
    /* the patch: the backup file's lines */
    P_LFO_RATE, P_LFO_MODE, P_LFO_WAVE,
    P_VCO_MOD, P_VCO_RANGE, P_VCO_PW, P_VCO_PWM_SRC,
    P_MIX_PULSE, P_MIX_SAW, P_MIX_SUB, P_MIX_SUB_TYPE, P_MIX_NOISE,
    P_VCF_FREQ, P_VCF_RES, P_VCF_ENV, P_VCF_MOD, P_VCF_KYBD,
    P_VCA_MODE, P_ENV_TRIG, P_ENV_A, P_ENV_D, P_ENV_S, P_ENV_R,
    P_ASSIGN, P_BEND_VCO, P_BEND_VCF, P_MOD_DEPTH, P_PORTA_MODE, P_PORTA_TIME, P_NOISE_MODE,
    P_CHORD2, P_SHIFT2, P_CHORD3, P_SHIFT3, P_CHORD4, P_SHIFT4,
    NPATCH,
    /* the performance */
    P_ARP = NPATCH, P_ARP_RANGE, P_ARP_SCALE, P_TEMPO, P_HOLD, P_SEQ_PLAY, P_OCTAVE, P_TUNE, P_VOICES, P_HOST_SYNC, P_QUALITY,
    P_UNISON_VOICES, P_UNISON_DETUNE, P_UNISON_POLY, P_UNISON_SPREAD, P_VCF_HPF,
    NPARAM
};

enum Kind : uint8_t { K_NUM, K_SIGNED, K_CHOICE, K_BPM, K_CENTS, K_PCT };

struct ParamDef {
    const char *id;     /* the host's id (stable: saved projects) */
    const char *name;   /* the host's and the display's name */
    const char *prm;    /* its line in a backup file (nullptr: not in a patch) */
    int lo, hi, def;
    Kind kind;
    const char *const *choice;
};

extern const ParamDef PARAMS[NPARAM];

/* the value as the display shows it */
void paramText(int p, int v, char *out, int n);

/* a patch: its name (the file's) and its values */
constexpr int NAME_LEN = 24;
struct Program {
    char name[NAME_LEN];
    int16_t p[NPATCH];
};
void programInit(Program &p);   /* the SH-01A's init sound: a sawtooth, the filter open */

/* the sequencer: up to 100 steps of a note, a rest, or a note joined to the one before (LEGATO) */
constexpr int SEQ_STEPS = 100;
enum StepKind : uint8_t { SK_NOTE, SK_REST, SK_LEGATO };
struct SeqData {
    uint8_t note[SEQ_STEPS];
    uint8_t kind[SEQ_STEPS];
    uint8_t length;
};
void seqClear(SeqData &s);
} // namespace am
