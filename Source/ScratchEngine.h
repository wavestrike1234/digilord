#pragma once
#include <vector>
#include <cmath>

// DJ SCRATCH engine. Like the tape transport, it keeps a long continuous record buffer of the
// master and reads it with a movable lag behind the write head - so at any instant you can pull
// the record BACKWARD into the recent audio (reverse), hold it (stop), or push it forward to catch
// up to live. The platter speed (hand or an automatic technique) sets the read speed; a fader
// "cut" gate mutes the cut-based techniques on their back-stroke. Passes through clean when idle.
namespace dlscratch
{
    enum Tech { Baby = 0, Forward, Military, Scribble, Stab, Drag, Chirp, Transformer };

    struct Engine
    {
        double sr = 48000.0;
        std::vector<float> cb[2];
        int    L = 0, writeIdx = 0;
        double lag = 0.0;            // read head distance behind live (samples); 0 = live
        float  gateSm = 1.0f;
        float  moveSm = 0.0f;        // smoothed "is the record moving" gate for MANUAL (silent when still)
        float  spdSm  = 1.0f;        // per-sample smoothed read speed (removes block-rate stepping / spikes)
        float  spdK   = 0.01f;       // smoothing coefficient (set from sr for ~2.5 ms)
        float  curSpeed = 1.0f;      // last read speed (for the platter display)
        float  curGate  = 1.0f;      // last crossfader/gate value (so the UI fader can follow)

        // AUTOMATIC-mode config (set from the processor)
        float autoScrub = 1.6f;      // how hard the record is pushed/pulled
        float autoRate  = 1.0f;      // record back-and-forth cycles per beat (1 = per quarter note)
        bool  gate16[16];            // crossfader on/off, one step per 16th across a bar (the "timing database")

        void prepare (double rate)
        {
            sr = rate;
            L = juce::jmax (4096, (int) (sr * 12.0));        // ~12 s continuous record buffer
            cb[0].assign ((size_t) L, 0.0f); cb[1].assign ((size_t) L, 0.0f);
            writeIdx = 0; lag = 0.0; gateSm = 1.0f; spdSm = 1.0f; moveSm = 0.0f;
            spdK = 1.0f - std::exp (-1.0f / (0.0025f * (float) sr));   // ~2.5 ms slew
            for (int i = 0; i < 16; ++i) gate16[i] = true;
        }

        // 4-point cubic (Catmull-Rom/Hermite) interpolation - smooth pitch-shifted reads (no 8-bit grit)
        inline float readBehind (int ch, double lg) const
        {
            double rp = (double) writeIdx - lg; rp -= std::floor (rp / L) * L;
            const int i1 = (int) rp; const float f = (float) (rp - i1);
            const int i0 = (i1 - 1 + L) % L, i2 = (i1 + 1) % L, i3 = (i1 + 2) % L;
            const float* b = cb[(size_t) ch].data();
            const float y0 = b[i0], y1 = b[i1], y2 = b[i2], y3 = b[i3];
            const float a0 = y3 - y2 - y0 + y1, a1 = y0 - y1 - a0, a2 = y2 - y0, a3 = y1;
            return ((a0 * f + a1) * f + a2) * f + a3;
        }

        // technique -> (read speed in playback-rate units, fader gate 0..1), from the cycle phase
        static void technique (int t, double frac, float& spd, float& gate)
        {
            const float tp = juce::MathConstants<float>::twoPi;
            gate = 1.0f;
            switch (t)
            {
                case Baby:        spd = 2.0f * std::sin (tp * (float) frac); break;
                case Forward:     spd = (frac < 0.5) ? 2.6f : -2.6f; gate = (frac < 0.5) ? 1.0f : 0.0f; break;
                case Military:    spd = 2.4f * std::sin (tp * 2.0f * (float) frac);
                                  gate = (std::fmod (frac * 4.0, 1.0) < 0.75) ? 1.0f : 0.0f; break;
                case Scribble:    spd = 3.2f * std::sin (tp * 8.0f * (float) frac); break;
                case Stab:        spd = (frac < 0.25) ? 4.4f : -1.47f;                       // push then even pull-back (net ~0)
                                  gate = (frac < 0.25) ? 1.0f : 0.0f; break;
                case Drag:        spd = (frac < 0.5) ? 0.6f : -0.6f; break;                  // slow push / pull, low pitch
                case Chirp:       spd = (frac < 0.5) ? 3.0f : -3.0f;
                                  { double e = (frac < 0.5 ? frac : frac - 0.5); e = std::min (e, 0.5 - e);
                                    gate = (e < 0.04) ? 0.0f : 1.0f; } break;
                case Transformer: spd = 1.4f * std::sin (tp * (float) frac);
                                  gate = (std::fmod (frac * 8.0, 1.0) < 0.5) ? 1.0f : 0.0f; break;
                default:          spd = 1.0f; break;
            }
        }

