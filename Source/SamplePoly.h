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
        float start = 0.0f;               // 0..1 play start
        float end   = 1.0f;               // 0..1 play end
        float loopStart = 0.0f, loopEnd = 1.0f;   // 0..1 loop region (when loop on)
        bool  loop = false, reverse = false;
        float gain = 0.8f;
        float cutoff = 1.0f, reso = 0.2f, envMod = 0.5f, keyf = 0.5f;
        float a = 0.0f, d = 0.45f, s = 0.7f, r = 0.4f;
        float vol = 0.8f, overdrive = 0.0f, pan = 0.0f;
        bool  poly = true;                // false = mono
        float lfoRate = 0.5f, lfoAmt = 0.0f, lfoVcf = 0.0f; int lfoWave = 0;   // lfoAmt->pitch, lfoVcf->cutoff
        float analogAmt = 0.0f;    // ANALOG: per-note random detune scale (0..1 -> +/-110 cents)
        float analogDrift = 0.0f;  // ANALOG: shared slow pitch drift in cents (set per block)
    };

    class Engine
    {
    public:
        void prepare (double sr, int) { sampleRate = sr; for (auto& v : voices) v = {}; lfoPhase = 0.0; }

        // normalized playback position (0..1) of a HELD voice, -1 when none held. A released voice is
        // NOT reported, so the waveform cursor vanishes the instant the key is let go (no release-tail chase).
        float playPos() const
        {
            const double N = (double) juce::jmax (1, sample.getNumSamples() - 1);
            for (int i = 0; i < kMax; ++i)
                if (voices[i].active && voices[i].env != Release) return (float) juce::jlimit (0.0, 1.0, voices[i].pos / N);
            return -1.0f;
        }

        bool loadFile (const juce::File& f)
        {
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
            if (rd == nullptr) return false;
            juce::AudioBuffer<float> tmp ((int) rd->numChannels, (int) rd->lengthInSamples);
            rd->read (&tmp, 0, (int) rd->lengthInSamples, 0, true, true);
            // store mono sum as the original; the played buffer starts un-stretched
            orig.setSize (1, tmp.getNumSamples()); orig.clear();
            for (int ch = 0; ch < tmp.getNumChannels(); ++ch)
                orig.addFrom (0, 0, tmp, ch, 0, tmp.getNumSamples(), 1.0f / tmp.getNumChannels());
            fileRate = rd->sampleRate > 0 ? rd->sampleRate : sampleRate;
            sample.makeCopyOf (orig);
            curStretch = -1.0f;                 // force a rebuild on the next setStretch
            return true;
        }

        bool hasSample() const { return sample.getNumSamples() > 1; }
        int  numSamples() const { return orig.getNumSamples(); }                       // for a waveform display
        const float* data() const { return orig.getNumSamples() > 0 ? orig.getReadPointer (0) : nullptr; }
        double getFileRate() const { return fileRate; }

        // load raw mono audio directly (used to restore a sample embedded in a preset)
        void loadData (const float* d, int n, double rate)
        {
            if (d == nullptr || n < 1) return;
            orig.setSize (1, n); std::memcpy (orig.getWritePointer (0), d, sizeof (float) * (size_t) n);
            fileRate = rate > 0 ? rate : sampleRate;
            sample.makeCopyOf (orig);
            curStretch = -1.0f;
        }

        // Akai S1000-style time stretch: SOLA (overlap-add of fixed splices with a
        // Hann window and no correlation search) — preserves pitch, changes length,
        // with the characteristic S1000 splice character. ratio>1 lengthens.
        void setStretch (float ratio)
        {
            ratio = juce::jlimit (0.25f, 8.0f, ratio);
            if (orig.getNumSamples() < 4) return;
            if (std::abs (ratio - curStretch) < 0.02f) return;
            curStretch = ratio;
            if (std::abs (ratio - 1.0f) < 0.02f) { sample.makeCopyOf (orig); return; }

            const int   inLen = orig.getNumSamples();
            const float* in   = orig.getReadPointer (0);
            const int G  = 1024;                 // splice (grain) length — S1000 flavour
            const int Hs = G / 2;                // synthesis hop (50% overlap)
            const int Ha = juce::jmax (1, (int) std::lround ((double) Hs / ratio));
            const int outLen = juce::jmax (G, (int) std::llround ((double) inLen * ratio));

            if ((int) window.size() != G)
            {
                window.resize (G);
                for (int i = 0; i < G; ++i)
                    window[i] = 0.5f - 0.5f * std::cos (2.0 * juce::MathConstants<double>::pi * i / (G - 1));
            }
            juce::AudioBuffer<float> out (1, outLen); out.clear();
            float* o = out.getWritePointer (0);
            double inPos = 0.0; int outPos = 0;
            while (outPos + G <= outLen)
            {
                const int ip = juce::jlimit (0, juce::jmax (0, inLen - G), (int) inPos);
                for (int i = 0; i < G; ++i) o[outPos + i] += in[ip + i] * window[i];
                outPos += Hs; inPos += Ha;
            }
            sample.makeCopyOf (out);
        }

        void noteOn (int midi, const Params& p)
        {
            const int  prev = lastNote;
            lastNote = midi;
            const float tgt  = rateFor (midi, p);
            // PORTA: glide from the previous note's rate; otherwise start on pitch
            const float seed = (p.porta ? rateFor (prev, p) : tgt);
            if (! p.poly)
            {
                auto& v = voices[0];
                const bool was     = v.active;
                const bool wasHeld = was && v.env != Release;   // true legato only from a still-HELD note
                v.active = true; v.note = midi; v.env = Attack; v.envVal = was ? v.envVal : 0.0f;
                v.targetRate = tgt;
                if (! (p.porta && wasHeld)) v.rate = tgt;   // held + porta -> keep current rate and glide
                // a fresh press (or retriggering a releasing voice) restarts the cursor at the sample start
                if (! (p.porta && wasHeld)) { v.pos = startPos (p); v.inLoop = false;
                    v.anCents = p.analogAmt * (rng.nextFloat() * 2.0f - 1.0f) * 110.0f; }   // ANALOG: fresh per-note detune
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
            v.targetRate = tgt;
            v.rate = seed;                               // porta: glide in from prev note (poly too)
            v.pos = startPos (p);
            v.anCents = p.analogAmt * (rng.nextFloat() * 2.0f - 1.0f) * 110.0f;   // ANALOG: fresh per-note detune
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

                    // live pitch: recompute the target each sample so TUNE/FINE/keytrack
                    // changes take effect immediately; PORTA glides toward it (poly + mono),
                    // otherwise snap so tune is heard at once.
                    v.targetRate = rateFor (v.note, p);
                    if (p.porta) v.rate += (v.targetRate - v.rate) * (float) glideCoef;
                    else         v.rate = v.targetRate;
                    // ANALOG: per-note random detune + a slow wandering drift, converted cents->rate.
                    // Fully inert at analog 0 (no rng advance, anMul exactly 1 -> bit-identical to before).
                    float anMul = 1.0f;
                    if (p.analogAmt > 0.0f)
                    {
                        if (--v.driftCount <= 0) { v.driftTarget = rng.nextFloat() * 2.0f - 1.0f; v.driftCount = (int) (sampleRate * 0.09); }
                        v.drift += (v.driftTarget - v.drift) * 0.0008f;
                        const float anCents = v.anCents + p.analogDrift + v.drift * p.analogAmt * 4.0f;
                        anMul = std::pow (2.0f, anCents / 1200.0f);
                    }
                    const float rate = v.rate * srRatio * pitchMod * anMul;

                    // read with linear interpolation
                    double rp = v.pos;
                    const int i0 = (int) rp; const float fr = (float) (rp - i0);
                    int i1 = i0 + 1;
                    float s0 = 0.0f, s1 = 0.0f;
                    if (i0 >= 0 && i0 < len) s0 = buf[i0];
                    if (i1 >= 0 && i1 < len) s1 = buf[i1];
                    float s = s0 + (s1 - s0) * fr;

                    // per-voice RESONANT lowpass (env-modulated): 2-pole with feedback so RESO is audible
                    float fc = p.cutoff + p.envMod * v.envVal * 0.8f + p.keyf * ((v.note - 60) / 60.0f) * 0.4f
                             + lfo * p.lfoVcf * 0.6f;                     // LFO -> cutoff (VCF LFO depth)
                    fc = juce::jlimit (0.02f, 0.999f, fc);
                    const float g   = fc * fc;
                    const float res = p.reso * 3.9f;                       // feedback amount (near self-oscillation at max)
                    const float in  = s - res * std::tanh (v.lp2);        // resonance feedback, soft-clipped for stability
                    v.lp1 += g * (in - v.lp1);
                    v.lp2 += g * (v.lp1 - v.lp2);
                    float fo = v.lp2 * (1.0f + res * 0.2f);               // make up a little level as resonance rises

                    float o = fo * v.envVal;
                    mixL += o; mixR += o;

                    // advance
                    v.pos += p.reverse ? -rate : rate;
                    const double maxP   = (double) (len - 1);
                    const double startP = juce::jlimit (0.0, maxP, (double) p.start * maxP);
                    const double endP   = juce::jlimit (startP + 1.0, maxP, (double) p.end * maxP);
                    const double ls     = juce::jlimit (0.0, maxP, (double) juce::jmin (p.loopStart, p.loopEnd) * maxP);
                    const double le     = juce::jlimit (ls + 1.0, maxP, (double) juce::jmax (p.loopStart, p.loopEnd) * maxP);
                    if (v.inLoop && v.env != Release)
                    {
                        // sustaining the loop region [ls, le] -- ONLY while the key is held
                        if (v.pos >= le) v.pos = ls + (v.pos - le);
                        if (v.pos < ls)  v.pos = le - (ls - v.pos);
                    }
                    else
                    {
                        // initial playthrough (start->END), or releasing: exit the loop and run to the end.
                        const bool reachedEnd = p.reverse ? (v.pos <= startP) : (v.pos >= endP);
                        if (reachedEnd)
                        {
                            if (p.loop && v.env != Release) { v.inLoop = true; v.pos = p.reverse ? le : ls; }   // enter loop while held
                            else if (v.env == Release)      { v.pos = p.reverse ? startP : endP; }             // released: hold at end, release env fades (no click)
                            else                            { v.active = false; }                              // non-loop one-shot done
                        }
                    }
                }

                const float dr = 1.0f + p.overdrive * 12.0f;
                float g = p.gain * p.vol * 1.8f;   // +50% level (sample ran quiet vs the synth voices)
                mixL = std::tanh (mixL * dr) / std::tanh (dr + 0.0001f) * g;
                L[i] += mixL * panL;
                if (R != L) R[i] += mixL * panR; else R[i] = L[i];
            }
        }

    private:
        enum Stage { Attack, Decay, Release };
        struct Voice { bool active=false; int note=60; double pos=0.0; float rate=1.0f, targetRate=1.0f;
                       float envVal=0.0f; Stage env=Attack; float lp1=0.0f, lp2=0.0f;
                       float anCents=0.0f, drift=0.0f, driftTarget=0.0f; int driftCount=0;   // ANALOG per-note detune + slow drift
                       bool inLoop=false; };   // false = initial start->end playthrough, true = sustaining the loop
        static constexpr int kMax = 16;

        float rateFor (int midi, const Params& p) const
        {
            const float semis = (p.keytrack ? (midi - 60) : 0) + p.tune + p.fine * 0.01f;
            return std::pow (2.0f, semis / 12.0f);
        }
        double startPos (const Params& p) const
        {
            const double maxP = (double) (sample.getNumSamples() - 1);
            return p.reverse ? juce::jlimit (0.0, maxP, (double) p.end   * maxP)    // reverse begins at END
                             : juce::jlimit (0.0, maxP, (double) p.start * maxP);   // forward begins at START
        }
        float envCoef (double sec) const { return (float) (1.0 - std::exp (-1.0 / (juce::jmax (0.0005, sec) * sampleRate))); }

        double sampleRate = 44100.0, fileRate = 44100.0, lfoPhase = 0.0;
        int lastNote = 60;
        float curStretch = 1.0f;
        juce::AudioBuffer<float> sample;    // played buffer (possibly time-stretched)
        juce::AudioBuffer<float> orig;      // original, un-stretched source
        std::vector<float> window;
        Voice voices[kMax];
        juce::Random rng;
    };
}
