/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace openam_unison
{
struct Settings {
    int model = 1; // Classic, Analog tight, Analog full
    float vintage = 1.0f;
    float body = 1.0f;

    float detune(int slot, int count) const
    {
        const float scale = model == 1 ? 0.6f : 1.0f;
        const int step = (slot & 1) ? slot : -slot;
        return scale * static_cast<float>(step) / static_cast<float>(count - 1);
    }
};

// Keep the native per-sample interpolation, but give a held voice 5 ms
// to reach its new pan and level after a model or stack-size change.
struct Transition {
    int count = 0;
    float remaining = 0.0f;

    float advance(int activeCount, float dt, bool fresh)
    {
        if (count != activeCount) {
            remaining = 0.005f;
            count = activeCount;
        }
        if (fresh || remaining <= dt) {
            remaining = 0.0f;
            return 1.0f;
        }
        const float fraction = dt / remaining;
        remaining -= dt;
        return fraction;
    }
};

// Keep the root in the middle for 3+ voices, and oppose L/R at equal 0.500 mean
// pan^2 power for 2-voice stacks while Body keeps the fundamental centered.
inline float pan(int slot, int count)
{
    if (count == 2)
        return slot == 0 ? -0.70710678f : 0.70710678f;
    const int pairs = (count - 1) / 2;
    if (slot == 0 || slot > pairs * 2)
        return 0.0f;
    const int pair = (slot + 1) / 2;
    const float width = std::sqrt(static_cast<float>(pair) / static_cast<float>(pairs));
    return ((slot ^ pair) & 1) ? width : -width;
}

// Limit the total side amplitude at full Body. Seven sides can add
// coherently even when each has little power on its own.
inline float centerShare(float count, float body)
{
    const float sides = count - 1.0f;
    const float maximum = std::max(0.9f, sides / (sides + 0.65f * 0.65f));
    return (1.0f - body) / count + body * maximum;
}

// Each lane is a permanent trim on one physical voice, independent of note allocation.
inline float trim(uint32_t card, uint32_t lane)
{
    uint32_t x = (card + 1u) * 0x9e3779b9u + (lane + 1u) * 0x85ebca6bu;
    x = (x ^ (x >> 16)) * 0x7feb352du;
    x = (x ^ (x >> 15)) * 0x846ca68bu;
    x ^= x >> 16;
    return static_cast<float>(x >> 8) * (1.0f / 8388608.0f) - 1.0f;
}

struct SumStage {
    float drive = 0.0f;

    void process(float &left, float &right, bool active, float rate)
    {
        if (!active && drive <= 0.0f)
            return;
        const float step = 0.18f / (0.005f * rate);
        drive = std::clamp(drive + (active ? step : -step), 0.0f, 0.18f);
        left /= std::sqrt(1.0f + drive * left * left);
        right /= std::sqrt(1.0f + drive * right * right);
    }
};

// A slow independent trajectory for each oscillator. Index it by elapsed
// audio time so it keeps moving even while the voice is asleep.
inline float wander(uint32_t card, double seconds)
{
    const double phase = seconds * (0.65 + 0.20 * trim(card, 16)) + 0.5 * (1.0 + trim(card, 17));
    const auto epoch = static_cast<uint32_t>(phase);
    const float t = static_cast<float>(phase - static_cast<double>(epoch));
    const float a = trim(card, 18u + epoch);
    const float b = trim(card, 19u + epoch);
    return a + t * t * (3.0f - 2.0f * t) * (b - a);
}

// Test at most eight assignments of tuning roles to already idle cards.
// Keep the first healthy attack. Never move a gate or restart a phase.
template <int Capacity>
void chooseSlots(int (&slots)[Capacity], const float *phases, int count, float hz,
                 float cents, const Settings &settings, uint32_t seed)
{
    int order[Capacity];
    float turns[Capacity];
    for (int i = 0; i < count; ++i) {
        order[i] = i;
        turns[i] = hz * (std::exp2(settings.detune(i, count) * cents / 1200.0f) - 1.0f);
    }
    const float share = centerShare(static_cast<float>(count), settings.body);
    const float center = std::sqrt(share);
    const float side = std::sqrt((1.0f - share) / static_cast<float>(count - 1));
    float best = 1e6f;
    for (int attempt = 0; attempt < 8; ++attempt) {
        float sum = 0.0f, penalty = 0.0f;
        for (float t : {0.010f, 0.045f, 0.085f}) {
            float x = 0.0f, y = 0.0f;
            for (int i = 0; i < count; ++i) {
                const int role = order[i];
                const float a = 6.28318531f * (phases[i] + t * turns[role]);
                const float w = role == 0 ? center : side;
                x += w * std::cos(a);
                y += w * std::sin(a);
            }
            const float power = x * x + y * y;
            penalty += std::max(0.0f, 0.25f - power);
            sum += power;
        }
        penalty += std::max(0.0f, 1.68f - sum) + std::max(0.0f, sum - 6.0f);
        if (penalty < best) {
            std::copy_n(order, count, slots);
            best = penalty;
        }
        if (best == 0.0f)
            return;
        for (int i = count - 1; i > 0; --i) {
            seed = seed * 1664525u + 1013904223u;
            std::swap(order[i], order[(seed >> 8) % static_cast<uint32_t>(i + 1)]);
        }
    }
}

// Distribute just the fundamental differently. With 1/sqrt(N) voice gain
// the sum of squared weights stays one for every Body setting.
struct Body {
    float band = 0.0f, low = 0.0f, subBand = 0.0f, subLow = 0.0f;
    float k = 0.0f, ks = 0.0f, m = 0.0f, ms = 0.0f, inv = 0.0f;
    float gain = 0.0f, target = 0.0f, step = 0.0f;

    void tune(float cyclesPerSample, int subDivider, int slot, int count, float amount, float smoothing)
    {
        const float n = static_cast<float>(count);
        float next = 0.0f;
        if (amount > 0.0f && count > 1) {
            const float power = n * centerShare(n, amount);
            const float weight = slot == 0 ? power : (n - power) / (n - 1.0f);
            next = std::sqrt(weight) - 1.0f;
        }
        target = next;
        step = smoothing;
        if (smoothing >= 1.0f)
            gain = next;
        const float w = 3.14159265f * std::clamp(cyclesPerSample, 0.00005f, 0.44f);
        k = std::tan(w);
        ks = 0.0f;
        if (subDivider > 1)
            ks = std::tan(w / static_cast<float>(subDivider));
        if (subDivider <= 1)
            subBand = subLow = 0.0f;
        m = 1.0f / (1.0f + k * k);
        ms = 1.0f / (1.0f + ks * ks);
        inv = 1.0f / (2.0f + k * m + ks * ms);
    }

    // Coupled trapezoidal integrators, Q=2. Use the voice envelope after
    // this correction so that a closed VCA cannot leave a ringing bass note.
    float process(float x)
    {
        gain += step * (target - gain);
        const float a = (band - k * low) * m;
        const float b = (subBand - ks * subLow) * ms;
        const float hp = (2.0f * x - a - b) * inv;
        const float bp = a + k * m * hp;
        const float sb = b + ks * ms * hp;
        band = 2.0f * bp - band;
        low += 2.0f * k * bp;
        subBand = 2.0f * sb - subBand;
        subLow += 2.0f * ks * sb;
        return x + gain * (x - hp);
    }
};
} // namespace openam_unison
