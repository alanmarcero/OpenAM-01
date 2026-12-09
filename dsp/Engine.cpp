/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#include "Engine.h"
#include <algorithm>
#include <vector>

namespace am
{
/* ------------------------------------------------------------------ tables --- */
const float *blepTables()
{
    /* PROPHET 67's: a Kaiser-windowed sinc (cutoff 0.9 of Nyquist, beta 8) over 16 samples, integrated once (the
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
constexpr float VOICE_GAIN = 0.4f;           /* a sawtooth through the open filter about -14 dB */
constexpr float SQRT2 = 1.41421356f;
const float STEPS_PER_BEAT[NSCALE] = {1, 2, 3, 4, 6, 8};

inline float unisonPos(int j, int n)
{
    if (n == 4) {
        /* hardware-measured SH-01A 4-voice asymmetric unison spread: -10.0, +0.4, +5.3, +9.7 ct at 10 ct detune */
        static constexpr float SH01A_4[4] = {-1.0f, 0.04f, 0.53f, 0.97f};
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
/* hardware-calibrated SH-01A envelope times (attack t10->90 and exponential decay/release tau) */
inline float attackSec(int v)
{
    float x = unit(v);
    return 0.002f + 3.55f * std::pow(x, 2.38f);
}
inline float decaySec(int v)
{
    float x = unit(v);
    float tau = 0.002f + 0.14f * x + 1.56f * x * x;
    return 4.6f * tau;
}
inline float portaSec(int v)
{
    float x = unit(v);
    return 0.0355f * (std::exp2(5.40f * x) - 1.0f) + 0.010f * x;
}
/* the LFO: hardware-calibrated SH-01A ORIGINAL (~0.08..27 Hz) and ADVANCED (~0.33..120+ Hz) */
inline float lfoHz(int v, int mode)
{
    float x = unit(v);
    if (mode)
        return 0.333f * std::exp2(x * 8.48f);
    return 0.08f + 27.1f * std::pow(x, 2.31f);
}
inline float coef(float sec, float sr, float k) { return 1.0f - std::exp(-k / (maxf(sec, 1e-5f) * sr)); }
} // namespace

/* ------------------------------------------------------------------- setup --- */
Engine::Engine()
{
    for (int i = 0; i < NPARAM; i++)
        P[i] = (int16_t)PARAMS[i].def;
    tab = blepTables();
    static constexpr float INIT_PH[4] = {0.0f, 0.2149f, 0.0685f, 0.6914f};
    static constexpr float INIT_SUB[4] = {1.0f, -1.0f, -1.0f, -1.0f};
    static constexpr int INIT_SUBN[4] = {2, 0, 0, 3};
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
    sr = (float)sampleRate;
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
    dcK = 1.0f - 2.0f * PI * 8.0f / sr;
    dcL = dcR = dcxL = dcxR = 0.0f;
    nzPinkA = nzPinkB = 0.0f;
    hasLastPitch = false;
    gpos = CH;
}

void Engine::setPatch(const Program &p)
{
    bool assign = p.p[P_ASSIGN] != P[P_ASSIGN];
    for (int i = 0; i < NPATCH; i++)
        P[i] = (int16_t)clampf((float)p.p[i], (float)PARAMS[i].lo, (float)PARAMS[i].hi);
    P[P_VCF_HPF] = 0;
    if (assign)
        allOff();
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
            const int active = lineNote >= 0 ? lineNote : (nKeys > 0 ? keys[nKeys - 1] : -1);
            if (active >= 0)
                monoTo(active, true, false);
        }
        break;
    case P_ARP:
        arpRunning = arpLatched = false;
        arpN = 0;
        arpI = -1;
        lineTo(-1);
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
        }
        break;
    case P_HOLD:
        if (!P[p] && !susOn)
            sustain(false);
        break;
    default: break;
    }
}

/* ------------------------------------------------------------------- notes --- */
void Engine::noteOn(int note)
{
    note = note < 0 ? 0 : note > 127 ? 127 : note;
    if (ktArmed) {                               /* KEY TRANSPOSE armed: this key sets it */
        setKeyTranspose(note - 60);
        ktArmed = false;
        return;
    }
    keyDown(note);
}
void Engine::noteOff(int note) { keyUp(note < 0 ? 0 : note > 127 ? 127 : note); }

