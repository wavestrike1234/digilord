#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <vector>
#include <algorithm>

// ============================================================================
// dlsample — a polyphonic (or mono) sample-player voice: one loaded sample
// played back across the keyboard like a synth, with per-voice ADSR, a shared
// resonant low-pass (env-modulated), start offset, loop, reverse, glide.
// ============================================================================
namespace dlsample
{
    struct Params
    {
        bool  porta = false; float portaTime = 0.2f;
        float tune = 0.0f, fine = 0.0f;   // semitones, cents
        bool  keytrack = true;
        float start = 0.0f;               // 0..1
        bool  loop = false, reverse = false;
        float gain = 0.8f;
        float cutoff = 1.0f, reso = 0.2f, envMod = 0.5f, keyf = 0.5f;
        float a = 0.0f, d = 0.45f, s = 0.7f, r = 0.4f;
        float vol = 0.8f, overdrive = 0.0f, pan = 0.0f;
        bool  poly = true;                // false = mono
        float lfoRate = 0.5f, lfoAmt = 0.0f; int lfoWave = 0;
    };

    class Engine
    {
    public:
        void prepare (double sr, int) { sampleRate = sr; for (auto& v : voices) v = {}; lfoPhase = 0.0; }

        bool loadFile (const juce::File& f)
        {
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
            if (rd == nullptr) return false;
            juce::AudioBuffer<float> tmp ((int) rd->numChannels, (int) rd->lengthInSamples);
            rd->read (&tmp, 0, (int) rd->lengthInSamples, 0, true, true);
            // store mono sum
            sample.setSize (1, tmp.getNumSamples());
            sample.clear();
            for (int ch = 0; ch < tmp.getNumChannels(); ++ch)
                sample.addFrom (0, 0, tmp, ch, 0, tmp.getNumSamples(), 1.0f / tmp.getNumChannels());
            fileRate = rd->sampleRate > 0 ? rd->sampleRate : sampleRate;
            return true;
        }

        bool hasSample() const { return sample.getNumSamples() > 1; }

        void noteOn (int midi, const Params& p)
        {
            lastNote = midi;
            if (! p.poly)
            {
                auto& v = voices[0];
                const bool was = v.active;
                v.active = true; v.note = midi; v.env = Attack; v.envVal = was ? v.envVal : 0.0f;
                v.targetRate = rateFor (midi, p);
                if (! (p.porta && was)) v.rate = v.targetRate;
                if (! was) v.pos = startPos (p);
                return;
            }
            // poly: find a free (or quietest) voice
            int idx = 0; float quietest = 1e9f;
            for (int i = 0; i < kMax; ++i)
            {
                if (! voices[i].active) { idx = i; break; }
                if (voices[i].envVal < quietest) { quietest = voices[i].envVal; idx = i; }
            }
            auto& v = voices[idx];
            v = {}; v.active = true; v.note = midi; v.env = Attack;
            v.rate = v.targetRate = rateFor (midi, p);
            v.pos = startPos (p);
        }

        void noteOff (int midi)
        {
            for (auto& v : voices)
                if (v.active && v.note == midi) v.env = Release;
        }

        void allOff() { for (auto& v : voices) if (v.active) v.env = Release; }

