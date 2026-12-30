/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
/* AM-01's engine: the SH-01A (its SH-101 voice) on FAKE5's band-limited oscillator, OTA ladder and half-bands.
 *
 *   voice      one VCO (RANGE 64' to 2', MOD from the LFO, PULSE WIDTH by hand, LFO or ENV), the SOURCE MIXER (pulse,
 *              sawtooth, SUB OSC an octave or two down or the narrow pulse two down, noise), the VCF (the IR3109's
 *              four OTA stages, self-oscillating: FREQ, RES, ENV, MOD, KYBD), the VCA (ENV or GATE), one ADSR whose
 *              attack comes with GATE+TRIG, GATE or every LFO cycle
 *   LFO        one for all the voices: sawtooth, reverse sawtooth, triangle, square, random, noise
 *   play       24 voices (VOICES: down to the SH-01A's 4, in fours): MONO, UNISON (four voices on one note), POLY, CHORD (up to four voices, shifted); PORTAMENTO
 *              off, auto (legato only) or on; the BENDER's VCO and VCF depths; the MOD depth for the mod
 *              wheel; HOLD; TRANSPOSE L / M / H; KEY TRANSPOSE; TUNE
 *   ARPEGGIO   up, up and down, down over one or two octaves, at the tempo's SCALE; it runs while two or more keys are
 *              held (one key plays as it is), its gate stays open between steps, as the SH-101's
 *   SEQUENCER  up to 100 steps: notes, rests and legato steps, loaded from the keys and played round at the tempo
 *
 * The engine renders in chunks of 16 samples (the modulation's rate); notes land on the next chunk. All calls from
 * the audio thread. */
#pragma once
#include "Dsp.h"
#include "AnalogUnison.h"
#include "Params.h"

namespace am
{
constexpr int MAXV = 24, VOICE_POOL = 96, CH = 16, NKEYS = 128, UNISON_N = 4;

class Engine
{
public:
    Engine();
    void prepare(double sampleRate);
    void setPatch(const Program &p);                 /* a whole patch at once */
    void setParam(int p, int v);
    int param(int p) const { return P[p]; }

    void noteOn(int note, float velocity01 = 1.0f, int channel = 1);
    void noteOff(int note, int channel = 1);
    void bend(float v);                              /* -1..1: the pitch wheel */
    void modWheel(float v);                          /* 0..1: the mod wheel */
    void sustain(bool on);
    void channelPressure(float v01);
    void polyAftertouch(int note, float v01);
    void mpePitchBend(int channel, float normNeg1To1);
    void mpeSlide(int channel, float v01);
    void mpePressure(int channel, float v01);
    void setMpeConfig(bool enabled, float bendRangeSemitones = 48.0f);
    void setMasterTuneCents(float cents);
    void setTuningCents(const float *cents128);
    void setVintageDriftScale(float scale0To2);
    void setAnalogUnison(int model, float vintage, float body);
    void setStereoVoiceSpread(float spread01);
    void setPolyphonyLimitOverride(int limit);
    void setVoiceStealMode(int mode);
    void setNotePriorityOverride(int mode);
    void setPitchBendRangeOverride(int semitones);
    void setQualityOverride(int osFactor);           /* 0=patch default, 1=1x, 2=2x, 4=4x */
    void resetControllers();
    void allOff();
    void panic();

    struct MidiOutEvent {
        int sampleOffset = 0;
        int note = 0;
        bool noteOn = false;
    };
    void beginRenderBlock() { midiOutCount = 0; blockRenderPos = 0; }
    int midiOutEventsCount() const { return midiOutCount; }
    const MidiOutEvent *midiOutEvents() const { return midiOutBuf; }
    /* the host's transport: playing, its position (quarters), its tempo; sync: follow it (else the TEMPO) */
    void host(bool playing, double ppq, double bpm, bool sync);

    void render(float *L, float *R, int n);

    /* the sequencer's LOAD: played notes become steps; REST a rest; LEGATO the next note joined to the one before */
    void seqLoad(bool on);
    void seqRest();
    void seqLegato();
    bool seqLoading() const { return loading; }
    const SeqData &seq() const { return sq; }
    void setSeq(const SeqData &s);
    int seqStep() const;                             /* the step playing, or the next to load (-1 none) */
    /* KEY TRANSPOSE: armed, the next note sets it (against middle C; middle C clears it) */
    void armKeyTranspose(bool on) { ktArmed = on; }
    bool keyTransposeArmed() const { return ktArmed; }
    int keyTranspose() const { return keyTrans; }
    void setKeyTranspose(int k) { keyTrans = k < -12 ? -12 : k > 12 ? 12 : k; }

