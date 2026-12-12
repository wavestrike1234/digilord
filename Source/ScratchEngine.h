#pragma once
#include <vector>
#include <cmath>

// DJ SCRATCH engine: continuously captures the master into a ring buffer. When engaged (hand on
// the record, or an automatic technique running) it captures a short loop and plays it back from
// a moving read head driven by the platter speed - forward, reverse, stop - with a fader "cut"
// gate for the cut-based techniques (forward/military/chirp/transformer), per the Turntablist
// Transcription Methodology. When not engaged it passes the audio through untouched.
namespace dlscratch
{
    enum Tech { Baby = 0, Forward, Military, Scribble, Stab, Drag, Chirp, Transformer };

    struct Engine
    {
        double sr = 48000.0;
        std::vector<float> ringL, ringR, loopL, loopR;
        int   bufLen = 0, loopLen = 0, loopCap = 0;
        long  writePos = 0;
        double readPos = 0.0;
        double phase = 0.0;          // technique phase, in cycles
        float gateSm = 1.0f;
        bool  wasEngaged = false;

        void prepare (double rate)
        {
            sr = rate;
            bufLen  = (int) (sr * 2.0);
            loopCap = (int) (sr * 1.2);
            ringL.assign (bufLen, 0.0f); ringR.assign (bufLen, 0.0f);
            loopL.assign (loopCap, 0.0f); loopR.assign (loopCap, 0.0f);
            writePos = 0; readPos = 0.0; phase = 0.0; gateSm = 1.0f; wasEngaged = false;
        }

        static float interp (const std::vector<float>& b, int len, double pos)
        {
            if (len < 2) return 0.0f;
            int i0 = (int) std::floor (pos); double fr = pos - i0;
            i0 = ((i0 % len) + len) % len; int i1 = (i0 + 1) % len;
            return b[i0] + (b[i1] - b[i0]) * (float) fr;
        }

        // capture the most recent `len` samples from the ring as the scratch loop
        void capture (int len)
        {
            loopLen = juce::jlimit (256, loopCap, len);
            for (int i = 0; i < loopLen; ++i)
            {
                long p = writePos - loopLen + i;
                int  r = (int) (((p % bufLen) + bufLen) % bufLen);
                loopL[i] = ringL[r]; loopR[i] = ringR[r];
            }
            readPos = 0.0; phase = 0.0;
        }

        // technique -> (scrub speed in playback-rate units, fader gate 0..1), from the cycle phase
        static void technique (int t, double frac, float& spd, float& gate)
        {
            const float tp = juce::MathConstants<float>::twoPi;
            gate = 1.0f;
            switch (t)
            {
                case Baby:        spd = 2.0f * std::sin (tp * (float) frac); break;                // rub, no cut
                case Forward:     spd = (frac < 0.5) ? 2.6f : -2.6f; gate = (frac < 0.5) ? 1.0f : 0.0f; break;  // cut the pull-back
                case Military:    spd = 2.4f * std::sin (tp * 2.0f * (float) frac);                // forward scratches + rubs
                                  gate = (std::fmod (frac * 4.0, 1.0) < 0.75) ? 1.0f : 0.0f; break;
                case Scribble:    spd = 3.2f * std::sin (tp * 8.0f * (float) frac); break;         // fast tiny rub
                case Stab:        spd = (frac < 0.22) ? 5.0f : (frac < 0.5 ? -3.0f : 0.05f);       // quick jab forward
                                  gate = (frac < 0.22) ? 1.0f : 0.0f; break;
                case Drag:        spd = 0.45f; break;                                              // slow push, low pitch
                case Chirp:       spd = (frac < 0.5) ? 3.0f : -3.0f;                               // tone per stroke
                                  { double e = std::min (frac < 0.5 ? frac : frac - 0.5, 0.5 - (frac < 0.5 ? frac : frac - 0.5));
                                    gate = (e < 0.04) ? 0.0f : 1.0f; } break;                       // cut at direction change
                case Transformer: spd = 1.4f * std::sin (tp * (float) frac);                       // slow back/forth...
                                  gate = (std::fmod (frac * 8.0, 1.0) < 0.5) ? 1.0f : 0.0f; break;  // ...chopped by the fader
                default:          spd = 1.0f; break;
            }
        }

        // beatsPerSample: tempo/60/sr. grabbed + handSpeed from the mouse; preset -1 = none.
        void process (float* L, float* R, int n, bool grabbed, float handSpeed, int preset, double beatsPerSample)
        {
            static const float cyclesPerBeat[8] = { 1.0f, 1.0f, 1.0f, 1.0f, 2.0f, 0.5f, 1.0f, 1.0f };
            for (int s = 0; s < n; ++s)
            {
                ringL[writePos % bufLen] = L[s];
                ringR[writePos % bufLen] = R[s];
                const bool engaged = grabbed || preset >= 0;
                if (engaged && ! wasEngaged) capture ((int) (sr * 0.5));   // grab ~0.5 s as the scratch sample

                if (engaged)
                {
                    float spd = 1.0f, gate = 1.0f;
                    if (preset >= 0)
                    {
                        const double cpb = cyclesPerBeat[juce::jlimit (0, 7, preset)];
                        phase += beatsPerSample * cpb;
                        technique (preset, phase - std::floor (phase), spd, gate);
                    }
                    else { spd = handSpeed; }

                    readPos += spd;
                    if (loopLen > 1) { while (readPos >= loopLen) readPos -= loopLen; while (readPos < 0) readPos += loopLen; }
                    gateSm += (gate - gateSm) * 0.02f;
                    L[s] = interp (loopL, loopLen, readPos) * gateSm;
                    R[s] = interp (loopR, loopLen, readPos) * gateSm;
                }
                // not engaged: pass through (L/R already the live audio)
                wasEngaged = engaged;
                ++writePos;
            }
        }
    };
}
