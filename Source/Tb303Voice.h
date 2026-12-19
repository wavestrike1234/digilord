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
        bool  osc2on = false;     // OSC2 enable (adds the second oscillator)
        float pano   = 0.0f;      // PANO 0..100: osc1 left / osc2 right spread (needs osc2 on)
        bool  rr     = false;     // RR: round-robin random stereo placement per note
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
            held.clear(); gate = false; curAccent = false; curNote = -1; sliding = false;
            gateCtr = -1; slideCtr = 0; slideMul = 1.0;
        }

        // gateSamples: how long the note's amp gate stays open before it auto-closes (the ~50%
        // 303 note gate, scaled with tempo). Pass 0 to HOLD the gate until the next noteOff -
        // used for ties / slides (legato) and SUSTAIN steps.
        void noteOn (int midi, bool accented = false, bool slide = false, bool sustain = false, float gateSamples = 0.0f)
        {
            // Monophonic: track ONE current note instead of an ever-growing held list.
            // A slide only glides when a note is already sounding; otherwise it retriggers
            // like a normal note. This guarantees noteOff always closes the gate - a stale
            // note-off can no longer leave an orphan holding the gate open (the bug that
            // made drawn/overlapping bass notes sustain forever).
            const bool glide = slide && gate && curNote >= 0;
            curNote = midi;
            held.clear(); held.push_back (midi);
            tbtg = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
            gate = true;
            sustaining = sustain;
            sliding = glide;
            // GATE length: a normal 303 note holds ~50% of a step then releases (gateSamples); ties /
            // slides / sustain pass 0 and hold until the next note closes them.
            gateCtr = (gateSamples > 0.0f) ? (int) gateSamples : -1;
            // SLIDE: fixed-time portamento - glide to the target pitch in exactly slideMs (~60 ms),
            // linear in pitch (constant semitones/sec), independent of tempo. Hold the gate at least
            // that long so the glide always completes as one legato note.
            if (glide)
            {
                slideCtr = std::max (1, (int) (curSlideMs * 0.001f * (float) sampleRate));
                slideMul = std::pow (tbtg / std::max (1.0e-6, tbf), 1.0 / (double) slideCtr);
                if (gateCtr >= 0) gateCtr = std::max (gateCtr, slideCtr);
            }
            else slideCtr = 0;
            // ANALOG: pick a fresh per-note detune (xorshift off the S&H state)
            { rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
              const float r = (float) (rngState & 0xffffff) / (float) 0x800000 - 1.0f;   // -1..1
              anNoteCents = pendingAnalogAmt * r * 110.0f; }
            // RR: pick a fresh random stereo position for this note
            { rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
              brrp = (float) (rngState & 0xffffff) / (float) 0x1000000 * 2.0f - 1.0f; }  // -1..1
            if (! glide)                 // normal note: jump pitch, retrigger envelopes + accent
            {
                tbf = tbtg;
                tbst = 1;                // amp attack
                // SUSTAIN step: open gate until the next note, no filter env, no accent, no amp decay
                tbfe = sustain ? 0.0f : 1.0f;
                curAccent = accented && ! sustain;
                if (curAccent) tbsw = std::min (tbsw + 0.3f, 0.6f);
            }
        }

        void noteOff (int midi)
        {
            held.erase (std::remove (held.begin(), held.end(), midi), held.end());
            // Only the CURRENT note closes the gate; a stale off (e.g. the note we just
            // slid away from) is ignored so it can't cut a live note, nor leave one hanging.
            if (midi == curNote)
            {
                curNote = -1;
                gateCtr = -1;
                if (! sustaining) { gate = false; if (tbst == 2) tbst = 3; }   // sustain holds until next note
            }
        }

        void allOff() { held.clear(); gate = false; curNote = -1; sliding = false; gateCtr = -1; tbst = (tbst == 2) ? 3 : tbst; }

        // --- test-only introspection (used by the render harness to verify gate/slide timing) ---
        double testFreq()     const { return tbf; }
        bool   testGateOpen() const { return gate; }
        bool   testSliding()  const { return sliding; }

        void renderBlock (juce::AudioBuffer<float>& stereo, const Params& p)
        {
            const int n = stereo.getNumSamples();
            auto* L = stereo.getWritePointer (0);
            auto* R = stereo.getNumChannels() > 1 ? stereo.getWritePointer (1) : L;
            const double sr = sampleRate;
            pendingAnalogAmt = p.analogAmt;   // ANALOG: remember amount so the next noteOn can scale its detune
            curSlideMs = p.slideMs;           // mirror glide time so noteOn can size the 60 ms ramp
            const double anMul = std::pow (2.0, (double) (anNoteCents + p.analogDrift) / 1200.0);  // ANALOG pitch offset
            const float  hpc = 1.0f - std::exp (-6.2831853f * 140.0f / (float) sr);   // feedback HP
            const float  ohpC = 1.0f - std::exp (-6.2831853f * 100.0f / (float) sr);  // output coupling HP
            const float  olC  = 1.0f - std::exp (-6.2831853f * 7000.0f / (float) sr); // top roll-off
            const float  ratPreC  = 1.0f - std::exp (-6.2831853f * 500.0f  / (float) sr);   // RAT pre-emphasis split (~500 Hz)
            const float  ratPostC = 1.0f - std::exp (-6.2831853f * 3500.0f / (float) sr);   // RAT FILTER tone (~3.5 kHz)

            for (int i = 0; i < n; ++i)
            {
                // pitch glide: fixed-time ~60 ms portamento, linear in pitch. A normal note already
                // jumped to tbtg in noteOn and just holds there.
                if (sliding)
                {
                    if (slideCtr > 0) { tbf *= slideMul; if (--slideCtr == 0) { tbf = tbtg; sliding = false; } }
                    else { tbf = tbtg; sliding = false; }
                }
                else tbf = tbtg;

                // GATE auto-close: the ~50% 303 note gate. Held notes (ties/slides/sustain) have
                // gateCtr < 0 and are closed by the sequencer's noteOff instead.
                if (gateCtr > 0 && --gateCtr == 0) { gate = false; if (tbst == 2) tbst = 3; }

                // amp envelope: snappy attack, long gated decay, short release
                // (SUSTAIN holds the decay stage flat until the next note)
                if (tbst == 1) { tbae += (1.1f - tbae) * (1.0f - std::exp (-1.0f / (0.0012f * (float) sr)));
                                 if (tbae >= 1.0f) { tbae = 1.0f; tbst = 2; } }
                else if (tbst == 2) { if (! sustaining) tbae *= std::exp (-1.0f / (3.5f * (float) sr)); }
                else if (tbst == 3) { tbae *= std::exp (-1.0f / (0.008f * (float) sr));
                                      if (tbae < 1.0e-5f) { tbae = 0.0f; tbst = 0; } }

                // filter envelope (Decay knob; accented notes use a short fixed decay) + accent sweep
                const bool accn = curAccent;
                const float tbdt = accn ? 0.18f : (0.15f + p.decay * p.decay * 2.6f);
                tbfe *= std::exp (-4.0f / (tbdt * (float) sr));
                tbsw *= std::exp (-1.0f / (0.12f * (float) sr));

                // OSC 1 (BLEP saw / square)
                const double dt = std::min (tbf * anMul / sr, 0.45);
                tbph = tbph + dt; if (tbph >= 1.0) tbph -= 1.0;
                const double ph5 = (tbph >= 0.5) ? tbph - 0.5 : tbph + 0.5;
                const float pb1 = blep (tbph, dt);
                const float pb2 = blep (ph5, dt);
                const float saw = (float) (2.0 * tbph - 1.0) - pb1;
                const float sqr = ((tbph < 0.5) ? 1.0f : -1.0f) + pb1 - pb2;
                const float osc = (p.wave < 0.5f) ? saw : sqr * 0.8f;

                // OSC 2: second oscillator, OSC2 PITCH semitones (+6 cents unison beat), same waveform
                const float o2on = p.osc2on ? 1.0f : 0.0f;
                const double dt2 = std::min (tbf * anMul * std::pow (2.0, ((double) p.osc2 + 0.06) / 12.0) / sr, 0.45);
                tbph2 = tbph2 + dt2; if (tbph2 >= 1.0) tbph2 -= 1.0;
                const double ph6 = (tbph2 >= 0.5) ? tbph2 - 0.5 : tbph2 + 0.5;
                const float q1 = blep (tbph2, dt2);
                const float q2 = blep (ph6, dt2);
                const float saw2 = (float) (2.0 * tbph2 - 1.0) - q1;
                const float sqr2 = ((tbph2 < 0.5) ? 1.0f : -1.0f) + q1 - q2;
                const float osc2v = (p.wave < 0.5f) ? saw2 : sqr2 * 0.8f;

                // PANO: osc 1 to the left, osc 2 to the right (constant power, unity in the centre)
                const float sp  = p.pano * 0.01f * o2on;
                const float g1l = std::cos ((1.0f - sp) * 0.7853982f) * 1.4142136f;
                const float g1r = std::sin ((1.0f - sp) * 0.7853982f) * 1.4142136f;
                const float g2l = std::cos ((1.0f + sp) * 0.7853982f) * 1.4142136f;
                const float g2r = std::sin ((1.0f + sp) * 0.7853982f) * 1.4142136f;
                const float oscL = osc * (1.0f - o2on * 0.38f) * g1l + osc2v * o2on * 0.62f * g2l;
                const float oscR = osc * (1.0f - o2on * 0.38f) * g1r + osc2v * o2on * 0.62f * g2r;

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

                // zero-delay 4-pole ladder (DRIVE overdrives the filter input + feedback HP);
                // run per channel so OSC2/PANO keep their stereo image through the filter
                auto ladder = [&] (float oscIn, float& z1_, float& z2_, float& z3_, float& z4_, float& fbz_) -> float
                {
                    const float fbh = z4_ - fbz_;  fbz_ += fbh * hpc;
                    const float in  = std::tanh ((oscIn - k * fbh) * 1.4f * (1.0f + p.drive * 3.0f)) / (1.0f + p.drive * 1.2f);
                    const float v1 = (in - z1_) * gk;             const float y1 = v1 + z1_; z1_ = y1 + v1;
                    const float v2 = (std::tanh (y1) - z2_) * gk; const float y2 = v2 + z2_; z2_ = y2 + v2;
                    const float v3 = (y2 - z3_) * gk;             const float y3 = v3 + z3_; z3_ = y3 + v3;
                    const float v4 = (y3 - z4_) * gk;             const float y4 = v4 + z4_; z4_ = y4 + v4;
                    return y4;
                };
                const float y4L = ladder (oscL, z1, z2, z3, z4, fbz);
                const float y4R = (o2on > 0.5f) ? ladder (oscR, z1r, z2r, z3r, z4r, fbzr) : y4L;

                const float vca = tbae * (0.62f + 0.38f * accn * acc);
                const float resBoost = 1.0f + resM * (0.6f + (p.mod < 0.5f ? 0.0f : 0.3f));
                // sub oscillator (sine, centred) added to both channels
                tbsph = tbsph + dt; if (tbsph >= 1.0) tbsph -= 1.0;
                const float subS = (float) std::sin (6.2831853 * tbsph) * tbae * p.sub * 1.3f;
                float sigL = y4L * resBoost * vca + subS;
                float sigR = y4R * resBoost * vca + subS;

                // output stage per channel: drive, coupling HP (~100 Hz), top roll-off (~7 kHz x2)
                const float drv = 1.0f + p.drive * 1.5f;
                float oL = std::tanh (sigL * drv) / std::tanh (drv) * 0.9f;
                ohp  += (oL - ohp)  * ohpC; oL -= ohp;  ol1  += (oL - ol1)  * olC; ol2  += (ol1  - ol2)  * olC;
                float oR = std::tanh (sigR * drv) / std::tanh (drv) * 0.9f;
                ohpR += (oR - ohpR) * ohpC; oR -= ohpR; ol1R += (oR - ol1R) * olC; ol2R += (ol1R - ol2R) * olC;

                // OVERDRIVE = Pro Co RAT distortion: bright pre-emphasis -> huge gain -> hard diode
                // clip -> FILTER low-pass, auto level-compensated so it stays in the mix
                float sL = ol2, sR = ol2R;
                if (p.overdrive > 0.001f)
                {
                    const float od = p.overdrive;
                    const float gain = 1.0f + od * od * 80.0f;
                    const float comp = 1.0f / (1.0f + od * 1.5f);
                    ratPreL  += (sL - ratPreL)  * ratPreC;   const float hiL = sL - ratPreL;   // high content
                    float dL = ratClip ((sL + hiL * 2.5f) * gain);
                    ratPostL += (dL - ratPostL) * ratPostC;  sL = ratPostL * comp;
                    ratPreR  += (sR - ratPreR)  * ratPreC;   const float hiR = sR - ratPreR;
                    float dR = ratClip ((sR + hiR * 2.5f) * gain);
                    ratPostR += (dR - ratPostR) * ratPostC;  sR = ratPostR * comp;
                }

                // RR: glide toward this note's random stereo spot (constant power); centre when off
                const float rrTarget = p.rr ? brrp : 0.0f;
                brrs += (rrTarget - brrs) * (1.0f - std::exp (-1.0f / (0.002f * (float) sr)));
                const float rrL = std::cos ((brrs + 1.0f) * 0.7853982f) * 1.4142136f;
                const float rrR = std::sin ((brrs + 1.0f) * 0.7853982f) * 1.4142136f;
                const float outL = sL * rrL;
                const float outR = sR * rrR;

                if (R != L) { L[i] += outL; R[i] += outR; }
                else        { L[i] += (outL + outR) * 0.5f; }
            }
        }

    private:
        // Pro Co RAT-style hard silicon-diode clip (hard knee with a touch of rounding)
        static float ratClip (float x)
        {
            const float t = 0.80f;
            if (x >  t) return  t + (1.0f - t) * std::tanh ((x - t) / (1.0f - t));
            if (x < -t) return -t + (1.0f - t) * std::tanh ((x + t) / (1.0f - t));
            return x;
        }
        static float blep (double t, double dt)
        {
            if (dt <= 0.0) return 0.0f;
            if (t < dt)       { double x = t / dt;        return (float) (x + x - x * x - 1.0); }
            if (t > 1.0 - dt) { double x = (t - 1.0) / dt; return (float) (x * x + x + x + 1.0); }
            return 0.0f;
        }

        double sampleRate = 44100.0;
        double tbph = 0.0, tbsph = 0.0, tbf = 55.0, tbtg = 55.0, tbph2 = 0.0;
        float  tbfe = 0.0f, tbae = 0.0f, tbsw = 0.0f, tbcs = 0.0f, tbrs = 0.0f;
        int    tbst = 0;
        float  z1 = 0, z2 = 0, z3 = 0, z4 = 0, fbz = 0;              // ladder (left)
        float  z1r = 0, z2r = 0, z3r = 0, z4r = 0, fbzr = 0;         // ladder (right, for stereo OSC2/PANO)
        float  ohp = 0, ol1 = 0, ol2 = 0;                           // output stage (left)
        float  ohpR = 0, ol1R = 0, ol2R = 0;                        // output stage (right)
        float  ratPreL = 0, ratPreR = 0, ratPostL = 0, ratPostR = 0;  // RAT distortion pre/post filter state
        bool   gate = false, curAccent = false, sustaining = false, sliding = false;
        int    gateCtr = -1;             // samples until the 50% note-gate auto-closes (-1 = held: tie/slide/sustain)
        int    slideCtr = 0;             // samples left in the fixed-time (60 ms) portamento ramp
        double slideMul = 1.0;           // per-sample frequency multiplier during a slide (linear in pitch)
        float  curSlideMs = 60.0f;       // glide time in ms, mirrored from Params each block
        int    curNote = -1;             // the single currently-held note (monophonic)
        float  brrp = 0.0f, brrs = 0.0f;                            // RR random target + smoothed position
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
