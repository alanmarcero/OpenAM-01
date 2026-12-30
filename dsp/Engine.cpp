/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#include "Engine.h"
#include <algorithm>
#include <vector>

namespace am
{
static constexpr float SUB2P[4] = {0.71f, 0.36f, 0.36f, -1.43f};
/* ------------------------------------------------------------------ tables --- */
const float *blepTables()
{
    /* A Kaiser-windowed sinc (cutoff 0.9 of Nyquist, beta 8) over 16 samples, integrated once (the
     * band-limited step) and its residual once more (the ramp's), 1024 points a sample. Made once, shared */
    static const std::vector<float> t = [] {
        const int H = BL_H, OS = BL_OS, N = BL_N;
        const double fc = 0.9, beta = 8.0, pi = 3.14159265358979323846;
        auto i0 = [](double x) {
            double s = 1, term = 1;
            for (int k = 1; k < 60; k++) {
                term *= (x / (2 * k)) * (x / (2 * k));
                s += term;
            }
            return s;
        };
        std::vector<double> h(N), B(N), R(N);
        for (int i = 0; i < N; i++) {
            double x = -H + (double)i / OS, r = x / H;
            double w = std::fabs(r) <= 1 ? i0(beta * std::sqrt(1 - r * r)) / i0(beta) : 0;
            double sc = x == 0 ? 1.0 : std::sin(pi * fc * x) / (pi * fc * x);
            h[i] = fc * sc * w;
        }
        double acc = 0;
        B[0] = 0;
        for (int i = 1; i < N; i++)
            B[i] = (acc += 0.5 * (h[i - 1] + h[i]) / OS);
        double total = B[2 * H * OS];
        for (int i = 0; i < N; i++)
            B[i] /= total;
        acc = 0;
        R[0] = 0;
        for (int i = 1; i < N; i++) {
            double x0 = -H + (double)(i - 1) / OS, x1 = -H + (double)i / OS;
            double e0 = B[i - 1] - (x0 >= 0 ? 1.0 : 0.0), e1 = B[i] - (x1 >= 0 ? 1.0 : 0.0);
            if (x0 < 0 && x1 >= 0)
                e0 = B[i - 1];
            R[i] = (acc += 0.5 * (e0 + e1) / OS);
        }
        double drift = R[2 * H * OS];
        std::vector<float> out(2 * N);
        for (int i = 0; i < N; i++) {
            out[i] = (float)B[i];
            out[N + i] = (float)(R[i] - drift * std::min(1.0, (double)i / (2 * H * OS)));
        }
        out[N - 1] = 1.0f;
        out[2 * N - 1] = 0.0f;
        return out;
    }();
    return t.data();
}

namespace
{
enum { K_STACK = 1000 };                     /* the key of the stack: MONO, UNISON, CHORD and the line */
enum { SM_INC, SM_PW, SM_GP, SM_GS, SM_GB, SM_GN, SM_CUT, SM_RES, SM_HPF, SM_PANL, SM_PANR, NSM };
static_assert(NSM <= 12, "Voice::sm too small");
constexpr float VOICE_GAIN = 0.32f;          /* open sawtooth through unity-DC ZDF VCF: ~-14 dBFS at vol 0.7 */
constexpr float SQRT2 = 1.41421356f;
const float STEPS_PER_BEAT[NSCALE] = {1, 2, 3, 4, 6, 8};

inline float unisonPos(int j, int n)
{
    if (n == 4) {
        /* hardware-measured SH-01A 4-voice asymmetric unison spread: -10.0, 0.0, +5.0, +10.0 ct across C2..C6 */
        static constexpr float SH01A_4[4] = {-1.0f, 0.0f, 0.5f, 1.0f};
        return SH01A_4[j];
    }
    return n > 1 ? 2.0f * (float)j / (float)(n - 1) - 1.0f : 0.0f;
}
inline float unisonPan(int j, int n)
{
    if (n <= 1)
        return 0.0f;
    const int half = n / 2;
    if ((n & 1) && j == half)
        return 0.0f;
    const int rank = j < half ? j : (n - 1 - j);
    const float mag = (float)(half - rank) / (float)half;
    return ((j < half) != ((rank & 1) != 0)) ? -mag : mag;
}
inline float unisonGain(int n, bool poly)
{
    if (n <= 1)
        return 1.0f;
    return minf(1.0f, (poly ? SQRT2 : 2.0f) / std::sqrt((float)n));
}

inline float unit(int v) { return (float)v * (1.0f / 255.0f); }
template <int N> inline float lutLin(const float (&t)[N], float x)
{
    float p = clampf(x, 0.0f, 1.0f) * (float)(N - 1);
    int i = (int)p;
    if (i >= N - 1)
        return t[N - 1];
    float f = p - (float)i;
    return t[i] + f * (t[i + 1] - t[i]);
}
/* hardware-calibrated SH-01A ADSR time constants: attack RC toward 2.0 asymptote, decay/release RC toward -0.018 rail */
inline float attackTau(int v)
{
    /* hardware-calibrated SH-01A attack (probe_18 + probe_03): fast floor PRM 0..4 (1.5..3 ms), knee at PRM 6 (13 ms) */
    if (v <= 2)
        return 0.0025f;
    if (v <= 4)
        return 0.0025f + 0.00125f * (float)(v - 2);
    if (v < 8)
        return 0.0050f + (0.0250f - 0.0050f) * ((float)(v - 4) * 0.25f);
    static constexpr float T[33] = {0.0025f, 0.0250f, 0.0310f, 0.0475f, 0.0620f, 0.0890f, 0.1160f, 0.1580f, 0.2050f,
                                    0.2510f, 0.2980f, 0.3650f, 0.4400f, 0.5250f, 0.6200f, 0.7450f, 0.8950f, 1.0150f,
                                    1.1400f, 1.3100f, 1.5000f, 1.7100f, 1.9200f, 2.1900f, 2.4800f, 2.7500f, 3.0400f,
                                    3.4100f, 3.8000f, 4.1000f, 4.4200f, 4.7800f, 5.1400f};
    return lutLin(T, unit(v));
}
inline float decayTau(int v)
{
    /* hardware-calibrated SH-01A decay (probes 03, 16, 20): fast floor PRM 0..4, knee at PRM 8 & PRM 96, -0.018 rail */
    if (v <= 4)
        return 0.0014f + 0.00050f * (float)v;
    if (v < 8)
        return 0.0034f + (0.0278f - 0.0034f) * ((float)(v - 4) * 0.25f);
    static constexpr float T[33] = {0.0014f, 0.0278f, 0.0376f, 0.0471f, 0.0563f, 0.0692f, 0.0850f, 0.1034f, 0.1264f,
                                    0.1597f, 0.2049f, 0.2828f, 0.3646f, 0.3993f, 0.4306f, 0.4678f, 0.5100f, 0.5572f,
                                    0.6087f, 0.6673f, 0.7316f, 0.8149f, 0.9089f, 1.0137f, 1.1306f, 1.2688f, 1.4247f,
                                    1.5999f, 1.7965f, 2.1155f, 2.5056f, 2.9677f, 3.5150f};
    return lutLin(T, unit(v));
}
inline float releaseTau(int v)
{
    /* hardware-calibrated SH-01A release (probes 03, 15, 20): fast floor PRM 0..4, knee at PRM 8 & PRM 96, -0.018 rail */
    if (v <= 4)
        return 0.0014f + 0.00035f * (float)v;
    if (v < 8)
        return 0.0028f + (0.0276f - 0.0028f) * ((float)(v - 4) * 0.25f);
    static constexpr float T[33] = {0.0014f, 0.0276f, 0.0372f, 0.0460f, 0.0570f, 0.0705f, 0.0873f, 0.1064f, 0.1296f,
                                    0.1663f, 0.2137f, 0.2828f, 0.3746f, 0.4102f, 0.4449f, 0.4860f, 0.5312f, 0.5829f,
                                    0.6399f, 0.6999f, 0.7654f, 0.8659f, 0.9825f, 1.1147f, 1.2647f, 1.4359f, 1.6302f,
                                    1.8509f, 2.1015f, 2.5566f, 3.1368f, 3.8487f, 4.7222f};
    return lutLin(T, unit(v));
}
inline float portaSec(int v)
{
    float x = unit(v), x2 = x * x, x6 = x2 * x2 * x2;
    return 0.03465f * (std::exp2(5.353f * x) - 1.0f) + 0.02876f * x + 0.11583f * x6;
}
/* hardware-calibrated SH-01A LFO rates: ORIGINAL (0.075..35.86 Hz, Probe 39) & ADVANCED (0.310..143.3 Hz, Probes 10/14/40) */
inline float lfoHz(int v, int mode)
{
    static constexpr float ORIG[33] = {
        0.075f,  0.098f,  0.128f,  0.166f,  0.218f,  0.289f,  0.385f,  0.496f,  0.676f,  0.918f,  1.236f,
        1.643f,  2.156f,  2.780f,  3.523f,  4.379f,  5.339f,  6.378f,  7.476f,  8.600f,  9.719f,  10.813f,
        11.873f, 12.915f, 13.946f, 15.010f, 16.177f, 17.564f, 19.281f, 21.566f, 24.692f, 29.190f, 35.864f};
    static constexpr float ADV[33] = {
        0.310f,  0.326f,  0.386f,  0.450f,  0.550f,  0.680f,  0.817f,  1.024f,  1.242f,  1.567f,  1.982f,
        2.409f,  3.037f,  3.674f,  4.589f,  5.710f,  6.809f,  8.340f,  9.817f,  11.807f, 14.092f, 16.200f,
        18.919f, 21.364f, 24.383f, 29.100f, 33.650f, 44.410f, 53.160f, 62.580f, 76.040f, 98.920f, 143.330f};
    return mode ? lutLin(ADV, unit(v)) : lutLin(ORIG, unit(v));
}
/* hardware-calibrated SH-01A IR3109 + BA662 ZDF 4-pole ladder resonance k (probes 01, 02, 13, 17, 22b, 34, 36) */
inline float vcfResK(int v)
{
    static constexpr float K[17] = {0.000f, 0.067f, 0.143f, 0.226f, 0.310f, 0.396f, 0.479f, 0.556f, 0.630f,
                                    0.706f, 0.782f, 0.856f, 0.928f, 1.010f, 1.095f, 1.215f, 1.355f};
    return lutLin(K, unit(v));
}
inline float vcfCutHz(float oct, float wmax)
{
    const float hzIdeal = 4.084f * fexp2(clampf(oct, -1.0f, 12.50f));
    return minf(hzIdeal / (1.0f + 2.4e-10f * hzIdeal * hzIdeal), wmax);
}
inline float vcfEffK(float kRaw, float hz)
{
    const float hf = hz * 1e-4f;
    return kRaw / (1.0f + 0.0450f * hf * hf * hf);
}
inline double lfoTriAt(double ph)
{
    return ph < 0.25 ? 4.0 * ph : ph < 0.75 ? 2.0 - 4.0 * ph : 4.0 * ph - 4.0;
}
inline void stepCvLpfLinear(double &y, double x0, double x1, double h, double wc, double &areaAcc)
{
    const double a = wc * h;
    if (a < 1e-4) {
        const double a2 = a * a;
        const double y1 = y + (x0 - y) * (a * (1.0 - 0.5 * a + a2 / 6.0)) +
                          (x1 - x0) * (a * (0.5 - a / 6.0 + a2 / 24.0));
        const double avg = y + (x0 - y) * (0.5 * a - a2 / 6.0) +
                           (x1 - x0) * (a / 6.0 - a2 / 24.0);
        areaAcc += avg * h;
        y = y1;
        return;
    }
    const double em = -std::expm1(-a);
    const double y1 = y + (x0 - y) * em + (x1 - x0) * (1.0 - em / a);
    areaAcc += (0.5 * (x0 + x1) - (y1 - y) / a) * h;
    y = y1;
}
inline double coef(double sec, double sr, double k) { return 1.0 - std::exp(-k / (std::max(sec, 1e-5) * sr)); }
} // namespace

// ES_REL falls 60 dB in 5.64 time constants, and a voice trim adds up to 3%.
float Engine::releaseTailSeconds(int r) { return 6.0f * releaseTau(r); }

/* ------------------------------------------------------------------- setup --- */
Engine::Engine()
{
    for (int i = 0; i < NPARAM; i++)
        P[i] = (int16_t)PARAMS[i].def;
    tab = blepTables();
    static constexpr float INIT_PH[4] = {0.0f, 0.6652f, 0.9162f, 0.5750f};
    static constexpr float INIT_SUB[4] = {-1.0f, -1.0f, 1.0f, -1.0f};
    static constexpr int INIT_SUBN[4] = {2, 2, 3, 2};
    uint32_t s = 0x51F15EEDu;
    for (int i = 0; i < VOICE_POOL; i++) {
        V[i].seed = 0x1234567u + 7919u * (uint32_t)i;
        V[i].own = rndF(s) * 0.5f;               /* subtle analogue per-voice offset */
        float rph = 0.5f + 0.5f * rndF(s);
        int rsn = (i + (int)(rndU(s) & 3u)) & 3;
        V[i].ph = i < 4 ? INIT_PH[i] : rph;      /* balanced incoherent phases for 4-voice unison + sub */
        V[i].subN = i < 4 ? INIT_SUBN[i] : rsn;
        V[i].sub = i < 4 ? INIT_SUB[i] : ((i & 1) ? 1.0f : -1.0f);
    }
    seqClear(sq);
}

void Engine::prepare(double sampleRate)
{
    sr = sampleRate > 1.0 ? (float)sampleRate : 44100.0f;
    for (auto &v : V) {
        uint32_t s = v.seed;
        float own = v.own, ph = v.ph, sub = v.sub;
        int subN = v.subN;
        v = Voice();
        v.seed = s;
        v.own = own;
        v.ph = ph;
        v.sub = sub;
        v.subN = subN;
    }
    nKeys = 0;
    std::memset(holdKeys, 0, sizeof holdKeys);
    arpN = 0;
    arpI = -1;
    arpDir = 1;
    arpRunning = arpLatched = false;
    lineNote = -1;
    playStep = -1;
    stepIdx = -1;
    stepHigh = false;
    pos = 0.0;
    loading = legatoNext = false;
    susOn = ktArmed = false;
    bendS = bendV = modS = modV = chPressureV = 0.0f;
    std::memset(mpeChBend, 0, sizeof mpeChBend);
    std::memset(mpeChSlide, 0, sizeof mpeChSlide);
    std::memset(mpeChPress, 0, sizeof mpeChPress);
    std::memset(outL, 0, sizeof outL);
    std::memset(outR, 0, sizeof outR);
    std::memset(nzBuf, 0, sizeof nzBuf);
    dcK = std::exp(-2.0f * PI * 10.6f / sr);
    dcL = dcR = dcxL = dcxR = 0.0f;
    nzPinkA = nzPinkB = nzLp1 = nzIc1 = nzIc2 = 0.0f;
    lfoPh = lfoHeld = lfoOut = lfoNz = lfoTri = lfoMod = lfoTriPrev = 0.0f;
    lfoTriState = lfoModState = lfoTriLp2 = lfoModLp2 = 0.0f;
    std::memset(lfoTriBuf, 0, sizeof lfoTriBuf);
    std::memset(lfoModBuf, 0, sizeof lfoModBuf);
    lfoTrigMask = lfoRelMask = 0;
    vcfCutS = unit(P[P_VCF_FREQ]);
    snapKnobs();
    hasLastPitch = false;
    gpos = CH;
    sumStage = {};
    analogTime = 0.0;
    thermal = 0.0f;
    midiOutCount = 0;
    blockRenderPos = 0;
}

void Engine::setPatch(const Program &p)
{
    bool assign = p.p[P_ASSIGN] != P[P_ASSIGN];
    for (int i = 0; i < NPATCH; i++)
        P[i] = (int16_t)clampf((float)p.p[i], (float)PARAMS[i].lo, (float)PARAMS[i].hi);
    P[P_VCF_HPF] = 0;
    vcfCutS = unit(P[P_VCF_FREQ]);
    snapKnobs();
    if (assign)
        allOff();
}

void Engine::snapKnobs()
{
    vcfEnvS = unit(P[P_VCF_ENV]);
    vcfModS = unit(P[P_VCF_MOD]);
    vcfKybdS = unit(P[P_VCF_KYBD]);
    vcoModS = unit(P[P_VCO_MOD]);
}

void Engine::setParam(int p, int v)
{
    if (p < 0 || p >= NPARAM)
        return;
    int old = P[p];
    P[p] = (int16_t)clampf((float)v, (float)PARAMS[p].lo, (float)PARAMS[p].hi);
    if (P[p] == old)
        return;
    switch (p) {
    case P_ASSIGN:
    case P_UNISON_POLY: allOff(); break;
    case P_UNISON_VOICES:
        if (P[P_ASSIGN] == AS_UNISON && !P[P_UNISON_POLY]) {
            const int active = (V[0].key == K_STACK && V[0].gate) ? V[0].note : -1;
            if (active >= 0)
                monoTo(active, true, false);
        }
        break;
    case P_ARP:
        if (P[p] == ARP_OFF) {
            arpRunning = arpLatched = false;
            arpN = 0;
            arpI = -1;
            lineTo(-1);
        } else if (old == ARP_OFF) {
            if (isPoly())
                for (auto &v : V)
                    if (v.key >= 0 && v.key != K_STACK && v.gate)
                        release(v);
            if (!P[P_SEQ_PLAY] && nKeys >= 2) {
                arpRebuild();
                startArp();
            } else if (!P[P_SEQ_PLAY] && nKeys == 1) {
                arpRebuild();
                lineTo(keys[0]);
            }
        }
        break;
    case P_SEQ_PLAY:
        playStep = -1;
        lineTo(-1);
        if (P[p]) {
            loading = false;
            if (!(hostSync && hostPlaying)) {
                pos = 0.0;
                stepIdx = 0;
                stepHigh = true;
                seqStepNext();
            }
        } else if (arpRunning) {
            // Keys skip the arpeggio while the sequence plays. Without this, it plays keys already let go.
            arpRebuild();
            arpRunning = arpN > 0;
        }
        break;
    case P_VCF_FREQ:
        if (voicesSounding() == 0)
            vcfCutS = unit(P[P_VCF_FREQ]);
        break;
    case P_VCF_ENV:
    case P_VCF_MOD:
    case P_VCF_KYBD:
    case P_VCO_MOD:
        if (voicesSounding() == 0)
            snapKnobs();
        break;
    case P_HOLD:
        if (!P[p] && !susOn)
            sustain(false);
        break;
    default: break;
    }
}

/* ------------------------------------------------------------------- notes --- */
void Engine::noteOn(int note, float velocity01, int channel)
{
    note = note < 0 ? 0 : note > 127 ? 127 : note;
    curNoteVel = clampf(velocity01, 0.01f, 1.0f);
    curNoteCh = channel < 1 ? 1 : channel > 16 ? 16 : channel;
    if (ktArmed) {                               /* KEY TRANSPOSE armed: this key sets it */
        setKeyTranspose(note - 60);
        ktArmed = false;
        return;
    }
    keyDown(note);
}
void Engine::noteOff(int note, int /*channel*/) { keyUp(note < 0 ? 0 : note > 127 ? 127 : note); }

void Engine::channelPressure(float v01) { chPressureV = clampf(v01, 0.0f, 1.0f); }
void Engine::polyAftertouch(int note, float v01)
{
    const float v = clampf(v01, 0.0f, 1.0f);
    for (auto &voice : V)
        if (voice.note == note)
            voice.polyAt = v;
}
void Engine::mpePitchBend(int channel, float normNeg1To1)
{
    const int idx = (channel < 1 ? 1 : channel > 16 ? 16 : channel) - 1;
    const float b = clampf(normNeg1To1, -1.0f, 1.0f);
    mpeChBend[idx] = b;
    for (auto &voice : V)
        if (voice.midiCh == idx + 1)
            voice.mpeBend = b;
}
void Engine::mpeSlide(int channel, float v01)
{
    const int idx = (channel < 1 ? 1 : channel > 16 ? 16 : channel) - 1;
    const float s = clampf(v01, 0.0f, 1.0f);
    mpeChSlide[idx] = s;
    for (auto &voice : V)
        if (voice.midiCh == idx + 1)
            voice.mpeSlide = s;
}
void Engine::mpePressure(int channel, float v01)
{
    const int idx = (channel < 1 ? 1 : channel > 16 ? 16 : channel) - 1;
    const float p = clampf(v01, 0.0f, 1.0f);
    mpeChPress[idx] = p;
    for (auto &voice : V)
        if (voice.midiCh == idx + 1)
            voice.mpePress = p;
}
void Engine::setMpeConfig(bool enabled, float bendRangeSemitones)
{
    mpeOn = enabled;
    mpeBendSemi = clampf(bendRangeSemitones, 1.0f, 96.0f);
}
void Engine::setMasterTuneCents(float cents) { masterTuneCents = clampf(cents, -1200.0f, 1200.0f); }
void Engine::setTuningCents(const float *cents128)
{
    if (!cents128) {
        std::memset(tuningCents, 0, sizeof tuningCents);
        return;
    }
    std::memcpy(tuningCents, cents128, sizeof tuningCents);
}
void Engine::setVintageDriftScale(float scale0To2) { vintageDriftScale = clampf(scale0To2, 0.0f, 2.5f); }
void Engine::setStereoVoiceSpread(float spread01) { stereoVoiceSpread = clampf(spread01, 0.0f, 1.0f); }
void Engine::setPolyphonyLimitOverride(int limit) { polyLimitOverride = limit < 0 ? 0 : limit > MAXV ? MAXV : limit; }
void Engine::setVoiceStealMode(int mode) { voiceStealMode = mode < 0 ? 0 : mode > 3 ? 3 : mode; }
void Engine::setNotePriorityOverride(int mode) { notePriorityMode = mode < 0 ? 0 : mode > 3 ? 3 : mode; }
void Engine::setPitchBendRangeOverride(int semitones) { bendRangeOverride = semitones < 0 ? 0 : semitones > 48 ? 48 : semitones; }
void Engine::setQualityOverride(int osFactor)
{
    qualityOverride = osFactor <= 0 ? 0 : osFactor == 1 ? 1 : osFactor == 2 ? 2 : 4;
}
void Engine::resetControllers()
{
    bendV = bendS = 0.0f;
    modV = modS = 0.0f;
    chPressureV = 0.0f;
    std::memset(mpeChBend, 0, sizeof mpeChBend);
    std::memset(mpeChSlide, 0, sizeof mpeChSlide);
    std::memset(mpeChPress, 0, sizeof mpeChPress);
    for (auto &v : V) {
        v.polyAt = v.mpeBend = v.mpeSlide = v.mpePress = 0.0f;
    }
    sustain(false);
}
void Engine::pushMidiOut(int note, bool on)
{
    if (note < 0 || note > 127 || midiOutCount >= 64)
        return;
    midiOutBuf[midiOutCount++] = {blockRenderPos, note, on};
}

void Engine::keyDown(int note)
{
    for (int i = 0; i < nKeys; i++)
        if (keys[i] == note)
            return;
    auto monoPick = [&]() -> int {
        if (nKeys <= 0)
            return -1;
        if (notePriorityMode == 2)
            return (int)*std::min_element(keys, keys + nKeys);
        if (notePriorityMode == 3)
            return (int)*std::max_element(keys, keys + nKeys);
        if (notePriorityMode == 1)
            return (int)keys[nKeys - 1];
        if (P[P_ENV_TRIG] != ET_GATE_TRIG)
            return (int)*std::min_element(keys, keys + nKeys);   // GATE and LFO: low-note priority (SH-101 manual p.29)
        return (int)keys[nKeys - 1];                             // GATE+TRIG: last-note priority
    };
    const bool wasHeld = nKeys > 0;
    const bool gateHeld = wasHeld || ((P[P_HOLD] || susOn) && V[0].key == K_STACK && V[0].gate);
    bool anyGated = false;
    for (const auto &v : V)
        if (v.gate) {
            anyGated = true;
            break;
        }
    if (P[P_ENV_TRIG] == ET_LFO && !wasHeld && !anyGated) {
        /* Probe 37/37b/37c: SH-01A hard-syncs LFO phase to 0 on 0->1 key-down in EnvTrg=LFO mode */
        lfoPh = 0.0f;
        lfoTrigMask = lfoRelMask = 0;
    }
    const int prevNote = monoPick();
    if (nKeys < NKEYS)
        keys[nKeys++] = (int8_t)note;
    holdKeys[note] = false;
    if (loading && sq.length < SEQ_STEPS) {      /* LOAD: the key is the next step (and heard) */
        sq.note[sq.length] = (uint8_t)note;
        sq.kind[sq.length] = legatoNext ? SK_LEGATO : SK_NOTE;
        legatoNext = false;
        if (++sq.length == SEQ_STEPS)
            loading = false;                     /* (all 100 loaded: back to playing, as the SH-01A) */
    }
    if (P[P_ARP] != ARP_OFF && !P[P_SEQ_PLAY]) {
        if (arpLatched && !wasHeld) {            /* HOLD's notes, then a new chord: it takes over */
            arpLatched = arpRunning = false;
            arpN = 0;
        }
        arpRebuild();
        if (!arpRunning && arpN >= 2) {          /* two keys or more: the arpeggio, from now */
            startArp();
        } else if (!arpRunning)
            lineTo(note);                        /* one key: played as it is */
        return;
    }
    if (isPoly()) {
        polyOn(note, note);
        return;
    }
    const int nextNote = monoPick();
    if (!wasHeld || nextNote != prevNote)
        monoTo(nextNote, gateHeld);
}

void Engine::keyUp(int note)
{
    int at = -1;
    for (int i = 0; i < nKeys; i++)
        if (keys[i] == note)
            at = i;
    if (at < 0)
        return;
    auto monoPick = [&]() -> int {
        if (nKeys <= 0)
            return -1;
        if (notePriorityMode == 2)
            return (int)*std::min_element(keys, keys + nKeys);
        if (notePriorityMode == 3)
            return (int)*std::max_element(keys, keys + nKeys);
        if (notePriorityMode == 1)
            return (int)keys[nKeys - 1];
        if (P[P_ENV_TRIG] != ET_GATE_TRIG)
            return (int)*std::min_element(keys, keys + nKeys);
        return (int)keys[nKeys - 1];
    };
    const int prevNote = monoPick();
    for (int i = at; i < nKeys - 1; i++)
        keys[i] = keys[i + 1];
    nKeys--;
    bool held = P[P_HOLD] || susOn;
    if (P[P_ARP] != ARP_OFF && !P[P_SEQ_PLAY]) {
        // A key struck while the sequence played has its own POLY voice.
        polyOff(note);
        if (held) {
            arpLatched = true;                   /* HOLD: the notes go on without the keys */
            return;
        }
        arpRebuild();
        if (arpN == 0) {
            arpRunning = false;
            lineTo(-1);
        } else if (!arpRunning)
            lineTo(keys[nKeys - 1]);
        return;
    }
    if (isPoly()) {
        if (held) {
            holdKeys[note] = true;
            return;
        }
        polyOff(note);
        return;
    }
    if (held && nKeys == 0) {                    /* MONO/UNISON/CHORD: sustain holds only when last key released */
        holdKeys[note] = true;
        return;
    }
    const int nextNote = monoPick();
    if (nextNote != prevNote)
        monoTo(nextNote, true);
}

int Engine::stackNotes(int note, int *notes, float *detPos, float *panPos) const
{
    switch (P[P_ASSIGN]) {
    case AS_UNISON: {
        const int n = P[P_UNISON_VOICES];
        for (int j = 0; j < n; j++) {
            notes[j] = note;
            detPos[j] = unisonPos(j, n);
            panPos[j] = unisonPan(j, n);
        }
        return n;
    }
    case AS_CHORD: {
        int n = 0;
        notes[n] = note;                         /* voice 1: always the key */
        detPos[n] = 0.0f;
        panPos[n++] = 0.0f;
        for (int k = 0; k < 3; k++)
            if (P[P_CHORD2 + 2 * k]) {
                notes[n] = std::min(127, std::max(0, note + P[P_SHIFT2 + 2 * k]));
                detPos[n] = 0.0f;
                panPos[n++] = 0.0f;
            }
        return n;
    }
    default:
        notes[0] = note;
        detPos[0] = 0.0f;
        panPos[0] = 0.0f;
        return 1;
    }
}

void Engine::setAnalogUnison(int model, float vintage, float body)
{
    unison = {model, clampf(vintage, 0.0f, 1.0f), clampf(body, 0.0f, 1.0f)};
}

void Engine::assignStack(int note, int count, const int *indices, bool legato)
{
    if (count < 1)
        return;
    const bool analog = unison.model && count >= 4;
    const bool subOnly = P[P_MIX_SUB] && !P[P_MIX_SAW] && !P[P_MIX_PULSE];
    const int divider = P[P_MIX_SUB_TYPE] == ST_1OCT ? 2 : 4;
    const int octaves = RANGE_OCTAVES[P[P_VCO_RANGE]] + P[P_OCTAVE] - OCT_M;
    const float pitch = static_cast<float>(note + 12 * octaves + keyTrans);
    const float hz = hzOf(pitch);
    const bool sameStack = analog && legato && !indices && V[0].stack == count;
    bool select = analog && !legato && P[P_PORTA_MODE] != PM_ON;
    float phases[MAXV];
    int slots[MAXV];
    for (int j = 0; j < count; ++j) {
        const int index = indices ? indices[j] : j;
        Voice &v = V[index];
        slots[j] = sameStack ? v.slot : j;
        v.stack = count;
        if (!analog || v.gate || v.stage != ES_IDLE || v.pendNote >= 0) {
            select = false;
            continue;
        }

        // Skip the muted oscillator forward in constant time, including divider carries.
        if (!v.used) {
            v.ph = 0.5f + 0.5f * openam_unison::trim(static_cast<uint32_t>(index), 13);
            v.subN = (int)((1.0f + openam_unison::trim(static_cast<uint32_t>(index), 14)) * 2.0f) & 3;
            v.sub = (v.subN & 1) ? -1.0f : 1.0f;
        }
        const double inc = v.sm[SM_INC] > 0.0f ? v.sm[SM_INC] : hz / sr;
        const double phase = v.ph + inc * static_cast<double>(v.idleSamples);
        const uint64_t wraps = static_cast<uint64_t>(phase);
        v.ph = static_cast<float>(phase - std::floor(phase));
        v.subN = (v.subN + int(wraps & 3)) & 3;
        if (divider == 2 && (wraps & 1))
            v.sub = -v.sub;
        if (divider == 4)
            v.sub = P[P_MIX_SUB_TYPE] == ST_2OCT ? (v.subN < 2 ? 1.0f : -1.0f) : SUB2P[v.subN];
        phases[j] = v.ph;
        if (subOnly) {
            const int cycle = divider == 4 ? v.subN : int(v.sub < 0.0f);
            phases[j] = (v.ph + static_cast<float>(cycle)) / static_cast<float>(divider);
        }
    }
    if (select)
        openam_unison::chooseSlots(slots, phases, count, subOnly ? hz / static_cast<float>(divider) : hz,
                                   P[P_UNISON_DETUNE], unison, ageN + 1);
    for (int j = 0; j < count; ++j)
        V[indices ? indices[j] : j].slot = slots[j];
}

void Engine::monoTo(int note, bool legato, bool allowRetrig)
{
    int notes[MAXV];
    float detPos[MAXV], panPos[MAXV];
    const int n = note < 0 ? 0 : stackNotes(note, notes, detPos, panPos);
    const bool stacking = P[P_ASSIGN] == AS_UNISON;
    const bool resize = stacking && unison.model && legato && !allowRetrig && n > 0 && std::max(n, V[0].stack) >= 4;
    if (stacking)
        assignStack(note, n, nullptr, legato);
    const float gain = stacking ? unisonGain(n, false) : 1.0f;
    const int pm = P[P_PORTA_MODE];
    // AUTO does not glide between arpeggio steps (SH-101 manual p.32).
    const bool arpLine = arpRunning && P[P_ARP] != ARP_OFF && !P[P_SEQ_PLAY];
    for (int j = 0; j < MAXV; j++) {
        Voice &v = V[j];
        const bool mine = v.key == K_STACK && v.gate;
        if (j >= n) {
            if (mine) {
                release(v);
                if (resize)
                    v.fade = 0.9999f;
            }
            continue;
        }
        if (!stacking)
            v.stack = 1;
        const bool cont = legato && mine;
        const bool canGlide = hasLastPitch && (pm == PM_ON || (pm == PM_AUTO && cont && !arpLine));
        startVoice(v, K_STACK, notes[j], detPos[j], panPos[j], gain, cont, canGlide, allowRetrig);
        if (resize && !cont) {
            // Join the held envelope and keep the new oscillator's own phase.
            v.pitch = V[0].pitch;
            v.stage = V[0].stage;
            v.env = V[0].env;
            v.envOvs = V[0].envOvs;
            v.amp = V[0].amp;
            v.stackGain = 0.0f;
        }
    }
    if (note >= 0) {
        lastPitch = (float)note;
        hasLastPitch = true;
    }
}

void Engine::polyOn(int key, int note)
{
    const bool polyUni = P[P_ASSIGN] == AS_UNISON && P[P_UNISON_POLY] != 0;
    const int count = polyUni ? P[P_UNISON_VOICES] : 1;
    const int requestedVoices = polyLimitOverride > 0 ? polyLimitOverride : POLY_VOICES[P[P_VOICES]];
    const int maxNotes = std::max(1, std::min(requestedVoices, VOICE_POOL / count));
    const int limit = maxNotes * count;
    int chosen[MAXV];
    const int got = pickPolyVoices(key, note, count, limit, chosen);
    if (got <= 0)
        return;
    const int pm = P[P_PORTA_MODE];
    const bool glide = hasLastPitch && (pm == PM_ON || (pm == PM_AUTO && nKeys > 1));
    assignStack(note, got, chosen, false);
    const float gain = unisonGain(got, true);
    const uint32_t noteAge = ++ageN;
    for (int j = 0; j < got; j++) {
        Voice &v = V[chosen[j]];
        const float detPos = unisonPos(j, got);
        const float panPos = unisonPan(j, got);
        /* probe_16 verified: SH-01A reuses releasing same-key voices and steals oldest voice directly from its
         * current envelope level without fading to zero (16-sample param smoothing keeps pitch/cutoff click-free). */
        startVoice(v, key, note, detPos, panPos, gain, false, glide);
        v.age = noteAge;
    }
    lastPitch = (float)note;
    hasLastPitch = true;
}

void Engine::polyOff(int key)
{
    for (auto &v : V) {
        if (v.pendKey == key)
            v.pendNote = v.pendKey = -1;         /* (let go before it began) */
        if (v.key == key && v.gate)
            release(v);
    }
}

int Engine::pickPolyVoices(int key, int note, int count, int limit, int *out)
{
    /* collect count voices in [0, limit): same key already active, idle (preferring last note), oldest releasing,
     * then steal the oldest gated note as a group; never the stack's while the line plays on it */
    bool picked[VOICE_POOL] = {};
    int found = 0;
    auto take = [&](int idx) {
        picked[idx] = true;
        out[found++] = idx;
    };
    auto ownerOf = [](const Voice &v) { return v.pendNote >= 0 ? v.pendKey : v.key; };
    auto takeKey = [&](int targetKey, bool activeOnly) {
        for (int i = 0; i < VOICE_POOL; i++) {
            Voice &v = V[i];
            if (picked[i] || ownerOf(v) != targetKey)
                continue;
            if (activeOnly && !v.gate && v.pendNote < 0)
                continue;
            if (i < limit && found < count) {
                take(i);
                continue;
            }
            if (v.pendKey == targetKey)
                v.pendNote = v.pendKey = -1;
            if (v.key == targetKey && v.gate)
                release(v);
        }
    };
    auto oldest = [&](auto pred) {
        int best = -1;
        uint32_t bestAge = 0xFFFFFFFFu;
        for (int i = 0; i < limit; i++)
            if (!picked[i] && pred(V[i]) && V[i].age < bestAge) {
                best = i;
                bestAge = V[i].age;
            }
        return best;
    };
    takeKey(key, false);                         /* SH-01A POLY: reuse same-key active OR releasing voice */
    for (int i = 0; i < limit && found < count; i++) {
        const Voice &v = V[i];
        if (!picked[i] && v.stage == ES_IDLE && !v.gate && v.pendNote < 0 && v.note == note && v.used)
            take(i);
    }
    while (found < count) {
        const int best = oldest([](const Voice &v) { return v.stage == ES_IDLE && !v.gate && v.pendNote < 0; });
        if (best < 0)
            break;
        take(best);
    }
    while (found < count) {
        const int best = oldest([](const Voice &v) { return !v.gate && v.pendNote < 0 && v.key != K_STACK; });
        if (best < 0)
            break;
        take(best);
    }
    while (found < count) {
        int victim = -1;
        if (voiceStealMode == 1) {
            float quietest = 1e9f;
            for (int i = 0; i < limit; i++)
                if (!picked[i] && !(V[i].key == K_STACK && V[i].gate) && V[i].level < quietest) {
                    quietest = V[i].level;
                    victim = i;
                }
        } else if (voiceStealMode == 2) {
            int lowest = 999;
            for (int i = 0; i < limit; i++)
                if (!picked[i] && !(V[i].key == K_STACK && V[i].gate) && V[i].note < lowest) {
                    lowest = V[i].note;
                    victim = i;
                }
        } else if (voiceStealMode == 3) {
            int highest = -1;
            for (int i = 0; i < limit; i++)
                if (!picked[i] && !(V[i].key == K_STACK && V[i].gate) && V[i].note > highest) {
                    highest = V[i].note;
                    victim = i;
                }
        } else {
            victim = oldest([](const Voice &v) { return !(v.key == K_STACK && v.gate); });
        }
        if (victim < 0)
            break;
        takeKey(ownerOf(V[victim]), false);
    }
    return found;
}

void Engine::startVoice(Voice &v, int key, int note, float detPos, float panPos, float gain, bool cont, bool glide, bool allowRetrig)
{
    /* probe_21 verified: POLY portamento always starts from lastPitch (even reusing same key); MONO/UNISON/CHORD use v.pitch */
    const double from = (cont || (v.used && !isPoly())) ? v.pitch : lastPitch;
    v.key = key;
    v.note = note;
    v.detPos = detPos;
    v.panPos = panPos;
    v.idleSamples = 0;
    if (v.stage == ES_IDLE) {
        v.body = {};
        v.stackGain = gain;
    }
    v.gain = gain;
    v.midiCh = curNoteCh;
    v.vel = curNoteVel;
    v.polyAt = 0.0f;
    v.mpeBend = mpeOn ? mpeChBend[curNoteCh - 1] : 0.0f;
    v.mpeSlide = mpeOn ? mpeChSlide[curNoteCh - 1] : 0.0f;
    v.mpePress = mpeOn ? mpeChPress[curNoteCh - 1] : 0.0f;
    const int voiceIdx = (int)(&v - V);
    v.spreadPan = ((voiceIdx & 1) ? 1.0f : -1.0f) * (0.35f + 0.65f * ((float)((voiceIdx >> 1) & 3) / 3.0f));
    v.target = (float)note;
    v.gate = true;
    v.fade = 1.0f;
    v.pendNote = v.pendKey = -1;
    v.pitch = glide ? from : (float)note;
    v.glide = glide;
    v.used = true;
    if (cont) {                                  /* legato: on it goes; GATE+TRIG strikes the envelope again */
        if (allowRetrig && P[P_ENV_TRIG] == ET_GATE_TRIG)
            retrigger(v);
        return;
    }
    v.age = ++ageN;
    if (v.stage == ES_IDLE) {
        v.env = v.envOvs = 0.0f;
        v.amp = 0.0f;
        v.hp1 = v.hp2 = 0.0f;
        v.prevG = -1.0f;
        v.smOk = false;
        const float k0 = vcfResK(P[P_VCF_RES]);
        const int os = effectiveOs();
        const float fos = sr * (float)os;
        const float hz = vcfCutHz(vcfBaseOct(v), 0.43f * fos);
        const float k = vcfEffK(k0, hz);
        if (k > 1.005f) {
            /* SH-01A self-oscillation free-runs continuously in the VCF; pre-seed the 4-pole BA662 limit-cycle eigenvector
             * converted from output phasors Y_i to trapezoidal integrator states S_i = Re((1 - j*g) * Y_i). */
            const float d = std::sqrt(k - 1.0f);
            const float hopfBloom = clampf((k - 1.05f) * (1.0f / 0.20f), 0.28f, 1.0f);
            const float a3 = (d / (1.0f + 1.32f * d)) * hopfBloom;
            const float g = tanW(minf(hz * (PI / fos), 1.35f));
            const float c = sinTurn(v.ph + 0.25f), s = sinTurn(v.ph);
            const float r0 = 2.8284271f * a3, r1 = 1.4142136f * a3, r3 = 0.70710678f * a3;
            v.f[0] = r0 * (c + g * s);
            v.f[1] = r1 * ((c + s) + g * (s - c));
            v.f[2] = r1 * (s - g * c);
            v.f[3] = r3 * ((s - c) - g * (c + s));
        } else {
            v.f[0] = v.f[1] = v.f[2] = v.f[3] = 0.0f;
        }
    }
    if (P[P_ENV_TRIG] == ET_LFO && lfoPh >= 0.5f) {
        /* Probe 37c: a voice starting during the LFO low half-cycle waits for the next rising edge */
        // A releasing ENV keeps releasing until then. Cutting it to 0 clicks.
        if (v.stage != ES_IDLE)
            v.stage = ES_REL;
        return;
    }
    retrigger(v);
}

void Engine::retrigger(Voice &v)
{
    v.env = std::min(v.env + v.envOvs, 1.0);     /* (from where it is: an analogue envelope's attack) */
    v.envOvs = 0.0f;
    v.stage = ES_ATT;
}

void Engine::release(Voice &v)
{
    v.gate = false;
    if (v.stage != ES_IDLE)
        v.stage = ES_REL;
}

void Engine::sustain(bool on)
{
    susOn = on;
    if (on || P[P_HOLD])
        return;
    /* the pedal and HOLD both up: what the keys no longer hold stops */
    if (arpLatched) {
        arpLatched = false;
        arpRebuild();
        if (arpN == 0) {
            arpRunning = false;
            lineTo(-1);
        }
    }
    for (int n = 0; n < 128; n++)
        if (holdKeys[n]) {
            holdKeys[n] = false;
            if (isPoly())
                polyOff(n);
        }
    if (!isPoly() && nKeys == 0 && lineNote < 0)
        monoTo(-1, false);
}

void Engine::bend(float v) { bendV = clampf(v, -1.0f, 1.0f); }
void Engine::modWheel(float v) { modV = clampf(v, 0.0f, 1.0f); }

void Engine::allOff()
{
    nKeys = 0;
    arpN = 0;
    arpI = -1;
    arpRunning = arpLatched = false;
    lineNote = -1;
    for (bool &h : holdKeys)
        h = false;
    for (auto &v : V) {
        v.pendNote = v.pendKey = -1;
        release(v);
    }
}

void Engine::panic()
{
    allOff();
    for (auto &v : V) {
        v.stage = ES_IDLE;
        v.env = v.envOvs = v.amp = v.level = 0.0f;
        v.key = -1;
        v.fade = 1.0f;
        v.f[0] = v.f[1] = v.f[2] = v.f[3] = 0.0f;
        v.hp1 = v.hp2 = 0.0f;
        v.os1 = {};
        v.os2 = {};
        v.osLast = 0;
        v.osJump = v.yLast[0] = v.yLast[1] = 0.0f;
        v.osMix = 1.0f;
        v.osOutMix = 1.0f;
        v.ring.clear();
        v.smOk = false;
    }
    dcL = dcR = dcxL = dcxR = 0.0f;
    nzPinkA = nzPinkB = nzLp1 = nzIc1 = nzIc2 = 0.0f;
    bendS = bendV = 0.0f;
    modS = modV = 0.0f;
    chPressureV = 0.0f;
    std::memset(mpeChBend, 0, sizeof mpeChBend);
    std::memset(mpeChSlide, 0, sizeof mpeChSlide);
    std::memset(mpeChPress, 0, sizeof mpeChPress);
    vcfCutS = unit(P[P_VCF_FREQ]);
    snapKnobs();
    susOn = false;
    loading = false;
    hasLastPitch = false;
    gpos = CH;
    sumStage = {};
    analogTime = 0.0;
    thermal = 0.0f;
    midiOutCount = 0;
}

void Engine::host(bool playing_, double ppq, double bpm, bool sync)
{
    hostSync = sync;
    if (bpm > 10.0)
        hostBpm = bpm;
    if (playing_ && !hostPlaying)
        stepIdx = (long)std::floor(ppq * STEPS_PER_BEAT[P[P_ARP_SCALE]]) - 1;
    else if (sync && playing_ && ppq < hostPpq - 1e-3)
        stepIdx = (long)std::floor(ppq * STEPS_PER_BEAT[P[P_ARP_SCALE]]) - 1;
    hostPlaying = playing_;
    hostPpq = ppq;
    // The next chunk starts after this one's remaining samples. Without this, odd block sizes move steps by one chunk.
    if (sync && playing_)
        pos = ppq + (gpos < CH ? CH - gpos : 0) * hostBpm / (60.0 * sr);
}

/* ------------------------------------------------------- the arpeggio, the sequencer --- */
void Engine::lineTo(int note)
{
    if (lineNote >= 0 && lineNote != note)
        pushMidiOut(lineNote, false);
    if (note >= 0 && note != lineNote)
        pushMidiOut(note, true);
    bool legato = lineNote >= 0 && note >= 0;
    lineNote = note;
    if (note < 0 && !isPoly() && nKeys > 0 && P[P_ARP] == ARP_OFF && !P[P_SEQ_PLAY])
        return;                                  /* (the keys play again: theirs, not the line's) */
    monoTo(note, legato);
}

void Engine::arpRebuild()
{
    if (arpLatched && nKeys == 0)
        return;                                  /* (held: the notes stay) */
    arpN = nKeys;
    for (int i = 0; i < nKeys; i++)
        arpNotes[i] = keys[i];
    std::sort(arpNotes, arpNotes + arpN);
}

void Engine::startArp()
{
    arpRunning = true;
    arpI = -1;
    const bool followHost = hostSync && hostPlaying;
    if (!followHost)
        pos = 0.0;
    /* Use the key's timestamp to pick the nearest step even inside a partial 16-sample chunk. */
    const double start = followHost ? hostPpq + blockRenderPos * hostBpm / (60.0 * sr) : 0.0;
    stepIdx = (long)std::floor(start * STEPS_PER_BEAT[P[P_ARP_SCALE]] + 0.5);
    stepHigh = true;
    arpStep();
}

void Engine::arpStep()
{
    if (arpN == 0)
        return;
    int oct = P[P_ARP_RANGE] ? 2 : 1, total = arpN * oct;
    switch (P[P_ARP]) {
    case ARP_DOWN: arpI = arpI <= 0 || arpI >= total ? total - 1 : arpI - 1; break;
    case ARP_UD:                                 /* C E G E C E G: the ends once */
        if (total == 1)
            arpI = 0;
        else if (arpI < 0 || arpI >= total) {
            arpI = 0;
            arpDir = 1;
        } else {
            arpI += arpDir;
            if (arpI >= total) {
                arpI = total - 2;
                arpDir = -1;
            } else if (arpI < 0) {
                arpI = 1;
                arpDir = 1;
            }
        }
        break;
    default: arpI = arpI + 1 >= total ? 0 : arpI + 1;
    }
    int note = arpNotes[arpI % arpN] + 12 * (arpI / arpN);
    while (note > 127)
        note -= 12;
    lineTo(note);                                /* (the gate stays open: the trigger switch says what strikes) */
}

void Engine::seqLoad(bool on)
{
    loading = on;
    legatoNext = false;
    if (on)
        seqClear(sq);                            /* (LOAD writes from the first step) */
}
void Engine::seqRest()
{
    if (!loading || sq.length >= SEQ_STEPS)
        return;
    sq.note[sq.length] = 0;
    sq.kind[sq.length] = SK_REST;
    if (++sq.length == SEQ_STEPS)
        loading = false;
}
void Engine::seqLegato()
{
    if (loading)
        legatoNext = true;
}
void Engine::setSeq(const SeqData &s)
{
    sq = s;
    if (sq.length > SEQ_STEPS)
        sq.length = SEQ_STEPS;
}
int Engine::seqStep() const { return P[P_SEQ_PLAY] ? playStep : loading ? (int)sq.length : -1; }

void Engine::seqStepNext()
{
    if (sq.length == 0)
        return;
    playStep = (playStep + 1) % sq.length;
    if (sq.kind[playStep] == SK_REST)
        lineTo(-1);
    else
        lineTo(sq.note[playStep]);               /* (a NOTE step's gate closed half a step ago: it strikes anew) */
}

void Engine::clockChunk()
{
    float dt = (float)CH / sr;
    bpmCur = hostSync ? (float)hostBpm : (float)P[P_TEMPO];
    /* advance sub-block position every 16 samples even under host sync so arp/seq never quantize to host buffer size */
    pos += (double)(dt * bpmCur / 60.0f);
    double x = pos * STEPS_PER_BEAT[P[P_ARP_SCALE]];
    long s = (long)std::floor(x);
    if (s < stepIdx - 1 || s > stepIdx + 64)     /* (the host jumped: from here) */
        stepIdx = s - 1;
    if (s > stepIdx) {
        stepIdx = s;
        stepHigh = true;
        if (arpRunning && P[P_ARP] != ARP_OFF && !P[P_SEQ_PLAY])
            arpStep();
        if (P[P_SEQ_PLAY])
            seqStepNext();
    } else if (stepHigh && s == stepIdx && x - (double)s >= 0.5) {
        stepHigh = false;
        /* the step's second half: the sequencer's gate closes, unless the next step is joined to this one */
        if (P[P_SEQ_PLAY] && playStep >= 0 && sq.length > 0 && sq.kind[(playStep + 1) % sq.length] != SK_LEGATO)
            lineTo(-1);
    }
}

int Engine::effectiveOs() const
{
    int os = qualityOverride > 0 ? qualityOverride : (P[P_QUALITY] ? 4 : 2); /* HIGH 4x, ECO 2x */
    if (sr > 80000.0f && os > 1)
        os = std::max(1, os / 2);
    if (sr > 160000.0f)
        os = 1;
    return os;
}

float Engine::vcfBaseOct(const Voice &v) const
{
    const float transSemi = 12.0f * (float)(P[P_OCTAVE] - OCT_M) + (float)keyTrans;
    const float atExpr = maxf(chPressureV, maxf(v.polyAt, mpeOn ? v.mpePress : 0.0f));
    const float slideExpr = mpeOn ? v.mpeSlide : 0.0f;
    return vcfCutS * 11.641f +
           vcfKybdS * ((float)v.pitch + transSemi - 36.0f) * (0.9985f / 12.0f) +
           lfoMod * 3.875f * vcfModS + bendS * unit(P[P_BEND_VCF]) * 1.955f +
           atExpr * 1.6f + slideExpr * 2.2f + (v.own * vintageDriftScale) * 0.01f;
}

/* --------------------------------------------------------------- the voice --- */
void Engine::voiceChunk(Voice &v, float *Lo, float *Ro)
{
    const float dt = (float)CH / sr, isr = 1.0f / sr;
    /* portamento, and the slow wander of an analogue VCO */
    if (v.glide && P[P_PORTA_MODE] == PM_OFF)
        v.glide = false;
    v.pitch = v.glide ? v.pitch + (v.target - v.pitch) * coef(portaSec(P[P_PORTA_TIME]), sr / (float)CH, 1.0f) : v.target;
    if (--v.driftN <= 0) {
        v.driftTo = rndF(v.seed) * 2.0f;
        v.driftN = (int)((0.3f + 0.5f * (float)(rndU(v.seed) & 1023u) / 1023.0f) / dt);
    }
    v.drift += (v.driftTo - v.drift) * (1.0f - std::exp(-dt / 0.4f));
    const float vcoMod = vcoModS, modDepth = unit(P[P_MOD_DEPTH]);
    const float vcoModDepth = vcoMod * (0.97f + 19.24f * vcoMod * vcoMod);
    const float wheelDepth = modS * 8.90f * modDepth;
    const bool hasLfoPitch = vcoModDepth > 1e-6f || wheelDepth > 1e-6f;
    const bool analog = unison.model && v.stack >= 4;
    const float vintage = analog ? unison.vintage : 0.0f;
    const auto card = static_cast<uint32_t>(&v - V);
    const auto trim = [card, vintage](uint32_t lane) {
        if (vintage <= 0.0f)
            return 0.0f;
        return vintage * openam_unison::trim(card, lane);
    };
    const float detPos = analog ? unison.detune(v.slot, v.stack) : v.detPos;
    const float det = detPos * (float)P[P_UNISON_DETUNE];
    float calibration = (v.drift + v.own) * vintageDriftScale;
    if (analog) {
        calibration = 1.2f * trim(0) + 0.24f * trim(1) * ((float)v.pitch - 60.0f) / 12.0f;
        const float drift = 0.7f * openam_unison::wander(card, analogTime);
        calibration += vintage * (drift + thermal) * vintageDriftScale;
    }
    const float transSemi = 12.0f * (float)(P[P_OCTAVE] - OCT_M) + (float)keyTrans;
    // Hardware-measured SH-01A BENDER VCO curve spans 0..2400 cents; default 2-semitone override applies when slider is 0.
    const float bv = unit(P[P_BEND_VCO]);
    const float sliderBend = 24.0f * bv * (1.0f + 0.14f * (1.0f - bv));
    const bool useOverride = bendRangeOverride > 0 && (P[P_BEND_VCO] == 0 || bendRangeOverride != 2);
    const float bendRange = useOverride ? (float)bendRangeOverride : sliderBend;
    const int clampedNote = v.note < 0 ? 0 : v.note > 127 ? 127 : v.note;
    const float microCents = masterTuneCents + tuningCents[clampedNote];
    const float mpeBendOffset = mpeOn ? (v.mpeBend * mpeBendSemi) : 0.0f;
    const float baseSemis = (float)v.pitch + 12.0f * (float)RANGE_OCTAVES[P[P_VCO_RANGE]] + transSemi +
                  ((float)P[P_TUNE] + microCents) * 0.01f + bendS * bendRange + mpeBendOffset + (det + calibration) * 0.01f;
    const int os = effectiveOs();
    const float fos = sr * (float)os, iso = 1.0f / (float)os, wmax = 0.43f * fos, piOverFos = PI / fos;
    /* PULSE WIDTH: hardware-measured duty(x) = 0.4950 - 0.4645*x; LFO PWM taps triangle core bipolar (3%..97%) */
    const float pwAmt = unit(P[P_VCO_PW]);
    const bool lfoPwm = P[P_VCO_PWM_SRC] == PS_LFO;
    float pwTgt = 0.4950f - 0.4645f * pwAmt;
    if (lfoPwm)
        pwTgt = clampf(0.4950f - 0.4645f * pwAmt * lfoTri, 0.03f, 0.97f);
    if (P[P_VCO_PWM_SRC] == PS_ENV)
        pwTgt = clampf(0.4950f - 0.4570f * pwAmt * ((float)v.env + v.envOvs), 0.030f, 0.495f);
    /* the VCF: hardware-calibrated SH-01A curve (probes 02, 19: 4.084 Hz * 2^(11.641*x) with 96 kHz ACB warping, KYBD C2=36) */
    const float vcfLfoScale = 3.875f * vcfModS;
    float oct0 = vcfBaseOct(v) - lfoMod * vcfLfoScale;
    float pwTrim = 0.0f;
    if (analog) {
        oct0 += 0.022f * trim(2) - v.own * vintageDriftScale * 0.01f;
        pwTrim = 0.005f * trim(3);
        pwTgt = clampf(pwTgt + pwTrim, 0.03f, 0.97f);
    }
    const float ve = vcfEnvS;
    const float envOct = ve * (1.8024f + ve * (3.4965f + ve * (-1.1672f + ve * 3.5548f)));
    float tgt[NSM];
    tgt[SM_INC] = minf(hzOf(baseSemis) * isr, 0.45f);
    tgt[SM_PW] = pwTgt;
    tgt[SM_GP] = 0.318f * unit(P[P_MIX_PULSE]);
    tgt[SM_GS] = 0.450f * unit(P[P_MIX_SAW]);
    tgt[SM_GB] = 0.299f * unit(P[P_MIX_SUB]);
    tgt[SM_GN] = 1.525f * unit(P[P_MIX_NOISE]);
    tgt[SM_CUT] = oct0;
    tgt[SM_RES] = vcfResK(P[P_VCF_RES]);
    const float hpfAmt = unit(P[P_VCF_HPF]);
    tgt[SM_HPF] = hpfAmt;
    const float panPos = analog ? openam_unison::pan(v.slot, v.stack) : v.panPos;
    const float uniPan = panPos * (float)P[P_UNISON_SPREAD] * 0.01f;
    const float pan = analog ? uniPan + (panPos - uniPan) * stereoVoiceSpread
                             : clampf(uniPan + (v.panPos == 0.0f ? v.spreadPan * stereoVoiceSpread : 0.0f), -1.0f, 1.0f);
    const float slew = 1.0f - std::exp(-isr / 0.004f);
    const bool filterBody = (analog && unison.body > 0.0f) || std::fabs(v.body.gain) > 1e-5f;
    if (analog) {
        tgt[SM_GN] /= std::sqrt(static_cast<float>(v.stack));
        tgt[SM_RES] *= 1.0f + 0.015f * trim(4);
    }
    if (filterBody) {
        const bool main = P[P_MIX_SAW] || P[P_MIX_PULSE];
        const int div = P[P_MIX_SUB_TYPE] == ST_1OCT ? 2 : 4;
        const bool sub = P[P_MIX_SUB] != 0;
        const float root = hzOf(baseSemis - (det + calibration) * 0.01f) * isr;
        v.body.tune(main ? root : root / static_cast<float>(div), main && sub ? div : 0, v.slot, v.stack,
                    analog && (main || sub) ? unison.body : 0.0f, v.smOk ? slew : 1.0f);
    }
    const float panAng = (pan + 1.0f) * (PI * 0.25f);
    tgt[SM_PANL] = pan == 0.0f ? 1.0f : std::cos(panAng) * SQRT2;
    tgt[SM_PANR] = pan == 0.0f ? 1.0f : std::sin(panAng) * SQRT2;
    const float ramp = v.transition.advance(analog ? v.stack : 0, dt, !v.smOk);
    if (ramp < 1.0f) {
        for (int i : {SM_PANL, SM_PANR, SM_GN})
            tgt[i] = v.sm[i] + ramp * (tgt[i] - v.sm[i]);
    }
    if (!v.smOk) {
        std::memcpy(v.sm, tgt, sizeof tgt);
        v.smOk = true;
    }
    float cur[NSM], stp[NSM];
    for (int i = 0; i < NSM; i++) {
        cur[i] = v.sm[i];
        stp[i] = (tgt[i] - v.sm[i]) * (1.0f / (float)CH);
        v.sm[i] = tgt[i];
    }
    const bool hpfOn = tgt[SM_HPF] > 0.0f || cur[SM_HPF] > 0.0f;
    const float hpfMid = 0.5f * (hpfAmt + cur[SM_HPF]);
    const float hpg = hpfOn ? std::tan(minf(PI * 20.0f * fexp2(hpfMid * 7.643856f) * isr, 1.3f)) : 0.0f;
    const float hpa1 = hpfOn ? 1.0f / (1.0f + hpg * (hpg + SQRT2)) : 0.0f;
    const float hpa2 = hpg * hpa1, hpa3 = hpg * hpa2;
    if (!hpfOn)
        v.hp1 = v.hp2 = 0.0f;
    /* the ADSR's and the GATE's speeds; probe_28/28b verified SH-01A IR3R01 fast-attack comparator overshoot:
     * for A < 8 PRM, attack peaks at ~1.034 then drops via ~8-9 ms ringback onto a 0.973 decay base; for A >= 8,
     * attack peaks cleanly at 0.990 with ~5% slower decay (matching releaseTau). */
    const float S = unit(P[P_ENV_S]);
    const int aPrm = P[P_ENV_A];
    const float aFast = aPrm <= 0 ? 1.0f : aPrm <= 4 ? (1.0f - 0.175f * (float)aPrm)
                                                     : aPrm < 8 ? 0.30f * (1.0f - 0.25f * (float)(aPrm - 4)) : 0.0f;
    const float eTrip = maxf(0.994f - 0.018f * aFast, S);
    const float ePeak = maxf(0.994f + 0.040f * aFast, eTrip);
    const float tauD = decayTau(P[P_ENV_D]) * (1.0f + 0.04f * (1.0f - aFast));
    const float tauR = releaseTau(P[P_ENV_R]);
    const float tauOvs = 1.0f / (1.0f / 0.0096f + 1.0f / maxf(0.0004f, 0.35f * (v.stage == ES_REL ? tauR : tauD)));
    const double kA = coef(attackTau(aPrm) * (1.0f + 0.04f * trim(5)), sr, 1.0f);
    const double kD = coef(tauD * (1.0f + 0.03f * trim(6)), sr, 1.0f);
    const double kR = coef(tauR * (1.0f + 0.03f * trim(7)), sr, 1.0f);
    const float kGa = (float)coef(0.00075, sr, 1.0), kG = (float)coef(0.0024f, sr, 1.0f),
                kOvs = std::exp(-isr / tauOvs);
    const bool vcaEnv = P[P_VCA_MODE] == VM_ENV;
    const int subType = P[P_MIX_SUB_TYPE];
    const float steal = 1.0f / (0.0045f * sr);
    /* 4-pole ZDF (TPT trapezoidal) IR3109 OTA ladder + BA662 soft-knee resonance VCA + mixer input rail */
    const float rail = 0.74f * (1.0f + 0.03f * trim(8));
    const float cardGain = 1.0f + 0.046f * trim(9);
    auto f4 = [&v, rail](float x, float G, float G2, float G3, float G4, float inv1pg, float fourK, float invLin) {
        static constexpr float FB_T = 0.113f, FB_W = 0.190f, INV_FBW = 1.0f / FB_W;
        static constexpr float L_OTA = 2.27f, INV_LOTA = 1.0f / L_OTA;
        x = softKnee(x, rail, 0.19f);
        float u = 0.0f;
        if (fourK < 1e-5f) {
            u = L_OTA * softT(x * INV_LOTA);
        } else {
            const float sum = (G3 * v.f[0] + G2 * v.f[1] + G * v.f[2] + v.f[3]) * inv1pg;
            auto fbSat = [](float y, float &val, float &der) {
                const float a = std::fabs(y);
                if (a <= FB_T) {
                    val = y;
                    der = 1.0f;
                    return;
                }
                const float th = softT((a - FB_T) * INV_FBW);
                const float mag = FB_T + FB_W * th;
                val = y >= 0.0f ? mag : -mag;
                der = maxf(0.0f, 1.0f - th * th);
            };
            bool solved = false;
            float y3 = (G4 * x + sum) * invLin;
            for (int it = 0; it < 3; it++) {
                float fbY, dFb;
                fbSat(y3, fbY, dFb);
                const float d = x - fourK * fbY;
                const float th0 = softT(d * INV_LOTA);
                const float uCur = L_OTA * th0;
                // Clip stages 1 to 3 in the solve, or self-oscillation is up to 5 cents sharp at 2x.
                const float t1 = softT((G * (uCur - v.f[0]) + v.f[0]) * INV_LOTA);
                const float t2 = softT((G * (L_OTA * t1 - v.f[1]) + v.f[1]) * INV_LOTA);
                const float t3 = softT((G * (L_OTA * t2 - v.f[2]) + v.f[2]) * INV_LOTA);
                const float err = G * (L_OTA * t3 - v.f[3]) + v.f[3] - y3;
                if (std::fabs(err) < 1e-5f) {
                    u = uCur;
                    solved = true;
                    break;
                }
                const float s20 = maxf(0.0f, 1.0f - th0 * th0);
                const float duDy = -fourK * dFb * s20 * (1.0f - t1 * t1) * (1.0f - t2 * t2) * (1.0f - t3 * t3);
                y3 -= err / (G4 * duDy - 1.0f);
            }
            if (!solved) {
                float fbY, dFb;
                fbSat(y3, fbY, dFb);
                u = L_OTA * softT((x - fourK * fbY) * INV_LOTA);
            }
        }
        float v0 = G * (u - v.f[0]), y0 = v0 + v.f[0];
        v.f[0] = y0 + v0;
        float v1 = G * (L_OTA * softT(y0 * INV_LOTA) - v.f[1]), y1 = v1 + v.f[1];
        v.f[1] = y1 + v1;
        float v2 = G * (L_OTA * softT(y1 * INV_LOTA) - v.f[2]), y2 = v2 + v.f[2];
        v.f[2] = y2 + v2;
        float v3 = G * (L_OTA * softT(y2 * INV_LOTA) - v.f[3]);
        float y3 = v3 + v.f[3];
        v.f[3] = y3 + v3;
        return y3;
    };
    float lvl = 0.0f;
    for (int s = 0; s < CH; s++) {
        if (P[P_ENV_TRIG] == ET_LFO && v.gate) {
            const uint16_t sBit = static_cast<uint16_t>(1u << s);
            if ((lfoTrigMask & sBit) != 0u)
                retrigger(v);
            if ((lfoRelMask & sBit) != 0u && v.stage != ES_IDLE)
                v.stage = ES_REL;
        }
        for (int i = 0; i < NSM; i++)
            cur[i] += stp[i];
        /* the envelope: attack RC toward 2.0 asymptote, IR3R01 fast-attack overshoot, decay/release toward -0.018 rail */
        switch (v.stage) {
        case ES_ATT:
            v.env += (2.0f - v.env) * kA;
            if (v.env >= ePeak) {
                v.env = eTrip;
                v.envOvs = ePeak - eTrip;
                v.stage = ES_DEC;
            }
            break;
        case ES_DEC:
        case ES_SUS:
            if (v.env > S) {
                const float dRail = S - 0.018f * maxf(0.0f, 1.0f - 5.0f * S);
                v.env += (dRail - v.env) * kD;
                if (v.env < S)
                    v.env = S;
            } else {
                v.env += (S - v.env) * kD;
            }
            break;
        case ES_REL: {
            const float rRail = -0.018f * minf(1.0f, (float)v.env * (1.0f / 0.054f));
            v.env += (rRail - v.env) * kR;
            if (v.env < 1.5e-5f)
                v.env = std::max(0.0, v.env - 1.5e-5f * kR);
            if (v.env <= 0.0f) {
                v.env = 0.0f;
                if (v.envOvs <= 1e-5f && !(!vcaEnv && v.amp > 1e-5f)) {
                    v.envOvs = 0.0f;
                    v.stage = ES_IDLE;
                }
            }
            break;
        }
        default: break;
        }
        if (v.envOvs > 0.0f) {
            v.envOvs *= kOvs;
            if (v.envOvs < 1e-6f)
                v.envOvs = 0.0f;
        }
        const float envOut = (float)v.env + v.envOvs;
        const float kGate = v.gate ? kGa : kG;
        v.amp += ((v.gate ? 1.0f : 0.0f) - v.amp) * kGate;
        if (!v.gate && v.amp < 1.5e-5f)
            v.amp = maxf(0.0f, v.amp - 1.5e-5f * kG);
        float vca = vcaEnv ? envOut : v.amp;
        if (v.fade < 1.0f) {                     /* taken: out on a smooth curve, then the note it was taken for */
            v.fade -= steal;
            if (v.fade <= 0.0f) {
                v.fade = 1.0f;
                v.env = v.envOvs = v.amp = 0.0f;
                v.stage = ES_IDLE;
                v.key = -1;
                if (v.pendNote >= 0) {
                    const int n = v.pendNote, k = v.pendKey;
                    startVoice(v, k, n, v.pendDetPos, v.pendPanPos, v.pendGain, false, v.pendGlide);
                }
                continue;
            }
            float f = v.fade;
            vca *= f * f * (3.0f - 2.0f * f);
        }
        /* shared global SH-01A noise sample + tiny per-voice hiss so self-oscillating VCF voices start independently */
        const float hiss = 2e-5f * rndF(v.seed);
        float oct = cur[SM_CUT] + lfoModBuf[s] * vcfLfoScale + envOct * envOut;
        /* probe_21b verified: SH-01A VCF ceiling ~20.9 kHz (oct 12.50) prevents phantom 19 kHz self-osc while matching open Res=0 air */
        const float hz = vcfCutHz(oct, wmax);
        float g = tanW(minf(hz * piOverFos, 1.35f));
        const float gPrev = v.prevG < 0.0f ? g : v.prevG;
        v.prevG = g;
        const float dg = g - gPrev;
        const bool interpG = os > 1 && std::fabs(dg) > 1e-6f;
        const float kRaw = cur[SM_RES];
        const float k = vcfEffK(kRaw, hz);
        const float dcRatio = (1.0f + 4.0f * k) / (1.0f + 4.0f * kRaw);
        const float makeup = (1.0f + kRaw * (0.814f - 0.0155f * kRaw)) * (0.75f + 0.25f * dcRatio);
        const float inv1pg = 1.0f / (1.0f + g);
        const float G = g * inv1pg, G2 = G * G, G3 = G2 * G, G4 = G2 * G2;
        const float fourK = 4.0f * k, invLin = 1.0f / (1.0f + fourK * G4);
        float inc = cur[SM_INC] * iso;
        if (hasLfoPitch) {
            const float lfoSemis = lfoModBuf[s] * vcoModDepth + lfoTriBuf[s] * wheelDepth;
            inc = minf(cur[SM_INC] * fexp2(lfoSemis * (1.0f / 12.0f)), 0.45f) * iso;
        }
        const float pw = cur[SM_PW], gP = cur[SM_GP], gS = cur[SM_GS], gB = cur[SM_GB];
        float pwStepSub = stp[SM_PW] * iso;
        float pw0 = pw - stp[SM_PW];
        if (lfoPwm) {
            const float triPrev = s == 0 ? lfoTriPrev : lfoTriBuf[s - 1];
            const float pwCur = clampf(0.4950f - 0.4645f * pwAmt * lfoTriBuf[s] + pwTrim, 0.03f, 0.97f);
            pw0 = clampf(0.4950f - 0.4645f * pwAmt * triPrev + pwTrim, 0.03f, 0.97f);
            pwStepSub = (pwCur - pw0) * iso;
        }
        float yos[4];
        for (int q = 0; q < os; q++) {
            float Gq = G, G2q = G2, G3q = G3, G4q = G4, inv1pgQ = inv1pg, invLinQ = invLin;
            if (interpG) {
                const float gs = gPrev + (float)(q + 1) * iso * dg;
                inv1pgQ = 1.0f / (1.0f + gs);
                Gq = gs * inv1pgQ;
                G2q = Gq * Gq;
                G3q = G2q * Gq;
                G4q = G2q * G2q;
                invLinQ = 1.0f / (1.0f + fourK * G4q);
            }
            /* the VCO: one phase, the sawtooth and the pulse from it, the sub counting its cycles; each corner
             * band-limited where it falls between the samples (including bidirectional PWM crossings) */
            const float pw1 = pw0 + pwStepSub;
            float old = v.ph, p = old + inc;
            if (gP != 0.0f) {
                if (old < pw0 && p >= pw1) {
                    const float denom = inc - pwStepSub;
                    const float d = denom > 1e-12f ? clampf((p - pw1) / denom, 0.0f, 0.999f) : 0.0f;
                    v.ring.add(tab, -2.0f * gP, d, 0);
                } else if (old >= pw0 && p < pw1) {
                    const float denom = pwStepSub - inc;
                    const float d = denom > 1e-12f ? clampf((pw1 - p) / denom, 0.0f, 0.999f) : 0.0f;
                    v.ring.add(tab, 2.0f * gP, d, 0);
                }
            }
            if (p >= 1.0f) {
                p -= 1.0f;
                const float d = inc > 1e-12f ? clampf(p / inc, 0.0f, 0.999f) : 0.0f;
                float was = v.sub;
                if (subType == ST_1OCT)
                    v.sub = v.sub >= 0.0f ? -1.0f : 1.0f;
                else {
                    v.subN = (v.subN + 1) & 3;
                    v.sub = subType == ST_2OCT ? (v.subN < 2 ? 1.0f : -1.0f) : SUB2P[v.subN];
                }
                const float jump = 2.0f * gS + 2.0f * gP + (v.sub - was) * gB;
                if (jump != 0.0f)
                    v.ring.add(tab, jump, d, 0);
                if (gP != 0.0f && p >= pw1) {
                    const float denom = inc - pwStepSub;
                    const float df = denom > 1e-12f ? clampf((p - pw1) / denom, 0.0f, 0.999f) : 0.0f;
                    v.ring.add(tab, -2.0f * gP, df, 0);
                }
            }
            v.ph = p;
            pw0 = pw1;
            float naive = gS * (1.0f - 2.0f * p) + gP * (p < pw1 ? 1.0f : -1.0f) + gB * v.sub;
            float x = v.ring.out(naive) + cur[SM_GN] * nzBuf[s * os + q] + hiss;
            yos[q] = f4(x, Gq, G2q, G3q, G4q, inv1pgQ, fourK, invLinQ) * makeup;
        }
        const bool osDrop = os < v.osLast;
        if (os != v.osLast) {
            // A QUALITY change can bring in a decimator stage with old samples. Start it at this level.
            for (const int need : {2, 4}) {
                HalfBand &h = need == 2 ? v.os1 : v.os2;
                if (os < need || v.osLast >= need)
                    continue;
                std::fill(std::begin(h.d0), std::end(h.d0), yos[0]);
                std::fill(std::begin(h.d1), std::end(h.d1), yos[0]);
                h.dp = yos[0];
            }
            // A rise to 4x adds os2 and its delay. Over one chunk, fade os1's input from the 2x samples to os2's output.
            if (os == 4 && v.osLast > 1)
                v.osMix = 0.0f;
            // A rise out of 1x adds os1 (and os2 for 4x). Fade from the 1x sample to the decimated output.
            if (os >= 2 && v.osLast == 1) {
                v.osOutMix = 0.0f;
                if (os == 4)
                    v.osMix = 0.0f;
            }
            v.osLast = os;
        }
        // A QUALITY drop removes a stage and its delay, so the samples into what is left step. Fade the step out.
        if (osDrop)
            v.osJump = (os == 2 ? 2.0f * v.os1.dp - v.os1.d0[0] : 2.0f * v.yLast[0] - v.yLast[1]) - yos[0];
        for (int q = 0; q < os; q++)
            yos[q] += v.osJump;
        v.osJump -= v.osJump * kG;
        float y;
        if (os == 4) {
            float d0 = v.os2.down(yos[0], yos[1]);
            float d1 = v.os2.down(yos[2], yos[3]);
            if (v.osMix < 1.0f) {
                d0 += (yos[0] - d0) * (1.0f - v.osMix);
                d1 += (yos[2] - d1) * (1.0f - v.osMix);
                v.osMix = minf(1.0f, v.osMix + 1.0f / (float)CH);
            }
            y = v.os1.down(d0, d1);
        } else {
            y = os == 2 ? v.os1.down(yos[0], yos[1]) : yos[0];
        }
        if (v.osOutMix < 1.0f) {
            const float w = 0.5f - 0.5f * std::cos(PI * v.osOutMix);
            y = yos[0] + (y - yos[0]) * w;
            v.osOutMix = minf(1.0f, v.osOutMix + 1.0f / (float)CH);
        }
        v.yLast[1] = v.yLast[0];
        v.yLast[0] = y;
        if (hpfOn && cur[SM_HPF] > 0.0f) {
            const float v3 = y - v.hp2;
            const float v1 = hpa1 * v.hp1 + hpa2 * v3;
            const float v2 = v.hp2 + hpa2 * v.hp1 + hpa3 * v3;
            v.hp1 = 2.0f * v1 - v.hp1;
            v.hp2 = 2.0f * v2 - v.hp2;
            y += (y - SQRT2 * v1 - v2 - y) * minf(1.0f, cur[SM_HPF] * 16.0f);
        }
        if (filterBody)
            y = v.body.process(y);
        if (analog || filterBody)
            v.stackGain += slew * (v.gain * cardGain - v.stackGain);
        const float gain = analog || filterBody ? v.stackGain : v.gain;
        float out = y * vca * VOICE_GAIN * gain;
        lvl = maxf(lvl, vca);
        Lo[s] += out * cur[SM_PANL];
        Ro[s] += out * cur[SM_PANR];
    }
    v.level = lvl;
    /* finished: the VCA closed, its key let go */
    // The ENV keeps releasing after a GATE-mode VCA closes. A new note attacks from that level.
    if (!v.gate && v.pendNote < 0 && v.stage == ES_IDLE && (vcaEnv || v.amp < 1e-5f)) {
        v.stage = ES_IDLE;
        v.env = v.envOvs = v.amp = 0.0f;
        v.key = -1;
    }
    for (float &f : v.f)
        f = flushDn(f);
    v.hp1 = flushDn(v.hp1);
    v.hp2 = flushDn(v.hp2);
    v.os1.flush();
    v.os2.flush();
    v.osJump = flushDn(v.osJump);
}

/* ------------------------------------------------------------------ render --- */
void Engine::chunk()
{
    const float dt = (float)CH / sr, kc = 1.0f - std::exp(-dt / 0.0015f);
    const float kcCut = 1.0f - std::exp(-dt / 0.0052f); /* probe_28b: ~12 ms CC 74 cutoff anti-zipper slew */
    bendS = flushDn(bendS + (bendV - bendS) * kc);   /* (fast zipper-free pitch bend / mod wheel smoothing: 1.5 ms) */
    modS = flushDn(modS + (modV - modS) * kc);
    vcfCutS = flushDn(vcfCutS + (unit(P[P_VCF_FREQ]) - vcfCutS) * kcCut);
    // Slew the depth knobs like FREQ. Without it, automation steps zipper.
    vcfEnvS = flushDn(vcfEnvS + (unit(P[P_VCF_ENV]) - vcfEnvS) * kcCut);
    vcfModS = flushDn(vcfModS + (unit(P[P_VCF_MOD]) - vcfModS) * kcCut);
    vcfKybdS = flushDn(vcfKybdS + (unit(P[P_VCF_KYBD]) - vcfKybdS) * kcCut);
    vcoModS = flushDn(vcoModS + (unit(P[P_VCO_MOD]) - vcoModS) * kcCut);
    clockChunk();

    // Per-sample sub-sample LFO integration keeps alias spurs <-95 dB without 16-sample chunk smearing.
    // RANDOM bypasses the 75 Hz ADV CV-bus LPF on SH-01A hardware, and LW_NOISE is ~950 Hz audio-rate noise.
    lfoTriPrev = lfoTri;
    lfoTrigMask = 0;
    lfoRelMask = 0;
    const float lfoFreq = lfoHz(P[P_LFO_RATE], P[P_LFO_MODE]);
    const int wave = P[P_LFO_WAVE];
    const bool adv = P[P_LFO_MODE] != 0;
    const float lfoNzA = 1.0f - std::exp(-2.0f * PI * 950.0f / sr);
    const float lfoNzScale = std::sqrt(1.08f * (2.0f - lfoNzA) / maxf(lfoNzA, 1e-6f));
    const float advLp2A = 1.0f - std::exp(-2.0f * PI * 680.0f / sr);
    const bool smoothAdvMod = adv && wave != LW_RANDOM && wave != LW_NOISE;
    const double dt1 = 1.0 / (double)sr;
    const double dph = (double)lfoFreq * dt1;
    const double wcTri = adv ? 2.0 * 3.14159265358979323846 * 75.0 : 1e12;
    const double wcMod = (adv && wave != LW_RANDOM) ? wcTri : 1e12;
    const bool filterMod = wave != LW_NOISE && wave != LW_TRI;
    const float triGain = adv ? 1.80f : 1.82f;
    const float triOff = adv ? 0.0f : 0.42f;
    static constexpr double LFO_RND_GAIN = 1.68, LFO_RND_BIAS = 0.035;
    double modC1 = 0.0;
    if (wave == LW_SAW)
        modC1 = 2.76;
    if (wave == LW_REVSAW)
        modC1 = -2.78;
    double modC0 = wave == LW_REVSAW ? 1.44 : -1.38;
    if (wave == LW_RANDOM)
        modC0 = LFO_RND_GAIN * (double)lfoHeld + LFO_RND_BIAS;
    double ph = (double)lfoPh;
    double yTri = (double)lfoTriState, yMod = (double)lfoModState;

    /* single shared SH-01A noise generator across all voices: 3-pole TPT bandlimit (~14.2/16.0 kHz) running at >= 88.2 kHz
     * matches hardware VARIATION/ORIGINAL HF rolloff (probe_23) while staying strictly sample-rate invariant (44.1..192 kHz)
     * with zero ultrasonic softKnee compression. */
    const bool variation = P[P_NOISE_MODE] != 0;
    // Each oversampled VCF step gets a new noise value. A held value dulls the top end.
    const int os = effectiveOs();
    const int osNz = std::max(os, sr < 80000.0f ? 2 : 1);
    const float fsNz = sr * (float)osNz;
    const float nzGain = std::sqrt(fsNz / 44100.0f);
    const float g1 = tanW(minf(PI * 14200.0f / fsNz, 1.35f)), G1 = g1 / (1.0f + g1);
    const float g2 = tanW(minf(PI * 16000.0f / fsNz, 1.35f));
    const float k2 = 1.0f / 0.96f, a1 = 1.0f / (1.0f + g2 * (g2 + k2)), a2 = g2 * a1, a3 = g2 * a2;
    const float gpA = 1.0f - std::exp(-2.0f * PI * 1280.0f / fsNz);
    const float gpB = 1.0f - std::exp(-2.0f * PI * 1980.0f / fsNz);
    for (int s = 0; s < CH; s++) {
        lfoNz = flushDn(lfoNz + (rndF(lfoSeed) * lfoNzScale - lfoNz) * lfoNzA);
        double nxt = 1.0;
        if (ph < 0.75)
            nxt = 0.75;
        if (ph < 0.50)
            nxt = 0.50;
        if (ph < 0.25)
            nxt = 0.25;
        const double span = nxt - ph;
        const bool hitBp = dph >= span;
        const double seg1 = hitBp ? span : dph;
        const double pMid = hitBp ? nxt : ph + dph;
        const double h1 = (seg1 / dph) * dt1;
        double accTri = 0.0, accMod = 0.0;
        stepCvLpfLinear(yTri, lfoTriAt(ph), lfoTriAt(pMid), h1, wcTri, accTri);
        if (filterMod) {
            double seg1C0 = modC0;
            if (wave == LW_SQUARE)
                seg1C0 = ph < 0.50 ? 0.985 : -1.035;
            stepCvLpfLinear(yMod, seg1C0 + modC1 * ph, seg1C0 + modC1 * pMid, h1, wcMod, accMod);
        }
        double pNext = pMid;
        if (hitBp) {
            if (nxt == 0.50)
                lfoRelMask |= static_cast<uint16_t>(1u << s);
            if (nxt >= 1.0) {
                lfoTrigMask |= static_cast<uint16_t>(1u << s);
                lfoHeld = rndF(lfoSeed);
                if (wave == LW_RANDOM)
                    modC0 = LFO_RND_GAIN * (double)lfoHeld + LFO_RND_BIAS;
            }
            const double pStart2 = nxt >= 1.0 ? 0.0 : nxt;
            const double seg2 = dph - seg1;
            pNext = pStart2 + seg2;
            if (seg2 > 0.0) {
                const double h2 = dt1 - h1;
                stepCvLpfLinear(yTri, lfoTriAt(pStart2), lfoTriAt(pNext), h2, wcTri, accTri);
                if (filterMod) {
                    double seg2C0 = modC0;
                    if (wave == LW_SQUARE)
                        seg2C0 = pStart2 < 0.50 ? 0.985 : -1.035;
                    stepCvLpfLinear(yMod, seg2C0 + modC1 * pStart2, seg2C0 + modC1 * pNext, h2, wcMod, accMod);
                }
            }
        }
        ph = pNext >= 1.0 ? pNext - 1.0 : pNext;
        float triVal = flushDn((float)(accTri * (double)sr));
        if (adv) {
            lfoTriLp2 = flushDn(lfoTriLp2 + (triVal - lfoTriLp2) * advLp2A);
            triVal = lfoTriLp2;
        }
        lfoTriBuf[s] = triVal;
        float modVal = flushDn((float)(accMod * (double)sr));
        if (wave == LW_TRI)
            modVal = flushDn(triGain * triVal - triOff);
        if (smoothAdvMod && wave != LW_TRI) {
            lfoModLp2 = flushDn(lfoModLp2 + (modVal - lfoModLp2) * advLp2A);
            modVal = lfoModLp2;
        }
        if (wave == LW_NOISE)
            modVal = 1.85f * softT((lfoNz + 0.08f) * (1.0f / 1.85f));
        lfoModBuf[s] = modVal;

        float nz = 0.0f;
        for (int q = 0; q < osNz; q++) {
            float raw = rndF(nzSeed) * nzGain;
            float v1 = G1 * (raw - nzLp1), y1 = v1 + nzLp1;
            nzLp1 = y1 + v1;
            float sv3 = y1 - nzIc2, sv1 = a1 * nzIc1 + a2 * sv3, sv2 = nzIc2 + a2 * nzIc1 + a3 * sv3;
            nzIc1 = 2.0f * sv1 - nzIc1;
            nzIc2 = 2.0f * sv2 - nzIc2;
            nz = sv2;
            if (!variation) {
                nzPinkA += (nz - nzPinkA) * gpA;
                nzPinkB += (nzPinkA - nzPinkB) * gpB;
                nz = nzPinkB * 1.44f;
            } else {
                nz *= 1.15f;
            }
            nzBuf[(s * osNz + q) * os / osNz] = nz;
        }
    }
    lfoPh = (float)ph;
    lfoTriState = flushDn((float)yTri);
    lfoTri = lfoTriBuf[CH - 1];
    lfoMod = lfoModBuf[CH - 1];
    const float phEnd = lfoPh;
    switch (wave) {
    case LW_SAW: lfoOut = 2.0f * phEnd - 1.0f; break;
    case LW_REVSAW: lfoOut = 1.0f - 2.0f * phEnd; break;
    case LW_SQUARE: lfoOut = phEnd < 0.5f ? 1.0f : -1.0f; break;
    case LW_RANDOM: lfoOut = lfoHeld; break;
    case LW_NOISE: lfoOut = clampf(lfoNz * 1.3f, -1.0f, 1.0f); break;
    default: lfoOut = (float)lfoTriAt(phEnd); break;
    }
    lfoModState = flushDn((float)yMod);
    if (wave == LW_NOISE)
        lfoModState = lfoMod;
    if (wave == LW_TRI)
        lfoModState = flushDn(triGain * lfoTriState - triOff);
    nzLp1 = flushDn(nzLp1);
    nzIc1 = flushDn(nzIc1);
    nzIc2 = flushDn(nzIc2);
    nzPinkA = flushDn(nzPinkA);
    nzPinkB = flushDn(nzPinkB);
    analogTime += dt;
    if (unison.model)
        thermal = 0.25f * openam_unison::wander(VOICE_POOL, 0.15 * analogTime);
    std::memset(outL, 0, sizeof outL);
    std::memset(outR, 0, sizeof outR);
    bool analogBus = false;
    for (auto &v : V) {
        if (v.key < 0 && v.stage == ES_IDLE && v.pendNote < 0 && v.amp < 1e-5f) {
            v.level = 0.0f;
            v.idleSamples += CH;
            continue;
        }
        analogBus |= unison.model && v.stack >= 4;
        voiceChunk(v, outL, outR);
    }
    /* hardware-measured 10.6 Hz AC-coupling HPF and linear master bus up to 0 dBFS (probe_15 + probe_17) */
    for (int i = 0; i < CH; i++) {
        float xl = outL[i], xr = outR[i];
        sumStage.process(xl, xr, analogBus, sr);
        dcL = xl - dcxL + dcK * dcL;
        dcR = xr - dcxR + dcK * dcR;
        dcxL = xl;
        dcxR = xr;
        outL[i] = softKnee(dcL, 1.0f, 0.5f);
        outR[i] = softKnee(dcR, 1.0f, 0.5f);
    }
    dcL = flushDn(dcL);
    dcR = flushDn(dcR);
}

void Engine::render(float *L, float *R, int n)
{
    while (n > 0) {
        if (gpos >= CH) {
            chunk();
            gpos = 0;
        }
        int k = std::min(CH - gpos, n);
        std::memcpy(L, outL + gpos, sizeof(float) * (size_t)k);
        std::memcpy(R, outR + gpos, sizeof(float) * (size_t)k);
        gpos += k;
        blockRenderPos += k;
        L += k;
        R += k;
        n -= k;
    }
}

int Engine::voicesSounding() const
{
    int n = 0;
    for (const auto &v : V)
        n += v.key >= 0 && (v.stage != ES_IDLE || v.amp > 1e-5f);
    return n;
}
} // namespace am
