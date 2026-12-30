/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (AM-01) */
/* AM-01's engine, alone: the factory bank against its files, every patch played at two sample rates, the assign
 * modes, the arpeggio, the sequencer, KEY TRANSPOSE, the filter's self-oscillation, and the block size never changing
 * the sound.   engine_tests [--levels] */
#include "Engine.h"
#include "Presets.h"
#include "Prm.h"
#include "UnisonAudio.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace am;

static int fails = 0;
#define CHECK(c, ...)                                                                                                   \
    do {                                                                                                                \
        if (!(c)) {                                                                                                     \
            std::printf("FAIL: " __VA_ARGS__);                                                                          \
            std::printf("\n");                                                                                          \
            fails++;                                                                                                    \
        }                                                                                                               \
    } while (0)

struct Stats {
    float peak = 0.0f, rms = 0.0f;
    bool nan = false;
};

static Stats play(Engine &e, float sr, float seconds)
{
    Stats s;
    int n = (int)(sr * seconds);
    std::vector<float> L(512), R(512);
    double sum = 0.0;
    for (int done = 0; done < n; done += 512) {
        int k = std::min(512, n - done);
        e.render(L.data(), R.data(), k);
        for (int i = 0; i < k; i++) {
            if (!std::isfinite(L[i]) || !std::isfinite(R[i]))
                s.nan = true;
            s.peak = std::max(s.peak, std::max(std::fabs(L[i]), std::fabs(R[i])));
            sum += (double)L[i] * L[i];
        }
    }
    s.rms = n > 0 ? (float)std::sqrt(sum / n) : 0.0f;
    return s;
}

static std::string readFile(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static Program patchWith(std::initializer_list<std::pair<int, int>> kv)
{
    Program p;
    programInit(p);
    for (auto &x : kv)
        p.p[x.first] = (int16_t)x.second;
    return p;
}

static std::vector<float> renderBuf(Engine &e, float sr, float seconds)
{
    int n = (int)(sr * seconds);
    std::vector<float> out(n), R(512);
    for (int done = 0; done < n; done += 512) {
        int k = std::min(512, n - done);
        e.render(out.data() + done, R.data(), k);
    }
    return out;
}

static float rmsSlice(const std::vector<float> &x, int i0, int i1)
{
    i0 = std::max(0, i0);
    i1 = std::min((int)x.size(), i1);
    if (i1 <= i0)
        return 0.0f;
    double sum = 0.0;
    for (int i = i0; i < i1; i++)
        sum += (double)x[i] * x[i];
    return (float)std::sqrt(sum / (double)(i1 - i0));
}

static float peakHzOf(const std::vector<float> &x, int i0, int i1, float sr, float fmin = 50.0f, float fmax = 18000.0f)
{
    i0 = std::max(0, i0);
    i1 = std::min((int)x.size(), i1);
    int len = i1 - i0;
    int N = 1;
    while (N * 2 <= len && N < 16384)
        N *= 2;
    if (N < 256)
        return 0.0f;
    int off = i0 + (len - N) / 2;
    std::vector<double> re(N), im(N, 0.0);
    const double twoPi = 6.28318530717958647692;
    for (int i = 0; i < N; i++) {
        double w = 0.5 - 0.5 * std::cos(twoPi * i / N);
        re[i] = x[off + i] * w;
    }
    for (int i = 1, j = 0; i < N; i++) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(re[i], re[j]);
    }
    for (int sz = 2; sz <= N; sz <<= 1) {
        double ang = -twoPi / sz;
        double wRe = std::cos(ang), wIm = std::sin(ang);
        for (int i = 0; i < N; i += sz) {
            double cRe = 1.0, cIm = 0.0;
            for (int j = 0; j < sz / 2; j++) {
                double uRe = re[i + j], uIm = im[i + j];
                double vRe = re[i + j + sz / 2] * cRe - im[i + j + sz / 2] * cIm;
                double vIm = re[i + j + sz / 2] * cIm + im[i + j + sz / 2] * cRe;
                re[i + j] = uRe + vRe;
                im[i + j] = uIm + vIm;
                re[i + j + sz / 2] = uRe - vRe;
                im[i + j + sz / 2] = uIm - vIm;
                double nr = cRe * wRe - cIm * wIm;
                cIm = cRe * wIm + cIm * wRe;
                cRe = nr;
            }
        }
    }
    int k0 = std::max(1, (int)std::ceil(fmin * N / sr));
    int k1 = std::min(N / 2 - 2, (int)std::floor(fmax * N / sr));
    int best = k0;
    double bestM = -1.0;
    for (int k = k0; k <= k1; k++) {
        double m = re[k] * re[k] + im[k] * im[k];
        if (m > bestM) {
            bestM = m;
            best = k;
        }
    }
    double a = std::log(std::sqrt(re[best - 1] * re[best - 1] + im[best - 1] * im[best - 1]) + 1e-18);
    double b = std::log(std::sqrt(bestM) + 1e-18);
    double c = std::log(std::sqrt(re[best + 1] * re[best + 1] + im[best + 1] * im[best + 1]) + 1e-18);
    double d = 0.5 * (a - c) / (a - 2.0 * b + c + 1e-18);
    d = std::max(-0.5, std::min(0.5, d));
    return (float)((best + d) * sr / N);
}

