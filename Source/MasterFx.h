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
        bool  tapeStop = false, tapeRev = false; float tapeStopTime = 0.5f;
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
            const float ra1=rap1.read(ap1S); const float rv1=rpin-0.6f*ra1; rap1.write(rv1); const float rx1=ra1+0.6f*rv1;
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
            const float pk = juce::jmax (std::abs(rl), std::abs(rr));
            if (pk > rvenv) rvenv += (pk-rvenv)*(1 - (float) std::exp(-1.0/(0.005*sr)));
            else            rvenv *= (float) std::exp(-1.0/(0.3*sr));
            const float g = juce::jmin (1.0f, 0.5f / juce::jmax (rvenv, 1e-4f));
            outL = rl*g; outR = rr*g;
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
    };

    class Engine
    {
    public:
        int stretchLatency() const { return tapeStretch.latency(); }
        void prepare (double sr, int block)
        {
            tapeStretch.prepare (sr);
            tapeVari.prepare (sr);
            reverbTank.prepare (sr);
            sampleRate = sr;
            juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, block), 2 };
            djLP.prepare (spec); djLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            djHP.prepare (spec); djHP.setType (juce::dsp::StateVariableTPTFilterType::highpass);
            delayL.prepare (spec); delayR.prepare (spec);
            delayL.setMaximumDelayInSamples ((int) (sr * 3.5) + 4);
            delayR.setMaximumDelayInSamples ((int) (sr * 2.0) + 4);
            wowLP.prepare (spec); wowLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            bdLP.prepare (spec); bdLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            wowDelay.prepare (spec); wowDelay.setMaximumDelayInSamples ((int) (sr * 0.05) + 4);
            fbL = fbR = dLpL = dLpR = 0.0f; gatePhase = 0.0; wowPhase = flutPhase = 0.0; dModPhase = 0.0;
        }

        void process (juce::AudioBuffer<float>& buf, const Params& p, double stepSamples, bool seqRun,
                      const float* revSendL = nullptr, const float* revSendR = nullptr,
                      const float* delSendL = nullptr, const float* delSendR = nullptr)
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
                    djLP.setCutoffFrequency (juce::jlimit (30.0f, 20000.0f, fc));
                    djLP.setResonance (reso);
                }
                else
                {
                    const float fc = 20.0f * std::pow (900.0f, dj);          // 20Hz up to ~18k
                    djHP.setCutoffFrequency (juce::jlimit (20.0f, 18000.0f, fc));
                    djHP.setResonance (reso);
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
            const float driveAmt = 1.0f + p.drive * 8.0f + p.analog * 2.0f;

            for (int i = 0; i < n; ++i)
            {
                float l = L[i], r = R[i];

                // DJ filter
                if (dj < -0.001f) { l = djLP.processSample (0, l); r = djLP.processSample (1, r); }
                else if (dj > 0.001f) { l = djHP.processSample (0, l); r = djHP.processSample (1, r); }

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
                    l += dout * dpLs; r += dout * dpRs;
                }

                // tape wow (slow) + flutter (fast) as a modulated short delay
                if (p.wow > 0.0001f || p.flutter > 0.0001f)
                {
                    wowPhase   += wowInc;   if (wowPhase   >= 1.0) wowPhase   -= 1.0;
                    flutPhase  += flutInc;  if (flutPhase  >= 1.0) flutPhase  -= 1.0;
                    flut2Phase += flut2Inc; if (flut2Phase >= 1.0) flut2Phase -= 1.0;
                    const double TWO_PI = 2.0 * juce::MathConstants<double>::pi;
                    // WOW: slow LFO on the tape speed (read-head position) -> audible pitch wobble, like the Max
                    const float wowMod  = std::sin ((float) (wowPhase * TWO_PI)) * p.wow * 0.006f * (float) sampleRate;   // +-6 ms
                    const float flutMod = (std::sin ((float) (flutPhase * TWO_PI)) * 0.7f
                                        +  std::sin ((float) (flut2Phase * TWO_PI)) * 0.3f) * p.flutter * 0.0012f * (float) sampleRate;
                    const float ds = juce::jlimit (1.0f, (float) (sampleRate * 0.045),
                                                   (float) (sampleRate * 0.015) + wowMod + flutMod);
                    wowDelay.pushSample (0, l); wowDelay.pushSample (1, r);
                    wowDelay.setDelay (ds);
                    l = wowDelay.popSample (0); r = wowDelay.popSample (1);
                }

                // hiss + saturation
                if (p.hiss > 0.0001f) { const float nz = (rng.nextFloat() * 2.0f - 1.0f) * p.hiss * 0.03f; l += nz; r += nz; }
                if (driveAmt > 1.001f) { l = std::tanh (l * driveAmt) / std::tanh (driveAmt); r = std::tanh (r * driveAmt) / std::tanh (driveAmt); }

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
                    L[i] += wl; R[i] += wr;
                }
            }

            // Akai S1000 time stretch — always running on the tape/output buffer
            // (knob 2 = 1.0x neutral). ratio = stretch / 2.
            tapeStretch.process (L, R, n, p.stretch * 0.5f);

            // tape transport: varispeed / tape stop (pulls pitch + speed down to a halt)
            tapeVari.process (L, R, n, p.tapeStop, p.tapeRev, p.tapeStopTime, p.tapeStutter, p.tempo,
                              p.tapeDragging, p.tapeDragSpeed);

            // BREAKDOWN: filter the mix down and dip the level as the crossfader rises
            if (p.breakdown > 0.01f)
            {
                const float fc = 18000.0f * std::pow (0.012f, p.breakdown);   // 18k -> ~220Hz
                bdLP.setCutoffFrequency (juce::jlimit (120.0f, 18000.0f, fc));
                bdLP.setResonance (0.4f + p.breakdown * 0.9f);
                const float g = 1.0f - p.breakdown * 0.35f;                   // gentle level dip
                for (int i = 0; i < n; ++i) { L[i] = bdLP.processSample (0, L[i]) * g; R[i] = bdLP.processSample (1, R[i]) * g; }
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
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delayL { 96000 }, delayR { 96000 }, wowDelay { 4096 };
        ReverbTank reverbTank;
        juce::Random rng;
        TapeStretch tapeStretch;
    public:
        float tapeSpeed() const { return tapeVari.speedNow(); }   // for the cassette reels
    private:
        TapeVari tapeVari;
    };
}
