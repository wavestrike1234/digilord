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
        int   lfoWave = 0;         // Max order: 0 tri, 1 square, 2 S&H, 3 noise
        float mod = 0.0f;          // LFO -> pitch depth (mlfovco / VIB)
        float lfoVcf = 0.0f;       // LFO -> cutoff depth (mlfovcf / VCF MOD)
        bool  lfoRetrig = false;   // RET: reset LFO phase + new S&H on each note
        bool  lfoSync = false;     // SYNC: LFO rate locks to tempo
        float tempo = 120.0f;      // host tempo for LFO sync
        int   vca = 0;             // 0 = ENV controls amp, 1 = GATE (organ) controls amp
        int   envTrig = 0;         // 0 GATE+TRIG (retrig every note), 1 GATE (legato holds), 2 LFO (retrig per LFO cycle)
        bool  tbMode = false;      // TB MODE: 303-style accent/slide env path
        float vel = 0.78f;         // note velocity 0..1 (TB accent when > ~0.87)
        float analogAmt = 0.0f;    // ANALOG: per-note random detune scale (0..1 -> +/-110 cents)
        float analogDrift = 0.0f;  // ANALOG: shared slow pitch drift in cents (set per block)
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
        float  gsm = 0.0f;                           // smoothed gate (VCA = GATE mode)
        float  lfoSh = 0.0f, lfoNz = 0.0f;           // LFO sample&hold value + smoothed noise
        float  anNoteCents = 0.0f;                    // ANALOG per-note detune, picked at trigger
        // TB MODE (303-style) parallel envelope path
        int    mtbst = 0; float mtbae = 0.0f, mtbfe = 0.0f, mtbsw = 0.0f; bool mtbacn = false, mtbtie = false, mlgPrev = false;
        // TB MODE note gate + fixed-time slide, mirroring the Bass (tb303) engine
        int    mtbGateCtr = -1;    // samples until the ~50% note gate auto-closes (-1 = held: tie/slide)
        int    mtbSlideCtr = 0;    // samples left in the fixed ~60 ms portamento ramp
        double mtbSlideMul = 1.0;  // per-sample frequency multiplier during a TB slide (linear in pitch)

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

        bool justTriggered = false;               // consumed by renderBlock for LFO retrigger
        bool tiePending = false;                  // this note overlapped a held one (legato) -> TB slide

        // gateSamples: in TB MODE, how long the note's amp gate stays open before it auto-closes
        // (the ~50% 303 note gate, tempo-scaled). 0 = HOLD until noteOff (ties/slides/legato). Ignored
        // outside TB MODE, where the SH-101 ADSR + portamento run as before.
        void noteOn (int n, float gateSamples = 0.0f)
        {
            tiePending = gate;                    // gate already open -> overlapping/legato note
            held.erase (std::remove (held.begin(), held.end(), n), held.end());
            held.push_back (n);
            targetFreq = midiToHz (n);
            curNote = n;
            mstg = 1;                             // SH-101 env attack
            justTriggered = true;
            // Portamento: like the Max SH-101, curFreq is NEVER snapped to the new note here -
            // it always GLIDES toward targetFreq in renderBlock, so the slide works between
            // consecutive sequencer notes (not only overlapping/legato ones). Only seed it on
            // the very first note so it doesn't swoop up from 0 Hz.
            if (curFreq <= 0.0) curFreq = targetFreq;
            gate = true;
            // TB MODE (303-style) note gate + fixed ~60 ms legato slide - same behaviour as the Bass:
            mtbGateCtr = (gateSamples > 0.0f) ? (int) gateSamples : -1;
            if (tiePending)                        // overlapping note -> glide to the new pitch in 60 ms
            {
                mtbSlideCtr = std::max (1, (int) (0.060f * (float) sr));
                mtbSlideMul = std::pow (targetFreq / std::max (1.0, curFreq), 1.0 / (double) mtbSlideCtr);
                if (mtbGateCtr >= 0) mtbGateCtr = std::max (mtbGateCtr, mtbSlideCtr);
            }
            else mtbSlideCtr = 0;
        }

        void noteOff (int n)
        {
            held.erase (std::remove (held.begin(), held.end(), n), held.end());
            if (held.empty()) { gate = false; mtbGateCtr = -1; if (mstg != 0) mstg = 4; }   // -> release
            else              { targetFreq = midiToHz (held.back()); curNote = held.back(); }
        }

        void allOff() { held.clear(); gate = false; mtbGateCtr = -1; if (mstg != 0) mstg = 4; }

        // --- test-only introspection (render harness: verify TB-mode gate/slide) ---
        double testFreq()     const { return curFreq; }
        bool   testGateOpen() const { return gate; }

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

        bool lfoWrapped = false;                 // set by lfo() when the phase wrapped this sample

        float lfo (const Params& p)
        {
            float rate = p.lfoRate;
            if (p.lfoSync && rate > 0.0001f)     // SYNC: quantise the rate to a tempo division
            {
                const float bt = std::pow (2.0f, juce::jlimit (-3.0f, 5.0f,
                                   std::floor (std::log2 (p.tempo / 60.0f / rate) + 0.5f)));
                rate = p.tempo / 60.0f / bt;
            }
            lfoPhase += (double) rate / sr;
            lfoWrapped = (lfoPhase >= 1.0);
            if (lfoWrapped) { lfoPhase -= 1.0; lfoSh = rng.nextFloat() * 2.0f - 1.0f; }   // S&H: new value each cycle
            lfoNz += (rng.nextFloat() * 2.0f - 1.0f - lfoNz) * 0.25f;                     // smoothed noise
            const float tri = std::abs ((float) lfoPhase * 4.0f - 2.0f) - 1.0f;          // Max triangle (peaks at phase 0/1)
            switch (p.lfoWave)   // Max order: 0 tri, 1 square, 2 S&H, 3 noise
            {
                case 1:  return (lfoPhase < 0.5) ? 1.0f : -1.0f;
                case 2:  return lfoSh;
                case 3:  return juce::jlimit (-1.0f, 1.0f, lfoNz * 3.0f);
                default: return tri;
            }
        }

        // renders into a stereo buffer — ported from the Max SH-101 clone
        void renderBlock (juce::AudioBuffer<float>& stereo, const Params& p, float /*unused*/)
        {
            const int n = stereo.getNumSamples();
            auto* L = stereo.getWritePointer (0);
            auto* R = stereo.getNumChannels() > 1 ? stereo.getWritePointer (1) : L;

            const bool tbon = p.tbMode;
            // consume a note trigger (set in noteOn): LFO retrigger + TB-mode note event
            if (justTriggered)
            {
                mtbtie = tiePending && tbon;              // overlapping note while TB on -> slide
                if (tbon && ! mtbtie)                     // new non-overlapping note -> retrig TB env (accent on high vel)
                {
                    mtbst = 1; mtbacn = (p.vel > 0.87f); mtbfe = 1.0f;
                    if (mtbacn) mtbsw = std::min (mtbsw + 0.3f, 0.6f);
                }
                if (p.lfoRetrig) { lfoPhase = 0.0; lfoSh = rng.nextFloat() * 2.0f - 1.0f; }
                anNoteCents = p.analogAmt * (rng.nextFloat() * 2.0f - 1.0f) * 110.0f;   // ANALOG: new per-note detune
                justTriggered = false;
            }
            if (mlgPrev && ! gate && mtbst != 0) mtbst = 3;   // gate dropped -> TB release
            mlgPrev = gate;
            // glide: SH-101 portamento (non-TB). In TB MODE the pitch instead glides over a fixed
            // ~60 ms (linear in pitch) on overlapping/legato notes and jumps otherwise - see below.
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
                // TB MODE envelopes (303-style): snappy attack, long gated decay, short release;
                // filter env set by DECAY (accents use a short fixed decay), accent sweep decays too
                if (tbon)
                {
                    if (mtbst == 1) { mtbae += (1.1f - mtbae) * (1.0f - std::exp (-1.0f / (0.0012f * (float) sr)));
                                      if (mtbae >= 1.0f) { mtbae = 1.0f; mtbst = 2; } }
                    else if (mtbst == 2) { mtbae *= std::exp (-1.0f / (3.5f * (float) sr)); }
                    else if (mtbst == 3) { mtbae *= std::exp (-1.0f / (0.008f * (float) sr));
                                           if (mtbae < 1.0e-5f) { mtbae = 0.0f; mtbst = 0; } }
                    const float tbdt = mtbacn ? 0.18f : (0.15f + p.dec * p.dec * 2.6f);
                    mtbfe *= std::exp (-4.0f / (tbdt * (float) sr));
                    mtbsw *= std::exp (-1.0f / (0.12f * (float) sr));
                    // ~50% note gate (tempo-scaled, passed as gateSamples): a normal note releases;
                    // a tie/slide note has mtbGateCtr < 0 and holds until noteOff.
                    if (mtbGateCtr > 0 && --mtbGateCtr == 0) { gate = false; if (mtbst == 2) mtbst = 3; }
                }
                if (mstg == 0 && mtbst == 0 && ! gate) { L[i] = 0.0f; if (R != L) R[i] = 0.0f; continue; }

                if (tbon)   // TB MODE: fixed ~60 ms linear-in-pitch slide on ties, jump otherwise
                {
                    if (mtbtie && mtbSlideCtr > 0) { curFreq *= mtbSlideMul; if (--mtbSlideCtr == 0) curFreq = targetFreq; }
                    else curFreq = targetFreq;
                }
                else curFreq += (targetFreq - curFreq) * glideCoef;   // SH-101 portamento
                const float lfoV = lfo (p);
                if (p.envTrig == 2 && gate && lfoWrapped) mstg = 1;   // ENV TRIG = LFO: retrig env each LFO cycle
                const double f  = curFreq * (double) rangeMul (p.range)
                                    * std::pow (2.0, (double) p.mod * lfoV * 0.24
                                                     + (double) (anNoteCents + p.analogDrift) / 1200.0);
                const double dt = juce::jlimit (0.0, 0.45, f / sr);

                // single phase core
                const double phl = mph;
                mph = mph + dt; if (mph >= 1.0) mph -= 1.0;
                const bool wrapped = mph < phl;
                // BLEP saw
                float saw = (float) (2.0 * mph - 1.0) - polyBlep (mph, dt);
                // pulse with PWM (manual / LFO / env source)
                const double pw0 = std::min ((double) p.pw, 1.0 - p.pw);
                const double pwmAmt = p.pwm * 0.46 * (((lfoV + 1.0) * 0.5) * (p.pwmSrc == 1) + juce::jlimit (0.0f, 1.0f, envv) * (p.pwmSrc == 2));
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
                const float tbf = tbon ? 1.0f : 0.0f;
                float fc = kf * std::pow (2.0f, p.envAmt * 7.0f * (envv * (1.0f - tbf) + mtbfe * tbf)
                                               + tbf * (mtbacn ? 1.0f : 0.0f) * (mtbsw * 0.9f + mtbfe * 0.6f)
                                               + lfoV * p.lfoVcf * 3.0f);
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

                // VCA: ENV (0) shapes amp with the envelope; GATE (1) = organ, amp follows the gate
                gsm += ((gate ? 1.0f : 0.0f) - gsm) * (1.0f - std::exp (-1.0f / (0.003f * (float) sr)));
                float amp = envv + (gsm - envv) * (p.vca ? 1.0f : 0.0f);
                amp = amp * (1.0f - tbf) + tbf * mtbae * (0.62f + 0.38f * (mtbacn ? 1.0f : 0.0f)) * 1.2f;   // TB amp
                const float out = y4 * (1.0f + p.reso * 0.6f) * amp;
                L[i] = out; if (R != L) R[i] = out;
            }
        }
    };
}