        // Two modes:
        //   MANUAL  - the hand is on the record (manualGrab): read speed = handSpeed, gate = handGate (crossfader).
        //   AUTO    - an algorithm runs locked to the song clock: the record swings back and forth
        //             (a square/triangle at autoRate cycles per beat) and the crossfader follows the
        //             16-step gate database (one step per 16th note across the bar).
        // beatPos0 = song beat at block start; beatsPerSample advances the clock within the block.
        void process (float* L_, float* R_, int n, bool manualGrab, float handSpeed, float handGate,
                      bool autoOn, double beatPos0, double beatsPerSample)
        {
            const double maxlag = (double) (L - 64);
            for (int s = 0; s < n; ++s)
            {
                cb[0][(size_t) writeIdx] = L_[s];
                cb[1][(size_t) writeIdx] = R_[s];
                const bool engaged = autoOn || manualGrab;

                if (engaged)
                {
                    float gate = 1.0f;
                    if (manualGrab)
                    {
                        // MANUAL: hand on the record. Integrate the read head from the hand speed; the
                        // crossfader is the gate.
                        gate = handGate;
                        spdSm += (handSpeed - spdSm) * spdK;   // smooth (no block-rate stepping / 8-bit grit)
                        lag = juce::jlimit (0.0, maxlag, lag + (1.0 - (double) spdSm));
                    }
                    else // AUTO: read head oscillates around a FIXED point behind live (no drift, no clamp),
                    {    // and the crossfader follows the 16-step gate database - so the chop is always audible.
                        const double beat = beatPos0 + beatsPerSample * s;
                        const double ph   = beat * (double) autoRate;
                        const double fr   = ph - std::floor (ph);
                        const float  tri  = 1.0f - 4.0f * std::abs ((float) fr - 0.5f);   // -1..+1 triangle (baby scratch)
                        const double centre = sr * 0.18;                                  // ~180 ms behind live
                        const double ampS   = sr * 0.05 * (double) autoScrub;             // swing depth
                        const double newLag = juce::jlimit (0.0, maxlag, centre + ampS * (double) tri);
                        spdSm = (float) (1.0 - (newLag - lag));                           // implied read speed (display)
                        lag   = newLag;
                        const int step = ((int) std::floor (beat * 4.0)) & 15;
                        gate = gate16[step] ? 1.0f : 0.0f;
                    }

                    curSpeed = spdSm; curGate = gate;
                    gateSm += (gate - gateSm) * 0.05f;          // smooth crossfade / crisp transformer cut
                    float amp = gateSm;
                    // MANUAL: silent when the record is held still, full as soon as it moves (volume is NOT
                    // tied to scrub speed, so the tone stays as smooth as the tape reverse). Direction
                    // follows the scratch via lag.
                    if (manualGrab)
                    {
                        moveSm += (juce::jlimit (0.0f, 1.0f, std::abs (spdSm) / 0.12f) - moveSm) * 0.05f;
                        amp *= moveSm;
                    }
                    L_[s] = readBehind (0, lag) * amp;
                    R_[s] = readBehind (1, lag) * amp;
                }
                else
                {
                    // released: ease the read head back to live over ~tens of ms, then pass through
                    if (lag >= 0.5)
                    {
                        lag *= 0.90;
                        L_[s] = readBehind (0, lag);
                        R_[s] = readBehind (1, lag);
                    }
                    else { lag = 0.0; gateSm = 1.0f; spdSm = 1.0f; curSpeed = 1.0f; curGate = 1.0f; }   // L_/R_ already live
                }
                writeIdx = (writeIdx + 1) % L;
            }
        }
    };
}
