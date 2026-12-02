/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (AM-01) */
/* AM-01's engine, alone: the factory bank against its files, every patch played at two sample rates, the assign
 * modes, the arpeggio, the sequencer, KEY TRANSPOSE, the filter's self-oscillation, and the block size never changing
 * the sound.   engine_tests [--levels] */
#include "Engine.h"
#include "Presets.h"
#include "Prm.h"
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
            Stats b = play(e, sr, 12.0f);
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
        auto stereoDiff = [](int spread) {
            Engine en;
            en.prepare(48000.0);
            en.setPatch(patchWith({{P_ASSIGN, AS_UNISON}}));
            en.setParam(P_UNISON_VOICES, 8);
            en.setParam(P_UNISON_DETUNE, 20);
            en.setParam(P_UNISON_SPREAD, spread);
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

    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
