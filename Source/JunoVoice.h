#pragma once

#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <cmath>

//==============================================================================
// Juno-60 flavoured poly synth engine.
//
// Character goals vs. the brighter/cleaner 106: band-limited DCO (polyBLEP saw +
// PWM pulse + sub + noise) for less digital grit, a smooth 24 dB low-pass (two
// TPT state-variable stages) with gentle tanh saturation for analog warmth,
// a non-resonant HPF, subtle per-voice tuning drift + detune, and the classic
// lush Juno chorus on the bus.
//==============================================================================
namespace dljuno
{
    inline float polyBlep (double t, double dt)
    {
        if (dt <= 0.0) return 0.0f;
        if (t < dt)            { t /= dt;          return (float) (t + t - t * t - 1.0); }
        if (t > 1.0 - dt)      { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); }
        return 0.0f;
    }

    struct Params
    {
        float cutoff = 1800.0f, reso = 0.3f, sub = 0.7f, pulse = 0.5f, pwm = 0.2f,
              noise = 0.0f, hpf = 0.0f, drive = 0.25f,
              atk = 0.005f, dec = 0.18f, sus = 0.6f, rel = 0.22f;
    };

    //==========================================================================
    struct Voice
    {
        double sr = 44100.0;
        bool   active = false;
        int    note = -1;
        double freq = 0.0;
        double age  = 0.0;
        double phase = 0.0, subPhase = 0.0;
        float  drift = 0.0f, driftTarget = 0.0f;
        int    driftCount = 0;
        float  hpState = 0.0f;
        double detune = 0.0; // cents

        juce::ADSR env;
        juce::dsp::StateVariableTPTFilter<float> f1, f2;
        juce::Random rng;

        void prepare (double sampleRate)
        {
            sr = sampleRate;
            env.setSampleRate (sampleRate);
            juce::dsp::ProcessSpec spec { sampleRate, 512, 1 };
            f1.prepare (spec); f2.prepare (spec);
            f1.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            f2.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            f1.reset(); f2.reset();
        }

        void start (int n, double detuneCents)
        {
            note = n; active = true; age = 0.0; detune = detuneCents;
            freq = 440.0 * std::pow (2.0, (n - 69) / 12.0);
            env.noteOn();
        }

        void stop() { env.noteOff(); }

        void setBlockParams (const Params& p)
        {
            juce::ADSR::Parameters ep { p.atk, p.dec, p.sus, p.rel };
            env.setParameters (ep);
            f1.setCutoffFrequency (juce::jlimit (30.0f, 16000.0f, p.cutoff));
            f2.setCutoffFrequency (juce::jlimit (30.0f, 16000.0f, p.cutoff));
            // modest, smooth resonance (Juno is not a screaming filter)
            f1.setResonance (juce::jlimit (0.3f, 3.2f, 0.5f + p.reso * 2.7f));
            f2.setResonance (0.55f);
        }

        float render (const Params& p)
        {
            if (! env.isActive()) { active = false; return 0.0f; }

            // slow analog drift
            if (--driftCount <= 0) { driftTarget = (rng.nextFloat() * 2.0f - 1.0f); driftCount = (int) (sr * 0.09); }
            drift += (driftTarget - drift) * 0.0006f;

            const double f  = freq * std::pow (2.0, (detune + drift * 1.5) / 1200.0);
            const double dt = f / sr;

            // band-limited saw
            float saw = (float) (2.0 * phase - 1.0) - polyBlep (phase, dt);

            // band-limited pulse (PWM)
            const double pw = 0.5 + juce::jlimit (0.0f, 0.45f, p.pwm) * 0.9;
            float pulse = (phase < pw ? 1.0f : -1.0f);
            pulse += polyBlep (phase, dt);
            double t2 = phase - pw; if (t2 < 0.0) t2 += 1.0;
            pulse -= polyBlep (t2, dt);

            phase += dt; if (phase >= 1.0) phase -= 1.0;

            // sub oscillator (one octave down, square)
            float sub = (subPhase < 0.5 ? 1.0f : -1.0f);
            subPhase += dt * 0.5; if (subPhase >= 1.0) subPhase -= 1.0;

            const float noise = rng.nextFloat() * 2.0f - 1.0f;

            float dco = saw * 0.75f
                      + pulse * p.pulse * 0.6f
                      + sub   * p.sub   * 0.7f
                      + noise * p.noise * 0.25f;

            // (HPF moved to the output stage; see the Max-ported 4-mode filter in renderBlock)
            float x = dco;

            // pre-filter soft saturation = analog warmth
            x = std::tanh (x * (1.0f + p.drive * 1.6f));

            // 24 dB low-pass (two TPT stages)
            float y = f1.processSample (0, x);
            y = f2.processSample (0, y);
            y = std::tanh (y * 1.04f);

            age += 1.0;
            return y * env.getNextSample();
        }
    };

    //==========================================================================
    struct Engine
    {
        std::vector<Voice> voices;
        juce::dsp::Chorus<float> chorus;
        double sr = 44100.0;
        float hpLp = 0.0f, hp1x = 0.0f, hp1y = 0.0f, hp2x = 0.0f, hp2y = 0.0f;  // output HPF state

        void prepare (double sampleRate, int blockSize)
        {
            sr = sampleRate;
            voices.clear();
            voices.resize (8);
            for (auto& v : voices) v.prepare (sampleRate);

            juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, blockSize), 2 };
            chorus.prepare (spec);
            chorus.setCentreDelay (7.0f);
            chorus.setFeedback (0.0f);
            chorus.setDepth (0.32f);
            chorus.setRate (0.8f);
            chorus.reset();
        }

        void noteOn (int n)
        {
            Voice* best = nullptr;
            for (auto& v : voices) if (! v.active) { best = &v; break; }
            if (best == nullptr)
            {
                double maxAge = -1.0;
                for (auto& v : voices) if (v.age > maxAge) { maxAge = v.age; best = &v; }
            }
            const int idx = (int) (best - voices.data());
            best->start (n, idx * 0.7 - 2.0); // small per-voice detune spread
        }

        void noteOff (int n)
        {
            for (auto& v : voices) if (v.active && v.note == n) v.stop();
        }

        void allOff() { for (auto& v : voices) v.stop(); }

        // renders into a stereo buffer (adds, does not clear); applies chorus
        void renderBlock (juce::AudioBuffer<float>& stereo, const Params& p, float chorusMix)
        {
            const int n = stereo.getNumSamples();
            for (auto& v : voices) v.setBlockParams (p);

            auto* L = stereo.getWritePointer (0);
            auto* R = stereo.getNumChannels() > 1 ? stereo.getWritePointer (1) : L;

            // Max output HPF: hpf 0 = bass boost, 1 = flat, 2 = 225 Hz, 3 = 680 Hz (two 1-pole HP)
            const int   hstep = juce::jlimit (0, 3, (int) std::floor (p.hpf + 0.5f));
            const float lpC   = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 120.0f / (float) sr);
            const float fh    = (hstep > 2) ? 680.0f : 225.0f;
            const float aHP   = std::exp (-juce::MathConstants<float>::twoPi * fh / (float) sr);

            for (int i = 0; i < n; ++i)
            {
                float s = 0.0f;
                for (auto& v : voices) if (v.active) s += v.render (p);
                s *= 0.3f;
                hpLp += lpC * (s - hpLp);                     // 120 Hz lowpass for the bass-boost shelf
                float y = s;
                if (hstep < 1) y = s + hpLp * 0.8f;           // 0: shelving bass boost
                else if (hstep > 1)                           // 2/3: two cascaded 1-pole HPFs
                {
                    const float h1 = aHP * (hp1y + s - hp1x);  hp1x = s;  hp1y = h1;
                    const float h2 = aHP * (hp2y + h1 - hp2x); hp2x = h1; hp2y = h2;
                    y = h2;
                }
                else { hp1x = s; hp1y = hp2x = hp2y = 0.0f; }  // 1: flat (reset HP state)
                L[i] = y;
                if (R != L) R[i] = y;
            }

            juce::dsp::AudioBlock<float> block (stereo);
            juce::dsp::ProcessContextReplacing<float> ctx (block);
            chorus.setMix (juce::jlimit (0.0f, 1.0f, chorusMix));
            chorus.process (ctx);
        }
    };
}
