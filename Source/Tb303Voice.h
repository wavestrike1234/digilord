#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <vector>
#include <algorithm>

// ============================================================================
// dltb303 — monophonic acid-bass engine ported from the DIGILORD Max device's
// "Monkey Drummer 303" voice: BLEP saw/square -> zero-delay 4-pole ladder with
// feedback high-pass, calibrated 303 cutoff (CUTOFF/ENV MOD/accent sweep), MOD
// mode, snappy amp + filter envelopes, slide/tie, sub oscillator, output stage.
// ============================================================================
namespace dltb303
{
    struct Params
    {
        float cutoff = 0.5f;   // 0..1
        float reso   = 0.5f;   // 0..1
        float envMod = 0.5f;   // 0..1  filter envelope depth
        float decay  = 0.5f;   // 0..1  filter envelope decay
        float accent = 1.0f;   // 0..1
        float drive  = 0.3f;   // 0..1  filter drive
        float slideMs= 60.0f;  // glide time (ms)
        int   wave   = 0;      // 0 saw, 1 square
        float osc2   = 0.0f;   // osc2 detune (semitones)  (unused in mono port)
        float overdrive = 0.0f;// kept for API compatibility
        float sub    = 0.0f;   // 0..1 sub oscillator level
        int   mod    = 0;      // 0 calibrated 303, 1 MOD (squelchier, wider sweep)
        // MOD section LFOs: LFO1 sweeps the filter CUTOFF, LFO2 sweeps the RESONANCE
        float lfo1Rate = 1.0f; // Hz
        float lfo1Amt  = 0.0f; // 0..1 depth into cutoff
        int   lfo1Shape= 0;    // 0 sine, 1 sample & hold
        float lfo2Rate = 1.0f; // Hz
        float lfo2Amt  = 0.0f; // 0..1 depth into resonance
        float analogAmt = 0.0f;   // ANALOG: per-note random detune scale (0..1 -> +/-110 cents)
        float analogDrift = 0.0f; // ANALOG: shared slow pitch drift in cents (set per block)
    };

    class Engine
    {
    public:
        void prepare (double sr, int /*block*/)
        {
            sampleRate = sr;
            tbph = tbsph = 0.0; tbf = tbtg = 55.0;
            tbfe = tbae = 0.0f; tbst = 0; tbsw = 0.0f;
            tbcs = tbrs = 0.0f;
            lfo1ph = lfo2ph = 0.0; lfo1sh = 0.0f;
            z1 = z2 = z3 = z4 = 0.0f; fbz = 0.0f;
            ohp = ol1 = ol2 = 0.0f;
            held.clear(); gate = false; curAccent = false;
        }

        void noteOn (int midi, bool accented = false, bool slide = false)
        {
            held.push_back (midi);
            tbtg = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
            gate = true;
            // ANALOG: pick a fresh per-note detune (xorshift off the S&H state)
            { rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
              const float r = (float) (rngState & 0xffffff) / (float) 0x800000 - 1.0f;   // -1..1
              anNoteCents = pendingAnalogAmt * r * 110.0f; }
            if (! slide)                 // normal note: jump pitch, retrigger envelopes + accent
            {
                tbf = tbtg;
                tbst = 1;                // amp attack
                tbfe = 1.0f;             // filter env peak
                curAccent = accented;
                if (accented) tbsw = std::min (tbsw + 0.3f, 0.6f);
            }
        }

        void noteOff (int midi)
        {
            held.erase (std::remove (held.begin(), held.end(), midi), held.end());
            if (held.empty()) { gate = false; if (tbst == 2) tbst = 3; }   // -> release
            else { tbtg = 440.0 * std::pow (2.0, (held.back() - 69) / 12.0); }
        }

        void allOff() { held.clear(); gate = false; tbst = (tbst == 2) ? 3 : tbst; }