    /* for the editor */
    int voicesSounding() const;
    float lfoValue() const { return lfoOut; }
    bool clockBeat() const { return pos - std::floor(pos) < 0.5; }
    float bpmNow() const { return bpmCur; }
    static float releaseTailSeconds(int r);          /* seconds for the release at R = r to fall 60 dB */

private:
    struct Voice {
        int note = -1, key = -1;                     /* key: what plays it (a MIDI key, the line, ...), -1 free */
        bool gate = false, used = false;
        // Double: in float, a step under half a float step rounds to zero, and the longest glide stops short.
        double pitch = 60.0, target = 60.0;          /* the VCO's note now, where portamento takes it */
        bool glide = false;                          /* portamento active (re-evaluates P_PORTA_TIME each chunk) */
        float detPos = 0.0f;                         /* -1..1: UNISON's normalised spread (scaled by P_UNISON_DETUNE) */
        float panPos = 0.0f;                         /* -1..1: UNISON's stereo pan position (scaled by P_UNISON_SPREAD) */
        float gain = 1.0f;                           /* per-voice level scaling (unison stacks) */
        int stack = 1, slot = 0;
        uint64_t idleSamples = 0;
        float stackGain = 1.0f;
        openam_unison::Body body;
        openam_unison::Transition transition;
        float ph = 0.0f, sub = 1.0f;                 /* the VCO's phase, the sub's level */
        int subN = 0;                                /* the sub's count of VCO cycles (the two-octave ones) */
        BlRing ring;
        // Double, as pitch: in float, the longest decay stops above SUSTAIN.
        double env = 0.0;                            /* the ADSR */
        float envOvs = 0.0f, amp = 0.0f;             /* fast-attack IR3R01 overshoot, the GATE's level */
        uint8_t stage = 0;
        float f[4] = {};
        float prevG = -1.0f;
        float hp1 = 0.0f, hp2 = 0.0f;
        HalfBand os1, os2;
        int osLast = 0;                              // the oversampling factor of the last sample
        float osJump = 0.0f, yLast[2] = {};          // the step a QUALITY drop leaves (fading out); the last two outputs
        float osMix = 1.0f;                          // after a rise to 4x: os2's share of the samples into os1
        float osOutMix = 1.0f;                       // after a rise out of 1x: decimated output share
        float sm[12] = {};
        bool smOk = false;
        float fade = 1.0f;                           /* (taken while it sounds: out quickly, then the new note) */
        int pendNote = -1, pendKey = -1;
        float pendDetPos = 0.0f, pendPanPos = 0.0f, pendGain = 1.0f;
        bool pendGlide = false;
        float drift = 0.0f, driftTo = 0.0f, own = 0.0f;
        int driftN = 0;
        uint32_t seed = 1, age = 0;
        float level = 0.0f;
        int midiCh = 1;
        float vel = 1.0f;
        float polyAt = 0.0f;
        float mpeBend = 0.0f;
        float mpeSlide = 0.0f;
        float mpePress = 0.0f;
        float spreadPan = 0.0f;
    };
    enum { ES_IDLE, ES_ATT, ES_DEC, ES_SUS, ES_REL };

