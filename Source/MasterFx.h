#pragma once
#include <juce_dsp/juce_dsp.h>
#include <cmath>

// ============================================================================
// dlmaster — master bus effects: DJ filter, rhythmic gate, tape delay,
// reverb, and tape coloration (wow/flutter/hiss/saturation).
// ============================================================================
namespace dlmaster
{
    struct Params
    {
        // DJ filter
        float djFilter = 0.0f, djReso = 0.2f;        // -1 LP .. +1 HP
        int   djSource = 2;                          // 0 DRUMS, 1 SYNTHS (filtered pre-FX in the processor), 2 MIX (here, end of chain)
        // gate
        bool  gateOn = false; int gatePattern = 0; float gateLen = 0.5f, gateDepth = 1.0f;
        // delay
        bool  delayOn = true; float delayTime = 2.0f, delayFb = 0.45f, delayAge = 0.3f, delayLevel = 0.6f; bool pingpong = false; bool delaySync = true;
        double ppqStart = 0.0, ppqPerSample = 0.0;   // host transport (for the beat-locked gate)
        int   gateTarget = 0;                         // 0 MIX, 1 BASS+MIX, 2 SYNTHS
        // reverb
        bool  reverbOn = true; int reverbType = 0; float revSize = 0.3f, revDecay = 4.0f, revTone = 0.6f, revLevel = 0.6f;
        // tape
        float wow = 0.0f, flutter = 0.0f, hiss = 0.0f, analog = 0.0f, stretch = 2.0f;
        // tape transport (varispeed / tape stop)
        bool  tapeStop = false, tapeRev = false; float tapeStopTime = 2.0f;
        int   tapeStutter = 0; double tempo = 120.0;   // stutter subdivision (0 off..5 = 1/16)
        bool  tapeDragging = false; float tapeDragSpeed = 1.0f;   // cassette varispeed drag
        // BREAKDOWN crossfader (0 = full, 1 = filtered/dropped)
        float breakdown = 0.0f;
        // master drive
        float drive = 0.0f;
    };

    // Real-time Akai S1000-style time stretch running on the tape (output) buffer:
    // overlapping Hann grains read at natural pitch; the grain anchor walks the
    // record buffer at 1/ratio, so time changes while pitch is preserved. Adds a
    // small fixed latency (one grain) — the "tiny delay" on the output.
    class TapeStretch
    {
    public:
        void prepare (double sr)
        {
            L = juce::jmax (4096, (int) (sr * 1.0));
            for (int c = 0; c < 2; ++c) { cb[c].assign ((size_t) L, 0.0f); }
            writeIdx = 0; hopCounter = 0;
            for (auto& g : grains) g = {};
            anchorDelay = (double) W;
            if ((int) win.size() != W)
            {
                win.resize ((size_t) W);
                for (int i = 0; i < W; ++i)
                    win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0 * juce::MathConstants<double>::pi * i / (W - 1));
            }
        }
        int latency() const { return 0; }      // bypasses cleanly at neutral, so no fixed latency

        void process (float* L_, float* R_, int n, float ratio)
        {
            ratio = juce::jlimit (0.25f, 8.0f, ratio);
            const bool engage = std::abs (ratio - 1.0f) > 0.06f;   // knob 2 = neutral -> clean passthrough
            const int H = W / 2;                                   // 50% overlap
            // higher stretch -> shorter loop window -> faster, more obvious stutter
            const double maxWin = (double) W * (2.0 + 10.0 / juce::jmax (1.0f, ratio));
            for (int i = 0; i < n; ++i)
            {
                cb[0][(size_t) writeIdx] = L_[i];
                cb[1][(size_t) writeIdx] = R_[i];

                if (! engage)
                {
                    for (auto& g : grains) g.active = false;       // keep armed, pass audio through dry
                    anchorDelay = (double) W; hopCounter = 0;
                }
                else
                {
                    if (--hopCounter <= 0)
                    {
                        hopCounter = H;
                        Grain& g = grains[nextGrain]; nextGrain ^= 1;
                        g.active = true; g.age = 0;
                        g.pos = (double) writeIdx - anchorDelay; while (g.pos < 0) g.pos += L;
                        anchorDelay += (double) H * (1.0 - 1.0 / ratio);     // walk the record buffer
                        if (anchorDelay > maxWin || anchorDelay > L - W) anchorDelay = (double) W;  // loop -> stutter
                        if (anchorDelay < W) anchorDelay = (double) W;
                    }
                    float oL = 0.0f, oR = 0.0f;
                    for (auto& g : grains)
                    {
                        if (! g.active) continue;
                        double rp = g.pos + g.age; rp -= std::floor (rp / L) * L;
                        const int i0 = (int) rp; const float fr = (float) (rp - i0);
                        const int i1 = (i0 + 1) % L;
                        const float wv = win[(size_t) g.age];
                        oL += (cb[0][(size_t) i0] + (cb[0][(size_t) i1] - cb[0][(size_t) i0]) * fr) * wv;
                        oR += (cb[1][(size_t) i0] + (cb[1][(size_t) i1] - cb[1][(size_t) i0]) * fr) * wv;
                        if (++g.age >= W) g.active = false;
                    }
                    L_[i] = oL; R_[i] = oR;
                }
                if (++writeIdx >= L) writeIdx = 0;
            }
        }