        void renderBlock (juce::AudioBuffer<float>& stereo, const Params& p)
        {
            const int n = stereo.getNumSamples();
            auto* L = stereo.getWritePointer (0);
            auto* R = stereo.getNumChannels() > 1 ? stereo.getWritePointer (1) : L;
            const double sr = sampleRate;
            pendingAnalogAmt = p.analogAmt;   // ANALOG: remember amount so the next noteOn can scale its detune
            const double anMul = std::pow (2.0, (double) (anNoteCents + p.analogDrift) / 1200.0);  // ANALOG pitch offset
            const float  hpc = 1.0f - std::exp (-6.2831853f * 140.0f / (float) sr);   // feedback HP
            const float  ohpC = 1.0f - std::exp (-6.2831853f * 100.0f / (float) sr);  // output coupling HP
            const float  olC  = 1.0f - std::exp (-6.2831853f * 7000.0f / (float) sr); // top roll-off
            const float  slideCoef = 1.0f - std::exp (-1.0f / std::max (1.0f, p.slideMs * 0.001f * 0.35f * (float) sr));

            for (int i = 0; i < n; ++i)
            {
                // pitch glide (slides ramp; new notes already jumped in noteOn)
                tbf += (tbtg - tbf) * ((held.size() > 1) ? slideCoef : 1.0f);

                // amp envelope: snappy attack, long gated decay, short release
                if (tbst == 1) { tbae += (1.1f - tbae) * (1.0f - std::exp (-1.0f / (0.0012f * (float) sr)));
                                 if (tbae >= 1.0f) { tbae = 1.0f; tbst = 2; } }
                else if (tbst == 2) { tbae *= std::exp (-1.0f / (3.5f * (float) sr)); }
                else if (tbst == 3) { tbae *= std::exp (-1.0f / (0.008f * (float) sr));
                                      if (tbae < 1.0e-5f) { tbae = 0.0f; tbst = 0; } }

                // filter envelope (Decay knob; accented notes use a short fixed decay) + accent sweep
                const bool accn = curAccent;
                const float tbdt = accn ? 0.18f : (0.15f + p.decay * p.decay * 2.6f);
                tbfe *= std::exp (-4.0f / (tbdt * (float) sr));
                tbsw *= std::exp (-1.0f / (0.12f * (float) sr));

                // oscillator (BLEP saw / square)
                const double dt = std::min (tbf * anMul / sr, 0.45);
                tbph = tbph + dt; if (tbph >= 1.0) tbph -= 1.0;
                const double ph5 = (tbph >= 0.5) ? tbph - 0.5 : tbph + 0.5;
                const float pb1 = blep (tbph, dt);
                const float pb2 = blep (ph5, dt);
                const float saw = (float) (2.0 * tbph - 1.0) - pb1;
                const float sqr = ((tbph < 0.5) ? 1.0f : -1.0f) + pb1 - pb2;
                const float osc = (p.wave < 0.5f) ? saw : sqr * 0.8f;

                // smoothed cutoff / resonance
                tbcs += (p.cutoff - tbcs) * 0.004f;
                tbrs += (p.reso   - tbrs) * 0.004f;
                const float acc = p.accent;

                // MOD LFOs: LFO1 -> cutoff, LFO2 -> resonance. Advance phases, derive values.
                lfo1ph += (double) p.lfo1Rate / sr;
                if (lfo1ph >= 1.0) { lfo1ph -= 1.0; lfo1sh = noise(); }   // new S&H value each cycle
                lfo2ph += (double) p.lfo2Rate / sr; if (lfo2ph >= 1.0) lfo2ph -= 1.0;
                const float l1 = (p.lfo1Shape < 0.5f)
                                   ? std::sin (juce::MathConstants<float>::twoPi * (float) lfo1ph)
                                   : lfo1sh;                                           // sine or sample & hold
                const float l2 = std::sin (juce::MathConstants<float>::twoPi * (float) lfo2ph);
                const float cutM = juce::jlimit (0.0f, 1.0f, tbcs + l1 * p.lfo1Amt * 0.5f);   // modulated 0..1
                const float resM = juce::jlimit (0.0f, 1.0f, tbrs + l2 * p.lfo2Amt * 0.5f);

                // calibrated 303 cutoff (314 Hz..2.4 kHz) or MOD (wider, squelchier)
                float fc;
                if (p.mod < 0.5f)
                    fc = 314.0f * std::pow (2.0f, cutM * 2.93f - p.envMod * 0.5f + p.envMod * 2.9f * tbfe
                                                  + tbsw * acc * 0.6f * accn + tbfe * acc * 0.3f * accn);
                else
                    fc = 45.0f * std::pow (2.0f, cutM * 7.4f + p.envMod * 4.8f * tbfe
                                                 + tbsw * acc * 1.4f * accn + tbfe * acc * 1.2f * accn);
                fc = juce::jlimit (25.0f, (float) std::min (9000.0, sr * 0.42), fc);

                const float g  = std::tan (juce::MathConstants<float>::pi * fc / (float) sr);
                const float gk = g / (1.0f + g);
                const float k  = resM * (2.5f + (p.mod < 0.5f ? 0.0f : 1.8f));

                // feedback high-pass keeps the low end at high resonance
                const float fbh = z4 - fbz;
                fbz += fbh * hpc;
                // drive overdrives the filter input
                const float in = std::tanh ((osc - k * fbh) * 1.4f * (1.0f + p.drive * 3.0f)) / (1.0f + p.drive * 1.2f);
                // zero-delay 4-pole ladder (tanh-saturated 2nd stage)
                const float v1 = (in - z1) * gk;        const float y1 = v1 + z1; z1 = y1 + v1;
                const float v2 = (std::tanh (y1) - z2) * gk; const float y2 = v2 + z2; z2 = y2 + v2;
                const float v3 = (y2 - z3) * gk;        const float y3 = v3 + z3; z3 = y3 + v3;
                const float v4 = (y3 - z4) * gk;        const float y4 = v4 + z4; z4 = y4 + v4;

                const float vca = tbae * (0.62f + 0.38f * accn * acc);
                float sig = y4 * (1.0f + resM * (0.6f + (p.mod < 0.5f ? 0.0f : 0.3f))) * vca;
                // sub oscillator (sine, one octave feel via same phase)
                tbsph = tbsph + dt; if (tbsph >= 1.0) tbsph -= 1.0;
                sig += (float) std::sin (6.2831853 * tbsph) * tbae * p.sub * 1.3f;

                // output stage: drive, coupling HP (~100 Hz), top roll-off (~7 kHz x2)
                const float drv = 1.0f + p.drive * 1.5f;
                float o = std::tanh (sig * drv) / std::tanh (drv) * 0.9f;
                ohp += (o - ohp) * ohpC; o -= ohp;
                ol1 += (o - ol1) * olC;
                ol2 += (ol1 - ol2) * olC;
                L[i] += ol2; if (R != L) R[i] += ol2;
            }
        }

