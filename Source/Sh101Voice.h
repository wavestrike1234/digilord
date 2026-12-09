#pragma once

#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <algorithm>
#include <cmath>

//==============================================================================
// SH-101 flavoured MONOPHONIC synth engine.
//
// Character vs. the Juno: a single raw VCO (band-limited saw + PWM pulse) with a
// strong square sub-oscillator (-1 / -2 oct) and noise, a punchy 4-pole low-pass
// that can self-oscillate at high resonance, envelope-to-cutoff, an internal LFO
// routed to pitch (MOD) and PWM, portamento (glide) and last-note-priority mono
// voicing. No chorus on the bus — the 101 is dry and gritty.
//==============================================================================
namespace dlsh101
{
    inline float polyBlep (double t, double dt)
    {
        if (dt <= 0.0) return 0.0f;
        if (t < dt)       { t /= dt;            return (float) (t + t - t * t - 1.0); }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); }
        return 0.0f;
    }

    struct Params
    {
        float cutoff = 1200.0f, reso = 0.4f, envAmt = 0.6f, keyf = 0.5f;
        float saw = 1.0f, pulse = 0.0f, sub = 0.7f, noise = 0.0f;
        float pw = 0.5f, pwm = 0.0f;
        int   pwmSrc = 0;          // 0 LFO, 1 MAN, 2 ENV
        int   subOct = 0;          // 0 = -1 oct, 1 = -2 oct, 2 = same-oct
        int   range = 2;           // 0:16'  1:8'  2:4'  3:2'   (index from the RANGE switch)
        float atk = 0.003f, dec = 0.25f, sus = 0.4f, rel = 0.3f;
        float glide = 0.0f;        // 0..1 -> portamento time
        float lfoRate = 4.0f;      // Hz
        int   lfoWave = 0;         // 0 tri, 1 saw, 2 square, 3 random
        float mod = 0.0f;          // LFO -> pitch depth (mlfovco)
        float lfoVcf = 0.0f;       // LFO -> cutoff depth (mlfovcf)
        bool  lfoRetrig = false;
    };

    //==========================================================================
    struct Engine
    {
        double sr = 44100.0;
        // mono note stack (last-note priority)
        std::vector<int> held;
        bool   gate = false;
        double targetFreq = 0.0, curFreq = 0.0;
        double phase = 0.0, lfoPhase = 0.0;
        int    subDiv = 0; float subState = 1.0f;   // sub = flip-flop divider off the main VCO (hard-synced)
        float  lfoRnd = 0.0f;
        float  drift = 0.0f, driftTarget = 0.0f; int driftCount = 0;
        // ported SH-101 state
        int    curNote = 60;
        double mph = 0.0; int msubcnt = 0;
        float  mz1 = 0, mz2 = 0, mz3 = 0, mz4 = 0, mfcs = 1200.0f;
        float  mecap = 0.0f; int mstg = 0;

        juce::ADSR env;
        juce::dsp::StateVariableTPTFilter<float> f1, f2;
        juce::Random rng;

        void prepare (double sampleRate, int)
        {
            sr = sampleRate;
            env.setSampleRate (sampleRate);
            juce::dsp::ProcessSpec spec { sampleRate, 512, 1 };
            f1.prepare (spec); f2.prepare (spec);
            f1.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            f2.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            f1.reset(); f2.reset();
            held.clear(); gate = false;
        }

        static double midiToHz (int n) { return 440.0 * std::pow (2.0, (n - 69) / 12.0); }

        void noteOn (int n)
        {
            held.erase (std::remove (held.begin(), held.end(), n), held.end());
            held.push_back (n);
            targetFreq = midiToHz (n);
            curNote = n;
            mstg = 1;                             // SH-101 env attack
            if (! gate) { curFreq = targetFreq; gate = true; lfoPhase = 0.0; }
        }

        void noteOff (int n)
        {
            held.erase (std::remove (held.begin(), held.end(), n), held.end());
            if (held.empty()) { gate = false; if (mstg != 0) mstg = 4; }   // -> release
            else              { targetFreq = midiToHz (held.back()); curNote = held.back(); }
        }

        void allOff() { held.clear(); gate = false; if (mstg != 0) mstg = 4; }

        float rangeMul (int r) const
        {
            switch (r) { case 0: return 0.5f;  case 1: return 1.0f;
                         case 2: return 2.0f;  default: return 4.0f; }   // 16'/8'/4'/2'
        }

        void setBlockParams (const Params& p)
        {
            juce::ADSR::Parameters ep { p.atk, p.dec, p.sus, p.rel };
            env.setParameters (ep);
            f1.setResonance (juce::jlimit (0.4f, 5.5f, 0.5f + p.reso * 5.0f));   // can self-oscillate
            f2.setResonance (0.5f);
        }

        float lfo (const Params& p)
        {
            lfoPhase += p.lfoRate / sr;
            if (lfoPhase >= 1.0) { lfoPhase -= 1.0; lfoRnd = rng.nextFloat() * 2.0f - 1.0f; }
            switch (p.lfoWave)
            {
                case 0:  return (float) (1.0 - 4.0 * std::abs (lfoPhase - 0.5));   // triangle
                case 1:  return (float) (2.0 * lfoPhase - 1.0);                    // saw
                case 2:  return lfoPhase < 0.5 ? 1.0f : -1.0f;                     // square
                default: return lfoRnd;                                           // random S&H
            }
        }

        // renders into a stereo buffer — ported from the Max SH-101 clone
        void renderBlock (juce::AudioBuffer<float>& stereo, const Params& p, float /*unused*/)
        {
            const int n = stereo.getNumSamples();
            auto* L = stereo.getWritePointer (0);
            auto* R = stereo.getNumChannels() > 1 ? stereo.getWritePointer (1) : L;

            const float glideCoef = (p.glide <= 0.0001f) ? 1.0f
                                    : 1.0f - std::exp (-1.0f / std::max (1.0f, p.glide * p.glide * (float) sr * 4.0f + 1.0f));
            // SH-101 ADSR times (per the spec)
            const float tA = p.atk * 6.7f + 0.0025f, tD = p.dec * 4.7f + 0.0052f, tR = p.rel * 4.7f + 0.0014f;

            for (int i = 0; i < n; ++i)
            {
                // SH-101 envelope (timing-cap model) drives VCF + VCA
                if (mstg == 1) { mecap += (2.2196f - mecap) * (1.0f - std::exp (-1.0f / (tA * (float) sr)));
                                 if (mecap >= 1.0f) mstg = 2; }
                else if (mstg == 2) { mecap += (((3.2f + p.sus * 6.08f) * 1.03f - 5.0f) / 4.28f - mecap) * (1.0f - std::exp (-1.0f / (tD * (float) sr))); }
                else if (mstg == 4) { mecap *= std::exp (-1.0f / (tR * (float) sr));
                                      if (std::abs (mecap) < 1.0e-5f) { mecap = 0.0f; mstg = 0; } }
                const float envv = juce::jlimit (0.0f, 1.1f, mecap);
                if (mstg == 0 && ! gate) { L[i] = 0.0f; if (R != L) R[i] = 0.0f; continue; }

                curFreq += (targetFreq - curFreq) * glideCoef;
                const float lfoV = lfo (p);
                const double f  = curFreq * (double) rangeMul (p.range) * std::pow (2.0, (double) p.mod * lfoV * 0.24);
                const double dt = juce::jlimit (0.0, 0.45, f / sr);

                // single phase core
                const double phl = mph;
                mph = mph + dt; if (mph >= 1.0) mph -= 1.0;
                const bool wrapped = mph < phl;
                // BLEP saw
                float saw = (float) (2.0 * mph - 1.0) - polyBlep (mph, dt);
                // pulse with PWM (manual / LFO / env source)
                const double pw0 = std::min ((double) p.pw, 1.0 - p.pw);
                const double pwmAmt = p.pwm * 0.46 * (((lfoV + 1.0) * 0.5) * (p.pwmSrc == 0) + juce::jlimit (0.0f, 1.0f, envv) * (p.pwmSrc == 2));
                const double pwn = juce::jlimit (0.04, 0.5, pw0 - pwmAmt);
                const double pwid = pwn + (p.pw > 0.5 ? (1.0 - 2.0 * pwn) : 0.0);
                const double phq = std::fmod (mph + pwid, 1.0), ph2 = std::fmod (phq - pwid + 1.0, 1.0);
                const float pulse = (float) (((phq < pwid) ? 1.0f : -1.0f) + polyBlep (phq, dt) - polyBlep (ph2, dt) + 1.0 - 2.0 * pwid);
                // phase-locked sub (counter divider): 0 = -1oct sq, 1 = -2oct sq, 2 = -2oct pulse
                if (wrapped) { msubcnt++; if (msubcnt >= 4) msubcnt -= 4; }
                const float sub1 = ((msubcnt % 2) < 1) ? 1.0f : -1.0f;
                const float sub2 = (msubcnt < 2) ? 1.0f : -1.0f;
                const float subp = (msubcnt < 1) ? 1.0f : -1.0f;
                const float sub  = (p.subOct == 0) ? sub1 : (p.subOct == 1 ? sub2 : subp);
                const float noise = rng.nextFloat() * 2.0f - 1.0f;
                const float osc = (saw * p.saw + pulse * p.pulse + sub * p.sub + noise * p.noise) * 0.5f;

                // VCF: 24 dB ladder, zero-delay feedback, with key tracking + env + LFO
                const float kf = p.cutoff * std::pow (2.0f, (float) (curNote - 60) / 12.0f * p.keyf);
                float fc = kf * std::pow (2.0f, p.envAmt * 7.0f * envv + lfoV * p.lfoVcf * 3.0f);
                fc = juce::jlimit (20.0f, (float) std::min (sr * 0.45, 20000.0), fc);
                mfcs += (fc - mfcs) * (1.0f - std::exp (-1.0f / (0.0003f * (float) sr)));
                const float gg = std::tan (juce::MathConstants<float>::pi * mfcs / (float) sr);
                const float gk = gg / (1.0f + gg);
                const float kk = p.reso * 4.2f;
                const float g2 = gk * gk, g4 = g2 * g2;
                const float sig = g2 * gk * (1 - gk) * mz1 + g2 * (1 - gk) * mz2 + gk * (1 - gk) * mz3 + (1 - gk) * mz4;
                const float y4e = (g4 * osc + sig) / (1.0f + kk * g4);
                const float fin = std::tanh ((osc - kk * y4e) * 1.3f);
                const float v1 = (fin - mz1) * gk; const float y1 = v1 + mz1; mz1 = y1 + v1;
                const float v2 = (y1 - mz2) * gk;  const float y2 = v2 + mz2; mz2 = y2 + v2;
                const float v3 = (y2 - mz3) * gk;  const float y3 = v3 + mz3; mz3 = y3 + v3;
                const float v4 = (y3 - mz4) * gk;  const float y4 = v4 + mz4; mz4 = y4 + v4;
                if (std::isnan (mz1 + mz2 + mz3 + mz4) || std::abs (mz4) > 50.0f) { mz1 = mz2 = mz3 = mz4 = 0.0f; }

                const float out = y4 * (1.0f + p.reso * 0.6f) * envv;
                L[i] = out; if (R != L) R[i] = out;
            }
        }
    };
}