    private:
        struct Grain { bool active = false; int age = 0; double pos = 0.0; };
        static constexpr int W = 2048;               // grain / splice length (S1000 flavour)
        int L = 44100, writeIdx = 0, hopCounter = 0, nextGrain = 0;
        double anchorDelay = (double) W;
        std::vector<float> cb[2], win;
        Grain grains[2];
    };

    // Tape transport: varispeed + tape-stop. Reads a record buffer at a ramping
    // speed (1 = normal, 0 = stopped, -1 = reverse) so pitch and time pull down/up
    // like a tape machine spinning up or coming to a halt.
    class TapeVari
    {
    public:
        void prepare (double sr)
        {
            sampleRate = sr;
            L = juce::jmax (4096, (int) (sr * 10.0));       // ~10 s buffer for 1-bar stutter at slow tempo
            cb[0].assign ((size_t) L, 0.0f); cb[1].assign ((size_t) L, 0.0f);
            writeIdx = 0; readPos = 0.0; speed = 1.0; engaged = false;
            trate = 1.0; tlag = 0.0; tjl = 0.0; tjx = 0.0; thp = false;
            stLoop = 0.0; stPos = 0.0; stActive = false;
        }

        // stutter: 0 off, 1 = 1 bar, 2 = 1/2, 3 = 1/4, 4 = 1/8, 5 = 1/16
        void process (float* Lp, float* Rp, int n, bool stop, bool rev, float stopTime, int stutter, double tempo,
                      bool dragging = false, float dragSpeed = 1.0f)
        {
            const double target = stop ? 0.0 : (rev ? -1.0 : 1.0);
            const double coef = 1.0 - std::exp (-1.0 / (juce::jmax (0.02f, stopTime) * sampleRate));
            static const double subBeats[6] = { 0.0, 4.0, 2.0, 1.0, 0.5, 0.25 };
            const double beat = 60.0 / juce::jmax (40.0, tempo) * sampleRate;
            const double stWin = juce::jmin ((double) (L - 64), beat * subBeats[juce::jlimit (0, 5, stutter)]);

            for (int i = 0; i < n; ++i)
            {
                cb[0][(size_t) writeIdx] = Lp[i];
                cb[1][(size_t) writeIdx] = Rp[i];

                // --- STUTTER: loop the last window while a subdivision key is held ---
                if (stutter > 0 && stWin > 64.0)
                {
                    if (! stActive) { stActive = true; stLoop = stWin; stPos = 0.0; stAnchor = (double) writeIdx - stWin; }
                    const double rp = std::fmod (stAnchor + stPos + (double) L * 4.0, (double) L);
                    const int i0 = (int) rp; const float fr = (float) (rp - i0); const int i1 = (i0 + 1) % L;
                    Lp[i] = cb[0][(size_t) i0] + (cb[0][(size_t) i1] - cb[0][(size_t) i0]) * fr;
                    Rp[i] = cb[1][(size_t) i0] + (cb[1][(size_t) i1] - cb[1][(size_t) i0]) * fr;
                    stPos += 1.0; if (stPos >= stLoop) stPos -= stLoop;
                    if (++writeIdx >= L) writeIdx = 0;
                    continue;
                }
                stActive = false;
                juce::ignoreUnused (target, coef);

                // --- VARISPEED / TAPE-STOP / REVERSE with Max tape physics (tlag/trate) ---
                auto readBehind = [&] (int ch, double lag) {
                    double rp = (double) writeIdx - lag; rp -= std::floor (rp / L) * L;
                    const int i0 = (int) rp; const float fr = (float) (rp - i0); const int i1 = (i0 + 1) % L;
                    return cb[(size_t) ch][(size_t) i0] + (cb[(size_t) ch][(size_t) i1] - cb[(size_t) ch][(size_t) i0]) * fr; };
                const bool held = stop || rev || dragging;
                const double maxlag = (double) (L - 64);
                const double inertia = 1.0 - std::exp (-1.0 / (sampleRate * 0.06));   // 60 ms motor inertia
                const double ttgt = dragging ? (double) dragSpeed
                                   : held     ? (rev ? -1.0 : 0.0)
                                              : (1.0 + std::min (1.0, tlag / (sampleRate * 0.08)));  // catch up to live
                trate += (ttgt - trate) * inertia;
                tlag = juce::jlimit (0.0, maxlag, tlag + (1.0 - trate));
                if (! held && tlag < 0.5) tlag = 0.0;
                const bool threl = thp && ! held; thp = held;               // just released -> snap to live
                if (threl) { tjl = tlag; tjx = 1.0; tlag = 0.0; trate = 1.0; }
                float oL = (tlag < 0.5) ? Lp[i] : readBehind (0, tlag);
                float oR = (tlag < 0.5) ? Rp[i] : readBehind (1, tlag);
                if (tjx > 0.0)   // 10 ms crossfade from the released spot back to live (no slur)
                {
                    oL = oL * (float) (1.0 - tjx) + readBehind (0, tjl) * (float) tjx;
                    oR = oR * (float) (1.0 - tjx) + readBehind (1, tjl) * (float) tjx;
                    tjx -= 1.0 / (sampleRate * 0.01); if (tjx < 0.0) tjx = 0.0;
                }
                Lp[i] = oL; Rp[i] = oR;
                if (++writeIdx >= L) writeIdx = 0;
            }
        }

        float speedNow() const { return (float) trate; }   // current tape speed for the reels

    private:
        double sampleRate = 44100.0, readPos = 0.0, speed = 1.0;
        int L = 44100, writeIdx = 0;
        bool engaged = false;
        double trate = 1.0, tlag = 0.0, tjl = 0.0, tjx = 0.0; bool thp = false;   // Max tape physics
        double stLoop = 0.0, stPos = 0.0, stAnchor = 0.0; bool stActive = false;
        std::vector<float> cb[2];
    };

    // ======================================================================
    // Cassette TAPE — ported verbatim from the Max gen~ tape section: varispeed
    // / tape-stop / reverse with motor inertia, rhythmic STUTTER with space-echo
    // wear, WOW + FLUTTER read-head modulation, worn-tape coloration, hiss, and
    // an S950/S1000 granular time-STRETCH.  Runs last, on the output buffer.
    // ======================================================================
    class TapeEngine
    {
    public:
        void prepare (double sr)
        {
            sampleRate = sr;
            tapCap = juce::jmax (4096, (int) (sr * 22.5) + 4);   // Max tmaxl ~ 980000 (22 s)
            strCap = juce::jmax (4096, (int) (sr * 2.2)  + 4);   // stretch buffer ~2 s
            for (int c = 0; c < 2; ++c) { tap[c].assign ((size_t) tapCap, 0.0f); str[c].assign ((size_t) strCap, 0.0f); }
            reelHistCap = tapCap + strCap;                      // covers the max varispeed + stretch lag
            reelHist.assign ((size_t) reelHistCap, 0.0f);
            tapW = strW = 0;
            reset();
        }
        void reset()
        {
            trate = 1; tlag = 0; tsact = 0; tst = 0; tsS = 1000; tsb = 0; tsprev = 0; thp = 0; tjx = 0; tjl = 0;
            twa = tfa = twph = tfn = tfn2 = tmod = tmodp = 0;
            tdg = tdn = tdn2 = tdf = tdf2 = tdt = tdz = 0; tdgn = 1;
            tf1L = tf2L = tf1R = tf2R = thpL = thpR = tgr = tdh1 = tdh2 = 0;
            tact = thg = thn1 = thn2 = 0;
            sga = 0; sgb = 1024; saS = sbS = splay = 2048; strm = 0; strPrev = false; strAnchor = 0; sp = 0.0;
            lastTspos = 1.0e9; kicks = 0; reel = 1.0f; reelAng = 0.0; reelTsPrev = 0.0;
            reelHistW = 0; reelAngOut = 0.0;
            if (! reelHist.empty()) std::fill (reelHist.begin(), reelHist.end(), 0.0f);
        }
        float reelSpeed()    const { return reel; }    // cassette reel speed (incl. stutter hitch)
        double reelPhase()   const { return reelAngOut; } // reel angle delayed to the OUTPUT - matches what is heard
        int   stutterKicks() const { return kicks; }   // ++ on each stutter-loop restart
        // tape record buffer (continuous master history) - the DJ deck snapshots this when it slides out
        const float* tapData (int ch) const { return tap[(size_t) juce::jlimit (0, 1, ch)].data(); }
        int   tapCapacity()  const { return tapCap; }
        int   tapWrite()     const { return tapW; }

        void process (float* Lp, float* Rp, int n,
                      float wow, float flut, float hiss, float stretchKnob,
                      bool hold, bool rev, float spd, int stut, double tempo,
                      float stopTime, bool stopping)
        {
            const double sr = sampleRate, twopi = 6.283185307179586;
            const double tmaxl = (double) (tapCap - 64);
            auto nz = [this] { return (double) rng.nextFloat() * 2.0 - 1.0; };
            const double stramt  = juce::jlimit (0.0, 15.0, (double) stretchKnob);  // S1000 amount
            // OFF at knob 0 (completely disconnected: no capture, no read, no latency). Turn the knob up
            // to engage the frozen-buffer stretch; amount grows with the knob.
            const double strgTgt = (stretchKnob > 0.5f) ? 1.0 : 0.0;
            static const double sub[6] = { 0, 4, 2, 1, 0.5, 0.25 };

            for (int i = 0; i < n; ++i)
            {
                const double tpl = Lp[i], tpr = Rp[i];
                tap[0][(size_t) tapW] = (float) tpl; tap[1][(size_t) tapW] = (float) tpr;

                // ---- transport: varispeed / tape-stop / reverse ----
                const double thx = (hold || rev) ? 1.0 : 0.0;
                const double ttgt = (thx > 0.5) ? (rev ? -1.0 : (double) spd)
                                                : (1.0 + std::min (1.0, tlag / (sr * 0.08)));
                // motor inertia: 60 ms normally, but a long slur (≈ stopTime) when braking to a
                // STOP, so the pitch - and the reels, which follow trate - coast down gradually
                const double motorTc = (stopping && ttgt == 0.0) ? juce::jmax (0.05, (double) stopTime * 0.3) : 0.06;
                trate += (ttgt - trate) * (1.0 - std::exp (-1.0 / (sr * motorTc)));
                tlag = juce::jlimit (0.0, tmaxl, tlag + (1.0 - trate));
                tlag = tlag * (((thx > 0.5) || (tlag >= 0.5)) ? 1.0 : 0.0);

                // ---- stutter (hold a subdivision key to loop the last slice) ----
                const double tbeat = 60.0 / std::max (tempo, 40.0) * sr;
                const double tssz  = std::min (tbeat * sub[juce::jlimit (0, 5, stut)], tmaxl * 0.45);
                const double tson  = (stut >= 1) ? 1.0 : 0.0;
                if (tson > 0.5 && (tsact < 0.5 || std::abs (tsS - std::max (tssz, 64.0)) > 1.0))
                { tsact = 1; tst = 0; tsS = std::max (tssz, 64.0); tsb = tlag; }
                tsact = tsact * tson;
                tst  += tsact;
                const double tspos = tst - std::floor (tst / std::max (tsS, 1.0)) * tsS;
                const double tslag = tsb + tst + tsS - tspos;
                if (tsact > 0.5 && tslag > tmaxl - tsS) { tst = 0; tsb = 0; }
                if (tsact > 0.5 && tspos < 2.0 && lastTspos >= 2.0) ++kicks;   // reel hitch per loop
                lastTspos = tspos;
                tlag = tsact * std::min (tslag, tmaxl) + (1.0 - tsact) * tlag;
                const double tsw = tsact * juce::jlimit (0.0, 1.0, std::min (tspos, tsS - tspos) / 96.0) + (1.0 - tsact);
                if (tsprev > 0.5 && tsact < 0.5) { tjl = tlag; tjx = 1; tlag = 0; }   // stutter released
                tsprev = tsact;
                if (thp > 0.5 && thx < 0.5) { tjl = tlag; tjx = 1; tlag = 0; trate = 1; }   // transport released
                thp = thx;
                tjx = std::max (tjx - 1.0 / (sr * 0.01), 0.0);                // 10 ms crossfade back to live
                trate = (tsact > 0.5) ? 1.0 : trate;

                // ---- wow (slow) + flutter (fast) as read-head modulation ----
                twa += (wow  * 0.006  * sr - twa) * 0.0005;
                tfa += (flut * 0.0012 * sr - tfa) * 0.0005;
                twph = std::fmod (twph + 0.55 / sr, 1.0);
                tfn  += (nz() - tfn) * 0.003; tfn2 += (tfn - tfn2) * 0.003;
                tmod = twa * (1.0 + std::sin (twopi * twph)) + tfa * (1.0 + juce::jlimit (-1.0, 1.0, tfn2 * 12.0));

                // ---- space-echo wear (grows the longer a stutter is held) ----
                tdg = tsact * std::min (tdg + 1.0 / (sr * 7.0), 1.0);
                tdn += (nz() - tdn) * 0.0006; tdn2 += (tdn - tdn2) * 0.0006;
                tdf += (nz() - tdf) * 0.01;   tdf2 += (tdf - tdf2) * 0.01;
                const double tdmod = tdg * (1.0 + juce::jlimit (-1.0, 1.0, tdn2 * 25.0)) * 0.006 * sr
                                   + tdg * tdg * (1.0 + juce::jlimit (-1.0, 1.0, tdf2 * 6.0)) * 0.0007 * sr;

                // ---- tape read ----
                const double tdl = tlag + tmod + tdmod;
                const bool   tdirect = tdl < 0.5;
                double trl = tdirect ? tpl : (double) tapRead (0, std::max (tdl, 0.0));
                double trr = tdirect ? tpr : (double) tapRead (1, std::max (tdl, 0.0));
                if (tjx > 0.0)
                { trl = trl * (1.0 - tjx) + (double) tapRead (0, std::max (tjl + tmod, 0.0)) * tjx;
                  trr = trr * (1.0 - tjx) + (double) tapRead (1, std::max (tjl + tmod, 0.0)) * tjx; }
                const double tgain = (thx > 0.5) ? juce::jlimit (0.0, 1.0, std::abs (trate) * 3.0) : 1.0;
                double tol = trl * tsw * tgain, tor = trr * tsw * tgain;

                // ---- worn-tape coloration while stuttering ----
                const double tdw = std::min (tdg * 30.0, 1.0);
                const double tfc = 16000.0 * std::pow (0.07, tdg);
                const double tfk = 1.0 - std::exp (-twopi * tfc / sr);
                tf1L += tfk * (tol - tf1L); tf2L += tfk * (tf1L - tf2L);
                tf1R += tfk * (tor - tf1R); tf2R += tfk * (tf1R - tf2R);
                const double thc = 1.0 - std::exp (-twopi * (20.0 + 320.0 * tdg) / sr);
                thpL += thc * (tf2L - thpL); thpR += thc * (tf2R - thpR);
                const double tdrv = 1.0 + 5.0 * tdg * tdg;
                const double twL = std::tanh ((tf2L - thpL) * tdrv) / tdrv * (1.0 + tdg);
                const double twR = std::tanh ((tf2R - thpR) * tdrv) / tdrv * (1.0 + tdg);
                tgr += (std::abs (nz()) - tgr) * 0.08;
                const double tcrk = 1.0 - tdg * tdg * 0.6 * tgr;
                if (tdt <= 0.0 && std::abs (nz()) < tdg * tdg * 3.0 / sr)
                { tdt = sr * (0.01 + 0.08 * std::abs (nz())); tdz = 0.25 + 0.7 * tdg * std::abs (nz()); }
                tdt = std::max (tdt - 1.0, 0.0);
                tdgn += ((1.0 - tdz * (tdt > 0.0 ? 1.0 : 0.0)) - tdgn) * 0.01;
                const double tdlv = (1.0 - 0.5 * tdg) * tcrk * tdgn;
                tol = tol * (1.0 - tdw) + twL * tdlv * tdw;
                tor = tor * (1.0 - tdw) + twR * tdlv * tdw;
                tdh1 += (nz() - tdh1) * 0.35; tdh2 += (tdh1 - tdh2) * 0.03;
                tol += (tdh1 - tdh2) * tdg * 0.012; tor += (tdh2 - tdh1) * tdg * 0.012;

                // ---- hiss (while audio plays; fades 5 s after it stops) ----
                tact = (std::abs (tpl) + std::abs (tpr) > 0.0005) ? sr * 5.0 : std::max (tact - 1.0, 0.0);
                thg += ((tact > 0.0 ? 1.0 : 0.0) - thg) * (1.0 - std::exp (-1.0 / (sr * 0.15)));
                thn1 += (nz() - thn1) * 0.45; thn2 += (thn1 - thn2) * 0.02;
                const double thz = (thn1 - thn2) * hiss * hiss * 0.05 * thg;

                // ---- S950/S1000 granular STRETCH: a FROZEN-BUFFER ISLAND ----
                // While the stretch is OFF, str[] is a rolling ~1.5 s recording of the mix (so there is
                // always fresh material to capture) and the stretch contributes NOTHING - it is completely
                // disconnected, no read, no latency. The MOMENT it engages we FREEZE the buffer (stop
                // writing) and play that captured recording back, time-stretched and looping, from its own
                // playhead. Nothing is added to the buffer while engaged, and the live mix is never touched -
                // the effect sits on an island. On disengage the buffer resumes recording and the stretch
                // output vanishes (strm -> 0), snapping back to the live mix.
                const bool strEng = strgTgt > 0.5;
                if (! strEng) { str[0][(size_t) strW] = (float) tol; str[1][(size_t) strW] = (float) tor; }  // record only when OFF
                if (strEng && ! strPrev) { strAnchor = strW; sga = 0.0; sgb = 1024.0; saS = sbS = splay = 0.0; }  // capture + reset grains
                strPrev = strEng;
                double sgl = 0.0, sgr = 0.0;
                if (strEng)
                {
                    // AKAI S1000 granular time-stretch on the frozen capture. Two 2048-sample grains (50%
                    // overlap, Hann). Within a grain the read advances at rate 1, so PITCH IS PRESERVED; at
                    // each grain boundary the source pointer only steps forward by Ha < grain, so grains are
                    // DUPLICATED to lengthen time (the metallic comb/grain-scan character). Bigger knob =
                    // more duplication = more stretch (up to ~10x).
                    const double grainN = 2048.0;
                    const double capLen = std::min ((double) (strCap - 4), sampleRate * 1.5);
                    const double factor = 1.0 + stramt * 0.6;               // stretch factor (knob 15 ~ 10x = 1000%)
                    const double Ha     = 1024.0 / factor;                  // source step per grain boundary (< 1024 => duplicate)
                    const double wrap   = std::max (capLen - grainN, 1.0);
                    sga += 1.0; if (sga >= grainN) { sga = 0.0; saS = splay; splay += Ha; if (splay >= wrap) splay -= wrap; }
                    sgb += 1.0; if (sgb >= grainN) { sgb = 0.0; sbS = splay; splay += Ha; if (splay >= wrap) splay -= wrap; }
                    const double posA = saS + sga, posB = sbS + sgb;        // forward read within each grain (rate 1 -> pitch kept)
                    const double dA = std::max (capLen - posA, 1.0);       // distance behind the frozen anchor
                    const double dB = std::max (capLen - posB, 1.0);
                    // LINEAR (trapezoidal/triangular) crossfade - as the early Akai hardware did, not a Hann
                    // window: two offset ramps sum to unity and give the harder, comb-filtered grain character
                    const double wA = 1.0 - std::fabs (2.0 * sga / grainN - 1.0);
                    const double wB = 1.0 - std::fabs (2.0 * sgb / grainN - 1.0);
                    sgl = strReadAt (0, strAnchor, dA) * wA + strReadAt (0, strAnchor, dB) * wB;
                    sgr = strReadAt (1, strAnchor, dA) * wA + strReadAt (1, strAnchor, dB) * wB;
                    sgl = std::round (sgl * 2048.0) / 2048.0; sgr = std::round (sgr * 2048.0) / 2048.0;   // 12-bit crunch
                }
                strm += (strgTgt - strm) * 0.0015;
                const double o1 = (tol + thz) * (1.0 - strm) + sgl * strm;
                const double o2 = (tor + thz * 0.9 + (nz() * 0.1) * thz) * (1.0 - strm) + sgr * strm;
                Lp[i] = (float) o1; Rp[i] = (float) o2;

                // reel-speed signal for the cassette graphic (Max out6, catch-up term dropped)
                const double tmp = tmod - tmodp; tmodp = tmod;
                reel = (float) ((trate - tmp) * (1.0 - tsact) + tsact * (tspos < 2.0 ? 4.0 : 0.0) + tsact);

                // ACCUMULATE the actual reel ANGLE from the real tape motion so the cassette
                // graphic matches what's heard: it winds at the tape speed (trate - so stop
                // slurs it to a halt, reverse winds it back, varispeed slows it), and while
                // stuttering it follows the looped slice - forward through the slice then a
                // snap back at each loop point (the "forward and back" stutter action).
                const double kAng = 2.55 / sr;                 // rad/sample at tape speed 1
                double reelDelta;
                if (tsact > 0.5)
                {
                    double d = tspos - reelTsPrev;             // +~1 across the slice, big -ve at the loop wrap
                    reelDelta = juce::jlimit (-std::max (tsS, 1.0), 4.0, d);
                }
                else reelDelta = trate;                        // normal / stop-slur / reverse / varispeed
                reelTsPrev = tspos;
                reelAng += reelDelta * kAng;
                if (reelAng >  twopi) reelAng -= twopi;         // keep bounded (float-precision safe)
                if (reelAng < -twopi) reelAng += twopi;

                // The reel follows the LIVE tape motion (the stretch is now a frozen island, and the
                // varispeed read-lag used to grow unbounded during a held reverse/stop and freeze the
                // graphic a few seconds in). So the reels keep winding for as long as the effect is held.
                reelAngOut = reelAng;

                if (++tapW >= tapCap) tapW = 0;
                if (! strEng) { if (++strW >= strCap) strW = 0; }   // freeze the stretch write head while engaged
            }
        }

    private:
        inline float tapRead (int ch, double d)
        {
            double rp = (double) tapW - d; rp -= std::floor (rp / tapCap) * tapCap;
            int i0 = (int) rp; float fr = (float) (rp - i0); int i1 = i0 + 1; if (i1 >= tapCap) i1 = 0;
            return tap[(size_t) ch][(size_t) i0] + (tap[(size_t) ch][(size_t) i1] - tap[(size_t) ch][(size_t) i0]) * fr;
        }
        inline float strRead (int ch, double d) { return strReadAt (ch, strW, d); }
        inline float strReadAt (int ch, int ref, double d)   // read d samples behind a fixed anchor (frozen buffer)
        {
            double rp = (double) ref - d; rp -= std::floor (rp / strCap) * strCap;
            int i0 = (int) rp; float fr = (float) (rp - i0); int i1 = i0 + 1; if (i1 >= strCap) i1 = 0;
            return str[(size_t) ch][(size_t) i0] + (str[(size_t) ch][(size_t) i1] - str[(size_t) ch][(size_t) i0]) * fr;
        }
        double sampleRate = 44100.0;
        int tapCap = 44100, strCap = 44100, tapW = 0, strW = 0;
        std::vector<float> tap[2], str[2];
        juce::Random rng;
        double trate = 1, tlag = 0, tsact = 0, tst = 0, tsS = 1000, tsb = 0, tsprev = 0, thp = 0, tjx = 0, tjl = 0;
        double twa = 0, tfa = 0, twph = 0, tfn = 0, tfn2 = 0, tmod = 0, tmodp = 0;
        double tdg = 0, tdn = 0, tdn2 = 0, tdf = 0, tdf2 = 0, tdt = 0, tdz = 0, tdgn = 1;
        double tf1L = 0, tf2L = 0, tf1R = 0, tf2R = 0, thpL = 0, thpR = 0, tgr = 0, tdh1 = 0, tdh2 = 0;
        double tact = 0, thg = 0, thn1 = 0, thn2 = 0;
        double sga = 0, sgb = 1024, saS = 2048, sbS = 2048, splay = 2048, strm = 0, lastTspos = 1.0e9;
        bool strPrev = false;   // stretch engaged last sample? (edge-detect the capture)
        int  strAnchor = 0;     // frozen write position captured when the stretch engaged
        double sp = 0.0;        // stretch playhead within the frozen capture (samples)
        int kicks = 0; float reel = 1.0f;
        double reelAng = 0.0;        // accumulated reel angle (rad), follows the real tape motion
        double reelTsPrev = 0.0;     // previous stutter read position, for the per-sample slice delta
        // reel-angle history, read back at the OUTPUT lag so the cassette matches the HEARD audio
        std::vector<float> reelHist; int reelHistCap = 0, reelHistW = 0;
        double reelAngOut = 0.0;     // reelAng delayed to the output/read position (what reelPhase returns)
    };

    // Dual reverb ported verbatim from the Max device: a 4-line FDN (Hadamard feedback,
    // two input diffusers, pre-delay, per-line damping) for the "SPRING"/room sound,
    // blended with a Dattorro figure-of-eight PLATE tank. Shared SIZE/DECAY/TONE/LEVEL,
    // with an AGC limiter on the wet output. reverbType 0 = spring/room, 1 = plate.
    class ReverbTank
    {
    public:
        void prepare (double sr)
        {
            sampleRate = sr;
            auto mk = [] (DL& d, double maxSamps) { d.init ((int) std::ceil (maxSamps) + 8); };
            const double rscMax = 0.18 + 2.3;
            mk (rpre, 1 + 0.03 * sr);
            mk (rap1, 0.0047 * sr * 1.5); mk (rap2, 0.0036 * sr * 1.5);
            mk (rd0, 0.0297 * rscMax * sr); mk (rd1, 0.0371 * rscMax * sr);
            mk (rd2, 0.0411 * rscMax * sr); mk (rd3, 0.0473 * rscMax * sr);
            const double p = sr / 29761.0 * 1.5;        // psc max
            mk (pid1, 142*p); mk (pid2, 107*p); mk (pid3, 379*p); mk (pid4, 277*p);
            mk (pmA, 932*p); mk (pdA, 4453*p); mk (paA, 1800*p); mk (pdA2, 3720*p);
            mk (pmB, 932*p); mk (pdB, 4453*p); mk (paB, 2656*p); mk (pdB2, 3163*p);
            reset();
        }
        void reset()
        {
            for (DL* d : { &rpre,&rap1,&rap2,&rd0,&rd1,&rd2,&rd3,
                           &pid1,&pid2,&pid3,&pid4,&pmA,&pdA,&paA,&pdA2,&pmB,&pdB,&paB,&pdB2 }) d->clear();
            rl0=rl1=rl2=rl3=0; pbw=pdmA=pdmB=pfbA=pfbB=0; plph=0; rvts=rvenv=0;
            for (auto& z : sdz) z = 0.0f;
        }
        void setParams (float size, float decay, float tone, int type)
        {
            const double sr = sampleRate, tp = juce::MathConstants<double>::twoPi;
            const float rsize = juce::jlimit (0.0f, 1.0f, size);
            const float rdec  = juce::jmax (0.05f, decay);
            const float rtone = juce::jlimit (0.0f, 1.0f, tone);
            typeTarget = (type == 0) ? 0.0f : 1.0f;
            const double rsc = 0.18 + rsize * 2.3;
            preS = 1 + rsize * 0.03 * sr;
            ap1S = 0.0047 * sr * (0.5 + rsize); ap2S = 0.0036 * sr * (0.5 + rsize);
            rL[0]=0.0297*rsc*sr; rL[1]=0.0371*rsc*sr; rL[2]=0.0411*rsc*sr; rL[3]=0.0473*rsc*sr;
            rdc = (float) (1 - std::exp (-tp * (1800 + rtone * 14000) / sr));
            for (int i=0;i<4;++i) rg[i] = (float) std::pow (10.0, -3.0 * rL[i] / (rdec * sr));
            psc  = sr / 29761.0 * (0.55 + rsize * 0.95);
            pbwc = (float) (1 - std::exp (-tp * (3500 + rtone * 15000) / sr));
            pg   = (float) juce::jmin (0.985, std::pow (10.0, -3.0 * (5300 * psc) / (rdec * sr)));
            pdmp = (float) (1 - std::exp (-tp * (1500 + rtone * 11000) / sr));
            pexc = 12 * psc;
        }
        void process (float in, float level, float& outL, float& outR)
        {
            const double sr = sampleRate, tp = juce::MathConstants<double>::twoPi;
            // ---- FDN / room ("spring") ----
            rpre.write (in);
            const float rpin = rpre.read (preS);
            // SPRING dispersion: a cascade of first-order allpasses gives the Roland Space-Echo "boing" chirp
            float sdin = rpin;
            for (int k = 0; k < 10; ++k) { const float y = -0.62f * sdin + sdz[k]; sdz[k] = sdin + 0.62f * y; sdin = y; }
            const float ra1=rap1.read(ap1S); const float rv1=sdin-0.6f*ra1; rap1.write(rv1); const float rx1=ra1+0.6f*rv1;
            const float ra2=rap2.read(ap2S); const float rv2=rx1 -0.6f*ra2; rap2.write(rv2); const float rx2=ra2+0.6f*rv2;
            const float ro0=rd0.read(rL[0]), ro1=rd1.read(rL[1]), ro2=rd2.read(rL[2]), ro3=rd3.read(rL[3]);
            rl0+=rdc*(ro0-rl0); rl1+=rdc*(ro1-rl1); rl2+=rdc*(ro2-rl2); rl3+=rdc*(ro3-rl3);
            const float rha=rl0+rl1, rhb=rl0-rl1, rhc=rl2+rl3, rhd=rl2-rl3;
            rd0.write (rx2 + rg[0]*(rha+rhc)*0.5f);
            rd1.write (rx2 + rg[1]*(rhb+rhd)*0.5f);
            rd2.write (      rg[2]*(rha-rhc)*0.5f);
            rd3.write (      rg[3]*(rhb-rhd)*0.5f);
            // ---- Dattorro PLATE ----
            pbw += pbwc*(rpin - pbw);
            const float pz1=pid1.read(142*psc); const float pw1=pbw-0.75f*pz1; pid1.write(pw1); const float py1=pz1+0.75f*pw1;
            const float pz2=pid2.read(107*psc); const float pw2=py1-0.75f*pz2; pid2.write(pw2); const float py2=pz2+0.75f*pw2;
            const float pz3=pid3.read(379*psc); const float pw3=py2-0.625f*pz3; pid3.write(pw3); const float py3=pz3+0.625f*pw3;
            const float pz4=pid4.read(277*psc); const float pw4=py3-0.625f*pz4; pid4.write(pw4); const float pdif=pz4+0.625f*pw4;
            plph += tp*0.9/sr; if (plph>tp) plph-=tp;
            const float pinA = pdif + pfbB*pg;
            const float pzA=pmA.read(672*psc + pexc*(1+std::sin((float)plph)));
            const float pwA=pinA+0.7f*pzA; pmA.write(pwA); const float pyA=pzA-0.7f*pwA; pdA.write(pyA);
            const float poA=pdA.read(4453*psc); pdmA+=pdmp*(poA-pdmA); const float pxA=pdmA*pg;
            const float pzA2=paA.read(1800*psc); const float pwA2=pxA-0.5f*pzA2; paA.write(pwA2); const float pyA2=pzA2+0.5f*pwA2; pdA2.write(pyA2);
            pfbA=pdA2.read(3720*psc);
            const float pinB = pdif + pfbA*pg;
            const float pzB=pmB.read(908*psc + pexc*(1+std::cos((float)plph)));
            const float pwB=pinB+0.7f*pzB; pmB.write(pwB); const float pyB=pzB-0.7f*pwB; pdB.write(pyB);
            const float poB=pdB.read(4217*psc); pdmB+=pdmp*(poB-pdmB); const float pxB=pdmB*pg;
            const float pzB2=paB.read(2656*psc); const float pwB2=pxB-0.5f*pzB2; paB.write(pwB2); const float pyB2=pzB2+0.5f*pwB2; pdB2.write(pyB2);
            pfbB=pdB2.read(3163*psc);
            const float plL = pdB.read(266*psc)+pdB.read(2974*psc)-paB.read(1913*psc)+pdB2.read(1996*psc)-pdA.read(1990*psc)-paA.read(187*psc)-pdA2.read(1066*psc);
            const float plR = pdA.read(353*psc)+pdA.read(3627*psc)-paA.read(1228*psc)+pdA2.read(2673*psc)-pdB.read(2111*psc)-paB.read(335*psc)-pdB2.read(121*psc);
            // ---- blend SPRING/PLATE + AGC limiter ----
            rvts += (typeTarget - rvts)*0.001f;
            float rl = ((rl0+rl2)*0.7f*(1-rvts) + plL*0.8f*rvts) * level;
            float rr = ((rl1+rl3)*0.7f*(1-rvts) + plR*0.8f*rvts) * level;
            // gentle soft-clip (the old AGC limiter pumped/ducked the tail, which is what sounded wrong)
            outL = std::tanh (rl); outR = std::tanh (rr);
            juce::ignoreUnused (sr);
        }

    private:
        struct DL {
            std::vector<float> b; int w=0, cap=0;
            void init (int c){ cap=juce::jmax(8,c); b.assign((size_t)cap,0.0f); w=0; }
            void clear(){ std::fill(b.begin(),b.end(),0.0f); w=0; }
            inline float read (double d) const {
                double rp=(double)w-d; while(rp<0) rp+=cap;
                int i0=(int)rp % cap; const float fr=(float)(rp-std::floor(rp));
                int i1=i0+1; if(i1>=cap) i1=0;
                return b[(size_t)i0] + (b[(size_t)i1]-b[(size_t)i0])*fr;
            }
            inline void write (float x){ b[(size_t)w]=x; if(++w>=cap) w=0; }
        };
        DL rpre,rap1,rap2,rd0,rd1,rd2,rd3;
        DL pid1,pid2,pid3,pid4,pmA,pdA,paA,pdA2,pmB,pdB,paB,pdB2;
        double sampleRate=44100.0;
        double preS=1,ap1S=1,ap2S=1,rL[4]={1,1,1,1},psc=1,pexc=0,plph=0;
        float rdc=0.5f,rg[4]={0,0,0,0},pbwc=0,pg=0,pdmp=0;
        float rl0=0,rl1=0,rl2=0,rl3=0,pbw=0,pdmA=0,pdmB=0,pfbA=0,pfbB=0;
        float rvts=0,rvenv=0,typeTarget=0;
        float sdz[12] = { 0 };   // spring dispersion allpass states
    };

    class Engine
    {
    public:
        int stretchLatency() const { return 0; }   // cassette TapeEngine bypasses cleanly at neutral
        void prepare (double sr, int block)
        {
            tapeStretch.prepare (sr);
            tapeVari.prepare (sr);
            tapeEngine.prepare (sr);
            reverbTank.prepare (sr);
            sampleRate = sr;
            juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, block), 2 };
            djLP.prepare (spec); djLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            djHP.prepare (spec); djHP.setType (juce::dsp::StateVariableTPTFilterType::highpass);
            juce::dsp::ProcessSpec fxspec { sr, (juce::uint32) juce::jmax (1, block), 3 };   // ch0 delay, ch1/2 reverb L/R
            djFxLP.prepare (fxspec); djFxLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            djFxHP.prepare (fxspec); djFxHP.setType (juce::dsp::StateVariableTPTFilterType::highpass);
            delayL.prepare (spec); delayR.prepare (spec);
            delayL.setMaximumDelayInSamples ((int) (sr * 3.5) + 4);
            delayR.setMaximumDelayInSamples ((int) (sr * 2.0) + 4);
            wowLP.prepare (spec); wowLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            bdLP.prepare (spec); bdLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            wowDelay.prepare (spec); wowDelay.setMaximumDelayInSamples ((int) (sr * 0.05) + 4);
            fbL = fbR = dLpL = dLpR = 0.0f; gatePhase = 0.0; wowPhase = flutPhase = 0.0; dModPhase = 0.0;
            tapeWetL.assign ((size_t) juce::jmax (1, block), 0.0f);
            tapeWetR.assign ((size_t) juce::jmax (1, block), 0.0f);
            tapeMixSm = 0.0f;
        }

        void process (juce::AudioBuffer<float>& buf, const Params& p, double stepSamples, bool seqRun,
                      const float* revSendL = nullptr, const float* revSendR = nullptr,
                      const float* delSendL = nullptr, const float* delSendR = nullptr,
                      const float* scGain = nullptr,   // sidechain duck gain per sample (MIX mode), applied pre-tape
                      const float* scKickL = nullptr, const float* scKickR = nullptr,   // exempt kick, added post-duck
                      const float* fxGate = nullptr)   // FX-gate gain per sample, applied to the reverb/delay returns
        {
            const int n = buf.getNumSamples();
            auto* L = buf.getWritePointer (0);
            auto* R = buf.getNumChannels() > 1 ? buf.getWritePointer (1) : L;

            // --- DJ filter (one knob: LP to the left, HP to the right) ---
            const float dj = p.djFilter;
            const float reso = 0.2f + p.djReso * 1.2f;
            if (std::abs (dj) > 0.001f)
            {
                if (dj < 0.0f)
                {
                    const float fc = 20000.0f * std::pow (0.0012f, -dj);     // 20k down to ~24Hz
                    djLP.setCutoffFrequency (juce::jlimit (30.0f, 20000.0f, fc));   djLP.setResonance (reso);
                    djFxLP.setCutoffFrequency (juce::jlimit (30.0f, 20000.0f, fc)); djFxLP.setResonance (reso);
                }
                else
                {
                    const float fc = 20.0f * std::pow (900.0f, dj);          // 20Hz up to ~18k
                    djHP.setCutoffFrequency (juce::jlimit (20.0f, 18000.0f, fc));   djHP.setResonance (reso);
                    djFxHP.setCutoffFrequency (juce::jlimit (20.0f, 18000.0f, fc)); djFxHP.setResonance (reso);
                }
            }

            // --- rhythmic gate (ported from the Max device): bar-locked pattern + duty + depth ---
            static const double gsubT[9] = { 4, 2, 4, 4, 4, 3, 6, 6, 6 };   // steps per bar per pattern
            const int    gpatI = juce::jlimit (0, 8, p.gatePattern);
            const double gsub  = gsubT[gpatI];

            // tape delay (ported from the Max device): tempo-synced beat selector OR free time,
            // age-driven wow/flutter, darkening, dropouts, hiss, age-dependent saturation + makeup
            static const double dMult[6] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 };   // beat fractions
            const double dBeat = stepSamples * 4.0;                              // samples per beat
            const double dTgt = p.delaySync
                ? dBeat * dMult[juce::jlimit (0, 5, (int) std::round (p.delayTime))]
                : (0.05 + juce::jlimit (0.0f, 5.0f, p.delayTime) / 5.0 * 0.75) * sampleRate;   // 50..800 ms
            const double dMaxTap = juce::jmin (sampleRate * 1.95, 299000.0);

            // reverb params -> ported tank (SPRING FDN / PLATE), set once per block
            reverbTank.setParams (p.revSize, p.revDecay, p.revTone, p.reverbType);

            const float wowDepth = p.wow * 0.012f + p.flutter * 0.003f;
            const float wowInc  = (float) (0.55 / sampleRate);   // wow: slow pitch drift (Max rate)
            const float flutInc = (float) (17.0 / sampleRate);   // flutter: fast
            const float flut2Inc= (float) (34.0 / sampleRate);   // + a faster shimmer component
            juce::ignoreUnused (wowDepth);
            // Neve-style console saturation: asymmetric (even + odd harmonics) and gain-
            // compensated so turning DRIVE up adds warmth/harmonics WITHOUT getting louder.
            const float satD  = 1.0f + p.drive * 3.5f;             // drive gain
            const float satB  = 0.10f * p.drive;                   // asymmetry bias -> even harmonics
            const float satDC = std::tanh (satB * satD);           // DC offset to recentre
            // makeup calibrated so a -12 dBFS reference level stays constant as DRIVE rises
            // (quiet signals unchanged, peaks compress) - the "volume-compensated" console feel
            const float satMk = 1.0f + p.drive * 3.46f - p.drive * p.drive * 1.14f;

            for (int i = 0; i < n; ++i)
            {
                float l = L[i], r = R[i];

                // (DJ filter is applied at the END of the chain when SOURCE = MIX - see after the tape;
                //  for SOURCE = DRUMS/SYNTHS it is applied per-bus in the processor, before this stage.)

                // rhythmic gate (Max port): bar-phase pattern, LENGTH duty, DEPTH, smoothed
                {
                    const double beatPos = p.ppqStart + (double) i * p.ppqPerSample;
                    const double barPh = beatPos * 0.25 - std::floor (beatPos * 0.25);   // 0..1 over a 4/4 bar
                    const double gpos = barPh * gsub;
                    const long   gidx = (long) std::floor (gpos);
                    const float  gfr  = (float) (gpos - gidx);
                    const long   gtri = gidx - (long) std::floor (gidx / 3.0) * 3;
                    float gstep = 1.0f;
                    switch (gpatI)
                    {
                        case 2: gstep = (gidx != 1); break;
                        case 3: gstep = (gidx != 2); break;
                        case 4: gstep = (gidx == 0 || gidx == 3); break;
                        case 7: gstep = (gtri != 1); break;
                        case 8: gstep = (gtri != 2); break;
                        default: gstep = 1.0f; break;   // 0,1,5,6 -> every step
                    }
                    const float gtg = 1.0f - p.gateDepth * ((gfr >= p.gateLen || gstep < 0.5f) ? 1.0f : 0.0f);
                    gSm += (gtg - gSm) * 0.0045f;
                    const float gg = p.gateOn ? gSm : 1.0f;
                    l *= gg; r *= gg;
                }

                // tape delay (Max port): mono tape loop, wow/flutter + dropouts + hiss + saturation
                if (p.delayOn)
                {
                    auto noise = [this] { return rng.nextFloat() * 2.0f - 1.0f; };   // -1..1
                    const float age = p.delayAge;
                    // delay is a SEND: its input is the per-channel delay-send bus (not the full mix)
                    const float din = delSendL ? (delSendL[i] + (delSendR ? delSendR[i] : delSendL[i])) * 0.5f
                                               : (l + r) * 0.5f;
                    dts += (dTgt - dts) * 0.00015;                              // glide to the new time
                    dWowPh = std::fmod (dWowPh + (0.45 + age * 0.5) / sampleRate, 1.0);
                    dFlPh  = std::fmod (dFlPh  + (6.5  + age * 3.0) / sampleRate, 1.0);
                    dRnd  += (noise() - dRnd) * 0.0004f;
                    const double dmod = age * (std::sin (6.2831853 * dWowPh) * 0.0045
                                              + std::sin (6.2831853 * dFlPh) * 0.0007 + dRnd * 0.012) * sampleRate;
                    const float dtap = delayL.popSample (0, (float) juce::jlimit (4.0, dMaxTap, dts + dmod), true);
                    // darken (age lowpass) then DC-block (highpass) -> the repeats' tone
                    const float lpCut = 1.0f - std::exp (-6.2831853f * (11000.0f - age * 8800.0f) / (float) sampleRate);
                    dLpf += lpCut * (dtap - dLpf);
                    dHpf += 0.008f * (dLpf - dHpf);
                    const float dsig = dLpf - dHpf;
                    // dropouts (more with age)
                    if (dDropCt <= 0.0f && age > 0.45f && noise() > 1.0f - (age - 0.45f) * 0.0006f)
                        dDropCt = (float) (sampleRate * (0.03 + std::abs (noise()) * 0.15));
                    dDropCt -= 1.0f;
                    dDg += ((dDropCt > 0.0f ? 0.08f : 1.0f) - dDg) * 0.003f;
                    // hiss only while the delay is in use
                    dAct = (std::abs (din) > 0.0005f) ? (float) (sampleRate * 5) : juce::jmax (dAct - 1.0f, 0.0f);
                    dHg += ((dAct > 0.0f ? 1.0f : 0.0f) - dHg) * (1.0f - std::exp (-1.0f / (float) (sampleRate * 0.15)));
                    const float dhiss = noise() * age * age * 0.006f * dHg;
                    // feedback write with age-dependent tape saturation
                    delayL.pushSample (0, std::tanh ((din + dsig * p.delayFb * dDg) * (1.0f + age * 2.5f)) / (1.0f + age * 1.3f) + dhiss);
                    dLms += ((1.0f) - dLms) * 0.002f;
                    const float dout = dsig * dDg * p.delayLevel * dLms * (1.0f + age);
                    // ping-pong: flip side every delay period
                    ppacc += 1.0; if (ppacc >= dts) { ppacc -= dts; ppSide = 1.0f - ppSide; }
                    const float dpp = p.pingpong ? 1.0f : 0.0f;
                    dpLs += ((dpp * ppSide       + (1.0f - dpp)) - dpLs) * 0.02f;
                    dpRs += ((dpp * (1.0f-ppSide)+ (1.0f - dpp)) - dpRs) * 0.02f;
                    const float fg = fxGate ? fxGate[i] : 1.0f;   // FX gate cuts the delay OUTPUT too
                    float doutF = dout;                            // SOURCE = SYNTHS: DJ filter the delay return too
                    if (p.djSource == 1 && dj < -0.001f) doutF = djFxLP.processSample (0, dout);
                    else if (p.djSource == 1 && dj > 0.001f) doutF = djFxHP.processSample (0, dout);
                    l += doutF * dpLs * fg; r += doutF * dpRs * fg;
                }

                // WOW / FLUTTER / HISS are applied by the cassette TapeEngine at the very end (Max order)
                if (p.drive > 0.001f)
                {
                    l = (std::tanh ((l + satB) * satD) - satDC) / satMk;
                    r = (std::tanh ((r + satB) * satD) - satDC) / satMk;
                }

                L[i] = l; R[i] = r;
            }

            // reverb is a SEND: fed by the per-channel reverb-send bus. The ported tank
            // (Max FDN "spring" blended with a Dattorro plate) takes a mono send, returns stereo.
            if (p.reverbOn && p.revLevel > 0.0001f)
            {
                for (int i = 0; i < n; ++i)
                {
                    const float inL = revSendL ? revSendL[i] : L[i];
                    const float inR = revSendR ? revSendR[i] : (revSendL ? revSendL[i] : R[i]);
                    float wl, wr;
                    reverbTank.process ((inL + inR) * 0.5f, p.revLevel, wl, wr);
                    const float fg = fxGate ? fxGate[i] : 1.0f;   // FX gate cuts the reverb OUTPUT too
                    if (p.djSource == 1 && dj < -0.001f) { wl = djFxLP.processSample (1, wl); wr = djFxLP.processSample (2, wr); }   // SYNTHS: filter the reverb return
                    else if (p.djSource == 1 && dj > 0.001f) { wl = djFxHP.processSample (1, wl); wr = djFxHP.processSample (2, wr); }
                    L[i] += wl * fg; R[i] += wr * fg;
                }
            }

            // Cassette TAPE (verbatim Max port): varispeed / tape-stop / reverse, stutter + space-echo wear,
            // wow + flutter, worn-tape coloration, hiss and the S950/S1000 granular time-stretch.
            //
            // PARALLEL WET PATH: the cassette NEVER delays the dry main audio. The engine always runs on a
            // COPY of the mix (so its buffer/reels stay fed and "run behind the scenes"), producing a WET
            // signal that carries the varispeed/stretch/stutter read-lag. We only crossfade the output to
            // that wet signal while a cassette effect is engaged; the moment every effect is off we return
            // to the LIVE dry mix - instantly, undelayed, untouched. (No PDC: the dry path has zero latency.)
            {
                const bool  hold = p.tapeStop || p.tapeDragging;   // held = pulled to a speed (stop = speed 0)
                const bool  rev  = p.tapeRev;
                const float spd  = p.tapeDragging ? p.tapeDragSpeed : 0.0f;
                const bool  stopping = p.tapeStop && ! p.tapeDragging;   // braking to a halt -> slur

                if ((int) tapeWetL.size() < n) { tapeWetL.assign ((size_t) n, 0.0f); tapeWetR.assign ((size_t) n, 0.0f); }
                float* wL = tapeWetL.data();
                float* wR = tapeWetR.data();
                // SIDECHAIN (MIX mode): duck the full post-FX mix (reverb/delay/drive are already in L/R),
                // then add the exempt kick. The TAPE is fed from the UN-ducked mix (+kick), so the cassette
                // buffer we hear while a tape effect is engaged is exempt from the compressor.
                for (int i = 0; i < n; ++i)
                {
                    const float g  = scGain  ? scGain[i]  : 1.0f;
                    const float kl = scKickL ? scKickL[i] : 0.0f;
                    const float kr = scKickR ? scKickR[i] : 0.0f;
                    wL[i] = L[i] + kl;            // tape source: un-ducked full mix + kick
                    wR[i] = R[i] + kr;
                    L[i]  = L[i] * g + kl;        // dry path: ducked mix + exempt kick
                    R[i]  = R[i] * g + kr;
                }
                tapeEngine.process (wL, wR, n, p.wow, p.flutter, p.hiss, p.stretch, hold, rev, spd, p.tapeStutter, p.tempo,
                                    p.tapeStopTime, stopping);

                // engaged = anything the cassette does to the sound (stretch off its "dry" detent at knob 2,
                // tape-stop/drag/reverse, a held stutter, or wow/flutter/hiss dialled in). Otherwise -> dry.
                const bool stretchOn = p.stretch > 0.5f;   // off at knob 0 (disconnected) - see strgTgt
                const bool tapeOn = hold || rev || (p.tapeStutter > 0) || stretchOn
                                    || p.wow > 0.001f || p.flutter > 0.001f || p.hiss > 0.001f;
                const float mixTarget = tapeOn ? 1.0f : 0.0f;
                const float mixCoef = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.008));   // ~8 ms crossfade
                for (int i = 0; i < n; ++i)
                {
                    tapeMixSm += (mixTarget - tapeMixSm) * mixCoef;
                    L[i] = L[i] * (1.0f - tapeMixSm) + wL[i] * tapeMixSm;
                    R[i] = R[i] * (1.0f - tapeMixSm) + wR[i] * tapeMixSm;
                }
            }

            // BREAKDOWN: filter the mix down and dip the level as the crossfader rises
            if (p.breakdown > 0.01f)
            {
                const float fc = 18000.0f * std::pow (0.012f, p.breakdown);   // 18k -> ~220Hz
                bdLP.setCutoffFrequency (juce::jlimit (120.0f, 18000.0f, fc));
                bdLP.setResonance (0.4f + p.breakdown * 0.9f);
                const float g = 1.0f - p.breakdown * 0.35f;                   // gentle level dip
                for (int i = 0; i < n; ++i) { L[i] = bdLP.processSample (0, L[i]) * g; R[i] = bdLP.processSample (1, R[i]) * g; }
            }

            // DJ filter on the TOTAL mix at the very END of the chain (SOURCE = MIX): everything -
            // synths, drums, reverb, delay, tape - passes through it. (DRUMS/SYNTHS filter pre-FX upstream.)
            if (p.djSource == 2 && std::abs (dj) > 0.001f)
            {
                if (dj < 0.0f) for (int i = 0; i < n; ++i) { L[i] = djLP.processSample (0, L[i]); R[i] = djLP.processSample (1, R[i]); }
                else { const float mk = 1.0f + dj * 1.4f;   // HP makeup: compensate the low-end lost as the knob sweeps up
                       for (int i = 0; i < n; ++i) { L[i] = djHP.processSample (0, L[i]) * mk; R[i] = djHP.processSample (1, R[i]) * mk; } }
            }
        }

    private:
        double sampleRate = 44100.0, gatePhase = 0.0, wowPhase = 0.0, flutPhase = 0.0, flut2Phase = 0.0, dModPhase = 0.0;
        float  fbL = 0.0f, fbR = 0.0f, dLpL = 0.0f, dLpR = 0.0f;
        // Max-style tape delay state
        double dts = 4800.0, dWowPh = 0.0, dFlPh = 0.0, ppacc = 0.0;
        float  dRnd = 0.0f, dLpf = 0.0f, dHpf = 0.0f, dDg = 1.0f, dAct = 0.0f, dHg = 0.0f, dLms = 1.0f;
        float  dDropCt = 0.0f, ppSide = 0.0f, dpLs = 1.0f, dpRs = 1.0f;
        float  gSm = 1.0f;     // smoothed gate gain
        juce::dsp::StateVariableTPTFilter<float> djLP, djHP, wowLP, bdLP;
        juce::dsp::StateVariableTPTFilter<float> djFxLP, djFxHP;   // DJ filter on reverb+delay returns when SOURCE = SYNTHS
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delayL { 96000 }, delayR { 96000 }, wowDelay { 4096 };
        ReverbTank reverbTank;
        juce::Random rng;
        TapeStretch tapeStretch;
        TapeEngine  tapeEngine;
        std::vector<float> tapeWetL, tapeWetR;   // scratch: cassette WET path (parallel, never delays dry)
        float tapeMixSm = 0.0f;                  // smoothed dry->wet crossfade (0 = live dry, 1 = full tape)
    public:
        float tapeSpeed()      const { return tapeEngine.reelSpeed(); }     // cassette reel speed
        double tapeReelPhase() const { return tapeEngine.reelPhase(); }    // accumulated reel angle (matches audio)
        int   tapeStutterKicks() const { return tapeEngine.stutterKicks(); } // reel hitch counter
        // tape record buffer, for the DJ deck to snapshot when it slides out (no second buffer / no extra CPU)
        const float* tapeData (int ch) const { return tapeEngine.tapData (ch); }
        int   tapeBufCap()    const { return tapeEngine.tapCapacity(); }
        int   tapeBufWrite()  const { return tapeEngine.tapWrite(); }
    private:
        TapeVari tapeVari;
    };
}