void Engine::keyDown(int note)
{
    for (int i = 0; i < nKeys; i++)
        if (keys[i] == note)
            return;
    bool wasHeld = nKeys > 0;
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
            arpRunning = true;
            arpI = -1;
            if (!(hostSync && hostPlaying)) {
                pos = 0.0;
                stepIdx = 0;
                stepHigh = true;
            }
            arpStep();
        } else if (!arpRunning)
            lineTo(note);                        /* one key: played as it is */
        return;
    }
    if (isPoly()) {
        polyOn(note, note);
        return;
    }
    monoTo(note, wasHeld);
}

void Engine::keyUp(int note)
{
    int at = -1;
    for (int i = 0; i < nKeys; i++)
        if (keys[i] == note)
            at = i;
    if (at < 0)
        return;
    for (int i = at; i < nKeys - 1; i++)
        keys[i] = keys[i + 1];
    nKeys--;
    bool held = P[P_HOLD] || susOn;
    if (P[P_ARP] != ARP_OFF && !P[P_SEQ_PLAY]) {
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
    if (held) {
        holdKeys[note] = true;
        return;
    }
    if (isPoly()) {
        polyOff(note);
        return;
    }
    monoTo(nKeys > 0 ? keys[nKeys - 1] : -1, true);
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

void Engine::monoTo(int note, bool legato, bool allowRetrig)
{
    int notes[MAXV];
    float detPos[MAXV], panPos[MAXV];
    const int n = note < 0 ? 0 : stackNotes(note, notes, detPos, panPos);
    const float gain = P[P_ASSIGN] == AS_UNISON ? unisonGain(n, false) : 1.0f;
    const int pm = P[P_PORTA_MODE];
    for (int j = 0; j < MAXV; j++) {
        Voice &v = V[j];
        const bool mine = v.key == K_STACK && v.gate;
        if (j >= n) {
            if (mine)
                release(v);
            continue;
        }
        const bool cont = legato && mine;
        const bool canGlide = hasLastPitch && (pm == PM_ON || (pm == PM_AUTO && cont));
        startVoice(v, K_STACK, notes[j], detPos[j], panPos[j], gain, cont, canGlide, allowRetrig);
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
    const int maxNotes = std::max(1, std::min(POLY_VOICES[P[P_VOICES]], VOICE_POOL / count));
    const int limit = maxNotes * count;
    int chosen[MAXV];
    const int got = pickPolyVoices(key, note, count, limit, chosen);
    if (got <= 0)
        return;
    const int pm = P[P_PORTA_MODE];
    const bool glide = hasLastPitch && (pm == PM_ON || (pm == PM_AUTO && nKeys > 1));
    const float gain = unisonGain(got, true);
    const uint32_t noteAge = ++ageN;
    for (int j = 0; j < got; j++) {
        Voice &v = V[chosen[j]];
        const float detPos = unisonPos(j, got);
        const float panPos = unisonPan(j, got);
        if (v.stage != ES_IDLE && v.level > 0.001f && v.key != key && v.note != note) {
            v.pendNote = note;                   /* taken while it sounds: out in 4.5 ms, then this note */
            v.pendKey = key;
            v.pendDetPos = detPos;
            v.pendPanPos = panPos;
            v.pendGain = gain;
            v.pendGlide = glide;
            v.gate = false;
            v.age = noteAge;
            if (v.fade >= 1.0f)
                v.fade = 0.9999f;
            continue;
        }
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
    takeKey(key, true);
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
        const int victim = oldest([](const Voice &v) { return !(v.key == K_STACK && v.gate); });
        if (victim < 0)
            break;
        takeKey(ownerOf(V[victim]), false);
    }
    return found;
}

void Engine::startVoice(Voice &v, int key, int note, float detPos, float panPos, float gain, bool cont, bool glide, bool allowRetrig)
{
    const float from = (cont || (v.used && v.key == key)) ? v.pitch : lastPitch;
    v.key = key;
    v.note = note;
    v.detPos = detPos;
    v.panPos = panPos;
    v.gain = gain;
    v.target = (float)note;
    v.gate = true;
    v.fade = 1.0f;
    v.pendNote = v.pendKey = -1;
    v.pitch = glide ? from : (float)note;
    v.glide = glide ? coef(portaSec(P[P_PORTA_TIME]), sr / (float)CH, 1.0f) : 0.0f;
    v.used = true;
    if (cont) {                                  /* legato: on it goes; GATE+TRIG strikes the envelope again */
        if (allowRetrig && P[P_ENV_TRIG] == ET_GATE_TRIG)
            retrigger(v);
        return;
    }
    v.age = ++ageN;
    if (v.stage == ES_IDLE) {
        v.env = 0.0f;
        v.amp = 0.0f;
        v.hp1 = v.hp2 = 0.0f;
        v.smOk = false;
    }
    retrigger(v);
}

void Engine::retrigger(Voice &v) { v.stage = ES_ATT; }   /* (from where it is: an analogue envelope's attack) */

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
        v.env = v.amp = v.level = 0.0f;
        v.key = -1;
        v.fade = 1.0f;
    }
    loading = false;
    hasLastPitch = false;
}

void Engine::host(bool playing_, double ppq, double bpm, bool sync)
{
    hostSync = sync;
    if (bpm > 10.0)
        hostBpm = bpm;
    if (playing_ && !hostPlaying)
        stepIdx = -1;
    hostPlaying = playing_;
    hostPpq = ppq;
    if (sync && playing_)
        pos = ppq;
}

/* ------------------------------------------------------- the arpeggio, the sequencer --- */
void Engine::lineTo(int note)
{
    bool legato = lineNote >= 0 && note >= 0;
    lineNote = note;
    if (note < 0 && nKeys > 0 && P[P_ARP] == ARP_OFF && !P[P_SEQ_PLAY])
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
    if (!(hostSync && hostPlaying))
        pos += (double)(dt * bpmCur / 60.0f);
    double x = pos * STEPS_PER_BEAT[P[P_ARP_SCALE]];
    long s = (long)std::floor(x);
    if (s < stepIdx - 1 || s > stepIdx + 64)     /* (the host jumped: from here) */
        stepIdx = s - 1;
    if (s != stepIdx) {
        stepIdx = s;
        stepHigh = true;
        if (arpRunning && P[P_ARP] != ARP_OFF && !P[P_SEQ_PLAY])
            arpStep();
        if (P[P_SEQ_PLAY])
            seqStepNext();
    } else if (stepHigh && x - (double)s >= 0.5) {
        stepHigh = false;
        /* the step's second half: the sequencer's gate closes, unless the next step is joined to this one */
        if (P[P_SEQ_PLAY] && playStep >= 0 && sq.length > 0 && sq.kind[(playStep + 1) % sq.length] != SK_LEGATO)
            lineTo(-1);
    }
}

void Engine::lfoChunk()
{
    float dt = (float)CH / sr;
    lfoPh += lfoHz(P[P_LFO_RATE], P[P_LFO_MODE]) * dt;
    lfoWrapped = lfoPh >= 1.0f;
    if (lfoWrapped) {
        lfoPh -= std::floor(lfoPh);
        lfoHeld = rndF(lfoSeed);
    }
    float ph = lfoPh;
    switch (P[P_LFO_WAVE]) {
    case LW_SAW: lfoOut = 2.0f * ph - 1.0f; break;
    case LW_REVSAW: lfoOut = 1.0f - 2.0f * ph; break;
    case LW_SQUARE: lfoOut = ph < 0.5f ? 1.0f : -1.0f; break;
    case LW_RANDOM: lfoOut = lfoHeld; break;
    case LW_NOISE: lfoOut = rndF(lfoSeed); break;
    default: lfoOut = ph < 0.25f ? 4.0f * ph : ph < 0.75f ? 2.0f - 4.0f * ph : 4.0f * ph - 4.0f;
    }
}

/* --------------------------------------------------------------- the voice --- */
void Engine::voiceChunk(Voice &v, float *Lo, float *Ro)
{
    const float dt = (float)CH / sr, isr = 1.0f / sr;
    /* portamento, and the slow wander of an analogue VCO */
    v.pitch = v.glide > 0.0f ? v.pitch + (v.target - v.pitch) * v.glide : v.target;
    if (--v.driftN <= 0) {
        v.driftTo = rndF(v.seed) * 2.0f;
        v.driftN = (int)((0.3f + 0.5f * (float)(rndU(v.seed) & 1023u) / 1023.0f) / dt);
    }
    v.drift += (v.driftTo - v.drift) * (1.0f - std::exp(-dt / 0.4f));
    const float lfo = lfoOut, vcoMod = unit(P[P_VCO_MOD]), modDepth = unit(P[P_MOD_DEPTH]);
    const float det = v.detPos * (float)P[P_UNISON_DETUNE];
    float semis = v.pitch + 12.0f * (float)(RANGE_OCTAVES[P[P_VCO_RANGE]] + P[P_OCTAVE] - OCT_M) + (float)keyTrans +
                  (float)P[P_TUNE] * 0.01f + bendS * minf(24.0f, unit(P[P_BEND_VCO]) * 25.4f) +
                  lfo * (19.2f * std::pow(vcoMod, 2.75f) + 0.55f * vcoMod) +
                  modS * lfo * 8.3f * modDepth + (det + v.drift + v.own) * 0.01f;
    int os = P[P_QUALITY] ? 4 : 2;               /* the rate the VCO and VCF run at: HIGH 4x, ECO 2x */
    if (sr > 80000.0f)
        os /= 2;
    if (sr > 160000.0f)
        os = 1;
    const float fos = sr * (float)os, iso = 1.0f / (float)os, wmax = 0.42f * fos, wk = 2.0f * PI / fos;
    /* PULSE WIDTH: by hand, or its slider the depth of the LFO's or the envelope's sweep (50 % down to 4 %) */
    float pwAmt = unit(P[P_VCO_PW]), pwm = pwAmt;
    if (P[P_VCO_PWM_SRC] == PS_LFO)
        pwm = pwAmt * (0.5f + 0.5f * lfo);
    else if (P[P_VCO_PWM_SRC] == PS_ENV)
        pwm = pwAmt * v.env;
    /* the VCF: hardware-calibrated SH-01A curve (4.37 Hz * 2^(11.45*x), KYBD pivoted at C2 = MIDI 36) */
    const float vcfX = unit(P[P_VCF_FREQ]);
    const float vcfTopOpen = vcfX > 0.85f ? 0.85f * (vcfX - 0.85f) * (1.0f / 0.15f) : 0.0f;
    float vcfMod = unit(P[P_VCF_MOD]);
    float oct0 = vcfX * 11.45f + vcfTopOpen * (1.0f - 0.95f * unit(P[P_VCF_RES])) +
                 unit(P[P_VCF_KYBD]) * (v.pitch - 36.0f) / 12.0f +
                 lfo * 3.95f * vcfMod + bendS * unit(P[P_BEND_VCF]) * 1.98f + v.own * 0.01f;
    const float ve = unit(P[P_VCF_ENV]);
    const float envOct = ve * (2.474f + ve * (-0.741f + ve * 5.730f));
    float tgt[NSM];
    tgt[SM_INC] = minf(hzOf(semis) * isr, 0.45f);
    tgt[SM_PW] = 0.5f - 0.46f * pwm;
    tgt[SM_GP] = 0.315f * unit(P[P_MIX_PULSE]);
    tgt[SM_GS] = 0.45f * unit(P[P_MIX_SAW]);
    tgt[SM_GB] = 0.300f * unit(P[P_MIX_SUB]);
    tgt[SM_GN] = 1.38f * unit(P[P_MIX_NOISE]);
    tgt[SM_CUT] = oct0;
    tgt[SM_RES] = 1.24f * std::pow(unit(P[P_VCF_RES]), 0.95f);
    const float hpfAmt = unit(P[P_VCF_HPF]);
    tgt[SM_HPF] = hpfAmt;
    const float pan = v.panPos * (float)P[P_UNISON_SPREAD] * 0.01f;
    const float panAng = (pan + 1.0f) * (PI * 0.25f);
    tgt[SM_PANL] = pan == 0.0f ? 1.0f : std::cos(panAng) * SQRT2;
    tgt[SM_PANR] = pan == 0.0f ? 1.0f : std::sin(panAng) * SQRT2;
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
    const float hpg = hpfOn ? std::tan(minf(PI * 20.0f * fexp2(maxf(hpfAmt, cur[SM_HPF]) * 7.643856f) * isr, 1.3f)) : 0.0f;
    const float hpa1 = hpfOn ? 1.0f / (1.0f + hpg * (hpg + SQRT2)) : 0.0f;
    const float hpa2 = hpg * hpa1, hpa3 = hpg * hpa2;
    if (!hpfOn)
        v.hp1 = v.hp2 = 0.0f;
    /* the ADSR's and the GATE's speeds */
    const float S = std::pow(unit(P[P_ENV_S]), 0.93f);
    const float kA = coef(attackSec(P[P_ENV_A]), sr, 1.609f), kD = coef(decaySec(P[P_ENV_D]), sr, 4.6f),
                kR = coef(decaySec(P[P_ENV_R]), sr, 4.6f), kG = coef(0.002f, sr, 1.0f);
    const bool vcaEnv = P[P_VCA_MODE] == VM_ENV;
    const int subType = P[P_MIX_SUB_TYPE];
    const float steal = 1.0f / (0.0045f * sr);
    /* a filter step: the IR3109's four OTA stages, the resonance from the last (averaged over two samples), each
     * stage's transconductor saturating as the chip's */
    auto f4 = [&v](float x, float g, float k) {
        float fb = 0.5f * (v.f[3] + v.ffb);
        v.ffb = v.f[3];
        float u = sat(x - 4.0f * k * fb);
        v.f[0] += g * ota(u - v.f[0]);
        v.f[1] += g * ota(v.f[0] - v.f[1]);
        v.f[2] += g * ota(v.f[1] - v.f[2]);
        v.f[3] += g * ota(v.f[2] - v.f[3]);
        return v.f[3];
    };
    float lvl = 0.0f;
    for (int s = 0; s < CH; s++) {
        for (int i = 0; i < NSM; i++)
            cur[i] += stp[i];
        /* the envelope */
        switch (v.stage) {
        case ES_ATT:
            v.env += (1.3f - v.env) * kA;        /* (charging toward past the top, as an analogue one) */
            if (v.env >= 1.0f) {
                v.env = 1.0f;
                v.stage = ES_DEC;
            }
            break;
        case ES_DEC:
        case ES_SUS: v.env += (S - v.env) * kD; break;
        case ES_REL:
            v.env += -v.env * kR;
            if (v.env < 1e-4f && !(!vcaEnv && v.amp > 1e-4f)) {
                v.env = 0.0f;
                v.stage = ES_IDLE;
            }
            break;
        default: break;
        }
        v.amp += ((v.gate ? 1.0f : 0.0f) - v.amp) * kG;
        float vca = vcaEnv ? v.env : v.amp;
        if (v.fade < 1.0f) {                     /* taken: out on a smooth curve, then the note it was taken for */
            v.fade -= steal;
            if (v.fade <= 0.0f) {
                v.fade = 1.0f;
                v.env = v.amp = 0.0f;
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
        const float nzSample = cur[SM_GN] * nzBuf[s] + 2e-5f * rndF(v.seed);
        float oct = cur[SM_CUT] + envOct * v.env;
        float hz = minf(4.37f * fexp2(clampf(oct, -1.0f, 12.75f)), wmax);
        float g = 1.0f - fexp2(-wk * hz * 1.4427f * 0.985f);
        float k = cur[SM_RES];
        const float inc = cur[SM_INC] * iso, pw = cur[SM_PW], gP = cur[SM_GP], gS = cur[SM_GS], gB = cur[SM_GB];
        float yos[4];
        for (int q = 0; q < os; q++) {
            /* the VCO: one phase, the sawtooth and the pulse from it, the sub counting its cycles; each corner
             * band-limited where it falls between the samples */
            float old = v.ph, p = old + inc;
            if (old < pw && p >= pw)
                v.ring.add(tab, -2.0f * gP, minf((p - pw) / inc, 0.999f), 0);
            if (p >= 1.0f) {
                p -= 1.0f;
                float d = minf(p / inc, 0.999f);
                float was = v.sub;
                if (subType == ST_1OCT)
                    v.sub = -v.sub;
                else {
                    v.subN = (v.subN + 1) & 3;
                    v.sub = subType == ST_2OCT ? (v.subN < 2 ? 1.0f : -1.0f) : (v.subN == 0 ? 1.5f : -0.5f);
                }
                v.ring.add(tab, 2.0f * gS + 2.0f * gP + (v.sub - was) * gB, d, 0);
                if (p >= pw)
                    v.ring.add(tab, -2.0f * gP, minf((p - pw) / inc, 0.999f), 0);
            }
            v.ph = p;
            float naive = gS * (1.0f - 2.0f * p) + gP * ((p < pw ? 1.0f : -1.0f) - (2.0f * pw - 1.0f)) + gB * v.sub;
            float x = v.ring.out(naive) + nzSample;
            yos[q] = f4(x, g, k) * (1.0f + 0.25f * k + 0.92f * k * k) * (1.0f / 1.25f);
        }
        float y = os == 4 ? v.os1.down(v.os2.down(yos[0], yos[1]), v.os2.down(yos[2], yos[3]))
                          : os == 2 ? v.os1.down(yos[0], yos[1]) : yos[0];
        if (hpfOn && cur[SM_HPF] > 0.0f) {
            const float v3 = y - v.hp2;
            const float v1 = hpa1 * v.hp1 + hpa2 * v3;
            const float v2 = v.hp2 + hpa2 * v.hp1 + hpa3 * v3;
            v.hp1 = 2.0f * v1 - v.hp1;
            v.hp2 = 2.0f * v2 - v.hp2;
            y += (y - SQRT2 * v1 - v2 - y) * minf(1.0f, cur[SM_HPF] * 16.0f);
        }
        float out = softT(y * 0.9f) * (1.0f / 0.9f) * vca * VOICE_GAIN * v.gain;
        lvl = maxf(lvl, vca);
        Lo[s] += out * cur[SM_PANL];
        Ro[s] += out * cur[SM_PANR];
    }
    v.level = lvl;
    /* finished: the VCA closed, its key let go */
    if (!v.gate && v.pendNote < 0 && (vcaEnv ? v.stage == ES_IDLE : v.amp < 1e-4f)) {
        v.stage = ES_IDLE;
        v.env = 0.0f;
        v.key = -1;
    }
    for (float &f : v.f)
        f = flushDn(f);
    v.ffb = flushDn(v.ffb);
    v.hp1 = flushDn(v.hp1);
    v.hp2 = flushDn(v.hp2);
    v.os1.flush();
    v.os2.flush();
}

/* ------------------------------------------------------------------ render --- */
void Engine::chunk()
{
    const float dt = (float)CH / sr, kc = 1.0f - std::exp(-dt / 0.005f);
    bendS = flushDn(bendS + (bendV - bendS) * kc);   /* (the ribbons and wheels glide: 5 ms) */
    modS = flushDn(modS + (modV - modS) * kc);
    clockChunk();
    lfoChunk();
    /* single shared SH-01A noise generator across all voices: ORIGINAL 2-pole LPF ~1.65 kHz, VARIATION flat white */
    const bool variation = P[P_NOISE_MODE] != 0;
    const float nzLpf = 1.0f - std::exp(-2.0f * PI * 1650.0f / sr);
    const float nzOrigGain = 1.53f * std::sqrt(sr / 44100.0f);
    for (int s = 0; s < CH; s++) {
        float nz = rndF(nzSeed);
        if (!variation) {
            nzPinkA += (nz - nzPinkA) * nzLpf;
            nzPinkB += (nzPinkA - nzPinkB) * nzLpf;
            nz = nzPinkB * nzOrigGain;
        }
        nzBuf[s] = nz;
    }
    nzPinkA = flushDn(nzPinkA);
    nzPinkB = flushDn(nzPinkB);
    if (lfoWrapped && P[P_ENV_TRIG] == ET_LFO)       /* the LFO trigger: a new attack each cycle while held */
        for (auto &v : V)
            if (v.gate)
                retrigger(v);
    std::memset(outL, 0, sizeof outL);
    std::memset(outR, 0, sizeof outR);
    for (auto &v : V) {
        if (v.key < 0 && v.stage == ES_IDLE && v.pendNote < 0 && v.amp < 1e-4f) {
            v.level = 0.0f;
            continue;
        }
        voiceChunk(v, outL, outR);
    }
    /* the DC let go (8 Hz), the output stage's top rounded */
    for (int i = 0; i < CH; i++) {
        float xl = outL[i], xr = outR[i];
        dcL = xl - dcxL + dcK * dcL;
        dcR = xr - dcxR + dcK * dcR;
        dcxL = xl;
        dcxR = xr;
        outL[i] = softT(dcL * 0.72f) * (1.0f / 0.72f);
        outR[i] = softT(dcR * 0.72f) * (1.0f / 0.72f);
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
        L += k;
        R += k;
        n -= k;
    }
}

int Engine::voicesSounding() const
{
    int n = 0;
    for (const auto &v : V)
        n += v.key >= 0 && (v.stage != ES_IDLE || v.amp > 1e-4f);
    return n;
}
} // namespace am
