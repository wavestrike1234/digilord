#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <vector>
#include <algorithm>

// ============================================================================
// dltb303 — monophonic acid-bass engine in the spirit of the Roland TB-303:
// single oscillator (saw/square), resonant low-pass with an envelope that
// sweeps the cutoff, accent, and slide (glide) between overlapping notes.
// ============================================================================
namespace dltb303
{
    struct Params
    {
        float cutoff = 0.5f;   // 0..1
        float reso   = 0.5f;   // 0..1
        float envMod = 0.5f;   // 0..1  filter envelope depth
        float decay  = 0.5f;   // 0..1  envelope decay
        float accent = 1.0f;   // 0..1
        float drive  = 0.3f;   // 0..1  internal distortion
        float slideMs= 60.0f;  // glide time (ms)
        int   wave   = 0;      // 0 saw, 1 square
        float osc2   = 0.0f;   // osc2 detune (semitones)
        float overdrive = 0.0f;// 0..1 post waveshaper
    };

    class Engine
    {
    public:
        void prepare (double sr, int /*block*/)
        {
            sampleRate = sr;
            phase = phase2 = 0.0; freqCur = freqTarget = 55.0;
            env = 0.0f; accentEnv = 0.0f;
            lp1 = lp2 = lp3 = lp4 = 0.0f;
            held.clear(); gate = false;
        }

        void noteOn (int midi, bool accented = false, bool slide = false)
        {
            held.push_back (midi);
            const double f = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
            freqTarget = f;
            if (! slide) freqCur = f;               // no glide unless overlapping/slide
            gate = true;
            // retrigger env unless slid into
            if (! slide) { env = 1.0f; accentEnv = accented ? 1.0f : 0.0f; }
            lastAccent = accented;
        }

        void noteOff (int midi)
        {
            held.erase (std::remove (held.begin(), held.end(), midi), held.end());
            if (held.empty()) gate = false;
            else { const int n = held.back();
                   freqTarget = 440.0 * std::pow (2.0, (n - 69) / 12.0); }
        }

        void allOff() { held.clear(); gate = false; }

        // adds mono signal to both channels of the stereo buffer
        void renderBlock (juce::AudioBuffer<float>& stereo, const Params& p)
        {
            const int n = stereo.getNumSamples();
            auto* L = stereo.getWritePointer (0);
            auto* R = stereo.getNumChannels() > 1 ? stereo.getWritePointer (1) : L;

            const double TWO_PI = 2.0 * juce::MathConstants<double>::pi;
            const double glideCoef = 1.0 - std::exp (-1.0 / (juce::jmax (1.0f, p.slideMs) * 0.001 * sampleRate));
            // envelope decay: 30ms..3s
            const double decSec = 0.03 + (double) p.decay * 2.5;
            const float  envCoef = (float) std::exp (-1.0 / (decSec * sampleRate));
            const float  accCoef = (float) std::exp (-1.0 / (0.20 * sampleRate));
            const double dt2 = std::pow (2.0, p.osc2 / 12.0);

            for (int i = 0; i < n; ++i)
            {
                freqCur += (freqTarget - freqCur) * glideCoef;

                // oscillator (band-limited saw / square)
                const double dt = freqCur / sampleRate;
                phase += dt;  if (phase >= 1.0) phase -= 1.0;
                phase2 += dt * dt2; if (phase2 >= 1.0) phase2 -= 1.0;
                float osc;
                if (p.wave == 0) osc = (float) (2.0 * phase - 1.0) - blep (phase, dt);
                else             osc = (phase < 0.5 ? 1.0f : -1.0f) - blep (phase, dt) + blep (std::fmod (phase + 0.5, 1.0), dt);

                // envelope
                if (gate) env = 1.0f; else env *= envCoef;
                accentEnv *= accCoef;
                const float acc = p.accent * accentEnv;

                // filter cutoff follows the env (classic 303 sweep)
                float fnorm = p.cutoff + p.envMod * env * (0.6f + acc) + acc * 0.1f;
                fnorm = juce::jlimit (0.02f, 0.999f, fnorm);
                const float fc = 40.0f * std::pow (300.0f, fnorm);          // ~40Hz..12kHz
                const float g = std::tan (juce::MathConstants<float>::pi * juce::jmin (0.49f, fc / (float) sampleRate));
                const float k = 0.3f + 3.6f * p.reso;                       // resonance feedback
                // 4-pole ladder (TPT), with feedback for resonance
                const float in = osc * (1.0f + acc * 0.7f);
                const float x  = in - k * lp4;
                lp1 += 2.0f * g * (std::tanh (x)     - std::tanh (lp1));
                lp2 += 2.0f * g * (std::tanh (lp1)   - std::tanh (lp2));
                lp3 += 2.0f * g * (std::tanh (lp2)   - std::tanh (lp3));
                lp4 += 2.0f * g * (std::tanh (lp3)   - std::tanh (lp4));
                float y = lp4;

                // drive / overdrive
                const float dr = 1.0f + p.drive * 6.0f + p.overdrive * 10.0f;
                y = std::tanh (y * dr) * (0.8f / std::tanh (dr));
                y *= (env * (0.7f + 0.3f * acc));

                L[i] += y; if (R != L) R[i] += y;
            }
        }

    private:
        static float blep (double t, double dt)
        {
            if (dt <= 0.0) return 0.0f;
            if (t < dt)            { double x = t / dt;       return (float) (x + x - x * x - 1.0); }
            if (t > 1.0 - dt)      { double x = (t - 1.0)/dt; return (float) (x * x + x + x + 1.0); }
            return 0.0f;
        }

        double sampleRate = 44100.0;
        double phase = 0.0, phase2 = 0.0, freqCur = 55.0, freqTarget = 55.0;
        float  env = 0.0f, accentEnv = 0.0f;
        float  lp1 = 0, lp2 = 0, lp3 = 0, lp4 = 0;
        bool   gate = false, lastAccent = false;
        std::vector<int> held;
    };
}
