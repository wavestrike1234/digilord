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
            writeIdx = 0; lag = 0.0; gateSm = 1.0f;
            for (int i = 0; i < 16; ++i) gate16[i] = true;
        }

        inline float readBehind (int ch, double lg) const
        {
            double rp = (double) writeIdx - lg; rp -= std::floor (rp / L) * L;
            const int i0 = (int) rp; const float fr = (float) (rp - i0); const int i1 = (i0 + 1) % L;
            return cb[(size_t) ch][(size_t) i0] + (cb[(size_t) ch][(size_t) i1] - cb[(size_t) ch][(size_t) i0]) * fr;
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
                    float spd = 1.0f, gate = 1.0f;
                    if (manualGrab) { spd = handSpeed; gate = handGate; }   // hand on the record always wins
                    else // AUTO (engaged implies autoOn here)
                    {
                        const double beat = beatPos0 + beatsPerSample * s;
                        // record motion: square wave -> constant forward then constant back (baby scratch)
                        const double ph = (beat * (double) autoRate);
                        const double fr = ph - std::floor (ph);
                        spd = (fr < 0.5 ? autoScrub : -autoScrub);
                        // crossfader: index the 16th-note gate database
                        const int step = ((int) std::floor (beat * 4.0)) & 15;
                        gate = gate16[step] ? 1.0f : 0.0f;
                    }

                    curSpeed = spd; curGate = gate;
                    // read head moves at `spd`; the write head always advances by 1 -> lag changes by (1-spd)
                    lag = juce::jlimit (0.0, maxlag, lag + (1.0 - (double) spd));
                    gateSm += (gate - gateSm) * 0.02f;
                    L_[s] = readBehind (0, lag) * gateSm;
                    R_[s] = readBehind (1, lag) * gateSm;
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
                    else { lag = 0.0; gateSm = 1.0f; curSpeed = 1.0f; curGate = 1.0f; }   // L_/R_ already live
                }
                writeIdx = (writeIdx + 1) % L;
            }
        }
    };
}
