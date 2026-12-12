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

        void prepare (double rate)
        {
            sr = rate;
            L = juce::jmax (4096, (int) (sr * 12.0));        // ~12 s continuous record buffer
            cb[0].assign ((size_t) L, 0.0f); cb[1].assign ((size_t) L, 0.0f);
            writeIdx = 0; lag = 0.0; gateSm = 1.0f;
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

        // beatPos0 = song beat at block start (locks techniques to the clock); xfade = the hand
        // crossfader (0 cut .. 1 open) used while hand-scratching.
        void process (float* L_, float* R_, int n, bool grabbed, float handSpeed, int preset,
                      double beatPos0, double beatsPerSample, float xfade)
        {
            // cycles per beat chosen so the motion lands on the 16th-note grid
            static const float cyclesPerBeat[8] = { 2.0f, 2.0f, 2.0f, 8.0f, 1.0f, 0.5f, 2.0f, 1.0f };
            const double maxlag = (double) (L - 64);
            for (int s = 0; s < n; ++s)
            {
                cb[0][(size_t) writeIdx] = L_[s];
                cb[1][(size_t) writeIdx] = R_[s];
                const bool engaged = grabbed || preset >= 0;

                if (engaged)
                {
                    float spd = 1.0f, gate = 1.0f;
                    if (preset >= 0)
                    {
                        const double cyc = (beatPos0 + beatsPerSample * s) * cyclesPerBeat[juce::jlimit (0, 7, preset)];
                        technique (preset, cyc - std::floor (cyc), spd, gate);
                    }
                    else { spd = handSpeed; gate = xfade; }   // hand scratch: the crossfader cuts the audio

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
