#pragma once
#include <juce_dsp/juce_dsp.h>
#include <cmath>

// ============================================================================
// dlmaster — master bus effects: DJ filter, rhythmic gate, tape delay,
// reverb, and tape coloration (wow/flutter/hiss/saturation).
// ============================================================================
namespace dlmaster
{
    struct Params
    {
        // DJ filter
        float djFilter = 0.0f, djReso = 0.2f;        // -1 LP .. +1 HP
        // gate
        bool  gateOn = false; int gatePattern = 0; float gateLen = 0.5f, gateDepth = 1.0f;
        // delay
        bool  delayOn = true; float delayTime = 2.0f, delayFb = 0.45f, delayAge = 0.3f, delayLevel = 0.6f; bool pingpong = false;
        // reverb
        bool  reverbOn = true; float revSize = 0.3f, revDecay = 4.0f, revTone = 0.6f, revLevel = 0.6f;
        // tape
        float wow = 0.0f, flutter = 0.0f, hiss = 0.0f, analog = 0.0f, stretch = 2.0f;
        // master drive
        float drive = 0.0f;
    };

    class Engine
    {
    public:
        void prepare (double sr, int block)
        {
            sampleRate = sr;
            juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, block), 2 };
            djLP.prepare (spec); djLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            djHP.prepare (spec); djHP.setType (juce::dsp::StateVariableTPTFilterType::highpass);
            delayL.prepare (spec); delayR.prepare (spec);
            delayL.setMaximumDelayInSamples ((int) (sr * 2.0) + 4);
            delayR.setMaximumDelayInSamples ((int) (sr * 2.0) + 4);
            reverb.prepare (spec);
            wowLP.prepare (spec); wowLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            wowDelay.prepare (spec); wowDelay.setMaximumDelayInSamples ((int) (sr * 0.05) + 4);
            fbL = fbR = 0.0f; gatePhase = 0.0; wowPhase = flutPhase = 0.0;
        }

        void process (juce::AudioBuffer<float>& buf, const Params& p, double stepSamples, bool seqRun)
        {
            const int n = buf.getNumSamples();
            auto* L = buf.getWritePointer (0);
            auto* R = buf.getNumChannels() > 1 ? buf.getWritePointer (1) : L;

            // --- DJ filter (one knob: LP to the left, HP to the right) ---
            const float dj = p.djFilter;
            const float reso = 0.2f + p.djReso * 1.2f;
            if (std::abs (dj) > 0.001f)
            {
                if (dj < 0.0f)
                {
                    const float fc = 20000.0f * std::pow (0.0012f, -dj);     // 20k down to ~24Hz
                    djLP.setCutoffFrequency (juce::jlimit (30.0f, 20000.0f, fc));
                    djLP.setResonance (reso);
                }
                else
                {
                    const float fc = 20.0f * std::pow (900.0f, dj);          // 20Hz up to ~18k
                    djHP.setCutoffFrequency (juce::jlimit (20.0f, 18000.0f, fc));
                    djHP.setResonance (reso);
                }
            }

            // --- gate rate (tempo-synced) ---
            static const double div[9] = { 0, 4, 2, 1.333, 1, 0.667, 0.5, 0.25, 0.125 };  // in 16th steps
            const double gateStepSamps = juce::jmax (1.0, stepSamples * (p.gatePattern < 9 ? div[juce::jlimit (0,8,p.gatePattern)] : 1.0));
            const double gateInc = (p.gateOn && p.gatePattern > 0 && seqRun) ? 1.0 / gateStepSamps : 0.0;

            const float delaySamps = juce::jlimit (1.0f, (float) (sampleRate * 1.99f),
                                                   (float) (p.delayTime * 0.001f * 48000.0f) + (float) (stepSamples * 2.0));
            // use a musical delay: time knob 0..5 -> 2..0.? we map to tempo: 2 steps default
            const float dTime = (float) juce::jlimit (1.0, sampleRate * 1.99, stepSamples * (1.0 + p.delayTime));
            delayL.setDelay (dTime);
            delayR.setDelay (dTime * (p.pingpong ? 1.0f : 1.0f));
            juce::ignoreUnused (delaySamps);

            const float ageCut = 2000.0f + (1.0f - p.delayAge) * 10000.0f;

            // reverb params
            juce::Reverb::Parameters rv;
            rv.roomSize = juce::jlimit (0.1f, 0.98f, p.revSize * 0.5f + juce::jmap (p.revDecay, 0.2f, 12.0f, 0.3f, 0.95f) * 0.5f);
            rv.damping  = juce::jlimit (0.0f, 1.0f, 1.0f - p.revTone);
            rv.wetLevel = p.revLevel; rv.dryLevel = 1.0f; rv.width = 1.0f;
            reverb.setParameters (rv);

            const float wowDepth = p.wow * 0.012f + p.flutter * 0.003f;
            const float wowInc = (float) (0.6 / sampleRate);
            const float flutInc = (float) (7.0 / sampleRate);
            const float driveAmt = 1.0f + p.drive * 8.0f + p.analog * 2.0f;

            for (int i = 0; i < n; ++i)
            {
                float l = L[i], r = R[i];

                // DJ filter
                if (dj < -0.001f) { l = djLP.processSample (0, l); r = djLP.processSample (1, r); }
                else if (dj > 0.001f) { l = djHP.processSample (0, l); r = djHP.processSample (1, r); }

                // gate
                if (gateInc > 0.0)
                {
                    gatePhase += gateInc; if (gatePhase >= 1.0) gatePhase -= 1.0;
                    const float g = (gatePhase < p.gateLen) ? 1.0f : (1.0f - p.gateDepth);
                    l *= g; r *= g;
                }

                // tape delay (feedback with age lowpass)
                if (p.delayOn)
                {
                    const float dl = delayL.popSample (0);
                    const float dr = delayR.popSample (1);
                    float inL = l + (p.pingpong ? fbR : fbL) * p.delayFb;
                    float inR = r + (p.pingpong ? fbL : fbR) * p.delayFb;
                    delayL.pushSample (0, inL);
                    delayR.pushSample (1, inR);
                    // age = darken feedback path
                    wowLP.setCutoffFrequency (juce::jlimit (800.0f, 16000.0f, ageCut));
                    fbL = wowLP.processSample (0, dl);
                    fbR = wowLP.processSample (1, dr);
                    l += dl * p.delayLevel; r += dr * p.delayLevel;
                }

                // tape wow/flutter (modulated short delay)
                if (wowDepth > 0.00001f)
                {
                    wowPhase += wowInc;   if (wowPhase >= 1.0) wowPhase -= 1.0;
                    flutPhase += flutInc; if (flutPhase >= 1.0) flutPhase -= 1.0;
                    const float mod = std::sin ((float) (wowPhase * 2.0 * juce::MathConstants<double>::pi)) * p.wow
                                    + std::sin ((float) (flutPhase * 2.0 * juce::MathConstants<double>::pi)) * p.flutter * 0.4f;
                    const float ds = juce::jlimit (1.0f, (float) (sampleRate * 0.045),
                                                   (float) (sampleRate * 0.02) * (1.0f + mod * 0.5f));
                    wowDelay.pushSample (0, l); wowDelay.pushSample (1, r);
                    wowDelay.setDelay (ds);
                    l = wowDelay.popSample (0); r = wowDelay.popSample (1);
                }

                // hiss + saturation
                if (p.hiss > 0.0001f) { const float nz = (rng.nextFloat() * 2.0f - 1.0f) * p.hiss * 0.03f; l += nz; r += nz; }
                if (driveAmt > 1.001f) { l = std::tanh (l * driveAmt) / std::tanh (driveAmt); r = std::tanh (r * driveAmt) / std::tanh (driveAmt); }

                L[i] = l; R[i] = r;
            }

            // reverb (block) — processes in place, wet mixed per params
            if (p.reverbOn && p.revLevel > 0.0001f)
            {
                juce::dsp::AudioBlock<float> block (buf);
                juce::dsp::ProcessContextReplacing<float> ctx (block);
                reverb.process (ctx);
            }
        }

    private:
        double sampleRate = 44100.0, gatePhase = 0.0, wowPhase = 0.0, flutPhase = 0.0;
        float  fbL = 0.0f, fbR = 0.0f;
        juce::dsp::StateVariableTPTFilter<float> djLP, djHP, wowLP;
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delayL { 96000 }, delayR { 96000 }, wowDelay { 4096 };
        juce::dsp::Reverb reverb;
        juce::Random rng;
    };
}