        void renderBlock (juce::AudioBuffer<float>& stereo, const Params& p)
        {
            const int n = stereo.getNumSamples();
            auto* L = stereo.getWritePointer (0);
            auto* R = stereo.getNumChannels() > 1 ? stereo.getWritePointer (1) : L;
            if (! hasSample()) return;

            const int len = sample.getNumSamples();
            const float* buf = sample.getReadPointer (0);
            const float atkC = envCoef (0.001 + p.a * 0.4);
            const float decC = envCoef (0.005 + p.d * 1.5);
            const float relC = envCoef (0.005 + p.r * 1.8);
            const float srRatio = (float) (fileRate / sampleRate);
            const float panL = std::cos ((p.pan * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi);
            const float panR = std::sin ((p.pan * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi);
            const double glideCoef = p.porta ? (1.0 - std::exp (-1.0 / (juce::jmax (0.001f, p.portaTime) * 0.5 * sampleRate))) : 1.0;
            const float lfoInc = (float) (p.lfoRate / sampleRate);

            for (int i = 0; i < n; ++i)
            {
                // LFO (-> pitch mod)
                lfoPhase += lfoInc; if (lfoPhase >= 1.0) lfoPhase -= 1.0;
                float lfo = p.lfoWave == 0 ? std::sin ((float) (lfoPhase * 2.0 * juce::MathConstants<double>::pi))
                          : p.lfoWave == 1 ? (float) (2.0 * lfoPhase - 1.0)
                          : p.lfoWave == 2 ? (lfoPhase < 0.5 ? 1.0f : -1.0f)
                                           : (rng.nextFloat() * 2.0f - 1.0f);
                const float pitchMod = 1.0f + lfo * p.lfoAmt * 0.06f;

                float mixL = 0.0f, mixR = 0.0f;
                for (auto& v : voices)
                {
                    if (! v.active) continue;
                    // env
                    switch (v.env)
                    {
                        case Attack:  v.envVal += (1.0f - v.envVal) * atkC; if (v.envVal > 0.999f) v.env = Decay; break;
                        case Decay:   v.envVal += (p.s   - v.envVal) * decC; break;
                        case Release: v.envVal += (0.0f  - v.envVal) * relC; if (v.envVal < 0.0003f) { v.active = false; } break;
                    }
                    if (! v.active) continue;

                    // glide (mono)
                    if (! p.poly) v.rate += (v.targetRate - v.rate) * (float) glideCoef;
                    const float rate = v.rate * srRatio * pitchMod;

                    // read with linear interpolation
                    double rp = v.pos;
                    const int i0 = (int) rp; const float fr = (float) (rp - i0);
                    int i1 = i0 + 1;
                    float s0 = 0.0f, s1 = 0.0f;
                    if (i0 >= 0 && i0 < len) s0 = buf[i0];
                    if (i1 >= 0 && i1 < len) s1 = buf[i1];
                    float s = s0 + (s1 - s0) * fr;

                    // per-voice lowpass (env-modulated), one-pole x2
                    float fc = p.cutoff + p.envMod * v.envVal * 0.8f + p.keyf * ((v.note - 60) / 60.0f) * 0.4f;
                    fc = juce::jlimit (0.02f, 0.999f, fc);
                    const float g = fc * fc;
                    v.lp1 += g * (s - v.lp1);
                    v.lp2 += g * (v.lp1 - v.lp2);
                    float fo = v.lp2 + (v.lp2 - v.lp1) * p.reso * 2.0f;   // light resonance emphasis

                    float o = fo * v.envVal;
                    mixL += o; mixR += o;

                    // advance
                    v.pos += p.reverse ? -rate : rate;
                    if (p.loop)
                    {
                        const double s0p = (double) startPos (p);
                        if (v.pos >= len) v.pos = s0p;
                        if (v.pos < 0)    v.pos = len - 1;
                    }
                    else if (v.pos >= len || v.pos < 0) v.active = false;
                }

                const float dr = 1.0f + p.overdrive * 12.0f;
                float g = p.gain * p.vol * 1.2f;
                mixL = std::tanh (mixL * dr) / std::tanh (dr + 0.0001f) * g;
                L[i] += mixL * panL;
                if (R != L) R[i] += mixL * panR; else R[i] = L[i];
            }
        }

    private:
        enum Stage { Attack, Decay, Release };
        struct Voice { bool active=false; int note=60; double pos=0.0; float rate=1.0f, targetRate=1.0f;
                       float envVal=0.0f; Stage env=Attack; float lp1=0.0f, lp2=0.0f; };
        static constexpr int kMax = 16;

        float rateFor (int midi, const Params& p) const
        {
            const float semis = (p.keytrack ? (midi - 60) : 0) + p.tune + p.fine * 0.01f;
            return std::pow (2.0f, semis / 12.0f);
        }
        double startPos (const Params& p) const
        { return p.reverse ? (sample.getNumSamples() - 1) : (double) p.start * (sample.getNumSamples() - 1); }
        float envCoef (double sec) const { return (float) (1.0 - std::exp (-1.0 / (juce::jmax (0.0005, sec) * sampleRate))); }

        double sampleRate = 44100.0, fileRate = 44100.0, lfoPhase = 0.0;
        int lastNote = 60;
        juce::AudioBuffer<float> sample;
        Voice voices[kMax];
        juce::Random rng;
    };
}
