/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
/* AM-01's building blocks, FAKE5's (from PROPHET 67's and REEVES' engine): the band-limited step (a windowed sinc's
 * step over 16 samples, each corner placed to 1/1024 of a sample, -80 dB of aliasing), the OTA's saturating curve
 * for the filter's stages, a polyphase half-band for the 2x and 4x, and small helpers. */
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

namespace am
{
constexpr float PI = 3.14159265358979f;

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
inline float minf(float a, float b) { return a < b ? a : b; }
inline float maxf(float a, float b) { return a > b ? a : b; }
inline float fastFloorF(float x)
{
    if (std::fabs(x) < 8388608.0f) {
        int i = static_cast<int>(x);
        return static_cast<float>(static_cast<float>(i) > x ? i - 1 : i);
    }
    return x;
}
/* 2^x, fast (a polynomial: 2e-7 off), for what runs per sample */
inline float fexp2(float x)
{
    if (!(x >= -126.0f))
        return 0.0f;
    if (x > 127.0f)
        x = 127.0f;
    int fi = static_cast<int>(x);
    if (static_cast<float>(fi) > x)
        --fi;
    float f = x - static_cast<float>(fi);
    float p = 1.534580891e-04f;
    p = p * f + 1.339993158e-03f;
    p = p * f + 9.618488972e-03f;
    p = p * f + 5.550328776e-02f;
    p = p * f + 2.402264689e-01f;
    p = p * f + 6.931472057e-01f;
    p = p * f + 1.0f;
    const uint32_t bits = static_cast<uint32_t>(fi + 127) << 23;
    float scale = 0.0f;
    std::memcpy(&scale, &bits, sizeof(scale));
    return p * scale;
}
/* a transconductor's curve: L tanh(x / L), L the level it saturates at (Pade, flat at +-3) */
inline float ota(float x)
{
    const float L = 1.25f;
    float t = x * (1.0f / L);
    if (t > 3.0f)
        return L;
    if (t < -3.0f)
        return -L;
    float t2 = t * t;
    return L * t * (27.0f + t2) / (27.0f + 9.0f * t2);
}
inline float hzOf(float midi) { return 440.0f * std::exp2((midi - 69.0f) * (1.0f / 12.0f)); }
inline float flushDn(float x) { return std::fabs(x) < 1e-15f ? 0.0f : x; }
inline float tanW(float w)                          /* tan(w) Pade [5/4]: < 5e-5 err up to w = 1.35 */
{
    float w2 = w * w, w4 = w2 * w2;
    return w * (945.0f - 105.0f * w2 + w4) / (945.0f - 420.0f * w2 + 15.0f * w4);
}
/* soft-knee clipper: linear inside [-thresh, +thresh], smooth tanh saturation toward +-(thresh + span) */
inline float softKnee(float x, float thresh, float span)
{
    float ax = std::fabs(x);
    if (ax <= thresh)
        return x;
    float t = (ax - thresh) / span;
    if (t > 3.0f)
        return x > 0.0f ? (thresh + span) : -(thresh + span);
    float t2 = t * t;
    float s = thresh + span * (t * (27.0f + t2) / (27.0f + 9.0f * t2));
    return x > 0.0f ? s : -s;
}
// A linear ramp of fixed length: it reaches each new target (including 0) in len samples at any block size.
struct Glide {
    float y = -1.0f, to = 0.0f, step = 0.0f;
    int len = 1, left = 0;
    void prepare(double sr, float sec)
    {
        len = (int)std::lround(maxf(sec * (float)sr, 1.0f));
        y = -1.0f;
        left = 0;
    }
    float next(float target)
    {
        if (y < 0.0f) {
            y = to = target;
            left = 0;
        } else if (std::fabs(target - to) > 0.0f) {
            to = target;
            step = (to - y) / (float)len;
            left = len;
        }
        if (left > 0)
            y = --left > 0 ? y + step : to;
        return y;
    }
};
inline void smoothGain(float *L, float *R, int n, Glide &g, float target)
{
    for (int i = 0; i < n; i++) {
        const float v = g.next(target);
        L[i] *= v;
        if (R != L)
            R[i] *= v;
    }
}
inline uint32_t rndU(uint32_t &s)
{
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}
inline float rndF(uint32_t &s) { return (float)(int32_t)rndU(s) * (1.0f / 2147483648.0f); }   /* -1..1 */
/* the filter's input stage: a soft clip without a division (flat at +-1.5, where it reaches 1) */
inline float sat(float x)
{
    x = clampf(x, -1.5f, 1.5f);
    return x - 0.148148f * x * x * x;
}
/* a gentle tanh (Pade, flat at +-3) */
inline float softT(float x)
{
    if (x > 3.0f)
        return 1.0f;
    if (x < -3.0f)
        return -1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
/* sin(2 pi ph), ph 0..1 (a parabola refined: 0.1 % off, no table) */
inline float sinTurn(float ph)
{
    float x = (ph >= 0.0f && ph < 1.0f) ? ph : (ph - fastFloorF(ph));
    x = x < 0.5f ? x : x - 1.0f;                   /* -0.5..0.5 */
    float y = 8.0f * x - 16.0f * x * std::fabs(x);
    return 0.225f * (y * std::fabs(y) - y) + y;
}

/* ----------------------------------------------------------- the BLEP tables --- */
constexpr int BL_H = 8, BL_OS = 1024, BL_N = 2 * BL_H * BL_OS + 2;
constexpr uint32_t ORING = 32u;
const float *blepTables();                           /* the step's (0..BL_N) and the ramp's residual (BL_N..) */

/* A band-limited output line: corrections land in a ring around where they happen, the output is BL_H samples late */
struct BlRing {
    float ring[ORING];
    uint32_t rp;
    void clear() { std::memset(this, 0, sizeof *this); }
    /* a step of height J (ramp 0) or a change of slope J per sample (ramp 1), d samples before this one */
    inline void add(const float *tab, float J, float d, int ramp)
    {
        const float *tb = tab + (ramp ? BL_N : 0);
        float di = d * (float)BL_OS;
        int i0 = (int)di;
        if (i0 >= BL_OS)
            i0 = BL_OS - 1;
        if (i0 < 0)
            i0 = 0;
        float fr = di - (float)i0;
        for (int j = -BL_H; j < BL_H; j++) {
            const float *q = tb + (j + BL_H) * BL_OS + i0;
            float b = q[0] + fr * (q[1] - q[0]);
            if (!ramp && j >= 0)
                b -= 1.0f;
            ring[(rp + (uint32_t)j) & (ORING - 1u)] += J * b;
        }
    }
    /* this sample's naive value in, the corrected one (BL_H late) out */
    inline float out(float naive)
    {
        ring[rp & (ORING - 1u)] += naive;
        uint32_t r = (rp - (uint32_t)BL_H) & (ORING - 1u);
        float o = ring[r];
        ring[r] = 0.0f;
        rp++;
        return o;
    }
};


/* ----------------------------------------------------------- the half-band --- */
/* a polyphase IIR half-band (two paths of four first-order allpasses; de Soras' elliptic design: -91 dB from 24.7 kHz
 * at 88.2, flat to 19.4 kHz) */
static const float HB_A0[4] = {0.0472898531f, 0.3385179585f, 0.6552730688f, 0.8745126132f};
static const float HB_A1[4] = {0.1727806110f, 0.5069776792f, 0.7764899192f, 0.9589457184f};
inline float hbAp4(float x, float *t, const float *a)
{
    float y0 = a[0] * (x - t[1]) + t[0], y1 = a[1] * (y0 - t[2]) + t[1], y2 = a[2] * (y1 - t[3]) + t[2],
          y3 = a[3] * (y2 - t[4]) + t[3];
    t[0] = x;
    t[1] = y0;
    t[2] = y1;
    t[3] = y2;
    t[4] = y3;
    return y3;
}
/* a 2x stage: up (one sample in, two out) and down (two in, one out), each through the half-band */
struct HalfBand {
    float u0[5] = {}, u1[5] = {}, d0[5] = {}, d1[5] = {}, dp = 0.0f;
    inline void up(float x, float &a, float &b)
    {
        a = hbAp4(x, u0, HB_A0);
        b = hbAp4(x, u1, HB_A1);
    }
    inline float down(float a, float b)
    {
        float y = 0.5f * (hbAp4(a, d0, HB_A0) + hbAp4(dp, d1, HB_A1));
        dp = b;
        return y;
    }
    void flush()
    {
        for (int i = 0; i < 5; i++) {
            u0[i] = flushDn(u0[i]);
            u1[i] = flushDn(u1[i]);
            d0[i] = flushDn(d0[i]);
            d1[i] = flushDn(d1[i]);
        }
        dp = flushDn(dp);
    }
};
} // namespace am
