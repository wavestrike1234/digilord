#pragma once
#include <vector>
#include <cmath>
#include <algorithm>

//============================================================================
// JunoChorus - Roland Juno-60 BBD chorus.
//
// Ported from Peter Allwin's "Junologue Chorus" (MIT license):
//   https://github.com/peterall/junologue-chorus
// Original was written for the Korg logue-sdk at a fixed 48 kHz with static
// global DSP state. This port adapts it to an arbitrary host sample rate and
// keeps all state inside the object, so every plug-in instance is independent.
//
// Model: the stereo input is summed to mono, soft-limited, pre-filtered and
// written into one BBD delay line. Two delay taps are read in ANTI-PHASE (one
// at modulation p, the other at 1 - p) to make the wide stereo image; two LFOs
// at the Juno's measured I/II rates drive the modulation, blended per mode.
// Pre/post first-order low-passes stand in for the BBD anti-alias/recon filters.
//============================================================================
struct JunoChorus
{
    // Measured Juno-60 constants (seconds / Hz), from the Junologue source.
    static constexpr float kRateHz[2] = { 0.513f, 0.863f };     // Chorus I (slow), II (fast)
    static constexpr float kDMin [2]  = { 0.00154f, 0.00151f }; // left/right tap delay range
    static constexpr float kDMax [2]  = { 0.00515f, 0.00540f };

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        const int maxSamp = (int) std::ceil (std::max (kDMax[0], kDMax[1]) * sr) + 4;
        size = 1; while (size < maxSamp + 4) size <<= 1;   // power-of-two ring buffer
        mask = size - 1;
        buf.assign ((size_t) size, 0.0f);
        setBrightness (0.5f);                               // hardware-ish default tone
        setMix (0.5f);
        reset();
    }

    void reset()
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        wi = 0; preZ = 0.0f; postZ[0] = postZ[1] = 0.0f;
        lfoPh[0] = 0.0f; lfoPh[1] = 0.0f;
    }

    // 0 = Chorus I (slow LFO only), 1 = I+II (both), 2 = Chorus II (fast LFO only)
    void setMode (int m)
    {
        m = std::clamp (m, 0, 2);
        static constexpr float ga[3] = { 1.0f, 0.70710678f, 0.0f };
        static constexpr float gb[3] = { 0.0f, 0.70710678f, 1.0f };
        gA = ga[m]; gB = gb[m];
    }

    void setMix (float wet01)   // 0..1 equal-power dry/wet
    {
        wet01 = std::clamp (wet01, 0.0f, 1.0f);
        wetG = std::sqrt (wet01);
        dryG = std::sqrt (1.0f - wet01);
    }

    void setBrightness (float fr)   // 0..1 (0.5 ~ stock Juno)
    {
        fr = std::clamp (fr, 0.0f, 1.0f);
        const float f2 = fr * fr;
        preA  = onePole (lin (f2, 2000.0f, 23500.0f));
        postA = onePole (lin (f2, 6000.0f, 23500.0f));
    }

    // Process one stereo sample in place.
    inline void process (float& L, float& R)
    {
        // 1) sum to mono, soft-limit, pre-LPF, write into the delay line
        const float mono = softLimit (L + R);
        preZ += preA * (mono - preZ);
        buf[(size_t) wi] = preZ;

        // 2) two unipolar-triangle LFOs at the Juno I/II rates
        const float t0 = triUni (lfoPh[0]);
        const float t1 = triUni (lfoPh[1]);
        lfoPh[0] += kRateHz[0] / sr; if (lfoPh[0] >= 1.0f) lfoPh[0] -= 1.0f;
        lfoPh[1] += kRateHz[1] / sr; if (lfoPh[1] >= 1.0f) lfoPh[1] -= 1.0f;

        // 3) anti-phase taps (left uses p, right uses 1-p) blended per mode
        float wl = gA * tap (0, t0)        + gB * tap (0, t1);
        float wr = gA * tap (1, 1.0f - t0) + gB * tap (1, 1.0f - t1);

        // 4) post reconstruction LPF per channel
        postZ[0] += postA * (wl - postZ[0]);
        postZ[1] += postA * (wr - postZ[1]);

        // 5) equal-power dry/wet mix
        L = dryG * L + wetG * postZ[0];
        R = dryG * R + wetG * postZ[1];

        wi = (wi + 1) & mask;
    }

private:
    inline float tap (int which, float p) const
    {
        const float dSamp = (kDMin[which] + (kDMax[which] - kDMin[which]) * p) * sr;
        float rp = (float) wi - dSamp;
        while (rp < 0.0f) rp += (float) size;
        int i0 = (int) rp; const float f = rp - (float) i0;
        i0 &= mask; const int i1 = (i0 + 1) & mask;
        return buf[(size_t) i0] + f * (buf[(size_t) i1] - buf[(size_t) i0]);
    }

    static inline float triUni (float ph)  { return (ph < 0.5f) ? (2.0f * ph) : (2.0f - 2.0f * ph); }
    static inline float softLimit (float x){ return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }
    static inline float lin (float t, float a, float b) { return a + (b - a) * t; }
    inline float onePole (float fc) const  { return 1.0f - std::exp (-2.0f * 3.14159265f * std::min (fc, sr * 0.45f) / sr); }

    float sr = 48000.0f;
    std::vector<float> buf;
    int   size = 1, mask = 0, wi = 0;
    float lfoPh[2] = { 0.0f, 0.0f };
    float preZ = 0.0f, postZ[2] = { 0.0f, 0.0f };
    float preA = 0.5f, postA = 0.5f;
    float gA = 1.0f, gB = 0.0f, dryG = 0.70710678f, wetG = 0.70710678f;
};
