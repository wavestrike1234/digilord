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
        double grabLag = 0.0;        // lag captured at the grab point - the hand position is measured from here
        double prevHandPos = 0.0;    // hand position at the previous block end - we interpolate from here across the block
        double smHandPos = 0.0;      // LFO-like smoothed hand position (rounds off jittery mouse motion)
        float  gateSm = 1.0f;
        float  xfSm   = 1.0f;        // smoothed crossfader openness (master cut), always applied
        float  bPosSm = 0.0f;        // smoothed A/B blend position (B-mix mode: scratch vs dry mix)
        float  moveSm = 0.0f;        // smoothed "is the record moving" gate for MANUAL (silent when still)
        float  spdSm  = 1.0f;        // per-sample smoothed read speed (removes block-rate stepping / spikes)
        bool   wasGrab = false;      // previous manual-grab state (to detect the grab rising edge)
        bool   wasAuto = false;      // previous auto-scratch state (to detect the engage edge)
        double autoPhase = 0.0;      // free-running LFO phase [0..1): accumulated so the rate can change without a jump
        float  spdK   = 0.01f;       // smoothing coefficient (set from sr for ~2.5 ms)
        float  curSpeed = 1.0f;      // last read speed (for the platter display)
        float  curGate  = 1.0f;      // last crossfader/gate value (so the UI fader can follow)
        float  autoPos  = 0.0f;      // AUTO-SCRATCH LFO triangle position (-1..+1) -> drives the platter rock

        // AUTOMATIC-mode config (set from the processor)
        float autoScrub = 1.6f;      // how hard the record is pushed/pulled
        float autoScrubSm = 1.6f;    // smoothed DEPTH (ramped per-sample so turning it doesn't jump the read head -> click)
        float autoRate  = 1.0f;      // record back-and-forth cycles per beat (1 = per quarter note)
        float autoRateSm = 1.0f;     // smoothed SPEED (ramped per-sample so a division change glides the LFO rate)
        float autoCentreSec = 0.18f; // RECENTER: where in the buffer the AUTO oscillation is centred (seconds behind live)
        // RECENTER crossfade state: moving the centre blends old->new tap instead of sliding the read head,
        // so a RECENTER change is a ~20 ms blend (no click from a jump, no pitch bloop from a ramp).
        double ctrActive = -1.0;   // active centre, samples (-1 = uninitialised)
        double ctrFrom = 0.0, ctrTo = 0.0;   // crossfade endpoints (samples)
        double ctrXf = 1.0;        // crossfade progress 0..1 (1 = settled)
        double swingPrev = 0.0;    // previous swing, for scratch-only read speed
        float autoShape = 0.0f;      // LFO SHAPE: 0 = symmetric triangle, 1 = shark fin (slow rise, fast fall)
        bool  autoSync  = false;     // SYNC: derive the LFO phase from the host beat so the swing locks to the metronome
        bool  gate16[16];            // crossfader on/off, one step per 16th across a bar (the "timing database")
        bool  snapshotMode = false;  // true = play a FROZEN copy of the tape buffer (no recording of our own)

        // ---- SMPLR mode: the deck plays the SAMPLE instrument's buffer (full record rotation = whole sample,
        //      play to the end then loop, no LFO; a grab scrubs the cursor across the sample) ----
        bool   smplr = false;
        const float* smpData = nullptr; int smpLen = 0; double smpRate = 48000.0;
        double smplrPos = 0.0;          // play cursor, in samples
        double smplrAngle = 0.0;        // platter angle (rad) while free-running at 33 1/3 rpm
        bool   wasGrabS = false; double grabSmpPos = 0.0;   // grab anchor for velocity scrubbing
        float  smplrCueReq = -1.0f;     // >=0: jump the cursor to this 0..1 position next block (hot cue)
        float  smplrSweepReq = -1.0f;   // >=0: fast BACKWARDS scratch sweep to this 0..1 position (right-click cue)
        double sweepTarget = -1.0, sweepRate = 0.0; int sweepLeft = 0;   // active backwards sweep
        void   setSmplrSample (const float* d, int nSamp, double rate) { smpData = d; smpLen = nSamp; smpRate = rate > 0 ? rate : sr; }
        float  smplrNormPos() const { return (smpLen > 1) ? (float) juce::jlimit (0.0, 1.0, smplrPos / (double) (smpLen - 1)) : -1.0f; }

        void prepare (double rate)
        {
            sr = rate;
            L = juce::jmax (4096, (int) (sr * 23.0));        // sized to hold a frozen snapshot of the tape buffer (~22.5 s)
            cb[0].assign ((size_t) L, 0.0f); cb[1].assign ((size_t) L, 0.0f);
            writeIdx = 0; lag = 0.0; grabLag = 0.0; prevHandPos = 0.0; smHandPos = 0.0; gateSm = 1.0f; xfSm = 1.0f; bPosSm = 0.0f; spdSm = 1.0f; moveSm = 0.0f; wasGrab = false; wasAuto = false; autoPhase = 0.25;
            spdK = 1.0f - std::exp (-1.0f / (0.0025f * (float) sr));   // ~2.5 ms slew
            for (int i = 0; i < 16; ++i) gate16[i] = true;
            snapshotMode = false;
        }

        // Load a FROZEN snapshot of the tape buffer and play from it - the deck no longer records its own
        // audio (no CPU/buffer overhead). The read head sweeps this fixed buffer forward (free-spin) and the
        // hand/LFO scrubs it. Called once each time the deck slides out. cb is pre-sized in prepare().
        void freezeFrom (const float* snapL, const float* snapR, int cap, int writePos)
        {
            cap = juce::jlimit (4096, (int) cb[0].size(), cap);
            for (int i = 0; i < cap; ++i) { cb[0][(size_t) i] = snapL[i]; cb[1][(size_t) i] = snapR[i]; }
            L = cap;
            writeIdx = ((writePos % cap) + cap) % cap;
            lag = 0.0; grabLag = 0.0; prevHandPos = 0.0; smHandPos = 0.0;
            gateSm = 1.0f; xfSm = 1.0f; spdSm = 1.0f; moveSm = 0.0f;
            snapshotMode = true;
        }

        // FREEZE the buffer we have been continuously recording and play it as a fixed snapshot: the deck
        // stops taking in new audio, so scratching reads the audio exactly as it stood the instant the deck
        // slid out to the vinyl. Called once on the flip to VINYL. (No buffer copy - we just stop recording.)
        void freezeSelf()
        {
            snapshotMode = true;
            lag = 0.0; grabLag = 0.0; prevHandPos = 0.0; smHandPos = 0.0;
            wasGrab = false; wasAuto = false;
        }
        // Resume live recording - the deck has slid back to the TAPE, so keep the buffer fresh for next time.
        void thaw() { snapshotMode = false; }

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
        void process (float* L_, float* R_, int n, bool manualGrab, float handPos, float handGate,
                      bool autoScratch, bool autoGate, bool active, double beatPos0, double beatsPerSample,
                      bool bMix = false, float xfPos = 0.0f, bool play = true)
        {
            if (smplr && smpData && smpLen > 1) { processSmplr (L_, R_, n, manualGrab, handPos, handGate, play, bMix, xfPos); return; }
            const double maxlag = (double) (L - 64);
            // On the grab DOWN-stroke, drop the read head back ~a measure so the user has buffer audio on
            // BOTH sides - they can push the record forward (toward live) without hitting the empty future.
            // Remember that lag as the anchor the hand POSITION is measured from.
            if (manualGrab && ! wasGrab)
            {
                // Start near the MIDDLE of the buffer so the hand has lots of room to push forward (toward
                // live) AND back without hitting an edge - roughly +/- 3 record revolutions each way.
                lag = juce::jlimit (sr * 0.3, maxlag - 64.0, maxlag * 0.5);
                grabLag = lag;
                prevHandPos = 0.0;   // the hand resets to dead-centre on each grab -> start the interpolation there
                smHandPos = 0.0;
            }
            wasGrab = manualGrab;
            if (autoScratch && ! wasAuto) autoPhase = 0.25;   // engage centred (tri = 0), then free-run
            wasAuto = autoScratch;
            // FREEZE: while the hand is on the record, stop taking in new audio and stop advancing the
            // write head, so the scrub works over a fixed snapshot (no "incoming" bleeding in, no racing
            // forward into the live edge). Recording resumes the instant the hand lifts.
            // Freeze the write head for MANUAL and AUTO-SCRATCH: with the write head held, the read speed
            // is purely the hand/LFO motion (no constant +1 forward bias), so the back-stroke actually
            // plays in REVERSE. AUTO-GATE alone keeps recording (it just chops the forward play).
            const bool freeze = (manualGrab || autoScratch) && active;
            // POSITION tracking: the read head's target lag is the grab anchor minus the hand's travel.
            // One full hand revolution = 1.8 s of audio (33 1/3 rpm). We ramp lag LINEARLY to that target
            // across the block, so the pitch is exactly the hand's velocity and reverse is immediate.
            const double kSamplesPerRad = sr * 1.8 / juce::MathConstants<double>::twoPi;
            // The UI hands us ONE position per block (sampled from the mouse at screen rate). Holding that flat
            // for the whole block and jumping at the seam is what made the grab sound jittery / low-bit, while
            // the LFO - which moves every sample - sounds smooth. So INTERPOLATE the hand position across the
            // block: lag then follows a continuous piecewise-linear path, exactly like the LFO triangle.
            const double hpStep = (freeze && n > 0) ? ((double) handPos - prevHandPos) / (double) n : 0.0;
            // TWO cascaded one-poles smooth the hand like an LFO: stage 1 rounds the jittery mouse position,
            // stage 2 glides the read head to it. Two gentle poles give a rounded, continuous motion (no raw
            // mouse lumps) while still tracking a steady drag at the right slope, so pitch = hand velocity.
            const double posCoef = 1.0 - std::exp (-1.0 / (0.022 * sr));   // ~22 ms position smoothing
            const double manCoef = 1.0 - std::exp (-1.0 / (0.014 * sr));   // ~14 ms read-head glide
            for (int s = 0; s < n; ++s)
            {
                if (! freeze && ! snapshotMode)            // snapshot mode never records - it plays the frozen
                {                                          // tape buffer; writeIdx still sweeps it (free-spin / scrub)
                    cb[0][(size_t) writeIdx] = L_[s];
                    cb[1][(size_t) writeIdx] = R_[s];
                }
                const float inL = L_[s], inR = R_[s];      // dry mix at this sample (the "B" side in B-mix mode)

                if (! active)
                {
                    // deck slid away: record only, pass the mix through UNTOUCHED (no crossfader, no scratch),
                    // and relax the engine state so it is neutral the next time it slides in.
                    xfSm  += (1.0f - xfSm)  * 0.05f; gateSm += (1.0f - gateSm) * 0.05f;
                    spdSm += (1.0f - spdSm) * 0.10f; moveSm += (0.0f - moveSm) * 0.10f;
                    lag = (lag >= 0.5) ? lag * 0.90 : 0.0;
                    curSpeed = 1.0f; curGate = 1.0f; autoPos = 0.0f;
                    writeIdx = (writeIdx + 1) % L;
                    continue;
                }
                const bool engaged = manualGrab || autoScratch || autoGate;
                float scrOutL = 0.0f, scrOutR = 0.0f; bool autoBlended = false;   // auto RECENTER crossfade feeds the output stage

                // the crossfader is a MASTER cut (openness 0..1): it always attenuates the output, whether
                // or not the record is being scratched. Smoothed so the fade is clean.
                xfSm += (handGate - xfSm) * 0.05f;

                if (engaged)
                {
                    float patt = 1.0f;   // gate pattern (1 = open)
                    if (manualGrab)
                    {
                        // MANUAL: the read head glides to the hand POSITION. The pitch is the real hand
                        // velocity, so forward plays forward, reverse plays reverse, and holding still is
                        // silent (the target stops moving -> the read head stops).
                        const double hp = prevHandPos + hpStep * (double) (s + 1);   // hand position interpolated to THIS sample
                        smHandPos += (hp - smHandPos) * posCoef;                     // stage 1: LFO-like position smoothing
                        const double manTarget = juce::jlimit (0.0, maxlag, grabLag - smHandPos * kSamplesPerRad);
                        const double dl = (manTarget - lag) * manCoef;               // stage 2: glide the read head
                        lag = juce::jlimit (0.0, maxlag, lag + dl);
                        spdSm = (float) (-dl);                 // read speed (move gate) = -d(lag)
                        autoPos = 0.0f;
                    }
                    else
                    {
                        const double beat = beatPos0 + beatsPerSample * s;
                        if (autoScratch)
                        {   // record LFO: read head oscillates around a FIXED point (no drift/clamp).
                            // Phase is ACCUMULATED (not beat*rate) so the depth-compensated rate can change
                            // smoothly - turning DEPTH re-rates the LFO without a phase jump/click.
                            autoRateSm += (autoRate - autoRateSm) * 0.0015f;   // SPEED glide (no velocity jump)
                            if (autoSync)
                            {   // phase-locked to the host beat: the swing restarts on the beat (metronome sync)
                                const double ph = beat * (double) autoRate;
                                autoPhase = ph - std::floor (ph);
                            }
                            else
                            {   // free-running (HZ / stopped): accumulate so depth/rate changes don't jump the phase
                                autoPhase += (double) autoRateSm * beatsPerSample;
                                autoPhase -= std::floor (autoPhase);
                            }
                            const double fr   = autoPhase;
                            // SHAPE skews the peak position: 0 = symmetric triangle, 1 = shark fin (a FAST rise
                            // then a long slow fall - the push is faster than the pull). Shape 0 = old triangle.
                            const float  pk   = 0.5f - autoShape * 0.45f;                      // peak phase 0.5 .. 0.05
                            const float  f    = (float) fr;
                            const float  tri  = (f < pk) ? (-1.0f + 2.0f * (f / pk))
                                                         : ( 1.0f - 2.0f * ((f - pk) / (1.0f - pk)));   // -1..+1
                            // DEPTH still ramps per-sample (that glide IS the scratch depth, so it's wanted).
                            autoScrubSm += (autoScrub - autoScrubSm) * 0.0015f;
                            const double ampS = sr * 0.05 * (double) autoScrubSm;
                            // RECENTER: crossfade old->new centre rather than sliding. Both taps carry the SAME
                            // swing (same pitch), so moving the centre is a ~20 ms blend, not a click or a bloop.
                            const double cTarget = juce::jlimit (ampS + sr * 0.02, maxlag - ampS - 8.0, sr * (double) autoCentreSec);
                            if (ctrActive < 0.0) { ctrActive = cTarget; ctrFrom = ctrTo = cTarget; ctrXf = 1.0; }
                            if (ctrXf >= 1.0 && std::abs (cTarget - ctrActive) > 1.0) { ctrFrom = ctrActive; ctrTo = cTarget; ctrXf = 0.0; }
                            const double swing = -ampS * (double) tri;             // scratch motion, identical for both taps
                            if (ctrXf < 1.0)
                            {   // blending between the old and new centre
                                ctrXf += 1.0 / (sr * 0.020); if (ctrXf > 1.0) ctrXf = 1.0;   // 20 ms
                                const double lagF = juce::jlimit (0.0, maxlag, ctrFrom + swing);
                                const double lagT = juce::jlimit (0.0, maxlag, ctrTo   + swing);
                                const float  g  = (float) ctrXf;
                                const float  gF = std::cos (g * 1.5707963f), gT = std::sin (g * 1.5707963f);   // equal power
                                scrOutL = readBehind (0, lagF) * gF + readBehind (0, lagT) * gT;
                                scrOutR = readBehind (1, lagF) * gF + readBehind (1, lagT) * gT;
                                ctrActive = ctrTo; lag = lagT;
                            }
                            else
                            {   // settled: single tap
                                const double lagN = juce::jlimit (0.0, maxlag, ctrActive + swing);
                                scrOutL = readBehind (0, lagN);
                                scrOutR = readBehind (1, lagN);
                                lag = lagN;
                            }
                            autoBlended = true;
                            spdSm = (float) (-(swing - swingPrev));   // read speed from the SWING only -> no centre-jump click
                            swingPrev = swing;
                            autoPos = tri;                                                  // -> platter rock
                        }
                        else
                        {   // AUTO GATE only (no scratch): play forward and let the gate chop the master
                            spdSm += (1.0f - spdSm) * 0.1f;
                            lag = (lag >= 0.5) ? lag * 0.95 : 0.0;
                            autoPos = 0.0f;
                        }
                        const int step = ((int) std::floor (beat * 4.0)) & 15;
                        patt = autoGate ? (gate16[step] ? 1.0f : 0.0f) : 1.0f;
                    }

                    curSpeed = spdSm; curGate = manualGrab ? handGate : patt;
                    gateSm += (patt - gateSm) * 0.05f;          // smooth AUTO pattern (crisp transformer cut)
                    const float kRecGain = 0.9f;                 // record 10% quieter (was too loud)
                    float amp = xfSm * gateSm * kRecGain;        // crossfader master cut * pattern
                    // MANUAL: silent when the record is held still, full as soon as it moves (volume is NOT
                    // tied to scrub speed, so the tone stays as smooth as the tape reverse).
                    if (manualGrab)
                    {
                        moveSm += (juce::jlimit (0.0f, 1.0f, std::abs (spdSm) / 0.05f) - moveSm) * 0.08f;
                        amp *= moveSm;
                    }
                    if (bMix)
                    {
                        // B-MIX: the crossfader blends the RECORD (A) against the dry main mix (B).
                        // A (xfPos 0) = all scratch, B (xfPos 1) = all dry mix, with a blend in between.
                        bPosSm += (xfPos - bPosSm) * 0.05f;
                        const float aG = 1.0f - bPosSm, bG = bPosSm;
                        const float mv = manualGrab ? moveSm : 1.0f;               // keep the manual move-gate on the A side
                        const float oL = autoBlended ? scrOutL : readBehind (0, lag);
                        const float oR = autoBlended ? scrOutR : readBehind (1, lag);
                        L_[s] = oL * gateSm * kRecGain * mv * aG + inL * bG;
                        R_[s] = oR * gateSm * kRecGain * mv * aG + inR * bG;
                    }
                    else
                    {
                        const float oL = autoBlended ? scrOutL : readBehind (0, lag);
                        const float oR = autoBlended ? scrOutR : readBehind (1, lag);
                        L_[s] = oL * amp;
                        R_[s] = oR * amp;
                    }
                }
                else
                {
                    // not scratching: pass the live mix through, but the crossfader still cuts it
                    float bl, br;
                    if (lag >= 0.5) { lag *= 0.90; bl = readBehind (0, lag); br = readBehind (1, lag); }  // ease back to live
                    else            { lag = 0.0;  bl = L_[s];               br = R_[s]; }
                    gateSm += (1.0f - gateSm) * 0.05f; spdSm += (1.0f - spdSm) * 0.1f; moveSm += (0.0f - moveSm) * 0.1f;
                    curSpeed = 1.0f; curGate = handGate; autoPos = 0.0f;
                    if (bMix)   // B lets the dry main mix through even when the fader cuts the deck
                    {
                        bPosSm += (xfPos - bPosSm) * 0.05f;
                        L_[s] = bl * (1.0f - bPosSm) + inL * bPosSm;
                        R_[s] = br * (1.0f - bPosSm) + inR * bPosSm;
                    }
                    else { L_[s] = bl * xfSm; R_[s] = br * xfSm; }
                }
                if (! freeze) writeIdx = (writeIdx + 1) % L;   // frozen snapshot while the hand is down
            }
            prevHandPos = (double) handPos;   // next block interpolates from here -> continuous across seams
        }

        // SMPLR playback. Free-running (only while PLAYing) the sample plays forward at natural pitch and loops;
        // the platter spins at 33 1/3 rpm. A grab scrubs with the SAME velocity-based read as the buffer scratch
        // (hand velocity = pitch), so it sounds identical. The crossfader is a master cut, and with MIX engaged
        // it blends the deck (A) against the dry/other audio (B).
        void processSmplr (float* L_, float* R_, int n, bool grab, float handPos, float handGate, bool play, bool bMix, float xfPos)
        {
            if (smplrCueReq >= 0.0f) { smplrPos = juce::jlimit (0.0, (double) (smpLen - 1), (double) smplrCueReq * (smpLen - 1)); smplrCueReq = -1.0f; sweepTarget = -1.0; }
            const double wrap = (double) smpLen;
            const double adv  = juce::jmax (1.0e-6, smpRate / sr);                               // natural-pitch forward rate
            const double kSamplesPerRad = smpRate * 1.8 / juce::MathConstants<double>::twoPi;    // 1 hand rev = 1.8 s of sample
            const double rpmInc = juce::MathConstants<double>::twoPi * (100.0 / 3.0 / 60.0) / sr; // 33 1/3 rpm platter spin / sample
            if (grab && ! wasGrabS) { grabSmpPos = smplrPos; prevHandPos = 0.0; smHandPos = 0.0; }
            wasGrabS = grab;
            // right-click cue: start a ~0.25 s BACKWARDS scratch to the marker, but only when the playhead is to its right
            if (smplrSweepReq >= 0.0f)
            {
                const double tgt = juce::jlimit (0.0, (double) (smpLen - 1), (double) smplrSweepReq * (smpLen - 1));
                if (smplrPos > tgt + 1.0)
                { sweepLeft = juce::jmax (1, (int) (0.25 * sr)); sweepTarget = tgt; sweepRate = (smplrPos - tgt) / (double) sweepLeft; }
                else { smplrPos = tgt; sweepTarget = -1.0; }   // already left of the cue -> just jump
                smplrSweepReq = -1.0f;
            }
            const double hpStep  = (grab && n > 0) ? ((double) handPos - prevHandPos) / (double) n : 0.0;
            const double posCoef = 1.0 - std::exp (-1.0 / (0.022 * sr));   // position smoothing (same as buffer scrub)
            const double manCoef = 1.0 - std::exp (-1.0 / (0.014 * sr));   // read-head glide
            for (int s = 0; s < n; ++s)
            {
                const bool sweeping = (sweepTarget >= 0.0);
                float moveGate = 1.0f;
                if (sweeping)
                {
                    // backwards scratch toward the cue (fast but not instant); plays the audio in reverse
                    smplrPos -= sweepRate;
                    --sweepLeft;
                    if (smplrPos <= sweepTarget || sweepLeft <= 0) { smplrPos = sweepTarget; sweepTarget = -1.0; }
                    curSpeed = (float) (-sweepRate);
                    moveSm += (1.0f - moveSm) * 0.2f;   // audible scratch
                    moveGate = moveSm;
                }
                else if (grab)
                {
                    const double hp = prevHandPos + hpStep * (double) (s + 1);
                    smHandPos += (hp - smHandPos) * posCoef;
                    const double target = grabSmpPos + smHandPos * kSamplesPerRad;   // hand TRAVEL -> sample travel (fwd hand = fwd)
                    const double dl = (target - smplrPos) * manCoef;
                    smplrPos += dl;
                    while (smplrPos >= wrap) smplrPos -= wrap;
                    while (smplrPos < 0.0)   smplrPos += wrap;
                    curSpeed = (float) dl;
                    moveSm += (juce::jlimit (0.0f, 1.0f, (float) (std::abs (dl) / adv)) - moveSm) * 0.08f;   // silent when held still
                    moveGate = moveSm;
                }
                else if (play)
                {
                    smplrPos += adv;
                    if (smplrPos >= wrap) smplrPos -= wrap;                  // loop at the end
                    smplrAngle += rpmInc;
                    if (smplrAngle > juce::MathConstants<double>::twoPi) smplrAngle -= juce::MathConstants<double>::twoPi;
                    moveSm += (1.0f - moveSm) * 0.05f; curSpeed = 1.0f;
                }
                else { moveSm += (0.0f - moveSm) * 0.1f; curSpeed = 0.0f; moveGate = 0.0f; }   // stopped: no advance, silent deck

                const int   i0 = juce::jlimit (0, smpLen - 1, (int) smplrPos);
                const int   i1 = juce::jmin (smpLen - 1, i0 + 1);
                const float fr = (float) (smplrPos - (double) i0);
                const float smp = smpData[i0] * (1.0f - fr) + smpData[i1] * fr;
                const float deck = ((play || grab || sweeping) ? smp : 0.0f) * moveGate;   // silent unless playing, scrubbing or sweeping
                xfSm += (handGate - xfSm) * 0.05f;
                const float inL = L_[s], inR = R_[s];                        // dry / other audio
                if (bMix)
                {
                    bPosSm += (xfPos - bPosSm) * 0.05f;                       // crossfade deck (A) vs dry (B)
                    const float aG = 1.0f - bPosSm, bG = bPosSm;
                    L_[s] = deck * aG + inL * bG;
                    R_[s] = deck * aG + inR * bG;
                }
                else { L_[s] = deck * xfSm; R_[s] = deck * xfSm; }           // deck only, crossfader master cut
                curGate = handGate;
            }
            prevHandPos = (double) handPos;
        }
    };
}
