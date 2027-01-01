#pragma once

#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <cmath>
#include "JunoChorus.h"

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
        float analogAmt = 0.0f;   // ANALOG: per-note random detune scale (0..1 -> +/-110 cents)
        float analogDrift = 0.0f; // ANALOG: shared slow pitch drift in cents (set per block)
        int   range = 1;          // DCO RANGE: value 0=-1 oct, 1=0 (default), 2=+1, 3=-2 (extra low). See kRangeOct.
        float glide = 0.0f;       // PORTAMENTO time (0..1)
        bool  porta = false;      // PORTA ON: glide between notes
        float saw = 0.8f;         // DCO SAW level (0..1)
        float lfoRate = 0.5f;     // LFO RATE (0..1 -> ~0.1..9 Hz)
        float lfoDelay = 0.0f;    // LFO DELAY: fade the LFO depth in over 0..~4 s after playing starts
        int   lfoWave = 0;        // LFO WAVE: 0 tri, 1 saw-down, 2 square, 3 S&H
        float dcoLfo = 0.0f;      // DCO LFO -> pitch (vibrato) depth
        int   pwmMode = 1;        // PWM MODE: 0 = LFO, 1 = MANUAL, 2 = ENV
        float vcfEnv = 0.0f;      // VCF ENV depth (0..1)
        float vcfLfo = 0.0f;      // VCF LFO -> cutoff depth (0..1)
        float vcfKybd = 0.5f;     // VCF keyboard tracking (0..1)
        float hpfRes = 0.2f;      // HPF resonance (0..1)
        bool  envPol = false;     // VCF env polarity: true = inverted (closes filter)
        int   vcaMode = 0;        // VCA MODE: 0 = ENV (ADSR shapes amp), 1 = GATE (organ on/off)
        float autoPan = 0.0f;     // AUTOPAN: 0 = mono/centre, 1 = each voice at its random stereo spot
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
        float  anNoteCents = 0.0f;        // ANALOG per-note detune, picked at trigger
        float  pendingAnalogAmt = 0.0f;   // latest p.analogAmt, so start() can scale the detune
        double glFreq = 0.0;              // PORTAMENTO: gliding oscillator frequency
        bool   held = false;              // key held (for GATE/organ VCA mode)
        float  gateSm = 0.0f;             // smoothed gate for VCA = GATE
        float  panPos = 0.0f;             // AUTOPAN: this voice's random stereo position (-1..+1), set at trigger

        // exponential ADSR (analog-style): eStage 0 idle, 1 attack, 2 decay/sustain, 4 release;
        // a/d/rCoef are per-block smoothing coefficients from the time constants in Params
        float eVal = 0.0f; int eStage = 0;
        float aCoef = 0.01f, dCoef = 0.01f, rCoef = 0.01f, susLvl = 0.6f;
        juce::dsp::StateVariableTPTFilter<float> f1, f2;
        juce::Random rng;

        void prepare (double sampleRate)
        {
            sr = sampleRate;
            juce::dsp::ProcessSpec spec { sampleRate, 512, 1 };
            f1.prepare (spec); f2.prepare (spec);
            f1.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            f2.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            f1.reset(); f2.reset();
        }

        void start (int n, double detuneCents, double glideSeed = 0.0)
        {
            note = n; active = true; age = 0.0; detune = detuneCents;
            freq = 440.0 * std::pow (2.0, (n - 69) / 12.0);
            glFreq = (glideSeed > 0.0) ? glideSeed : freq;   // PORTAMENTO: glide from the last-played pitch
            anNoteCents = pendingAnalogAmt * (rng.nextFloat() * 2.0f - 1.0f) * 110.0f;  // ANALOG per-note detune
            panPos = rng.nextFloat() * 2.0f - 1.0f;   // AUTOPAN: random stereo spot for this voice
            held = true;
            eStage = 1;                       // -> exponential attack
        }

        void stop() { eStage = 4; held = false; }   // -> exponential release

        void setBlockParams (const Params& p)
        {
            pendingAnalogAmt = p.analogAmt;   // ANALOG: remember amount for the next note trigger
            // Params a/d/r are time CONSTANTS (seconds); build per-sample exponential coefficients
            aCoef = 1.0f - std::exp (-1.0f / (juce::jmax (1.0e-5f, p.atk) * (float) sr));
            dCoef = 1.0f - std::exp (-1.0f / (juce::jmax (1.0e-5f, p.dec) * (float) sr));
            rCoef = 1.0f - std::exp (-1.0f / (juce::jmax (1.0e-5f, p.rel) * (float) sr));
            susLvl = juce::jlimit (0.0f, 1.0f, p.sus);
            f1.setCutoffFrequency (juce::jlimit (30.0f, 16000.0f, p.cutoff));
            f2.setCutoffFrequency (juce::jlimit (30.0f, 16000.0f, p.cutoff));
            // modest, smooth resonance (Juno is not a screaming filter)
            f1.setResonance (juce::jlimit (0.3f, 3.2f, 0.5f + p.reso * 2.7f));
            f2.setResonance (0.55f);
        }

        float render (const Params& p, float lfoVal, float cutBaseHz)
        {
            if (eStage == 0) { active = false; return 0.0f; }

            // slow analog drift
            if (--driftCount <= 0) { driftTarget = (rng.nextFloat() * 2.0f - 1.0f); driftCount = (int) (sr * 0.09); }
            drift += (driftTarget - drift) * 0.0006f;

            // PORTAMENTO: glide glFreq toward the note freq (instant when porta off / glide ~0)
            const float glideCoef = (! p.porta || p.glide < 0.0001f) ? 1.0f
                                    : 1.0f - std::exp (-1.0f / std::max (1.0f, p.glide * p.glide * (float) sr * 3.0f));
            glFreq += (freq - glFreq) * glideCoef;
            // DCO RANGE octave offset via lookup so each value keeps its octave when a new one is added:
            // 0=-1, 1=0, 2=+1, 3=-2 (extra octave below). DCO LFO adds vibrato (+/-50c at full depth).
            static constexpr int kRangeOct[4] = { -1, 0, 1, -2 };
            const int rr = p.range < 0 ? 0 : (p.range > 3 ? 3 : p.range);
            const double f  = glFreq * std::pow (2.0, (detune + drift * 1.5 + anNoteCents + p.analogDrift
                                                       + p.dcoLfo * lfoVal * 50.0) / 1200.0
                                                      + (double) kRangeOct[rr]);
            const double dt = f / sr;

            // exponential ADSR: attack to 1, decay toward sustain, release toward 0 (analog shape)
            if      (eStage == 1) { eVal += (1.04f - eVal) * aCoef; if (eVal >= 1.0f) { eVal = 1.0f; eStage = 2; } }
            else if (eStage == 2) { eVal += (susLvl - eVal) * dCoef; }
            else if (eStage == 4) { eVal += (0.0f  - eVal) * rCoef; if (eVal < 1.0e-5f) { eVal = 0.0f; eStage = 0; } }
            const float envv = eVal;                     // pull env once (amp + PWM-ENV)

            // band-limited saw
            float saw = (float) (2.0 * phase - 1.0) - polyBlep (phase, dt);

            // PWM: 0 = LFO-swept, 1 = MANUAL, 2 = ENV-swept. Juno sweeps the pulse width from
            // 50% right down to ~2% (very thin pulse) at full depth.
            double pwc = (p.pwmMode == 0) ? 0.5 + 0.48 * p.pwm * lfoVal
                       : (p.pwmMode == 2) ? 0.5 + 0.48 * p.pwm * envv
                                          : 0.5 + 0.48 * p.pwm;
            const double pw = juce::jlimit (0.02, 0.98, pwc);
            // Pulse polarity is flipped so its fundamental is IN PHASE with the saw. On a real
            // Juno both waves reinforce; un-flipped they were anti-phase, so raising the pulse
            // against a full saw cancelled the fundamental at mid-levels (it "disappeared" then
            // returned). Flipping only changes how it sums with the saw, not the pulse-alone tone.
            float pulse = (phase < pw ? -1.0f : 1.0f);
            pulse -= polyBlep (phase, dt);
            double t2 = phase - pw; if (t2 < 0.0) t2 += 1.0;
            pulse += polyBlep (t2, dt);

            phase += dt; if (phase >= 1.0) phase -= 1.0;

            // sub oscillator (one octave down, square)
            float sub = (subPhase < 0.5 ? 1.0f : -1.0f);
            subPhase += dt * 0.5; if (subPhase >= 1.0) subPhase -= 1.0;

            const float noise = rng.nextFloat() * 2.0f - 1.0f;

            // DCO mix: each source has its own level (SAW was previously fixed, ignoring the SAW dial)
            float dco = saw   * p.saw   * 0.9f
                      + pulse * p.pulse * 0.7f
                      + sub   * p.sub   * 0.8f
                      + noise * p.noise * 0.30f;

            // (HPF moved to the output stage; see the smooth HPF in renderBlock)
            float x = dco;

            // pre-filter soft saturation = analog warmth
            x = std::tanh (x * (1.0f + p.drive * 1.6f));

            // per-sample VCF cutoff (smooth, no stepping): engine base (smoothed + VCF LFO)
            // * keyboard tracking, then VCF envelope (polarity-aware)
            float fc = cutBaseHz * std::pow (2.0f, p.vcfKybd * (float) (note - 60) / 12.0f);
            const float envc = p.envPol ? -envv : envv;
            fc += p.vcfEnv * envc * 9000.0f;
            fc = juce::jlimit (30.0f, 16000.0f, fc);
            f1.setCutoffFrequency (fc);
            f2.setCutoffFrequency (fc);

            // 24 dB low-pass (two TPT stages)
            float y = f1.processSample (0, x);
            y = f2.processSample (0, y);
            y = std::tanh (y * 1.04f);

            // VCA MODE: ENV = ADSR shapes the amp; GATE = organ-style on/off (held key = full level)
            float amp = envv;
            if (p.vcaMode == 1)
            {
                const float gcoef = 1.0f - std::exp (-1.0f / (0.004f * (float) sr));   // 4 ms click-free gate
                gateSm += ((held ? 1.0f : 0.0f) - gateSm) * gcoef;
                amp = gateSm;
            }

            age += 1.0;
            return y * amp;
        }
    };

    //==========================================================================
    struct Engine
    {
        std::vector<Voice> voices;
        JunoChorus junoChorus;   // authentic Juno-60 BBD chorus (replaces the generic dsp::Chorus)
        double sr = 44100.0;
        float hpLp = 0.0f, hp1x = 0.0f, hp1y = 0.0f, hp2x = 0.0f, hp2y = 0.0f;  // output HPF state
        // global DCO/VCF LFO + smoothed filter frequencies (so sweeps are smooth, not stepped)
        double lfoPhase = 0.0; float lfoSh = 0.0f;
        double lfoEnvT = 1.0e9; double lfoSilenceT = 1.0e9;   // LFO DELAY fade-in timer + time the synth has been silent
        float  cutSm = 1000.0f, hpfSm = 30.0f;
        juce::Random lfoRng;                            // S&H LFO source
        double engLastFreq = 0.0;                       // last-played pitch, for PORTAMENTO glide seeding
        int    maxVoices   = 6;                          // VOICES limit (analog-style polyphony cap)
        juce::dsp::StateVariableTPTFilter<float> hpf;   // smooth resonant output HPF

        void prepare (double sampleRate, int blockSize)
        {
            sr = sampleRate;
            voices.clear();
            voices.resize (6);   // Juno-60 is 6-voice polyphonic
            for (auto& v : voices) v.prepare (sampleRate);

            juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, blockSize), 2 };
            hpf.prepare (spec);
            hpf.setType (juce::dsp::StateVariableTPTFilterType::highpass);
            hpf.reset();
            junoChorus.prepare (sampleRate);
            junoChorus.setMix (0.5f);     // classic Juno dry/wet blend
        }

        // VOICES limit (1..6): cap active polyphony like an analog poly synth. Only the first
        // `maxVoices` voices are used; exceeding them steals the oldest, so an N-voice setting
        // sounds only N notes of a bigger chord. Lowering it stops the now-excluded voices.
        void setMaxVoices (int m)
        {
            const int lim = juce::jlimit (1, (int) voices.size(), m);
            if (lim == maxVoices) return;
            maxVoices = lim;
            for (int i = maxVoices; i < (int) voices.size(); ++i) voices[(size_t) i].stop();
        }

        void noteOn (int n)
        {
            const int lim = juce::jlimit (1, (int) voices.size(), maxVoices);
            Voice* best = nullptr;
            // 1) a free (idle) voice
            for (int i = 0; i < lim; ++i) if (! voices[(size_t) i].active) { best = &voices[(size_t) i]; break; }
            // 2) else steal the oldest RELEASED voice (key already up, only a decaying tail). HELD keys
            //    are never stolen while any released tail is still ringing, so keys you are holding stay
            //    down as long as the number of HELD notes does not exceed the voice count.
            if (best == nullptr)
            {
                double maxAge = -1.0;
                for (int i = 0; i < lim; ++i) if (! voices[(size_t) i].held && voices[(size_t) i].age > maxAge)
                    { maxAge = voices[(size_t) i].age; best = &voices[(size_t) i]; }
            }
            // 3) else every voice is held (true over-polyphony) -> steal the oldest held voice
            if (best == nullptr)
            {
                double maxAge = -1.0;
                for (int i = 0; i < lim; ++i) if (voices[(size_t) i].age > maxAge) { maxAge = voices[(size_t) i].age; best = &voices[(size_t) i]; }
            }
            const int idx = (int) (best - voices.data());
            best->start (n, idx * 0.7 - 2.0, engLastFreq); // detune spread + PORTAMENTO seed (last pitch)
            engLastFreq = best->freq;                       // remember for the next note's glide
        }

        void noteOff (int n)
        {
            for (auto& v : voices) if (v.active && v.note == n) v.stop();
        }

        void allOff() { for (auto& v : voices) v.stop(); }

        // renders into a stereo buffer (adds, does not clear); applies chorus
        void renderBlock (juce::AudioBuffer<float>& stereo, const Params& p, int chorusMode)
        {
            const int n = stereo.getNumSamples();
            const bool chOn = chorusMode > 0;
            if (chOn) junoChorus.setMode (chorusMode == 1 ? 0 : 2);   // UI 1 -> Juno I, 2 -> Juno II
            for (auto& v : voices) v.setBlockParams (p);

            auto* L = stereo.getWritePointer (0);
            auto* R = stereo.getNumChannels() > 1 ? stereo.getWritePointer (1) : L;

            // LFO rate (0..1 -> ~0.1..9 Hz); per-sample smoothing coefficients for the filters
            const float  lfoHz   = 0.1f + p.lfoRate * p.lfoRate * 9.0f;
            const double lfoInc  = (double) lfoHz / sr;
            // LFO DELAY: restart a fade-in each time playing begins after silence, then ramp the LFO
            // depth from 0 to full over lfoDelay^2 * 4 s (0 = instant / disabled).
            const double lfoDelaySec = (double) p.lfoDelay * p.lfoDelay * 4.0;
            // Restart the fade only when a note begins after a REAL silence (a new phrase). During
            // continuous playing the timer keeps accumulating through the brief gaps between chords, so
            // the LFO can take the full delay time (up to ~4 s) to swell in - it no longer re-zeros every
            // chord (which capped the delay at a fraction of a second).
            { bool anyActive = false; for (auto& v : voices) if (v.active) { anyActive = true; break; }
              const double blockSec = (double) n / sr;
              if (anyActive) { if (lfoSilenceT > 0.3) lfoEnvT = 0.0; lfoSilenceT = 0.0; }
              else            lfoSilenceT += blockSec; }
            const float  cutCoef = 1.0f - std::exp (-1.0f / (0.006f * (float) sr));   // ~6 ms VCF glide
            const float  hpCoef  = 1.0f - std::exp (-1.0f / (0.006f * (float) sr));   // ~6 ms HPF glide
            // smooth, resonant output HPF (continuous, not the old 4-position step)
            hpf.setResonance (juce::jlimit (0.5f, 4.0f, 0.6f + p.hpfRes * 3.4f));

            for (int i = 0; i < n; ++i)
            {
                // ---- global LFO, matching the UI labels TRI / SQR / RND / NOI ----
                float lv;
                if      (p.lfoWave == 1) lv = (lfoPhase < 0.5) ? 1.0f : -1.0f;             // SQR  square
                else if (p.lfoWave == 2) lv = lfoSh;                                        // RND  stepped random (S&H at LFO rate)
                else if (p.lfoWave == 3) lv = lfoRng.nextFloat() * 2.0f - 1.0f;             // NOI  per-sample white noise
                else                     lv = 1.0f - 4.0f * std::abs ((float) lfoPhase - 0.5f);  // TRI triangle
                lfoPhase += lfoInc;
                if (lfoPhase >= 1.0) { lfoPhase -= 1.0; lfoSh = lfoRng.nextFloat() * 2.0f - 1.0f; }

                // LFO DELAY fade-in: scale the whole LFO depth by a 0->1 ramp (DCO, VCF and PWM follow)
                if (lfoDelaySec > 1.0e-4)
                { lv *= (float) juce::jlimit (0.0, 1.0, lfoEnvT / lfoDelaySec); lfoEnvT += 1.0 / sr; }

                // ---- smoothed VCF base cutoff (+ VCF LFO, shared by all voices) ----
                cutSm += (juce::jlimit (30.0f, 16000.0f, p.cutoff) - cutSm) * cutCoef;
                const float cutBase = cutSm * std::pow (2.0f, p.vcfLfo * lv * 2.0f);       // +/-2 octaves

                // AUTOPAN: balance-pan each voice to its random spot (pan 0 -> full both channels = mono)
                float sL = 0.0f, sR = 0.0f;
                for (auto& v : voices) if (v.active)
                {
                    const float vs = v.render (p, lv, cutBase);
                    const float pan = v.panPos * p.autoPan;                 // -1..+1
                    sL += vs * (1.0f - juce::jmax (0.0f, pan));             // centre -> 1.0 both; hard L -> R muted
                    sR += vs * (1.0f + juce::jmin (0.0f, pan));
                }
                sL *= 0.3f; sR *= 0.3f;

                // ---- smooth resonant output HPF (per channel; the filter keeps separate state per ch) ----
                hpfSm += (20.0f * std::pow (2.0f, juce::jlimit (0.0f, 3.0f, p.hpf) / 3.0f * 6.0f) - hpfSm) * hpCoef;  // 20..1280 Hz
                hpf.setCutoffFrequency (juce::jlimit (20.0f, 1280.0f, hpfSm));
                float yL = hpf.processSample (0, sL);
                float yR = hpf.processSample (1, sR);

                if (chOn) junoChorus.process (yL, yR);   // Juno BBD chorus as the final stage

                L[i] = yL;
                if (R != L) R[i] = yR;
            }
        }
    };
}