    private:
        static float blep (double t, double dt)
        {
            if (dt <= 0.0) return 0.0f;
            if (t < dt)       { double x = t / dt;        return (float) (x + x - x * x - 1.0); }
            if (t > 1.0 - dt) { double x = (t - 1.0) / dt; return (float) (x * x + x + x + 1.0); }
            return 0.0f;
        }

        double sampleRate = 44100.0;
        double tbph = 0.0, tbsph = 0.0, tbf = 55.0, tbtg = 55.0;
        float  tbfe = 0.0f, tbae = 0.0f, tbsw = 0.0f, tbcs = 0.0f, tbrs = 0.0f;
        int    tbst = 0;
        float  z1 = 0, z2 = 0, z3 = 0, z4 = 0, fbz = 0;
        float  ohp = 0, ol1 = 0, ol2 = 0;
        bool   gate = false, curAccent = false;
        double lfo1ph = 0.0, lfo2ph = 0.0;    // MOD LFO phases (0..1)
        float  lfo1sh = 0.0f;                 // LFO1 sample & hold value
        uint32_t rngState = 0x1234567u;       // S&H noise
        float    anNoteCents = 0.0f;          // ANALOG per-note detune, picked at trigger
        float    pendingAnalogAmt = 0.0f;     // latest p.analogAmt, so noteOn can scale the detune
        std::vector<int> held;

        float noise()                         // -1..1 white noise for S&H
        {
            rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
            return (float) ((int32_t) rngState) / 2147483648.0f;
        }
    };
}