    int16_t P[NPARAM] = {};
    Voice V[VOICE_POOL];
    float sr = 44100.0f;
    const float *tab = nullptr;
    uint32_t ageN = 0, lfoSeed = 0x9E3779B9u, nzSeed = 0xA341316Cu;
    float nzPinkA = 0.0f, nzPinkB = 0.0f, nzLp1 = 0.0f, nzIc1 = 0.0f, nzIc2 = 0.0f;
    float nzBuf[CH * 4] = {};
    float bendV = 0.0f, modV = 0.0f, bendS = 0.0f, modS = 0.0f, vcfCutS = 0.0f, vcfEnvS = 0.0f, vcfModS = 0.0f,
          vcfKybdS = 0.0f, vcoModS = 0.0f;
    bool susOn = false, ktArmed = false;
    int keyTrans = 0;
    bool hostPlaying = false, hostSync = true;
    double hostPpq = 0.0, hostBpm = 120.0;
    float outL[CH] = {}, outR[CH] = {};
    int gpos = CH;
    /* the keys held (from MIDI), in order */
    int8_t keys[NKEYS];
    int nKeys = 0;
    bool holdKeys[128] = {};                         /* (HOLD: keys let go that still sound) */
    float lastPitch = 60.0f;
    bool hasLastPitch = false;
    /* the LFO */
    float lfoPh = 0.0f, lfoHeld = 0.0f, lfoOut = 0.0f, lfoTri = 0.0f, lfoMod = 0.0f, lfoNz = 0.0f;
    float lfoTriState = 0.0f, lfoModState = 0.0f, lfoTriLp2 = 0.0f, lfoModLp2 = 0.0f, lfoTriPrev = 0.0f;
    float lfoTriBuf[CH] = {}, lfoModBuf[CH] = {};
    uint16_t lfoTrigMask = 0, lfoRelMask = 0;
    /* the clock */
    double pos = 0.0;
    float bpmCur = 120.0f;
    long stepIdx = -1;
    bool stepHigh = false;
    /* the line: one note at a time from the arpeggio or the sequencer (sounds as MONO, UNISON or CHORD say) */
    int lineNote = -1;
    /* the arpeggio */
    int8_t arpNotes[NKEYS];
    int arpN = 0, arpI = -1, arpDir = 1;
    bool arpRunning = false, arpLatched = false;
    /* the sequencer */
    SeqData sq;
    bool loading = false, legatoNext = false;
    int playStep = -1;
    float dcL = 0, dcR = 0, dcxL = 0, dcxR = 0, dcK = 0.999f;
    float chPressureV = 0.0f;
    bool mpeOn = false;
    float mpeBendSemi = 48.0f;
    float mpeChBend[16] = {};
    float mpeChSlide[16] = {};
    float mpeChPress[16] = {};
    float curNoteVel = 1.0f;
    int curNoteCh = 1;
    float masterTuneCents = 0.0f;
    float tuningCents[128] = {};
    openam_unison::Settings unison;
    openam_unison::SumStage sumStage;
    double analogTime = 0.0;
    float thermal = 0.0f;
    float vintageDriftScale = 1.0f;
    float stereoVoiceSpread = 0.0f;
    int polyLimitOverride = 0;
    int voiceStealMode = 0;
    int notePriorityMode = 0;
    int bendRangeOverride = 0;
    int qualityOverride = 0;
    MidiOutEvent midiOutBuf[64] = {};
    int midiOutCount = 0;
    int blockRenderPos = 0;
    void pushMidiOut(int note, bool on);

    /* what the keys do: the MIDI keys, or the line's single note */
    bool isPoly() const { return P[P_ASSIGN] == AS_POLY || (P[P_ASSIGN] == AS_UNISON && P[P_UNISON_POLY] != 0); }
    void keyDown(int note);
    void keyUp(int note);
    void monoTo(int note, bool legato, bool allowRetrig = true); /* MONO, UNISON (mono), CHORD: the stack (-1: off) */
    void polyOn(int key, int note);
    void polyOff(int key);
    /* cont: the voice goes on legato (no new attack, unless GATE+TRIG); glide: portamento from where it was */
    void assignStack(int note, int count, const int *indices, bool legato);
    void startVoice(Voice &v, int key, int note, float detPos, float panPos, float gain, bool cont, bool glide, bool allowRetrig = true);
    void retrigger(Voice &v);
    void release(Voice &v);
    int pickPolyVoices(int key, int note, int count, int limit, int *out);
    int stackNotes(int note, int *notes, float *detPos, float *panPos) const;
    void lineTo(int note);                           /* the arpeggio's or sequencer's note now (-1: none) */
    bool arpActive() const { return P[P_ARP] != ARP_OFF && !P[P_SEQ_PLAY] && (arpN >= 2 || (arpLatched && arpN > 0)); }
    void arpRebuild();
    void startArp();
    void arpStep();
    void seqStepNext();
    int effectiveOs() const;
    float vcfBaseOct(const Voice &v) const;
    void snapKnobs();
    void clockChunk();
    void chunk();
    void voiceChunk(Voice &v, float *L, float *R);
};
} // namespace am