int main(int argc, char **argv)
{
    bool levels = argc > 1 && std::strcmp(argv[1], "--levels") == 0;

    /* the factory bank: 64 patches, named as the SH-01A shows them, each written back byte for byte */
    CHECK(NFACTORY == 64, "the factory bank has %d patches", NFACTORY);
    for (int i = 0; i < NFACTORY; i++) {
        char want[8];
        std::snprintf(want, sizeof want, "%d-%d", i / 8 + 1, i % 8 + 1);
        CHECK(std::strcmp(FACTORY[i].name, want) == 0, "patch %d is named %s", i, FACTORY[i].name);
        char path[512];
        std::snprintf(path, sizeof path, "%s/SH01A_PATCH%d_%02d.PRM", AM_PATCH_DIR, i / 8 + 1, i % 8 + 1);
        std::string file = readFile(path);
        CHECK(!file.empty() && prmWrite(FACTORY[i]) == file, "%s: not written back byte for byte", FACTORY[i].name);
    }
    {
        Program p;
        CHECK(!prmParse("hello\nworld\n", 12, p), "a file with no patch line reads as a patch");
        const char *odd = "VcfCutoff = 300\r\nAsgnChord 3\t= SW=1,SHIFT=-7\r\nSomethingNew\t= 4\r\n";
        CHECK(prmParse(odd, std::strlen(odd), p), "a patch with CRLF and spaces is not read");
        CHECK(p.p[P_VCF_FREQ] == 255 && p.p[P_CHORD3] == 1 && p.p[P_SHIFT3] == -7 && p.p[P_ENV_S] == PARAMS[P_ENV_S].def,
              "an odd patch: cutoff %d, chord 3 %d/%d, sustain %d", p.p[P_VCF_FREQ], p.p[P_CHORD3], p.p[P_SHIFT3], p.p[P_ENV_S]);
    }

    /* every patch: a note (a chord in POLY) at 44.1 and 96 kHz: no NaN, no runaway, not silent, all quiet after */
    if (levels)
        std::printf("patch  assign   peak    rms\n");
    for (int i = 0; i < NFACTORY; i++)
        for (float sr : {44100.0f, 96000.0f}) {
            Engine e;
            e.prepare(sr);
            e.setPatch(FACTORY[i]);
            bool poly = FACTORY[i].p[P_ASSIGN] == AS_POLY;
            std::vector<int> notes = poly ? std::vector<int>{48, 55, 60, 64} : std::vector<int>{45};
            for (int n : notes)
                e.noteOn(n);
            Stats a = play(e, sr, 1.5f);
            for (int n : notes)
                e.noteOff(n);
            Stats b = play(e, sr, 18.0f);
            CHECK(!a.nan && !b.nan, "%s @%g: NaN", FACTORY[i].name, sr);
            CHECK(a.peak < 1.6f, "%s @%g: peak %.2f", FACTORY[i].name, sr, a.peak);
            CHECK(a.rms > 0.004f, "%s @%g: too quiet (rms %.4f)", FACTORY[i].name, sr, a.rms);
            CHECK(e.voicesSounding() == 0, "%s @%g: %d voices still sound", FACTORY[i].name, sr, e.voicesSounding());
            if (levels && sr == 44100.0f)
                std::printf("%-5s  %-7s %5.3f  %5.3f\n", FACTORY[i].name, PARAMS[P_ASSIGN].choice[FACTORY[i].p[P_ASSIGN]], a.peak, a.rms);
        }

    /* the assign modes: voices for one key, and for many */
    {
        auto voicesFor = [](const Program &p, std::initializer_list<int> keys, int voices = NVOICES - 1) {
            Engine e;
            e.prepare(48000.0);
            e.setParam(P_VOICES, voices);
            e.setPatch(p);
            for (int k : keys)
                e.noteOn(k);
            play(e, 48000.0f, 0.1f);
            return e.voicesSounding();
        };
        CHECK(voicesFor(patchWith({{P_ASSIGN, AS_MONO}}), {60, 64, 67}) == 1, "MONO: not one voice");
        CHECK(voicesFor(patchWith({{P_ASSIGN, AS_UNISON}}), {60}) == UNISON_N, "UNISON: not %d voices", UNISON_N);
        CHECK(voicesFor(patchWith({{P_ASSIGN, AS_CHORD}, {P_CHORD2, 1}, {P_SHIFT2, 7}, {P_CHORD4, 1}, {P_SHIFT4, 12}}), {48}) == 3,
              "CHORD with voices 2 and 4: not three voices");
        CHECK(voicesFor(patchWith({{P_ASSIGN, AS_POLY}}), {48, 52, 55, 59, 62, 64}, 0) == 4, "POLY at 4 VOICES: six keys, not 4 voices");
        CHECK(voicesFor(patchWith({{P_ASSIGN, AS_POLY}}), {36, 40, 43, 47, 48, 50, 52, 55, 57, 59, 60, 62, 64, 65}, 2) == 12, "POLY at 12 VOICES: not 12");
        CHECK(voicesFor(patchWith({{P_ASSIGN, AS_POLY}}), {36, 38, 40, 41, 43, 45, 47, 48, 50, 52, 53, 55, 57, 59, 60, 62, 64,
                                                           65, 67, 69, 71, 72, 74, 76}) == MAXV,
              "POLY (24 VOICES): 24 keys do not take 24 voices");
        int many = voicesFor(patchWith({{P_ASSIGN, AS_POLY}}), {36, 38, 40, 41, 43, 45, 47, 48, 50, 52, 53, 55, 57, 59, 60, 62,
                                                                 64, 65, 67, 69, 71, 72, 74, 76, 77, 79, 81, 83});
        CHECK(many == MAXV, "POLY (24 VOICES): 28 keys sound %d voices", many);
    }

    /* variable unison (2-24 voices), unison detune, and poly unison */
    {
        const auto analogNote = [](int count, int model, float vintage, float body, int block, bool sub) {
            Engine instrument;
            instrument.prepare(48000);
            instrument.setAnalogUnison(model, vintage, body);
            instrument.setParam(P_ASSIGN, AS_UNISON);
            instrument.setParam(P_UNISON_VOICES, count);
            instrument.setParam(P_MIX_SUB, sub ? 210 : 0);
            instrument.noteOn(60);
            std::vector<float> left(96000), right(96000);
            for (int t = 0; t < 96000; t += block)
                instrument.render(left.data() + t, right.data() + t, std::min(block, 96000 - t));
            CHECK(left == right, "zero-spread unison should be mono");
            return left;
        };
        const auto classic = analogNote(8, 0, 1, 1, 128, false);
        const auto full = analogNote(8, 1, 1, 1, 128, false);
        const auto mixed = analogNote(8, 1, 1, 1, 128, true);
        CHECK(full == analogNote(8, 1, 1, 1, 73, false), "analog unison depends on host block size");
        CHECK(full != analogNote(8, 1, 0, 1, 128, false), "Vintage should change the sound");
        CHECK(full != analogNote(8, 2, 1, 1, 128, false), "full detune should differ from tight");
        CHECK(analogNote(3, 1, 1, 1, 128, false) == analogNote(3, 0, 1, 1, 128, false), "three voices must stay classic");
        const double dip = unison_test::dipDb(full);
        CHECK(dip > -6.0 && dip > unison_test::dipDb(classic) + 3.0, "analog fundamental dip %.2f dB", dip);
        CHECK(dip > unison_test::dipDb(analogNote(8, 1, 1, 0, 128, false)) + 2.0, "Body should reduce dropouts");
        CHECK(unison_test::dipDb(mixed, 130.81278) > -7.0, "sub octave needs its own correction");

        Engine held;
        held.prepare(48000);
        held.setAnalogUnison(1, 1, 1);
        held.setParam(P_ASSIGN, AS_UNISON);
        held.setParam(P_UNISON_VOICES, 4);
        held.setParam(P_ENV_R, 255);
        held.noteOn(60);
        play(held, 48000, 0.1f);
        held.setParam(P_UNISON_VOICES, 16);
        CHECK(!play(held, 48000, 0.02f).nan && held.voicesSounding() == 16, "Analog expansion while held");
        held.setParam(P_UNISON_VOICES, 4);
        CHECK(!play(held, 48000, 0.02f).nan && held.voicesSounding() == 4, "Remove voices independently of release");
        held.noteOff(60);
        play(held, 48000, 0.05f);
        CHECK(held.voicesSounding() == 4, "A real note-off still uses the patch release");

        auto renderSig = [](int voices, int detune) {
            Engine e;
            e.prepare(48000.0);
            e.setPatch(patchWith({{P_ASSIGN, AS_UNISON}}));
            e.setParam(P_UNISON_VOICES, voices);
            e.setParam(P_UNISON_DETUNE, detune);
            e.noteOn(60);
            std::vector<float> L(4800), R(4800);
            e.render(L.data(), R.data(), (int)L.size());
            return L;
        };
        auto dry = renderSig(8, 0), wide = renderSig(8, 50);
        float maxDiff = 0.0f;
        for (size_t i = 0; i < dry.size(); i++)
            maxDiff = std::max(maxDiff, std::fabs(dry[i] - wide[i]));
        CHECK(maxDiff > 0.05f, "UNISON detune 0 vs 50 ct has no effect (diff %.4f)", maxDiff);

        Engine e;
        e.prepare(48000.0);
        e.setPatch(patchWith({{P_ASSIGN, AS_UNISON}}));
        for (int u : {2, 7, 24}) {
            e.setParam(P_UNISON_VOICES, u);
            e.noteOn(48);
            Stats s = play(e, 48000.0f, 0.1f);
            CHECK(e.voicesSounding() == u && !s.nan && s.peak < 1.6f && s.rms > 0.01f,
                  "MONO UNISON %d voices: sounding %d peak %.2f rms %.4f", u, e.voicesSounding(), s.peak, s.rms);
            e.noteOff(48);
            play(e, 48000.0f, 1.0f);
            CHECK(e.voicesSounding() == 0, "MONO UNISON %d voices: hangs after release", u);
        }

        /* live change of unison voices while a mono note is held */
        e.setParam(P_UNISON_VOICES, 4);
        e.noteOn(60);
        play(e, 48000.0f, 0.05f);
        e.setParam(P_UNISON_VOICES, 16);
        play(e, 48000.0f, 0.05f);
        CHECK(e.voicesSounding() == 16, "MONO UNISON live increase to 16: %d sounding", e.voicesSounding());
        e.setParam(P_UNISON_VOICES, 3);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 3, "MONO UNISON live decrease to 3: %d sounding", e.voicesSounding());
        e.noteOff(60);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 0, "MONO UNISON after live change: hangs");

        /* poly unison: chords, stealing at 24 voices, HOLD, and POLY VOICES cap */
        e.setParam(P_UNISON_POLY, 1);
        e.setParam(P_UNISON_VOICES, 4);
        e.noteOn(60);
        e.noteOn(64);
        e.noteOn(67);
        Stats chord = play(e, 48000.0f, 0.1f);
        CHECK(e.voicesSounding() == 12 && !chord.nan && chord.peak < 1.6f, "POLY UNISON 3x4: %d voices", e.voicesSounding());
        e.noteOff(64);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 8, "POLY UNISON release 1 of 3 notes: %d voices", e.voicesSounding());
        e.noteOff(60);
        e.noteOff(67);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 0, "POLY UNISON release all: %d voices hang", e.voicesSounding());

        e.setParam(P_UNISON_VOICES, 24);
        for (int n : {48, 52, 55, 59, 62})
            e.noteOn(n);
        Stats big = play(e, 48000.0f, 0.1f);
        CHECK(e.voicesSounding() == VOICE_POOL && !big.nan && big.peak < 1.6f,
              "POLY UNISON 5x24 steal: %d voices peak %.2f", e.voicesSounding(), big.peak);
        for (int n : {48, 52, 55, 59, 62})
            e.noteOff(n);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 0, "POLY UNISON 24v release all: %d voices hang", e.voicesSounding());

        e.setParam(P_VOICES, 0);                 /* 4-note cap with 4 unison voices = 16 voices max */
        e.setParam(P_UNISON_VOICES, 4);
        e.setParam(P_HOLD, 1);
        for (int n : {48, 52, 55, 59, 62, 64}) {
            e.noteOn(n);
            e.noteOff(n);
        }
        play(e, 48000.0f, 0.1f);
        CHECK(e.voicesSounding() == 16, "POLY UNISON 4-note cap + HOLD: %d voices", e.voicesSounding());
        e.setParam(P_HOLD, 0);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 0, "POLY UNISON HOLD off: %d voices hang", e.voicesSounding());

        /* unison pan spread: mono at 0%, wide stereo at 100% */
        auto stereoDiff = [](int spread, int model = 0, float globalSpread = 0.0f) {
            Engine en;
            en.prepare(48000.0);
            en.setPatch(patchWith({{P_ASSIGN, AS_UNISON}}));
            en.setParam(P_UNISON_VOICES, 8);
            en.setParam(P_UNISON_DETUNE, 20);
            en.setParam(P_UNISON_SPREAD, spread);
            en.setAnalogUnison(model, 1, 1);
            en.setStereoVoiceSpread(globalSpread);
            en.noteOn(60);
            std::vector<float> L(4800), R(4800);
            en.render(L.data(), R.data(), (int)L.size());
            float diff = 0.0f;
            for (size_t i = 0; i < L.size(); i++)
                diff = std::max(diff, std::fabs(L[i] - R[i]));
            return diff;
        };
        CHECK(stereoDiff(0) < 1e-6f, "UNISON spread 0%% is not mono");
        CHECK(stereoDiff(100) > 0.05f, "UNISON spread 100%% is not stereo");
        CHECK(stereoDiff(0, 1, 1) > 0.05f, "Global spread should widen the Analog stack");
        CHECK(std::fabs(stereoDiff(0, 1, 1) - stereoDiff(100, 1)) < 1e-6f, "Global and panel spread should place the same voices");
        CHECK(openam_unison::Settings{}.model == 1, "AnalogUnison default model should be 1 (Analog 60%%)");
        {
            const double p0 = openam_unison::pan(0, 2);
            const double p1 = openam_unison::pan(1, 2);
            CHECK(std::fabs(p0 + 0.70710678) < 1e-6 && std::fabs(p1 - 0.70710678) < 1e-6
                      && std::fabs((p0 * p0 + p1 * p1) * 0.5 - 0.5) < 1e-6,
                  "Analog 2-voice pan should be +/-0.70710678 (meanSq=0.500)");
        }
        for (int n : {4, 8, 16, 24}) {
            double sum = 0.0, sq = 0.0;
            for (int s = 0; s < n; ++s) {
                const double p = openam_unison::pan(s, n);
                sum += p;
                sq += p * p;
            }
            CHECK(openam_unison::pan(0, n) == 0.0f && std::fabs(sum) < 1e-6 && std::fabs(sq / n - 0.5) < 1e-5,
                  "Analog pan balance/width for %d voices (sum=%.6f meanSq=%.6f)", n, sum, sq / n);
        }

        e.setAnalogUnison(1, 1.0f, 1.0f);
        e.setParam(P_UNISON_VOICES, 8);
        e.noteOn(48);
        e.noteOn(60);
        CHECK(!play(e, 48000.0f, 0.1f).nan && e.voicesSounding() == 16, "analog poly stack");
        e.noteOff(48);
        e.noteOff(60);
        CHECK(!play(e, 48000.0f, 1.0f).nan && !e.voicesSounding(), "analog release");
        e.setAnalogUnison(0, 1.0f, 1.0f);

        /* high-pass filter: cuts low end when raised, resets to 0 on preset load */
        auto lowRms = [](int hpf) {
            Engine en;
            en.prepare(48000.0);
            en.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 100}}));
            en.setParam(P_VCF_HPF, hpf);
            en.noteOn(36);
            return play(en, 48000.0f, 0.25f);
        };
        Stats hpfOff = lowRms(0), hpfHigh = lowRms(220);
        CHECK(!hpfHigh.nan && hpfHigh.peak < 1.6f && hpfHigh.rms < hpfOff.rms * 0.4f,
              "VCF HPF does not attenuate low end (off %.4f, high %.4f)", hpfOff.rms, hpfHigh.rms);
        e.setParam(P_VCF_HPF, 180);
        e.setPatch(FACTORY[0]);
        CHECK(e.param(P_VCF_HPF) == 0, "setPatch does not reset VCF HPF to 0 (%d)", e.param(P_VCF_HPF));
    }

    /* MONO: the last key sounds, and letting it go goes back to the one still held */
    {
        Engine e;
        e.prepare(48000.0);
        e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_ENV_TRIG, ET_GATE}}));
        e.noteOn(60);
        e.noteOn(67);
        play(e, 48000.0f, 0.05f);
        e.noteOff(67);
        Stats s = play(e, 48000.0f, 0.2f);
        CHECK(e.voicesSounding() == 1 && s.rms > 0.01f, "MONO: letting go of the last key stops the held one");
        e.noteOff(60);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 0, "MONO: a note hangs");
    }

    /* HOLD: the notes go on without the keys, and stop when it goes off */
    {
        Engine e;
        e.prepare(48000.0);
        e.setPatch(patchWith({{P_ASSIGN, AS_POLY}}));
        e.setParam(P_HOLD, 1);
        e.noteOn(60);
        e.noteOn(64);
        e.noteOff(60);
        e.noteOff(64);
        play(e, 48000.0f, 0.5f);
        CHECK(e.voicesSounding() == 2, "HOLD: %d voices sound, not 2", e.voicesSounding());
        e.setParam(P_HOLD, 0);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 0, "HOLD off: %d voices still sound", e.voicesSounding());
    }

    /* the arpeggio: two keys start it, it plays through them, letting go stops it */
    {
        Engine e;
        e.prepare(48000.0);
        e.host(false, 0.0, 120.0, false);
        e.setPatch(patchWith({{P_ASSIGN, AS_POLY}, {P_ENV_D, 40}, {P_ENV_S, 0}}));
        e.setParam(P_ARP, ARP_UP);
        e.noteOn(60);
        e.noteOn(64);
        e.noteOn(67);
        Stats s = play(e, 48000.0f, 2.0f);
        CHECK(s.rms > 0.005f && !s.nan, "arpeggio: rms %.4f", s.rms);
        CHECK(e.voicesSounding() <= 1, "arpeggio: %d voices (the line is one)", e.voicesSounding());
        for (int n : {60, 64, 67})
            e.noteOff(n);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 0, "arpeggio: a note hangs after the keys");
    }

    /* Start 30 ms before a sixteenth or one sample past the midpoint, inside a partial DSP chunk. */
    for (int lead : {1440, 2999}) {
        Engine e;
        e.prepare(48000.0);
        e.setParam(P_ARP_SCALE, 3);
        e.setParam(P_ARP, ARP_UP);
        float left[6], right[6];
        e.render(left, right, 3);
        e.host(true, 0.25 - (lead + 6) / 24000.0, 120.0, true);
        e.beginRenderBlock();
        e.render(left, right, 6);
        e.noteOn(60);
        e.noteOn(64);
        play(e, 48000.0f, 0.08f);
        CHECK(e.midiOutEventsCount() == 1 && e.midiOutEvents()[0].noteOn,
              "synced arp retriggered the chord on the nearby clock edge");
        play(e, 48000.0f, 0.12f);
        CHECK(e.midiOutEventsCount() == 3 && e.midiOutEvents()[2].note == 64 && e.midiOutEvents()[2].noteOn,
              "synced arp missed the following sixteenth");
    }

    /* the sequencer: LOAD three notes, a rest, a legato note; PLAY goes round them */
    {
        Engine e;
        e.prepare(48000.0);
        e.host(false, 0.0, 120.0, false);
        e.setPatch(patchWith({{P_ASSIGN, AS_MONO}}));
        e.seqLoad(true);
        for (int n : {48, 51, 55}) {
            e.noteOn(n);
            e.noteOff(n);
        }
        e.seqRest();
        e.seqLegato();
        e.noteOn(58);
        e.noteOff(58);
        e.seqLoad(false);
        const SeqData &q = e.seq();
        CHECK(q.length == 5 && q.kind[3] == SK_REST && q.kind[4] == SK_LEGATO && q.note[2] == 55,
              "LOAD: %d steps, step 4 %d, step 5 %d", q.length, q.kind[3], q.kind[4]);
        play(e, 48000.0f, 0.3f);
        e.setParam(P_SEQ_PLAY, 1);
        bool seen[5] = {};
        Stats s;
        for (int b = 0; b < 400; b++) {
            Stats t = play(e, 48000.0f, 0.01f);
            s.rms = std::max(s.rms, t.rms);
            int st = e.seqStep();
            if (st >= 0 && st < 5)
                seen[st] = true;
        }
        CHECK(seen[0] && seen[1] && seen[2] && seen[3] && seen[4], "PLAY: not every step played");
        CHECK(s.rms > 0.01f, "PLAY: silent");
        e.setParam(P_SEQ_PLAY, 0);
        play(e, 48000.0f, 1.0f);
        CHECK(e.voicesSounding() == 0, "PLAY off: a note hangs");
    }

    /* KEY TRANSPOSE: armed, a key sets it, and it is not played */
    {
        Engine e;
        e.prepare(48000.0);
        e.armKeyTranspose(true);
        e.noteOn(65);
        play(e, 48000.0f, 0.05f);
        CHECK(e.keyTranspose() == 5 && !e.keyTransposeArmed() && e.voicesSounding() == 0,
              "KEY TRANSPOSE: %d, armed %d, %d voices", e.keyTranspose(), (int)e.keyTransposeArmed(), e.voicesSounding());
    }

    /* the VCF self-oscillates with RES all the way up and nothing in the mixer */
    {
        Engine e;
        e.prepare(48000.0);
        e.setPatch(patchWith({{P_MIX_SAW, 0}, {P_VCF_RES, 255}, {P_VCF_FREQ, 150}, {P_ENV_S, 255}}));
        e.noteOn(60);
        Stats s = play(e, 48000.0f, 1.0f);
        CHECK(s.rms > 0.02f && !s.nan, "the VCF does not self-oscillate (rms %.4f)", s.rms);
    }

    /* the block size never changes the sound */
    {
        auto run = [](int block) {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(FACTORY[40]);
            std::vector<float> out, L(block), R(block);
            int t = 0;
            auto go = [&](int n) {
                while (n > 0) {
                    int k = std::min(block, n);
                    e.render(L.data(), R.data(), k);
                    out.insert(out.end(), L.begin(), L.begin() + k);
                    n -= k;
                    t += k;
                }
            };
            go(1024);
            e.noteOn(57);
            e.noteOn(64);
            go(20000);
            e.noteOff(57);
            go(5000);
            return out;
        };
        auto a = run(64), b = run(1000);
        float diff = 0.0f;
        for (size_t i = 0; i < a.size() && i < b.size(); i++)
            diff = std::max(diff, std::fabs(a[i] - b[i]));
        CHECK(a.size() == b.size() && diff < 1e-6f, "the block size changes the sound (%.3g)", diff);
    }

    /* 1. Sample-rate (44.1 / 48 / 96 / 192 kHz) and quality (HIGH / ECO) invariance */
    {
        struct SrCase {
            const char *name;
            Program p;
            int hpf;
            float maxDb;
            bool checkPitch;
        };
        std::vector<SrCase> cases = {
            {"saw_c4", patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}), 0, 0.25f, true},
            {"pulse_narrow", patchWith({{P_MIX_SAW, 0}, {P_MIX_PULSE, 255}, {P_VCO_PW, 200}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}), 0, 0.30f, true},
            {"noise_orig", patchWith({{P_MIX_SAW, 0}, {P_MIX_NOISE, 255}, {P_NOISE_MODE, 0}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}), 0, 0.35f, false},
            {"noise_var", patchWith({{P_MIX_SAW, 0}, {P_MIX_NOISE, 255}, {P_NOISE_MODE, 1}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}), 0, 0.40f, false},
            {"vcf_res", patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 160}, {P_VCF_RES, 180}, {P_ENV_S, 255}}), 0, 0.35f, true},
            {"self_osc", patchWith({{P_MIX_SAW, 0}, {P_VCF_FREQ, 200}, {P_VCF_RES, 255}, {P_ENV_S, 255}}), 0, 0.30f, true},
            {"vcf_hpf", patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}), 160, 0.35f, false},
        };
        for (const auto &sc : cases) {
            float refDb = 0.0f, refHz = 0.0f;
            bool first = true;
            for (float sr : {44100.0f, 48000.0f, 96000.0f, 192000.0f}) {
                for (int q : {1, 0}) {
                    Engine e;
                    e.prepare(sr);
                    e.setPatch(sc.p);
                    e.setParam(P_QUALITY, q);
                    e.setParam(P_VCF_HPF, sc.hpf);
                    e.noteOn(60);
                    auto buf = renderBuf(e, sr, 0.6f);
                    float r = rmsSlice(buf, (int)(0.15f * sr), (int)(0.55f * sr));
                    float db = 20.0f * std::log10(r + 1e-12f);
                    float hz = sc.checkPitch ? peakHzOf(buf, (int)(0.15f * sr), (int)(0.55f * sr), sr) : 0.0f;
                    if (first) {
                        refDb = db;
                        refHz = hz;
                        first = false;
                    } else {
                        CHECK(std::fabs(db - refDb) < sc.maxDb, "SR/Q %s @%gk %s: dRms=%+.2f dB", sc.name, sr * 0.001f, q ? "HIGH" : "ECO", db - refDb);
                        if (sc.checkPitch && refHz > 50.0f && hz > 50.0f) {
                            float ct = 1200.0f * std::log2(hz / refHz);
                            CHECK(std::fabs(ct) < 6.0f, "SR/Q %s @%gk %s: dPitch=%+.2f ct", sc.name, sr * 0.001f, q ? "HIGH" : "ECO", ct);
                        }
                    }
                }
            }
        }
    }

    /* 2. Hardware-verified note priority (GATE low-note vs GATE+TRIG last-note) & MONO+GATE+CC64 sustain legato */
    {
        /* MONO + GATE: low-note priority, releasing non-active upper key does not change pitch or retrigger */
        Engine e;
        e.prepare(44100.0);
        e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_ENV_TRIG, ET_GATE}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}));
        e.noteOn(60);
        play(e, 44100.0f, 0.05f);
        e.noteOn(67);
        auto b1 = renderBuf(e, 44100.0f, 0.12f);
        float f1 = peakHzOf(b1, 0, (int)b1.size(), 44100.0f, 200.0f, 500.0f);
        CHECK(std::fabs(1200.0f * std::log2(f1 / 261.63f)) < 15.0f, "MONO+GATE low-note priority failed: %.1f Hz", f1);
        e.noteOn(55);
        auto b2 = renderBuf(e, 44100.0f, 0.12f);
        float f2 = peakHzOf(b2, 0, (int)b2.size(), 44100.0f, 150.0f, 300.0f);
        CHECK(std::fabs(1200.0f * std::log2(f2 / 196.00f)) < 15.0f, "MONO+GATE lower key G3 failed: %.1f Hz", f2);
        e.noteOff(67); /* non-active key up: stays on G3 */
        auto b3 = renderBuf(e, 44100.0f, 0.12f);
        float f3 = peakHzOf(b3, 0, (int)b3.size(), 44100.0f, 150.0f, 300.0f);
        CHECK(std::fabs(1200.0f * std::log2(f3 / 196.00f)) < 15.0f, "MONO+GATE non-active keyUp shifted pitch: %.1f Hz", f3);

        /* MONO + GATE+TRIG: last-note priority */
        Engine e2;
        e2.prepare(44100.0);
        e2.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_ENV_TRIG, ET_GATE_TRIG}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}));
        e2.noteOn(60);
        play(e2, 44100.0f, 0.04f);
        e2.noteOn(67);
        auto bt = renderBuf(e2, 44100.0f, 0.12f);
        float ft = peakHzOf(bt, 0, (int)bt.size(), 44100.0f, 200.0f, 500.0f);
        CHECK(std::fabs(1200.0f * std::log2(ft / 392.00f)) < 15.0f, "MONO+GATE+TRIG last-note priority failed: %.1f Hz", ft);

        /* MONO + LFO trigger: low-note priority (SH-101 manual p.29) */
        Engine el;
        el.prepare(44100.0);
        el.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_ENV_TRIG, ET_LFO}, {P_LFO_RATE, 150}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}));
        el.noteOn(60);
        play(el, 44100.0f, 0.04f);
        el.noteOn(67);
        auto bl = renderBuf(el, 44100.0f, 0.3f);
        float fl = peakHzOf(bl, 0, (int)bl.size(), 44100.0f, 200.0f, 500.0f);
        CHECK(std::fabs(1200.0f * std::log2(fl / 261.63f)) < 15.0f, "MONO+LFO low-note priority failed: %.1f Hz", fl);
        el.noteOff(60);
        auto bl2 = renderBuf(el, 44100.0f, 0.3f);
        float fl2 = peakHzOf(bl2, 0, (int)bl2.size(), 44100.0f, 200.0f, 500.0f);
        CHECK(std::fabs(1200.0f * std::log2(fl2 / 392.00f)) < 15.0f, "MONO+LFO release of the low key did not move to G4: %.1f Hz", fl2);

        /* MONO + GATE + Sustain Pedal CC64: releasing C4 under sustain then pressing E4 stays legato (no attack reset) */
        Engine es;
        es.prepare(44100.0);
        es.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_ENV_TRIG, ET_GATE}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_A, 120}, {P_ENV_S, 255}, {P_ENV_R, 10}}));
        es.noteOn(60);
        es.sustain(true);
        play(es, 44100.0f, 0.9f); /* let slow attack reach full sustain */
        auto bPre = renderBuf(es, 44100.0f, 0.05f);
        float rPre = rmsSlice(bPre, 0, (int)bPre.size());
        es.noteOff(60); /* held by sustain pedal */
        play(es, 44100.0f, 0.05f);
        es.noteOn(64); /* E4 under sustain+GATE: must stay legato without resetting env to 0! */
        auto bPost = renderBuf(es, 44100.0f, 0.04f);
        float rPost = rmsSlice(bPost, 0, (int)bPost.size());
        CHECK(rPost > rPre * 0.85f, "MONO+GATE+CC64 sustain retriggered instead of legato (pre=%.4f post=%.4f)", rPre, rPost);
    }

    /* 3. Hardware-verified Portamento (POLY+ON lastPitch reuse, POLY+AUTO staccato vs overlap, CHORD+ON) */
    {
        /* POLY + PM_ON: C4 -> release -> G4 -> release -> C4 glides DOWN from G4 (lastPitch) even reusing C4 voice */
        Engine e;
        e.prepare(44100.0);
        e.setPatch(patchWith({{P_ASSIGN, AS_POLY}, {P_PORTA_MODE, PM_ON}, {P_PORTA_TIME, 140}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}, {P_ENV_R, 5}}));
        e.noteOn(60);
        play(e, 44100.0f, 0.08f);
        e.noteOff(60);
        play(e, 44100.0f, 0.08f);
        e.noteOn(67);
        play(e, 44100.0f, 0.30f);
        e.noteOff(67);
        play(e, 44100.0f, 0.08f);
        e.noteOn(60); /* reusing C4 voice: must glide down from G4! */
        auto bg = renderBuf(e, 44100.0f, 0.10f);
        float fMid = peakHzOf(bg, (int)(0.01f * 44100), (int)(0.07f * 44100), 44100.0f, 200.0f, 450.0f);
        CHECK(fMid > 295.0f, "POLY+PORTA ON C4->G4->C4 did not glide from G4 (mid=%.1f Hz)", fMid);

        /* POLY + PM_AUTO: staccato does NOT glide, overlapping DOES glide */
        Engine ea;
        ea.prepare(44100.0);
        ea.setPatch(patchWith({{P_ASSIGN, AS_POLY}, {P_PORTA_MODE, PM_AUTO}, {P_PORTA_TIME, 160}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}, {P_ENV_R, 5}}));
        ea.noteOn(60);
        play(ea, 44100.0f, 0.08f);
        ea.noteOff(60);
        play(ea, 44100.0f, 0.12f);
        ea.noteOn(72); /* staccato C5: must NOT glide */
        auto bs = renderBuf(ea, 44100.0f, 0.08f);
        float fStac = peakHzOf(bs, (int)(0.01f * 44100), (int)(0.07f * 44100), 44100.0f, 250.0f, 650.0f);
        CHECK(std::fabs(1200.0f * std::log2(fStac / 523.25f)) < 25.0f, "POLY+PORTA AUTO staccato glided (%.1f Hz)", fStac);
        ea.noteOn(60); /* overlapping while C5 still held: MUST glide down from C5 */
        ea.noteOff(72);
        auto bo = renderBuf(ea, 44100.0f, 0.10f);
        float fOv = peakHzOf(bo, (int)(0.02f * 44100), (int)(0.08f * 44100), 44100.0f, 240.0f, 550.0f);
        CHECK(fOv > 320.0f && fOv < 495.0f, "POLY+PORTA AUTO overlap did not glide (%.1f Hz)", fOv);

        /* Arpeggio: only PORTAMENTO ON glides between steps, AUTO does not (SH-101 manual p.32) */
        for (int pm : {PM_AUTO, PM_ON}) {
            Engine e;
            e.prepare(44100.0);
            e.host(false, 0.0, 120.0, false);
            e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_PORTA_MODE, pm}, {P_PORTA_TIME, 200}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}));
            e.setParam(P_ARP_SCALE, 0); /* one step a beat: G4 starts at 0.5 s */
            e.setParam(P_ARP, ARP_UP);
            e.noteOn(60);
            e.noteOn(67);
            auto b = renderBuf(e, 44100.0f, 0.65f);
            float f = peakHzOf(b, (int)(0.52f * 44100), (int)(0.62f * 44100), 44100.0f, 200.0f, 500.0f);
            const bool atStep = std::fabs(1200.0f * std::log2(f / 392.00f)) < 25.0f;
            CHECK(atStep == (pm == PM_AUTO), "ARP + PORTA %s: %.1f Hz 20-120 ms into the G4 step", pm == PM_AUTO ? "AUTO" : "ON", f);
        }
    }

    /* 4. Hardware-verified LFO / PWM / VCF / ADSR physics */
    {
        /* EnvTrg = ET_LFO: periodic 50% gate retriggering in both ENV (VCA) and GATE (VCF env) modes */
        for (int vm : {VM_ENV, VM_GATE}) {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_ENV_TRIG, ET_LFO}, {P_VCA_MODE, vm}, {P_LFO_RATE, 150}, {P_MIX_SAW, 255},
                                  {P_VCF_FREQ, vm == VM_GATE ? 40 : 255}, {P_VCF_ENV, vm == VM_GATE ? 255 : 0},
                                  {P_ENV_D, 25}, {P_ENV_S, 0}, {P_ENV_R, 15}}));
            e.noteOn(60);
            auto b = renderBuf(e, 44100.0f, 0.8f);
            float mn = 1e9f, mx = 0.0f;
            for (int k = 0; k < 30; k++) {
                float r = rmsSlice(b, (int)((0.05f + k * 0.02f) * 44100), (int)((0.07f + k * 0.02f) * 44100));
                mn = std::min(mn, r);
                mx = std::max(mx, r);
            }
            CHECK(mx > 0.03f && mn < mx * 0.30f, "ET_LFO vm=%d did not cycle (min=%.4f max=%.4f)", vm, mn, mx);
        }

        /* PWM = PS_LFO always taps triangle core regardless of P_LFO_WAVE (SAW == SQR == NOISE) */
        auto pwmRms = [](int wave) {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 0}, {P_MIX_PULSE, 255}, {P_VCO_PWM_SRC, PS_LFO}, {P_VCO_PW, 220}, {P_LFO_RATE, 140}, {P_LFO_WAVE, wave}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}));
            e.noteOn(60);
            auto b = renderBuf(e, 44100.0f, 0.6f);
            return rmsSlice(b, (int)(0.1f * 44100), (int)(0.55f * 44100));
        };
        float pTri = pwmRms(LW_TRI), pSqr = pwmRms(LW_SQUARE), pNz = pwmRms(LW_NOISE);
        CHECK(std::fabs(pSqr - pTri) < 0.002f && std::fabs(pNz - pTri) < 0.002f,
              "PWM=LFO changed with LFO wave (tri=%.5f sqr=%.5f nz=%.5f)", pTri, pSqr, pNz);

        /* PWM = PS_ENV (Probe 22): narrow duty ~4.3% at PW=255, S=255 (ratio to 50% square ~ -4.5 to -7.5 dB) */
        auto envPwmRms = [](int pw) {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 0}, {P_MIX_PULSE, 255}, {P_VCO_PWM_SRC, PS_ENV}, {P_VCO_PW, pw}, {P_VCA_MODE, VM_GATE}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}));
            e.noteOn(60);
            auto b = renderBuf(e, 44100.0f, 0.4f);
            return rmsSlice(b, (int)(0.1f * 44100), (int)(0.35f * 44100));
        };
        float pwRatioDb = 20.0f * std::log10((envPwmRms(255) + 1e-12f) / (envPwmRms(0) + 1e-12f));
        CHECK(pwRatioDb < -7.5f && pwRatioDb > -9.5f, "PWM=ENV PW=255 ratio %.2f dB out of expected [-9.5,-7.5]", pwRatioDb);

        /* VCF Kybd = 255 tracks Octave/KeyTranspose (+1200 ct) and ignores VCO Range & BendVCO */
        auto selfOscHz = [](int oct, int kt, int range, float bendV, int bendVco) {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 0}, {P_VCF_FREQ, 160}, {P_VCF_RES, 255}, {P_VCF_KYBD, 255}, {P_VCO_RANGE, range}, {P_BEND_VCO, bendVco}, {P_ENV_S, 255}}));
            e.setParam(P_OCTAVE, oct);
            e.setKeyTranspose(kt);
            e.bend(bendV);
            e.noteOn(60);
            auto b = renderBuf(e, 44100.0f, 0.5f);
            return peakHzOf(b, (int)(0.15f * 44100), (int)(0.45f * 44100), 44100.0f, 100.0f, 8000.0f);
        };
        float fBase = selfOscHz(1, 0, 2, 0.0f, 0);
        float fOctH = selfOscHz(2, 0, 2, 0.0f, 0);
        float fKt12 = selfOscHz(1, 12, 2, 0.0f, 0);
        float fRng2 = selfOscHz(1, 0, 0, 0.0f, 0);
        float fBnd = selfOscHz(1, 0, 2, 1.0f, 255);
        CHECK(std::fabs(1200.0f * std::log2(fOctH / fBase) - 1200.0f) < 15.0f, "VCF Kybd did not track Octave H (%.1f -> %.1f)", fBase, fOctH);
        CHECK(std::fabs(1200.0f * std::log2(fKt12 / fBase) - 1200.0f) < 15.0f, "VCF Kybd did not track KeyTranspose +12 (%.1f -> %.1f)", fBase, fKt12);
        CHECK(std::fabs(1200.0f * std::log2(fRng2 / fBase)) < 5.0f, "VCF Kybd wrongly tracked VCO Range (%.1f -> %.1f)", fBase, fRng2);
        CHECK(std::fabs(1200.0f * std::log2(fBnd / fBase)) < 5.0f, "VCF Kybd wrongly tracked BendVCO (%.1f -> %.1f)", fBase, fBnd);

        // Hardware-verified SH-01A BENDER VCO at 255 bends +2400 cents (2 octaves, C4 -> C6 1046.5 Hz).
        {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_BEND_VCO, 255}, {P_ENV_S, 255}}));
            e.bend(1.0f);
            e.noteOn(60);
            auto b = renderBuf(e, 44100.0f, 0.3f);
            float f = peakHzOf(b, (int)(0.1f * 44100), (int)(0.3f * 44100), 44100.0f, 300.0f, 1500.0f);
            CHECK(std::fabs(1200.0f * std::log2(f / 1046.50f)) < 5.0f, "BENDER VCO 255 full bend: %.1f Hz, want C6 1046.5", f);
        }

        /* VCF high-cutoff ceiling (Probe 21b): Cut=255 + Env=255 + Res=255 produces NO phantom audible self-oscillation */
        {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 0}, {P_VCF_FREQ, 255}, {P_VCF_ENV, 255}, {P_VCF_RES, 255}, {P_ENV_S, 255}}));
            e.noteOn(60);
            auto b = renderBuf(e, 44100.0f, 0.6f);
            float r = rmsSlice(b, (int)(0.2f * 44100), (int)(0.55f * 44100));
            CHECK(r < 1e-3f, "VCF Cut=255 Env=255 Res=255 phantom self-oscillation (rms=%.5f)", r);
        }

        /* ADSR mid-attack immediate release & mid-release upward continuation */
        {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_A, 160}, {P_ENV_S, 255}, {P_ENV_R, 140}}));
            e.noteOn(60);
            auto bA = renderBuf(e, 44100.0f, 0.30f);
            float rMidA = rmsSlice(bA, (int)(0.26f * 44100), (int)(0.30f * 44100));
            e.noteOff(60);
            auto bR = renderBuf(e, 44100.0f, 0.25f);
            float rMidR = rmsSlice(bR, (int)(0.20f * 44100), (int)(0.25f * 44100));
            CHECK(rMidA > 0.01f && rMidR < rMidA * 0.85f, "Mid-attack release did not decay (midA=%.4f midR=%.4f)", rMidA, rMidR);
            e.noteOn(60);
            auto bRetrig = renderBuf(e, 44100.0f, 0.05f);
            float rStart = rmsSlice(bRetrig, 0, (int)(0.02f * 44100));
            CHECK(rStart > rMidR * 0.9f, "Mid-release retrigger reset envelope to 0 (midR=%.4f start=%.4f)", rMidR, rStart);
        }
    }

    /* 5. Extended settings (Tune, Octave, Arp live switch/HostSync, Seq 100-step cap, Panic, Extreme stress) */
    {
        /* Tune (+-50 ct) & Octave (L/M/H) */
        auto pitchOf = [](int tune, int oct) {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}}));
            e.setParam(P_TUNE, tune);
            e.setParam(P_OCTAVE, oct);
            e.noteOn(60);
            auto b = renderBuf(e, 44100.0f, 0.35f);
            return peakHzOf(b, (int)(0.08f * 44100), (int)(0.32f * 44100), 44100.0f, 100.0f, 1200.0f);
        };
        float f0 = pitchOf(0, 1);
        float fP50 = pitchOf(50, 1), fM50 = pitchOf(-50, 1);
        float fOctL = pitchOf(0, 0), fOctH = pitchOf(0, 2);
        CHECK(std::fabs(1200.0f * std::log2(fP50 / f0) - 50.0f) < 3.0f, "P_TUNE +50ct err (%.2f ct)", 1200.0f * std::log2(fP50 / f0));
        CHECK(std::fabs(1200.0f * std::log2(fM50 / f0) + 50.0f) < 3.0f, "P_TUNE -50ct err (%.2f ct)", 1200.0f * std::log2(fM50 / f0));
        CHECK(std::fabs(1200.0f * std::log2(fOctL / f0) + 1200.0f) < 3.0f, "P_OCTAVE L err");
        CHECK(std::fabs(1200.0f * std::log2(fOctH / f0) - 1200.0f) < 3.0f, "P_OCTAVE H err");

        /* Arp live mode switching (UP -> UD -> DOWN), 2 OCT, and HostSync rewind */
        {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_D, 30}, {P_ENV_S, 0}}));
            e.setParam(P_ARP, ARP_UP);
            e.setParam(P_ARP_RANGE, 1); /* 2 OCT */
            e.setParam(P_ARP_SCALE, 3); /* 1/16 */
            e.host(true, 0.0, 120.0, true);
            e.noteOn(60);
            e.noteOn(64);
            e.noteOn(67);
            double ppq = 0.0;
            for (int blk = 0; blk < 40; blk++) {
                if (blk == 12) e.setParam(P_ARP, ARP_UD);
                if (blk == 24) e.setParam(P_ARP, ARP_DOWN);
                if (blk == 32) ppq = 0.0; /* simulate DAW loop rewind */
                e.host(true, ppq, 120.0, true);
                Stats st = play(e, 44100.0f, 0.05f);
                CHECK(!st.nan && st.peak < 1.6f, "Arp hostSync/live switch NaN or clip");
                ppq += 0.1;
            }
            CHECK(e.voicesSounding() <= 1, "Arp live switch left >1 voice");
            e.noteOff(60); e.noteOff(64); e.noteOff(67);
            play(e, 44100.0f, 0.6f);
            CHECK(e.voicesSounding() == 0, "Arp hostSync hung after release");

            /* Toggling ARP ON or OFF while keys are held in POLY mode must never hang voices */
            Engine ep;
            ep.prepare(44100.0);
            ep.setPatch(patchWith({{P_ASSIGN, AS_POLY}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_S, 255}, {P_ENV_R, 0}}));
            ep.noteOn(60);
            ep.noteOn(64);
            play(ep, 44100.0f, 0.05f);
            ep.setParam(P_ARP, ARP_UP); /* poly -> arp while 2 keys held */
            play(ep, 44100.0f, 0.05f);
            ep.noteOff(60);
            ep.noteOff(64);
            play(ep, 44100.0f, 0.2f);
            CHECK(ep.voicesSounding() == 0, "POLY->ARP ON while holding keys hung %d voices", ep.voicesSounding());

            ep.noteOn(60);
            ep.noteOn(64);
            play(ep, 44100.0f, 0.05f);
            ep.setParam(P_ARP, ARP_OFF); /* arp -> poly while 2 keys held */
            ep.noteOff(60);
            ep.noteOff(64);
            play(ep, 44100.0f, 0.2f);
            CHECK(ep.voicesSounding() == 0, "ARP OFF while holding keys in POLY hung %d voices", ep.voicesSounding());

            ep.noteOn(60);
            play(ep, 44100.0f, 0.05f);
            ep.setParam(P_ARP, ARP_UP); /* poly -> arp while 1 key held */
            ep.noteOff(60);
            play(ep, 44100.0f, 0.2f);
            CHECK(ep.voicesSounding() == 0, "POLY->ARP ON while holding 1 key hung %d voices", ep.voicesSounding());
        }

        /* Sequencer 100-step cap & empty-play safety */
        {
            Engine e;
            e.prepare(44100.0);
            e.host(false, 0.0, 120.0, false);
            e.setParam(P_SEQ_PLAY, 1);
            Stats sEmpty = play(e, 44100.0f, 0.2f);
            CHECK(!sEmpty.nan && sEmpty.rms < 1e-6f, "Empty sequencer produced audio or NaN");
            e.setParam(P_SEQ_PLAY, 0);
            e.seqLoad(true);
            for (int i = 0; i < SEQ_STEPS + 15; i++) {
                e.noteOn(48 + (i % 12));
                e.noteOff(48 + (i % 12));
            }
            e.seqLoad(false);
            CHECK(e.seq().length == SEQ_STEPS, "Sequencer cap %d != %d", e.seq().length, SEQ_STEPS);
        }

        /* Panic immediately silences self-oscillating VCF & clears sustain/bend/mod */
        {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 0}, {P_VCF_FREQ, 160}, {P_VCF_RES, 255}, {P_ENV_S, 255}, {P_ENV_R, 255}}));
            e.sustain(true);
            e.bend(1.0f);
            e.modWheel(1.0f);
            e.noteOn(60);
            play(e, 44100.0f, 0.4f);
            e.panic();
            Stats sp = play(e, 44100.0f, 0.1f);
            CHECK(e.voicesSounding() == 0 && sp.rms < 1e-6f, "Panic left residual audio (rms=%.6f)", sp.rms);
        }

        /* Hardware-calibrated IR3R01 fast-attack overshoot (A=0 peak > 1.02, A=0/D=0/S=0 no 9ms tail, A=0/S=255 settles to 1.0) */
        {
            /* 1) A=0, D=0, S=0 pluck must NOT leave a lingering 9 ms tail */
            Engine e0;
            e0.prepare(44100.0);
            e0.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_VCA_MODE, VM_ENV},
                                   {P_ENV_A, 0}, {P_ENV_D, 0}, {P_ENV_S, 0}, {P_ENV_R, 0}}));
            e0.noteOn(60);
            play(e0, 44100.0f, 0.025f);
            Stats sTail = play(e0, 44100.0f, 0.05f);
            CHECK(!sTail.nan && sTail.rms < 5e-4f, "A=0 D=0 S=0 left lingering tail rms=%.6f", sTail.rms);

            /* 2) A=0, D=0, S=255 settles cleanly to full sustain level (matching A=32, D=0, S=255) */
            Engine ea0, ea32;
            ea0.prepare(44100.0);
            ea32.prepare(44100.0);
            ea0.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_VCA_MODE, VM_ENV},
                                    {P_ENV_A, 0}, {P_ENV_D, 0}, {P_ENV_S, 255}, {P_ENV_R, 0}}));
            ea32.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_VCA_MODE, VM_ENV},
                                     {P_ENV_A, 32}, {P_ENV_D, 0}, {P_ENV_S, 255}, {P_ENV_R, 0}}));
            ea0.noteOn(60);
            ea32.noteOn(60);
            play(ea0, 44100.0f, 0.25f);
            play(ea32, 44100.0f, 0.25f);
            Stats sa0 = play(ea0, 44100.0f, 0.15f), sa32 = play(ea32, 44100.0f, 0.15f);
            float dSus = 20.0f * std::log10((sa0.rms + 1e-12f) / (sa32.rms + 1e-12f));
            CHECK(std::fabs(dSus) < 0.08f, "A=0 vs A=32 S=255 sustain mismatch %.3f dB", dSus);

            /* 3) 5 ms staccato note with A=0, D=255, S=255, R=0 drops cleanly with R=0 (no 9.6 ms overshoot tail; Probe 36) */
            Engine eStac;
            eStac.prepare(44100.0);
            eStac.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_VCA_MODE, VM_ENV},
                                      {P_ENV_A, 0}, {P_ENV_D, 255}, {P_ENV_S, 255}, {P_ENV_R, 0}}));
            eStac.noteOn(84);
            play(eStac, 44100.0f, 0.005f);
            eStac.noteOff(84);
            play(eStac, 44100.0f, 0.015f);
            Stats sRel = play(eStac, 44100.0f, 0.02f);
            CHECK(!sRel.nan && sRel.rms < 2e-4f, "5 ms staccato A=0 D=255 R=0 left overshoot tail rms=%.6f", sRel.rms);
        }

        /* Live CC 74 cutoff anti-zipper slew (instant when idle, ~12 ms smooth slew when sounding) */
        {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_MIX_SAW, 0}, {P_VCF_FREQ, 80}, {P_VCF_RES, 255}, {P_VCA_MODE, VM_GATE}}));
            e.noteOn(60);
            play(e, 44100.0f, 0.25f);
            e.setParam(P_VCF_FREQ, 180);                 /* live step while sounding: must slew over ~12 ms */
            std::vector<float> buf(4410);
            std::vector<float> R(4410);
            e.render(buf.data(), R.data(), 4410);
            float fEarly = peakHzOf(buf, 80, 380, 44100.0f);                /* ~1.8..8.6 ms: mid-slew */
            float fLate = peakHzOf(buf, 2600, 4200, 44100.0f);              /* ~60..95 ms: settled */
            CHECK(fEarly > 100.0f && fLate > fEarly * 1.4f,
                  "Live VCF cutoff slew failed: fEarly=%.1f Hz fLate=%.1f Hz", fEarly, fLate);
        }

        /* Hardware-calibrated 4-source mixer overdrive saturation ceiling (all4_open <= saw_sqr_sub1 + 0.3 dB) */
        {
            auto renderMix = [&](int saw, int sqr, int sub, int nz) {
                Engine e;
                e.prepare(44100.0);
                e.setPatch(patchWith({{P_MIX_SAW, saw}, {P_MIX_PULSE, sqr}, {P_MIX_SUB, sub}, {P_MIX_NOISE, nz},
                                      {P_NOISE_MODE, 1}, {P_VCF_FREQ, 255}, {P_VCF_RES, 0}, {P_VCA_MODE, VM_GATE}}));
                e.noteOn(60);
                play(e, 44100.0f, 0.15f);
                return play(e, 44100.0f, 0.30f);
            };
            Stats s3 = renderMix(255, 255, 255, 0);
            Stats s4 = renderMix(255, 255, 255, 255);
            float dAll4 = 20.0f * std::log10((s4.rms + 1e-12f) / (s3.rms + 1e-12f));
            CHECK(!s3.nan && !s4.nan && dAll4 < -0.5f && dAll4 > -1.8f,
                  "4-source mixer overdrive compression out of range: all4-3osc=%.2f dB", dAll4);
        }

        /* Extreme-modulation stress test across 44.1 / 96 / 192 kHz x HIGH / ECO */
        for (float sr : {44100.0f, 96000.0f, 192000.0f}) {
            for (int q : {1, 0}) {
                Engine e;
                e.prepare(sr);
                e.setPatch(patchWith({
                    {P_ASSIGN, AS_POLY}, {P_MIX_SAW, 255}, {P_MIX_PULSE, 255}, {P_MIX_SUB, 255}, {P_MIX_NOISE, 255},
                    {P_NOISE_MODE, 1}, {P_VCF_FREQ, 255}, {P_VCF_RES, 255}, {P_VCF_ENV, 255}, {P_VCF_MOD, 255},
                    {P_VCO_MOD, 255}, {P_LFO_MODE, 1}, {P_LFO_RATE, 255}, {P_LFO_WAVE, LW_NOISE},
                    {P_BEND_VCO, 255}, {P_BEND_VCF, 255}, {P_MOD_DEPTH, 255}, {P_ENV_S, 255},
                }));
                e.setParam(P_QUALITY, q);
                e.setParam(P_VOICES, NVOICES - 1);
                e.setParam(P_VCF_HPF, 255);
                e.bend(1.0f);
                e.modWheel(1.0f);
                for (int n = 36; n < 60; n++)
                    e.noteOn(n);
                Stats st = play(e, sr, 0.25f);
                CHECK(!st.nan && st.peak < 2.0f, "Extreme stress @%gk %s: nan=%d peak=%.2f", sr * 0.001f, q ? "HIGH" : "ECO", (int)st.nan, st.peak);
            }
        }
        /* Probe 37/37b/37c: EnvTrg=LFO hard-syncs LFO phase to 0 on 0->1 key-down; MONO legato keeps phase;
         * POLY voice pressed during LFO low half-cycle waits silently for next LFO rising edge */
        {
            auto lfoTrigTest = [](float preIdleSec) {
                Engine e;
                e.prepare(44100.0);
                e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_ENV_TRIG, ET_LFO}, {P_VCA_MODE, VM_ENV},
                                      {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_LFO_RATE, 80},
                                      {P_ENV_A, 0}, {P_ENV_D, 0}, {P_ENV_S, 255}, {P_ENV_R, 0}}));
                play(e, 44100.0f, preIdleSec); /* advance free-running LFO to arbitrary phase before noteOn */
                e.noteOn(60);
                return renderBuf(e, 44100.0f, 1.0f); /* period at PRM=80 is ~805 ms (HI 0..402 ms, LO 402..805 ms) */
            };
            auto b0 = lfoTrigTest(0.05f), b1 = lfoTrigTest(0.37f); /* ~0.4 cycle apart pre-idle */
            float hi0 = rmsSlice(b0, (int)(0.05f * 44100), (int)(0.35f * 44100));
            float lo0 = rmsSlice(b0, (int)(0.48f * 44100), (int)(0.75f * 44100));
            float re0 = rmsSlice(b0, (int)(0.85f * 44100), (int)(0.98f * 44100));
            float hi1 = rmsSlice(b1, (int)(0.05f * 44100), (int)(0.35f * 44100));
            float lo1 = rmsSlice(b1, (int)(0.48f * 44100), (int)(0.75f * 44100));
            float re1 = rmsSlice(b1, (int)(0.85f * 44100), (int)(0.98f * 44100));
            CHECK(hi0 > 0.05f && lo0 < 1e-3f && re0 > 0.05f, "EnvTrg=LFO first strike cycle mismatch (hi=%.4f lo=%.4f re=%.4f)", hi0, lo0, re0);
            CHECK(hi1 > 0.05f && lo1 < 1e-3f && re1 > 0.05f, "EnvTrg=LFO did not phase-sync after pre-idle (hi=%.4f lo=%.4f re=%.4f)", hi1, lo1, re1);

            /* POLY: 2nd key pressed during LFO low half-cycle waits silently until next LFO rising edge */
            Engine ep;
            ep.prepare(44100.0);
            ep.setPatch(patchWith({{P_ASSIGN, AS_POLY}, {P_ENV_TRIG, ET_LFO}, {P_VCA_MODE, VM_ENV},
                                   {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_LFO_RATE, 80},
                                   {P_ENV_A, 0}, {P_ENV_D, 0}, {P_ENV_S, 255}, {P_ENV_R, 0}}));
            ep.noteOn(60);
            play(ep, 44100.0f, 0.50f); /* now well inside LO half-cycle (402..805 ms) */
            ep.noteOn(72);
            Stats sLow = play(ep, 44100.0f, 0.20f);  /* 500..700 ms: still LO */
            Stats sRise = play(ep, 44100.0f, 0.25f); /* 700..950 ms: crosses 805 ms rising edge */
            CHECK(sLow.rms < 1e-3f && sRise.rms > 0.05f,
                  "POLY EnvTrg=LFO 2nd note during LO half did not wait for rising edge (low=%.4f rise=%.4f)", sLow.rms, sRise.rms);
            ep.noteOff(60); ep.noteOff(72);
            play(ep, 44100.0f, 0.1f);
            CHECK(ep.voicesSounding() == 0, "POLY EnvTrg=LFO left %d voices sounding", ep.voicesSounding());

            /* Probe 39/40/40b/41: LFO ORIG & ADV 33-pt rate accuracy and CC 64 sustain holding LFO trigger clock */
            auto measureLfoGateHz = [](int prmRate, int advMode, float durSec) {
                Engine e;
                e.prepare(44100.0);
                e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_ENV_TRIG, ET_LFO}, {P_VCA_MODE, VM_ENV},
                                      {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_LFO_MODE, advMode}, {P_LFO_RATE, prmRate},
                                      {P_ENV_A, 0}, {P_ENV_D, 0}, {P_ENV_S, 255}, {P_ENV_R, 0}}));
                e.noteOn(76);
                auto b = renderBuf(e, 44100.0f, durSec);
                const int hop = 44, win = 132, n = ((int)b.size() - win) / hop;
                std::vector<float> rises;
                bool hi = false;
                for (int i = 0; i < n; i++) {
                    float r = rmsSlice(b, i * hop, i * hop + win);
                    if (!hi && r > 0.04f) { hi = true; rises.push_back((float)(i * hop) / 44100.0f); }
                    else if (hi && r < 0.01f) hi = false;
                }
                return rises.size() >= 2 ? (float)(rises.size() - 1) / (rises.back() - rises.front()) : 0.0f;
            };
            float hzOrig65 = measureLfoGateHz(130, 0, 1.5f); /* HW Probe 39: 5.659 Hz */
            float hzOrig92 = measureLfoGateHz(184, 0, 1.0f); /* HW Probe 39: 13.008 Hz */
            float hzAdv16  = measureLfoGateHz(32,  1, 4.5f); /* HW Probe 40: 0.552 Hz */
            float hzAdv40  = measureLfoGateHz(80,  1, 2.0f); /* HW Probe 40: 1.999 Hz */
            CHECK(std::fabs(hzOrig65 - 5.659f) / 5.659f < 0.02f, "LFO ORIG PRM=130 rate %.3f Hz (exp 5.659)", hzOrig65);
            CHECK(std::fabs(hzOrig92 - 13.008f) / 13.008f < 0.02f, "LFO ORIG PRM=184 rate %.3f Hz (exp 13.008)", hzOrig92);
            CHECK(std::fabs(hzAdv16  - 0.552f) / 0.552f < 0.02f, "LFO ADV PRM=32 rate %.3f Hz (exp 0.552)", hzAdv16);
            CHECK(std::fabs(hzAdv40  - 1.999f) / 1.999f < 0.02f, "LFO ADV PRM=80 rate %.3f Hz (exp 1.999)", hzAdv40);

            /* Probe 41: CC 64 sustain keeps voice gated under EnvTrg=LFO so a new key during LO half does not reset LFO */
            Engine es;
            es.prepare(44100.0);
            es.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_ENV_TRIG, ET_LFO}, {P_VCA_MODE, VM_ENV},
                                   {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_LFO_RATE, 80},
                                   {P_ENV_A, 0}, {P_ENV_D, 0}, {P_ENV_S, 255}, {P_ENV_R, 0}}));
            es.noteOn(60);
            es.sustain(true);
            play(es, 44100.0f, 0.15f);
            es.noteOff(60);             /* key up, but CC64 keeps voice gated */
            play(es, 44100.0f, 0.35f);  /* t = 500 ms -> inside LO half-cycle (400..800 ms) */
            es.noteOn(67);
            Stats sSusLow = play(es, 44100.0f, 0.20f); /* 500..700 ms: must stay silent */
            Stats sSusHi  = play(es, 44100.0f, 0.25f); /* 700..950 ms: crosses 800 ms rising edge */
            CHECK(sSusLow.rms < 1e-3f && sSusHi.rms > 0.05f,
                  "CC64 sustain + EnvTrg=LFO reset phase unexpectedly (low=%.4f hi=%.4f)", sSusLow.rms, sSusHi.rms);
            es.noteOff(67); es.sustain(false);
            play(es, 44100.0f, 0.1f);
            CHECK(es.voicesSounding() == 0, "CC64 sustain + EnvTrg=LFO hung %d voices", es.voicesSounding());
        }
        {
            /* Regression: switching sub-osc from 2-oct narrow pulse to 1-oct must normalize amplitude to +-1 */
            Engine eBase;
            eBase.prepare(44100.0);
            eBase.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_MIX_SAW, 0}, {P_MIX_PULSE, 0}, {P_MIX_NOISE, 0},
                                      {P_MIX_SUB, 255}, {P_MIX_SUB_TYPE, ST_1OCT}, {P_VCF_FREQ, 255},
                                      {P_VCA_MODE, VM_GATE}}));
            eBase.noteOn(60);
            play(eBase, 44100.0f, 0.05f);
            float baseRms = play(eBase, 44100.0f, 0.15f).rms;
            for (int delay = 17; delay <= 290; delay += 37) {
                Engine eSw;
                eSw.prepare(44100.0);
                eSw.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_MIX_SAW, 0}, {P_MIX_PULSE, 0}, {P_MIX_NOISE, 0},
                                        {P_MIX_SUB, 255}, {P_MIX_SUB_TYPE, 0}, {P_VCF_FREQ, 255},
                                        {P_VCA_MODE, VM_GATE}}));
                eSw.noteOn(60);
                std::vector<float> tmpL((size_t)delay), tmpR((size_t)delay);
                eSw.render(tmpL.data(), tmpR.data(), delay);
                eSw.setParam(P_MIX_SUB_TYPE, ST_1OCT);
                play(eSw, 44100.0f, 0.05f);
                float swRms = play(eSw, 44100.0f, 0.15f).rms;
                CHECK(std::fabs(swRms - baseRms) / baseRms < 0.05f,
                      "sub switch delay=%d rms=%.4f (exp %.4f)", delay, swRms, baseRms);
            }

            /* Regression: prepare() clears held keys so re-pressing a previously held note sounds */
            Engine ePrep;
            ePrep.prepare(44100.0);
            ePrep.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}}));
            ePrep.noteOn(60);
            play(ePrep, 44100.0f, 0.02f);
            ePrep.prepare(44100.0);
            ePrep.noteOn(60);
            float rPrep = play(ePrep, 44100.0f, 0.05f).rms;
            CHECK(rPrep > 0.05f, "prepare() mid-note left note 60 silenced (rms=%.5f)", rPrep);

            /* Regression: >32 simultaneous keys release cleanly with zero stuck voices */
            Engine eKeys;
            eKeys.prepare(44100.0);
            eKeys.setPatch(patchWith({{P_ASSIGN, AS_POLY}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_ENV_R, 0}}));
            for (int n = 10; n < 60; n++) eKeys.noteOn(n);
            for (int n = 10; n < 60; n++) eKeys.noteOff(n);
            play(eKeys, 44100.0f, 0.2f);
            CHECK(eKeys.voicesSounding() == 0, "50-key release hung %d voices", eKeys.voicesSounding());

            /* Regression: setQualityOverride clamps unsupported values (no stack overflow / desync) */
            for (int q : {-1, 0, 1, 2, 3, 4, 8, 16}) {
                Engine eQ;
                eQ.prepare(44100.0);
                eQ.setQualityOverride(q);
                eQ.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}}));
                eQ.noteOn(60);
                Stats st = play(eQ, 44100.0f, 0.02f);
                CHECK(st.nan == 0 && st.rms > 0.01f, "qualityOverride=%d bad output (nan=%d rms=%.4f)", q, st.nan, st.rms);
            }
        }
    }

    /* 6. Regression tests: note priority overrides, ADV LFO antialiasing, VCF HF seed rolloff, live portamento */
    {
        /* AM01-01: Engine::setNotePriorityOverride (0=default, 1=Last, 2=Low, 3=High) in ET_GATE and ET_GATE_TRIG */
        auto assertPitch = [&](Engine &en, float wantHz, const char *label) {
            auto b = renderBuf(en, 44100.0f, 0.12f);
            float f = peakHzOf(b, (int)(0.02f * 44100), (int)b.size(), 44100.0f, 100.0f, 800.0f);
            float err = std::fabs(1200.0f * std::log2((f + 1e-6f) / wantHz));
            CHECK(err < 15.0f, "%s: got %.1f Hz (want %.1f Hz)", label, f, wantHz);
        };
        auto checkPriority = [&](int mode, int trig, float after60_67, float after55, float afterRel) {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_ENV_TRIG, trig}, {P_MIX_SAW, 255},
                                  {P_VCF_FREQ, 255}, {P_VCA_MODE, VM_GATE}}));
            e.setNotePriorityOverride(mode);
            char lbl[64];
            e.noteOn(60);
            e.noteOn(67);
            std::snprintf(lbl, sizeof lbl, "prio=%d trig=%d 60+67", mode, trig);
            assertPitch(e, after60_67, lbl);
            e.noteOn(55);
            std::snprintf(lbl, sizeof lbl, "prio=%d trig=%d +55", mode, trig);
            assertPitch(e, after55, lbl);
            e.noteOff(mode == 3 ? 67 : 55);
            std::snprintf(lbl, sizeof lbl, "prio=%d trig=%d rel", mode, trig);
            assertPitch(e, afterRel, lbl);
        };
        constexpr float G3 = 196.00f, C4 = 261.63f, G4 = 392.00f;
        checkPriority(0, ET_GATE, C4, G3, C4);
        checkPriority(0, ET_GATE_TRIG, G4, G3, G4);
        checkPriority(1, ET_GATE, G4, G3, G4);
        checkPriority(2, ET_GATE_TRIG, C4, G3, C4);
        checkPriority(3, ET_GATE, G4, G4, C4);
        checkPriority(3, ET_GATE_TRIG, G4, G4, C4);

        /* AM01-02: ADV LFO (143.33 Hz) sub-100 Hz alias spurs stay < -60 dB rel fundamental across 44.1/48/96 kHz */
        auto dftAt = [](const std::vector<float> &x, float fs, double freq) {
            const size_t N = x.size();
            double re = 0.0, im = 0.0, wsum = 0.0;
            const double twoPi = 6.28318530717958647692;
            const double invN = 1.0 / (double)N;
            for (size_t i = 0; i < N; i++) {
                const double t = twoPi * (double)i * invN;
                const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2.0 * t) - 0.01168 * std::cos(3.0 * t);
                const double ang = -twoPi * freq * (double)i / (double)fs;
                re += (double)x[i] * w * std::cos(ang);
                im += (double)x[i] * w * std::sin(ang);
                wsum += w;
            }
            return 2.0 * std::hypot(re, im) / wsum;
        };
        for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
            const double aliasF = sr == 44100.0f ? 32.98 : (sr == 48000.0f ? 9.91 : 19.91);
            for (int wave : {LW_SQUARE, LW_SAW, LW_REVSAW, LW_TRI}) {
                Engine e;
                e.prepare(sr);
                e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_MIX_SAW, 0}, {P_VCF_FREQ, 178}, {P_VCF_RES, 255},
                                      {P_VCF_MOD, 1}, {P_LFO_MODE, 1}, {P_LFO_RATE, 255}, {P_LFO_WAVE, wave},
                                      {P_VCA_MODE, VM_GATE}}));
                e.noteOn(60);
                play(e, sr, 0.25f);
                auto buf = renderBuf(e, sr, 1.0f);
                /* Narrowband FM sidebands around self-osc carrier: signal at fc +- 143.33 Hz, spurs at fc +- [8..98] Hz */
                double fc = peakHzOf(buf, 0, (int)buf.size(), sr, 500.0f, 6000.0f);
                double bestM = 0.0, bestFc = fc;
                for (double df = -6.0; df <= 6.0; df += 0.25) {
                    double m = dftAt(buf, sr, fc + df);
                    if (m > bestM) {
                        bestM = m;
                        bestFc = fc + df;
                    }
                }
                fc = bestFc;
                const double fund = 0.5 * (dftAt(buf, sr, fc + 143.330) + dftAt(buf, sr, fc - 143.330));
                double worstSpur = 0.5 * (dftAt(buf, sr, fc + aliasF) + dftAt(buf, sr, fc - aliasF));
                double worstOff = aliasF;
                for (double off = 10.0; off <= 98.0; off += 2.0) {
                    double m = 0.5 * (dftAt(buf, sr, fc + off) + dftAt(buf, sr, fc - off));
                    if (m > worstSpur) {
                        worstSpur = m;
                        worstOff = off;
                    }
                }
                const double relDb = 20.0 * std::log10((worstSpur + 1e-18) / (fund + 1e-18));
                CHECK(relDb < -60.0, "ADV LFO sr=%g wave=%d fc=%.2f spur@%.2fHz=%.1f dB (want <-60)",
                      sr, wave, fc, worstOff, relDb);
            }
        }

        /* AM01-03: startVoice() applies HF k rolloff before pre-seeding self-oscillation state */
        {
            Engine eHi;
            eHi.prepare(44100.0);
            eHi.setPatch(patchWith({{P_MIX_SAW, 0}, {P_VCF_FREQ, 255}, {P_VCF_KYBD, 255},
                                    {P_VCF_RES, 255}, {P_ENV_S, 255}}));
            eHi.noteOn(96);
            Stats sHi = play(eHi, 44100.0f, 0.02f);
            CHECK(!sHi.nan && sHi.peak < 0.005f, "VCF Cut=255 Kybd=255 note=96 startup pop peak=%.4f", sHi.peak);

            Engine eEnv;
            eEnv.prepare(44100.0);
            eEnv.setPatch(patchWith({{P_MIX_SAW, 0}, {P_VCF_FREQ, 255}, {P_VCF_KYBD, 0},
                                     {P_VCF_ENV, 255}, {P_ENV_A, 0}, {P_VCF_RES, 255}, {P_ENV_S, 255}}));
            eEnv.noteOn(60);
            Stats sEnv = play(eEnv, 44100.0f, 0.02f);
            CHECK(!sEnv.nan && sEnv.peak < 0.08f, "VCF Cut=255 Env=255 A=0 startup peak=%.4f", sEnv.peak);

            Engine eMid;
            eMid.prepare(44100.0);
            eMid.setPatch(patchWith({{P_MIX_SAW, 0}, {P_VCF_FREQ, 150}, {P_VCF_RES, 255}, {P_ENV_S, 255}}));
            eMid.noteOn(60);
            Stats sMid = play(eMid, 44100.0f, 0.02f);
            CHECK(!sMid.nan && sMid.rms > 0.04f, "VCF Cut=150 Res=255 self-osc lagged at start (rms=%.4f)", sMid.rms);
        }

        /* AM01-04: Portamento glide responds mid-glide to P_PORTA_TIME and P_PORTA_MODE=PM_OFF */
        {
            Engine eTime;
            eTime.prepare(44100.0);
            eTime.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_PORTA_MODE, PM_ON}, {P_PORTA_TIME, 240},
                                      {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_VCA_MODE, VM_GATE}}));
            eTime.noteOn(48);
            play(eTime, 44100.0f, 0.05f);
            eTime.noteOn(72);
            play(eTime, 44100.0f, 0.05f);
            eTime.setParam(P_PORTA_TIME, 0);
            assertPitch(eTime, 523.25f, "PORTA mid-glide TIME->0");

            Engine eOff;
            eOff.prepare(44100.0);
            eOff.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_PORTA_MODE, PM_ON}, {P_PORTA_TIME, 240},
                                     {P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_VCA_MODE, VM_GATE}}));
            eOff.noteOn(48);
            play(eOff, 44100.0f, 0.05f);
            eOff.noteOn(72);
            play(eOff, 44100.0f, 0.05f);
            eOff.setParam(P_PORTA_MODE, PM_OFF);
            auto bOff = renderBuf(eOff, 44100.0f, 0.04f);
            float fOff = peakHzOf(bOff, 64, (int)bOff.size(), 44100.0f, 200.0f, 800.0f);
            CHECK(std::fabs(1200.0f * std::log2((fOff + 1e-6f) / 523.25f)) < 15.0f,
                  "PORTA mid-glide MODE->OFF did not snap to C5 (got %.1f Hz)", fOff);
        }

        // AM01-05: the analog VCF has one self-oscillation pitch. ECO and HIGH at 44.1 kHz stay within 1 cent of 384 kHz.
        {
            auto selfOscHzAt = [](float sr, int os, int cut) {
                Engine e;
                e.prepare(sr);
                e.setQualityOverride(os);
                e.setPatch(patchWith({{P_MIX_SAW, 0}, {P_VCF_FREQ, cut}, {P_VCF_KYBD, 0},
                                      {P_VCF_RES, 255}, {P_ENV_S, 255}}));
                e.noteOn(60);
                const auto b = renderBuf(e, sr, 0.6f);
                return peakHzOf(b, (int)(0.2f * sr), (int)b.size(), sr, 1000.0f, 18000.0f);
            };
            for (const int cut : {245, 255}) {
                const float ref = selfOscHzAt(384000.0f, 0, cut);
                for (const int os : {2, 4}) {
                    const float ct = 1200.0f * std::log2(selfOscHzAt(44100.0f, os, cut) / ref);
                    CHECK(std::fabs(ct) < 1.0f, "VCF Cut=%d Res=255 self-osc 44.1 kHz %dx is %+.2f ct off 384 kHz (%.1f Hz)",
                          cut, os, ct, ref);
                }
            }
        }

        // AM01-06: the noise top end at 44.1 kHz HIGH must match 96 kHz within 0.5 dB.
        {
            auto noise15kDb = [](float sr) {
                Engine e;
                e.prepare(sr);
                e.setQualityOverride(4);
                e.setPatch(patchWith({{P_MIX_SAW, 0}, {P_MIX_PULSE, 0}, {P_MIX_SUB, 0}, {P_MIX_NOISE, 255},
                                      {P_NOISE_MODE, 1}, {P_VCF_FREQ, 255}, {P_VCF_KYBD, 0}, {P_VCF_RES, 0},
                                      {P_VCF_ENV, 0}, {P_ENV_S, 255}, {P_VCA_MODE, VM_GATE}}));
                e.noteOn(60);
                const auto b = renderBuf(e, sr, 4.0f);
                const int N = 2048;
                std::vector<double> w(N);
                for (int i = 0; i < N; i++)
                    w[i] = 0.5 - 0.5 * std::cos(6.283185307179586 * i / N);
                auto bandPower = [&](float f0, float f1) {
                    double sum = 0.0;
                    int bins = 0;
                    for (int off = (int)(0.3f * sr); off + N <= (int)b.size(); off += N / 2) {
                        for (int k = (int)(f0 * N / sr); k <= (int)(f1 * N / sr); k++, bins++) {
                            const double c = 2.0 * std::cos(6.283185307179586 * k / N);
                            double s1 = 0.0, s2 = 0.0;
                            for (int i = 0; i < N; i++) {
                                const double s0 = w[i] * b[off + i] + c * s1 - s2;
                                s2 = s1;
                                s1 = s0;
                            }
                            sum += s1 * s1 + s2 * s2 - c * s1 * s2;
                        }
                    }
                    return sum / bins;
                };
                return 10.0 * std::log10(bandPower(14500.0f, 15500.0f) / bandPower(1000.0f, 3000.0f));
            };
            const double at96 = noise15kDb(96000.0f), at44 = noise15kDb(44100.0f);
            CHECK(std::fabs(at44 - at96) < 0.5, "noise 15 kHz rel 1-3 kHz: 44.1 kHz HIGH %.2f dB, 96 kHz %.2f dB", at44,
                  at96);
        }

        // AM01-07: VCA=GATE, the ENV keeps releasing after the VCA closes. A 60 ms gap sounds like a 15 ms gap.
        {
            auto onsetDb = [](float gapSec) {
                Engine e;
                e.prepare(44100.0);
                e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_VCA_MODE, VM_GATE}, {P_MIX_SAW, 255}, {P_VCF_FREQ, 60},
                                      {P_VCF_RES, 0}, {P_VCF_KYBD, 0}, {P_VCF_ENV, 255}, {P_ENV_A, 60}, {P_ENV_S, 255},
                                      {P_ENV_R, 200}}));
                e.noteOn(48);
                play(e, 44100.0f, 0.4f);
                e.noteOff(48);
                play(e, 44100.0f, gapSec);
                e.noteOn(48);
                const auto b = renderBuf(e, 44100.0f, 0.02f);
                return 20.0f * std::log10(rmsSlice(b, (int)(0.003f * 44100), (int)(0.013f * 44100)) + 1e-9f);
            };
            const float short15 = onsetDb(0.015f), long60 = onsetDb(0.060f);
            CHECK(std::fabs(long60 - short15) < 1.0f, "VCA=GATE note after 60 ms gap %.2f dB vs 15 ms gap %.2f dB",
                  long60, short15);
        }

        // AM01-08: EnvTrg=LFO, POLY. A key pressed again in the LFO low half must not cut its voice's release.
        {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_ASSIGN, AS_POLY}, {P_ENV_TRIG, ET_LFO}, {P_VCA_MODE, VM_ENV}, {P_MIX_SAW, 255},
                                  {P_VCF_FREQ, 255}, {P_LFO_RATE, 80}, {P_ENV_A, 0}, {P_ENV_D, 0}, {P_ENV_S, 255},
                                  {P_ENV_R, 200}}));
            e.noteOn(60);
            play(e, 44100.0f, 0.1f);
            e.noteOn(72);
            play(e, 44100.0f, 0.1f);
            e.noteOff(72);
            play(e, 44100.0f, 0.27f);
            const auto pre = renderBuf(e, 44100.0f, 0.03f);
            e.noteOn(72); // 500 ms: in the LFO low half (402 to 805 ms)
            const auto post = renderBuf(e, 44100.0f, 0.03f);
            const float dB = 20.0f * std::log10(rmsSlice(post, 0, (int)post.size()) / rmsSlice(pre, 0, (int)pre.size()));
            CHECK(std::fabs(dB) < 1.0f, "EnvTrg=LFO re-press in LFO low half changed the level by %+.2f dB", dB);
        }

        // AM01-09: ORIG LFO at 35.86 Hz. Harmonic 77 folds around the 2756 Hz chunk rate to 5.28 Hz. Keep it below
        // -60 dB, as AM01-02 does for ADV.
        for (const int wave : {LW_SQUARE, LW_SAW}) {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_MIX_SAW, 0}, {P_VCF_FREQ, 178}, {P_VCF_RES, 255},
                                  {P_VCF_MOD, 1}, {P_LFO_MODE, 0}, {P_LFO_RATE, 255}, {P_LFO_WAVE, wave},
                                  {P_VCA_MODE, VM_GATE}}));
            e.noteOn(60);
            play(e, 44100.0f, 0.25f);
            const auto buf = renderBuf(e, 44100.0f, 1.0f);
            const double fc0 = peakHzOf(buf, 0, (int)buf.size(), 44100.0f, 500.0f, 6000.0f);
            double fc = fc0, bestM = 0.0;
            for (double df = -6.0; df <= 6.0; df += 0.25) {
                const double m = dftAt(buf, 44100.0f, fc0 + df);
                if (m > bestM) {
                    bestM = m;
                    fc = fc0 + df;
                }
            }
            const double fund = 0.5 * (dftAt(buf, 44100.0f, fc + 35.864) + dftAt(buf, 44100.0f, fc - 35.864));
            const double spur = 0.5 * (dftAt(buf, 44100.0f, fc + 5.278) + dftAt(buf, 44100.0f, fc - 5.278));
            const double relDb = 20.0 * std::log10((spur + 1e-18) / (fund + 1e-18));
            CHECK(relDb < -60.0, "ORIG LFO wave=%d spur@5.28Hz=%.1f dB (want <-60)", wave, relDb);
        }

        // AM01-10: a QUALITY change during a note must not click. The 4x stage holds old samples from its last use.
        // A drop to 2x or 1x removes a stage and its delay. A rise from 2x to 4x adds them.
        {
            Engine e;
            e.prepare(44100.0);
            e.setQualityOverride(4);
            e.setPatch(patchWith({{P_MIX_SAW, 255}, {P_MIX_PULSE, 0}, {P_MIX_SUB, 0}, {P_VCF_FREQ, 110},
                                  {P_VCF_RES, 0}, {P_ENV_S, 255}}));
            e.noteOn(48);
            play(e, 44100.0f, 0.5f);
            e.setQualityOverride(2);
            const auto before = renderBuf(e, 44100.0f, 0.25f);
            const float rms = rmsSlice(before, 0, (int)before.size());
            for (const int q : {4, 2, 1}) {
                e.setQualityOverride(q);
                const auto after = renderBuf(e, 44100.0f, 0.01f);
                float sw = 0.0f;
                for (int i = 2; i < (int)after.size(); i++)
                    sw = std::max(sw, std::fabs(after[i] - 2.0f * after[i - 1] + after[i - 2]));
                CHECK(sw < 0.003f * rms, "QUALITY to %dx mid-note: 2nd-difference peak %.2e vs signal rms %.2e", q, sw, rms);
            }
        }

        // AM01-11: one-step depth-knob automation must not zipper. A FREQ step of the same size gives -58 dB.
        // Each row: the knob, SAW, RES, FREQ, the note. The square LFO at rate 0 holds still.
        const int knobs[][5] = {{P_VCF_ENV, 0, 255, 60, 60}, {P_VCF_MOD, 0, 255, 120, 84},
                                {P_VCF_KYBD, 0, 255, 120, 84}, {P_VCO_MOD, 255, 0, 150, 84}};
        for (const auto &[prm, saw, res, freq, note] : knobs) {
            Engine e;
            e.prepare(44100.0);
            e.setVintageDriftScale(0.0f);
            e.setPatch(patchWith({{P_MIX_SAW, saw}, {P_MIX_PULSE, 0}, {P_MIX_SUB, 0}, {P_MIX_NOISE, 0}, {P_VCF_RES, res},
                                  {P_VCF_KYBD, 0}, {P_VCF_FREQ, freq}, {P_LFO_WAVE, LW_SQUARE}, {P_LFO_RATE, 0},
                                  {P_ENV_A, 0}, {P_ENV_S, 255}, {P_VCA_MODE, VM_GATE}, {prm, 200}}));
            e.noteOn(note);
            play(e, 44100.0f, 3.0f);
            std::vector<float> buf, L(64), R(64);
            for (int b = 0; b < 1024; b++) {
                e.setParam(prm, 200 + (b & 1));
                e.render(L.data(), R.data(), 64);
                buf.insert(buf.end(), L.begin(), L.end());
            }
            const double f0 = peakHzOf(buf, 0, (int)buf.size(), 44100.0f);
            const double sb = std::max(dftAt(buf, 44100.0f, f0 + 344.53), dftAt(buf, 44100.0f, f0 - 344.53));
            const double relDb = 20.0 * std::log10(sb / dftAt(buf, 44100.0f, f0));
            CHECK(relDb < -50.0, "%s 200<->201 every 64 samples: sideband %.1f dB (want <-50)", PARAMS[prm].name, relDb);
        }

        // AM01-12: a host-synced arpeggio or sequence must step at the same samples for any host block size.
        {
            auto run = [](int block, bool seq) {
                Engine e;
                e.prepare(48000.0);
                e.setPatch(patchWith({{P_ENV_A, 0}, {P_ENV_D, 40}, {P_ENV_S, 100}}));
                if (seq) {
                    e.seqLoad(true);
                    for (int n : {48, 55, 52, 60}) {
                        e.noteOn(n);
                        e.noteOff(n);
                    }
                    e.seqLoad(false);
                    e.setParam(P_SEQ_PLAY, 1);
                } else {
                    e.setParam(P_ARP, ARP_UP);
                }
                std::vector<float> L(48000 * 2), R(L.size());
                double ppq = 3.37;
                for (int d = 0; d < (int)L.size(); d += block) {
                    const int k = std::min(block, (int)L.size() - d);
                    e.beginRenderBlock();
                    e.host(true, ppq, 123.0, true);
                    if (d == 0 && !seq)
                        for (int n : {48, 52, 55})
                            e.noteOn(n);
                    e.render(L.data() + d, R.data() + d, k);
                    ppq += k * 123.0 / (60.0 * 48000.0);
                }
                return L;
            };
            for (const bool seq : {false, true}) {
                const auto ref = run(64, seq), odd = run(7, seq);
                float diff = 0.0f;
                for (size_t i = 0; i < ref.size(); i++)
                    diff = std::max(diff, std::fabs(ref[i] - odd[i]));
                CHECK(diff < 1e-4f, "host-synced %s, blocks of 7 vs 64: max |diff| %.3e", seq ? "sequence" : "arp", diff);
            }
        }

        // AM01-13: a master gain change must take the same time at any host block size. L == R is the mono case.
        {
            auto gainStep = [](int block) {
                std::vector<float> x(48000, 1.0f);
                Glide g;
                g.prepare(48000.0, 0.005f);
                float init = 0.2f;
                smoothGain(&init, &init, 1, g, 0.2f);
                for (int d = 0; d < (int)x.size(); d += block)
                    smoothGain(x.data() + d, x.data() + d, std::min(block, (int)x.size() - d), g, 1.0f);
                return x;
            };
            const auto ref = gainStep(64);
            for (const int block : {1, 4096}) {
                const auto x = gainStep(block);
                float diff = 0.0f;
                for (size_t i = 0; i < x.size(); i++)
                    diff = std::max(diff, std::fabs(x[i] - ref[i]));
                CHECK(diff < 1e-6f, "master gain, blocks of %d vs 64: max |diff| %.3e", block, diff);
            }
            const auto t10 = std::find_if(ref.begin(), ref.end(), [](float v) { return v >= 0.28f; }) - ref.begin();
            const auto t90 = std::find_if(ref.begin(), ref.end(), [](float v) { return v >= 0.92f; }) - ref.begin();
            const float riseMs = (float)(t90 - t10) / 48.0f;
            CHECK(std::fabs(riseMs - 4.0f) < 0.2f, "master gain 10-90%% rise %.2f ms (want 4.0 +- 0.2)", riseMs);
            CHECK(ref[239] == 1.0f, "master gain lands exactly on target after 5 ms (got %.7f)", ref[239]);
            Glide gm;
            gm.prepare(48000.0, 0.005f);
            float s = 1.0f;
            smoothGain(&s, &s, 1, gm, 1.0f);
            std::vector<float> mute(240, 1.0f);
            smoothGain(mute.data(), mute.data(), (int)mute.size(), gm, 0.0f);
            CHECK(mute.back() == 0.0f, "master mute lands on exact 0.0 after 5 ms (got %.7e)", mute.back());
        }

        // AM01-14: after panic(), a drop to 1x must not offset the next note with the old note's samples.
        // The two histories leave the VCO phase about 1e-5 apart, so allow 1e-4. The stale offset gave 1e-2.
        {
            auto afterPanic = [](int qBefore) {
                Engine e;
                e.prepare(44100.0);
                e.setQualityOverride(qBefore);
                e.setPatch(patchWith({{P_MIX_SAW, 255}, {P_MIX_PULSE, 0}, {P_MIX_SUB, 0}, {P_VCF_FREQ, 110},
                                      {P_VCF_RES, 0}, {P_ENV_S, 255}}));
                e.noteOn(48);
                play(e, 44100.0f, 0.3f);
                e.panic();
                e.setQualityOverride(1);
                e.noteOn(48);
                return renderBuf(e, 44100.0f, 0.01f);
            };
            const auto drop = afterPanic(4), same = afterPanic(1);
            float diff = 0.0f;
            for (size_t i = 0; i < drop.size(); i++)
                diff = std::max(diff, std::fabs(drop[i] - same[i]));
            CHECK(diff < 1e-4f, "a note after panic() and a drop to 1x: max |diff| %.2e from one without the drop", diff);
        }

        // AM01-15: keys let go while the sequence plays must not go on in the arpeggio after SEQ PLAY goes off.
        for (int assign : {AS_MONO, AS_POLY}) {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_ASSIGN, assign}}));
            e.setParam(P_ARP, ARP_UP);
            e.noteOn(55);
            e.noteOn(50);
            play(e, 44100.0f, 0.2f);
            e.setParam(P_SEQ_PLAY, 1);
            e.noteOff(55);
            e.noteOff(50);
            e.setParam(P_SEQ_PLAY, 0);
            play(e, 44100.0f, 3.0f);
            const Stats s = play(e, 44100.0f, 0.1f);
            CHECK(e.voicesSounding() == 0 && s.peak < 1e-4f,
                  "assign %d, ARP, keys up while the sequence plays, then SEQ PLAY off: %d voices, peak %.3g", assign,
                  e.voicesSounding(), s.peak);
        }

        // AM01-16: a POLY key struck while the sequence plays must stop at its note-off after SEQ PLAY goes off.
        {
            Engine e;
            e.prepare(44100.0);
            e.setPatch(patchWith({{P_ASSIGN, AS_POLY}}));
            e.setParam(P_ARP, ARP_UP);
            e.setParam(P_SEQ_PLAY, 1);
            e.noteOn(53);
            play(e, 44100.0f, 0.2f);
            e.setParam(P_SEQ_PLAY, 0);
            e.noteOff(53);
            play(e, 44100.0f, 3.0f);
            const Stats s = play(e, 44100.0f, 0.1f);
            CHECK(e.voicesSounding() == 0 && s.peak < 1e-4f,
                  "POLY, ARP, a key struck while the sequence plays, up after SEQ PLAY off: %d voices, peak %.3g",
                  e.voicesSounding(), s.peak);
        }

        // AM01-17: release tail decays smoothly across 10 ms windows without abrupt cutoff in ENV and GATE modes.
        {
            constexpr float kSr = 48000.0f;
            constexpr int kWin = 480;
            auto checkSmoothRelease = [&](int vcaMode, int envRel, int maxWins) {
                Engine e;
                e.prepare(kSr);
                e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_VCA_MODE, vcaMode}, {P_MIX_SAW, 255},
                                      {P_VCF_FREQ, 255}, {P_VCF_RES, 0}, {P_ENV_A, 0}, {P_ENV_D, 0},
                                      {P_ENV_S, 255}, {P_ENV_R, envRel}}));
                e.noteOn(60);
                play(e, kSr, 0.25f);
                std::vector<float> wL(kWin), wR(kWin);
                auto nextWinRms = [&]() {
                    e.render(wL.data(), wR.data(), kWin);
                    double acc = 0.0;
                    int idx = 0;
                    while (idx < kWin) {
                        acc += (double)wL[(size_t)idx] * (double)wL[(size_t)idx];
                        idx++;
                    }
                    return (float)std::sqrt(acc / (double)kWin);
                };
                float prevRms = nextWinRms();
                CHECK(prevRms > 0.05f, "AM01-17 mode=%d sustained RMS too low: %.5f", vcaMode, prevRms);
                e.noteOff(60);
                bool cliff = false;
                bool steepStep = false;
                bool sawDeepTail = false;
                int w = 0;
                while (w < maxWins) {
                    const float curRms = nextWinRms();
                    if (prevRms > 0.012589f && curRms < 3.1623e-5f)
                        cliff = true;
                    if (vcaMode == VM_ENV && prevRms > 1e-3f && curRms < prevRms * 0.316f)
                        steepStep = true;
                    if (curRms > 0.0f && curRms < 5e-4f)
                        sawDeepTail = true;
                    prevRms = curRms;
                    w++;
                }
                CHECK(!cliff && !steepStep, "AM01-17 mode=%d abrupt release cliff=%d steep=%d",
                      vcaMode, (int)cliff, (int)steepStep);
                CHECK(sawDeepTail, "AM01-17 mode=%d missed smooth deep tail (0 < rms < 5e-4)", vcaMode);
                CHECK(e.voicesSounding() == 0 && prevRms < 1e-6f,
                      "AM01-17 mode=%d did not reach idle silence (voices=%d endRms=%.3e)",
                      vcaMode, e.voicesSounding(), prevRms);
            };
            checkSmoothRelease(VM_ENV, 52, 200);
            checkSmoothRelease(VM_GATE, 0, 40);
        }

        // AM01-c3: DECAY 255 and PORTA TIME 255 reach their targets. In float, a step under half a float step rounds to
        // zero, so both stopped short. The two renders of each pair differ in one time only, so drift and noise match.
        for (const float sr : {48000.0f, 192000.0f}) {
            // VCF FREQ 255 holds the cutoff at its ceiling, so the level shows only the VCA. At VCF FREQ 128 and RES 255
            // through a GATE VCA, the VCF self-oscillates at a pitch that the cutoff sets.
            const auto sustained = [sr](int decay, bool selfOsc) {
                Engine e;
                e.prepare(sr);
                e.setPatch(patchWith({{P_ENV_A, 8}, {P_ENV_D, decay}, {P_ENV_S, 128}, {P_VCF_ENV, 255},
                                      {P_VCF_FREQ, selfOsc ? 128 : 255}, {P_VCF_RES, selfOsc ? 255 : 0},
                                      {P_MIX_SAW, selfOsc ? 0 : 255}, {P_VCA_MODE, selfOsc ? VM_GATE : VM_ENV}}));
                e.noteOn(60);
                play(e, sr, 30.0f);
                const auto b = renderBuf(e, sr, 0.3f);
                if (selfOsc)
                    return peakHzOf(b, 0, (int)b.size(), sr, 1000.0f, 12000.0f);
                return rmsSlice(b, 0, (int)b.size());
            };
            const float db = 20.0f * std::log10(sustained(255, false) / sustained(0, false));
            const float semi = 12.0f * std::log2(sustained(255, true) / sustained(0, true));
            CHECK(std::fabs(db) < 0.01f && std::fabs(semi) < 0.05f,
                  "AM01-c3 @%g: DECAY 255 settles %+.3f dB and %+.3f semitone off SUSTAIN 128 at VCF ENV max", sr, db, semi);
            const auto glided = [sr](int time) {
                Engine e;
                e.prepare(sr);
                e.setPatch(patchWith({{P_ASSIGN, AS_MONO}, {P_PORTA_MODE, PM_ON}, {P_PORTA_TIME, time}, {P_VCA_MODE, VM_GATE}}));
                e.noteOn(60);
                play(e, sr, 0.1f);
                e.noteOn(96);
                play(e, sr, 16.0f);
                const auto b = renderBuf(e, sr, 0.3f);
                return peakHzOf(b, 0, (int)b.size(), sr, 1500.0f, 3000.0f);
            };
            const float cents = 1200.0f * std::log2(glided(255) / glided(0));
            CHECK(std::fabs(cents) < 0.5f, "AM01-c3 @%g: PORTA TIME 255 from key 60 to 96 stops %+.2f cent off", sr, cents);
        }

        // AM01-18: per-sample fast LFO VCO FM preserves center pitch without chunk-rate linear-Hz upward drift.
        {
            auto lfoVcoCenterHz = [](int lfoMode, int lfoWave, int vcoMod) {
                Engine e;
                e.prepare(44100.0);
                e.setVintageDriftScale(0.0f);
                e.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_LFO_MODE, lfoMode},
                                      {P_LFO_RATE, 255}, {P_LFO_WAVE, lfoWave}, {P_VCO_MOD, vcoMod},
                                      {P_ENV_S, 255}}));
                e.noteOn(60);
                const auto b = renderBuf(e, 44100.0f, 0.85f);
                return peakHzOf(b, (int)(0.10f * 44100), (int)(0.82f * 44100), 44100.0f, 180.0f, 360.0f);
            };
            const float fDry = lfoVcoCenterHz(1, LW_TRI, 0);
            const float fAdvTri = lfoVcoCenterHz(1, LW_TRI, 96);
            const float fAdvSaw = lfoVcoCenterHz(1, LW_SAW, 96);
            CHECK(std::fabs(1200.0f * std::log2(fAdvTri / fDry)) < 3.0f &&
                      std::fabs(1200.0f * std::log2(fAdvSaw / fDry)) < 3.0f,
                  "AM01-18: fast ADV LFO FM shifted center pitch (dry=%.2f tri=%.2f saw=%.2f Hz)",
                  fDry, fAdvTri, fAdvSaw);
        }

        // AM01-19: BENDER VCO > 0 overrides the default 2-semitone keyboard fallback while still honoring explicit != 2 overrides.
        {
            auto bentHz = [](int bendVco, int overrideSt) {
                Engine e;
                e.prepare(44100.0);
                e.setPitchBendRangeOverride(overrideSt);
                e.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 255}, {P_BEND_VCO, bendVco}, {P_ENV_S, 255}}));
                e.bend(1.0f);
                e.noteOn(48);
                const auto b = renderBuf(e, 44100.0f, 0.30f);
                return peakHzOf(b, (int)(0.10f * 44100), (int)(0.28f * 44100), 44100.0f, 100.0f, 900.0f);
            };
            const float fFallback2 = bentHz(0, 2);
            const float fSliderHalf = bentHz(128, 2);
            const float fExplicit7 = bentHz(128, 7);
            CHECK(std::fabs(1200.0f * std::log2(fFallback2 / 146.83f)) < 8.0f &&
                      1200.0f * std::log2(fSliderHalf / 130.81f) > 1200.0f &&
                      std::fabs(1200.0f * std::log2(fExplicit7 / 196.00f)) < 8.0f,
                  "AM01-19: BENDER VCO / override mismatch (fb2=%.2f half=%.2f exp7=%.2f Hz)",
                  fFallback2, fSliderHalf, fExplicit7);
        }

        // AM01-20: ADVANCED RANDOM bypasses the 75 Hz CV-bus LPF at 143.3 Hz, and LW_NOISE modulates VCF at audio rate.
        {
            auto vcfModHfRms = [](int lfoMode, int lfoWave, int vcfMod) {
                Engine e;
                e.prepare(44100.0);
                e.setPatch(patchWith({{P_MIX_SAW, 255}, {P_VCF_FREQ, 96}, {P_VCF_RES, 192}, {P_VCF_ENV, 0},
                                      {P_VCF_KYBD, 0}, {P_LFO_MODE, lfoMode}, {P_LFO_RATE, 255},
                                      {P_LFO_WAVE, lfoWave}, {P_VCF_MOD, vcfMod}, {P_ENV_S, 255}}));
                e.setParam(P_VCF_HPF, 240);
                e.noteOn(36);
                const auto b = renderBuf(e, 44100.0f, 0.70f);
                return rmsSlice(b, (int)(0.10f * 44100), (int)(0.68f * 44100));
            };
            const float hfStatic = vcfModHfRms(1, LW_RANDOM, 0);
            const float hfAdvRnd = vcfModHfRms(1, LW_RANDOM, 160);
            const float hfOrigNz = vcfModHfRms(0, LW_NOISE, 160);
            CHECK(hfAdvRnd > hfStatic * 8.0f && hfOrigNz > hfStatic * 4.0f,
                  "AM01-20: fast ADV RANDOM or LW_NOISE VCF HF energy too weak (static=%.5f rnd=%.5f nz=%.5f)",
                  hfStatic, hfAdvRnd, hfOrigNz);
        }
    }

    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
