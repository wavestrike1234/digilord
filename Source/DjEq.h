#pragma once
#include <cmath>
#include <atomic>

// 3-band DJ EQ (kill/boost low/mid/high) + a 10-band level analyzer for the OLED meters.
namespace dldjeq
{
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        float z1 = 0, z2 = 0;
        inline float process (float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() { z1 = z2 = 0; }

        void setLowShelf (double sr, double f, double gainDb)
        {
            const double A = std::pow (10.0, gainDb / 40.0);
            const double w = 2.0 * 3.14159265358979 * f / sr, cw = std::cos (w), sw = std::sin (w);
            const double S = 0.9, beta = std::sqrt (A) / S;
            const double a0 = (A + 1) + (A - 1) * cw + beta * sw;
            b0 = (float) (A * ((A + 1) - (A - 1) * cw + beta * sw) / a0);
            b1 = (float) (2 * A * ((A - 1) - (A + 1) * cw) / a0);
            b2 = (float) (A * ((A + 1) - (A - 1) * cw - beta * sw) / a0);
            a1 = (float) (-2 * ((A - 1) + (A + 1) * cw) / a0);
            a2 = (float) (((A + 1) + (A - 1) * cw - beta * sw) / a0);
        }
        void setHighShelf (double sr, double f, double gainDb)
        {
            const double A = std::pow (10.0, gainDb / 40.0);
            const double w = 2.0 * 3.14159265358979 * f / sr, cw = std::cos (w), sw = std::sin (w);
            const double S = 0.9, beta = std::sqrt (A) / S;
            const double a0 = (A + 1) - (A - 1) * cw + beta * sw;
            b0 = (float) (A * ((A + 1) + (A - 1) * cw + beta * sw) / a0);
            b1 = (float) (-2 * A * ((A - 1) + (A + 1) * cw) / a0);
            b2 = (float) (A * ((A + 1) + (A - 1) * cw - beta * sw) / a0);
            a1 = (float) (2 * ((A - 1) - (A + 1) * cw) / a0);
            a2 = (float) (((A + 1) - (A - 1) * cw - beta * sw) / a0);
        }
        void setPeak (double sr, double f, double Q, double gainDb)
        {
            const double A = std::pow (10.0, gainDb / 40.0);
            const double w = 2.0 * 3.14159265358979 * f / sr, cw = std::cos (w), sw = std::sin (w);
            const double alpha = sw / (2.0 * Q);
            const double a0 = 1 + alpha / A;
            b0 = (float) ((1 + alpha * A) / a0);
            b1 = (float) (-2 * cw / a0);
            b2 = (float) ((1 - alpha * A) / a0);
            a1 = (float) (-2 * cw / a0);
            a2 = (float) ((1 - alpha / A) / a0);
        }
        void setBandPass (double sr, double f, double Q)
        {
            const double w = 2.0 * 3.14159265358979 * f / sr, cw = std::cos (w), sw = std::sin (w);
            const double alpha = sw / (2.0 * Q);
            const double a0 = 1 + alpha;
            b0 = (float) (alpha / a0);
            b1 = 0.0f;
            b2 = (float) (-alpha / a0);
            a1 = (float) (-2 * cw / a0);
            a2 = (float) ((1 - alpha) / a0);
        }
    };

    static constexpr int kBands = 10;

    struct Engine
    {
        double sr = 48000.0;
        Biquad loL, loR, midL, midR, hiL, hiR;          // EQ bands (stereo)
        Biquad bp[kBands];                              // analyzer bandpass (mono sum)
        float  env[kBands] = { 0 };
        float  decay = 0.9985f;
        std::atomic<float>* meter[kBands] = { nullptr };

        void prepare (double sampleRate, std::atomic<float>* meterArray)
        {
            sr = sampleRate;
            loL.reset(); loR.reset(); midL.reset(); midR.reset(); hiL.reset(); hiR.reset();
            for (int b = 0; b < kBands; ++b)
            {
                // 10 log-spaced centers ~ 45 Hz .. 14 kHz
                const double f = 45.0 * std::pow (14000.0 / 45.0, (double) b / (kBands - 1));
                bp[b].setBandPass (sr, juce::jlimit (20.0, sr * 0.45, f), 2.0);
                bp[b].reset(); env[b] = 0.0f;
            }
            for (int b = 0; b < kBands; ++b) meter[b] = meterArray ? &meterArray[b] : nullptr;
        }

        // knobs in -1..+1 (0 = flat, +1 = boost, -1 = kill)
        void setEq (float lo, float mid, float hi)
        {
            auto db = [] (float k) { return k >= 0.0f ? (double) k * 9.0 : (double) k * 42.0; };   // boost +9, kill -42
            loL.setLowShelf  (sr, 220.0,  db (lo)); loR = loL;
            midL.setPeak     (sr, 1000.0, 0.9, db (mid)); midR = midL;
            hiL.setHighShelf (sr, 3800.0, db (hi)); hiR = hiL;
        }

        void process (float* L, float* R, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                float l = hiL.process (midL.process (loL.process (L[i])));
                float r = hiR.process (midR.process (loR.process (R[i])));
                L[i] = l; R[i] = r;
                const float m = 0.5f * (l + r);
                for (int b = 0; b < kBands; ++b)
                {
                    const float v = std::fabs (bp[b].process (m));
                    env[b] = v > env[b] ? v : env[b] * decay;
                }
            }
            for (int b = 0; b < kBands; ++b)
                if (meter[b]) meter[b]->store (juce::jlimit (0.0f, 1.0f, env[b] * 3.0f));   // scaled for display
        }
    };
}
