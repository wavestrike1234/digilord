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
        float mod = 0.0f;          // LFO -> pitch depth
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
            if (! gate) { curFreq = targetFreq; env.noteOn(); gate = true; lfoPhase = 0.0; }
            else        { env.noteOn(); }        // re-trigger on legato-ish
        }

        void noteOff (int n)
        {
            held.erase (std::remove (held.begin(), held.end(), n), held.end());
            if (held.empty()) { env.noteOff(); gate = false; }
            else              { targetFreq = midiToHz (held.back()); }
        }

        void allOff() { held.clear(); env.noteOff(); gate = false; }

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

        // renders into a stereo buffer (adds; actually replaces its own content region)
        void renderBlock (juce::AudioBuffer<float>& stereo, const Params& p, float /*unused*/)
        {
            const int n = stereo.getNumSamples();
            setBlockParams (p);
            auto* L = stereo.getWritePointer (0);
            auto* R = stereo.getNumChannels() > 1 ? stereo.getWritePointer (1) : L;

            const float glideCoef = (p.glide <= 0.0001f) ? 1.0f
                                    : 1.0f - std::exp (-1.0f / juce::jmax (1.0f, (float) (sr * p.glide * 0.6f)));

            for (int i = 0; i < n; ++i)
            {
                if (! env.isActive()) { L[i] = 0.0f; if (R != L) R[i] = 0.0f; continue; }

                // glide toward the target
                curFreq += (targetFreq - curFreq) * glideCoef;

                // slow drift
                if (--driftCount <= 0) { driftTarget = rng.nextFloat() * 2.0f - 1.0f; driftCount = (int) (sr * 0.08); }
                drift += (driftTarget - drift) * 0.0007f;

                const float lfoV = lfo (p);
                const double modCents = (double) p.mod * lfoV * 700.0 + drift * 2.0;
                const double f  = curFreq * (double) rangeMul (p.range) * std::pow (2.0, modCents / 1200.0);
                const double dt = juce::jlimit (0.0, 0.49, f / sr);

                // band-limited saw
                float saw = (float) (2.0 * phase - 1.0) - polyBlep (phase, dt);

                // PWM pulse: width from PW + modulation source
                float pwMod = 0.0f;
                if (p.pwmSrc == 0)      pwMod = lfoV * p.pwm * 0.45f;
                else if (p.pwmSrc == 2) pwMod = env.getNextSample() * 0.0f;  // (env read below)
                double pw = juce::jlimit (0.05, 0.95, (double) p.pw + pwMod);
                float pulse = (phase < pw ? 1.0f : -1.0f);
                pulse += polyBlep (phase, dt);
                double t2 = phase - pw; if (t2 < 0.0) t2 += 1.0;
                pulse -= polyBlep (t2, dt);

                // advance the single VCO; the sub is a flip-flop divider locked to its wraps
                phase += dt;
                bool wrapped = false;
                if (phase >= 1.0) { phase -= 1.0; wrapped = true; }

                // sub oscillator derived from the SAME oscillation (hard-synced)
                // subOct: 0 = -1 oct (/2), 1 = -2 oct (/4), 2 = same oct (square of main)
                float sub;
                if (p.subOct == 2) { sub = (phase < 0.5 ? 1.0f : -1.0f); }
                else
                {
                    const int divN = (p.subOct == 1) ? 4 : 2;
                    if (wrapped) { if (++subDiv >= divN / 2) { subState = -subState; subDiv = 0; } }
                    sub = subState;
                }

                const float noise = rng.nextFloat() * 2.0f - 1.0f;

                float vco = saw   * p.saw   * 0.9f
                          + pulse * p.pulse * 0.8f
                          + sub   * p.sub   * 0.9f
                          + noise * p.noise * 0.3f;

                // envelope (one read per sample) drives VCA + cutoff
                const float e = env.getNextSample();

                // cutoff: base + env + keyboard tracking
                const float kt   = 1.0f + p.keyf * (float) ((f / 261.63) - 1.0) * 0.5f;
                const float cut  = juce::jlimit (30.0f, 16000.0f,
                                                 p.cutoff * kt + e * p.envAmt * 9000.0f);
                f1.setCutoffFrequency (cut);
                f2.setCutoffFrequency (cut);

                // drive into the ladder-ish filter (gritty 101 edge)
                float x = std::tanh (vco * 1.3f);
                float y = f1.processSample (0, x);
                y = f2.processSample (0, y);
                y = std::tanh (y * 1.1f);

                const float s = y * e * 0.5f;
                L[i] = s; if (R != L) R[i] = s;
            }
        }
    };
}
