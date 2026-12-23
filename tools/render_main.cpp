#include "../Source/PluginProcessor.h"
#include "../Source/ChordDb.h"
#include "../Source/ChordMarkov.h"
#include "../Source/BassDb.h"
#include "../Source/BassMarkov.h"
#include "../Source/MelodyDb.h"
#include "../Source/MelodyMarkov.h"
#include "../Source/Tb303Voice.h"
#include "../Source/Sh101Voice.h"
#include <set>
#include "../Source/PluginEditor.h"
#include "../Source/LedSelector.h"
#include <juce_gui_basics/juce_gui_basics.h>

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    DigilordAudioProcessor proc;
    proc.prepareToPlay (44100.0, 512);

    if (std::getenv ("DL_ENVTEST"))   // SH-101 envelope: hold then release, print output peak over time
    {
        dlsh101::Engine e; e.prepare (48000, 512);
        dlsh101::Params p; p.sus = 1.0f; p.atk = 0.0f; p.dec = 0.3f; p.rel = 0.2f; p.vca = 0; p.cutoff = 2200.0f; p.saw = 1.0f;
        juce::AudioBuffer<float> buf (2, 512);
        auto peak = [&] { float m = 0; for (int i = 0; i < buf.getNumSamples(); ++i) m = std::max (m, std::fabs (buf.getSample (0, i))); return m; };
        e.noteOn (60);
        for (int b = 0; b < 12; ++b) { buf.clear(); e.renderBlock (buf, p, 0.0f); }
        printf ("held peak=%.4f\n", peak());
        e.noteOff (60);
        for (int b = 0; b < 500; ++b) { buf.clear(); e.renderBlock (buf, p, 0.0f); if (b % 50 == 0) printf ("rel b=%d (%.2fs) peak=%.5f\n", b, b*512/48000.0, peak()); }
        return 0;
    }
    // SIDECHAIN: full-mix duck via masterFx, kick exempt, tape exempt (set DL_SCTEST=1).
    if (std::getenv ("DL_SCTEST"))
    {
        dlmaster::Engine fx; fx.prepare (48000.0, 512);
        const int N = 512;
        std::vector<float> gfull (N, 0.0f), gopen (N, 1.0f), kick (N, 0.0f), zero (N, 0.0f);
        kick[20] = 1.0f;   // exempt kick impulse at sample 20
        auto mk = [] (float stretch) { dlmaster::Params p {}; p.delayOn=false; p.reverbOn=false; p.gateOn=false;
            p.djFilter=0; p.drive=0; p.stretch=stretch; p.wow=0; p.flutter=0; p.hiss=0; p.tempo=120; return p; };
        auto fill = [&] (juce::AudioBuffer<float>& b, float v) { for (int i=0;i<N;++i){ b.setSample(0,i,v); b.setSample(1,i,v);} };
        // FULL duck (scGain=0), tape OFF: the mix tone is silenced, only the exempt kick remains
        { juce::AudioBuffer<float> b (2, N); fill (b, 0.5f); auto p = mk (0.0f);
          fx.process (b, p, 1000.0, false, nullptr,nullptr,nullptr,nullptr, gfull.data(), kick.data(), kick.data());
          float toneLvl=0, kickLvl=0; for(int i=0;i<N;++i){ if(i!=20) toneLvl=std::max(toneLvl,std::fabs(b.getSample(0,i))); else kickLvl=std::fabs(b.getSample(0,i)); }
          printf ("SC full duck, tape off: mix tone level=%.3f (expect ~0), kick=%.3f (expect ~1)\n", toneLvl, kickLvl); }
        // OPEN (scGain=1): the mix tone passes
        { juce::AudioBuffer<float> b (2, N); fill (b, 0.5f); auto p = mk (0.0f);
          fx.process (b, p, 1000.0, false, nullptr,nullptr,nullptr,nullptr, gopen.data(), zero.data(), zero.data());
          printf ("SC open      : mix tone level=%.3f (expect ~0.5)\n", std::fabs (b.getSample (0, 100))); }
        return 0;
    }
    // KEY DETECTION: entering a C major scale should read as C MAJOR, not a mode (set DL_KEYTEST=1).
    if (std::getenv ("DL_KEYTEST"))
    {
        static const char* kS[5] = { "PENTA","PHRYG","DORIAN","MAJOR","MINOR" };
        static const char* kN[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
        proc.uiActiveVoice.store (2);   // MELODY voice is the one being viewed/played
        auto detect = [&] (std::vector<int> pcs) {
            for (int v=0;v<4;++v) for (int s=0;s<DigilordAudioProcessor::kRollSteps;++s) proc.voiceSeq[v][s].store(-1);
            for (size_t i=0;i<pcs.size();++i) proc.voiceSeq[2][i].store(60 + pcs[i]);
            proc.updateKeyDetection();
            int k=proc.detectedKey.load(), sc=proc.detectedScale.load();
            return std::string(k<0?"(none)":(std::string(kN[k])+" "+kS[juce::jlimit(0,4,sc)])); };
        printf ("C major {0,2,4,5,7,9,11} -> %s (want C MAJOR)\n", detect({0,2,4,5,7,9,11}).c_str());
        printf ("A natural minor {9,11,0,2,4,5,7} -> %s (want A MINOR)\n", detect({9,11,0,2,4,5,7}).c_str());
        printf ("A phrygian {9,10,0,2,4,5,7} -> %s\n", detect({9,10,0,2,4,5,7}).c_str());
        printf ("C major DESCENDING {11,9,7,5,4,2,0} -> %s (want C MAJOR)\n", detect({11,9,7,5,4,2,0}).c_str());
        // C major in melody but CHORDS voice also holds some notes (pollution)
        for (int v=0;v<4;++v) for (int s=0;s<DigilordAudioProcessor::kRollSteps;++s) proc.voiceSeq[v][s].store(-1);
        { int cmaj[7]={0,2,4,5,7,9,11}; for (int i=0;i<7;++i) proc.voiceSeq[2][i].store(60+cmaj[i]); }
        proc.voiceSeq[0][0].store(60+9); proc.voiceSeq[0][1].store(60+0); proc.voiceSeq[0][2].store(60+4);   // chords Am-ish
        proc.updateKeyDetection();
        printf ("C major melody + Am chords -> %s %s\n", kN[juce::jlimit(0,11,proc.detectedKey.load())], kS[juce::jlimit(0,4,proc.detectedScale.load())]);
        // REGRESSION: switching INST SEL (uiActiveVoice) must NOT change the detected key - it is
        // read from the MELODY track only. Same notes as above; flip the viewed voice and re-detect.
        proc.uiActiveVoice.store (2); proc.updateKeyDetection();
        const int km = proc.detectedKey.load(), sm = proc.detectedScale.load();
        proc.uiActiveVoice.store (0); proc.updateKeyDetection();   // select CHORDS
        const int kc = proc.detectedKey.load(), sc2 = proc.detectedScale.load();
        proc.uiActiveVoice.store (1); proc.updateKeyDetection();   // select BASS
        const int kb = proc.detectedKey.load(), sb = proc.detectedScale.load();
        printf ("INST SEL melody=%s%s chords=%s%s bass=%s%s -> %s\n",
                kN[juce::jlimit(0,11,km)], kS[juce::jlimit(0,4,sm)],
                kN[juce::jlimit(0,11,kc)], kS[juce::jlimit(0,4,sc2)],
                kN[juce::jlimit(0,11,kb)], kS[juce::jlimit(0,4,sb)],
                (km==kc && km==kb && sm==sc2 && sm==sb) ? "UNCHANGED (pass)" : "CHANGED (FAIL)");
        return 0;
    }
    // TB-303 gate + slide calibration: normal note gates ~50% of a step; slide glides in exactly
    // ~60 ms, independent of tempo (set DL_TB303=1).
    if (std::getenv ("DL_TB303"))
    {
        const double sr = 48000.0;
        dltb303::Engine eng; eng.prepare (sr, 64);
        dltb303::Params p; p.slideMs = 60.0f;
        juce::AudioBuffer<float> buf (2, 1);
        auto step1 = [&] { buf.clear(); eng.renderBlock (buf, p); };
        step1();   // one block so curSlideMs picks up p.slideMs

        // GATE: 125 ms step (a 16th at 120 BPM) -> 50% gate = 62.5 ms. Measure when the gate closes.
        const double stepSamples = sr * 60.0 / 120.0 / 4.0;      // 16th-note at 120 BPM
        const float gateSamp = 0.5f * (float) stepSamples;
        eng.noteOn (60, false, false, false, gateSamp);
        int closeAt = -1;
        for (int i = 0; i < (int) stepSamples * 2; ++i) { step1(); if (! eng.testGateOpen()) { closeAt = i + 1; break; } }
        printf ("GATE: closed at %d samples = %.1f ms (want %.1f ms, 50%% of a %.1f ms step)\n",
                closeAt, 1000.0 * closeAt / sr, 1000.0 * gateSamp / sr, 1000.0 * stepSamples / sr);

        // SLIDE: play C2 (held), then slide to C3; measure how long tbf takes to reach the target.
        eng.allOff();
        eng.noteOn (48, false, false, false, 0.0f);             // held (gate stays open)
        for (int i = 0; i < 2000; ++i) step1();                 // let pitch settle at C2
        const double target = 440.0 * std::pow (2.0, (60 - 69) / 12.0);
        eng.noteOn (60, false, true, false, 0.0f);              // slide up to C3 (legato)
        int reach = -1;
        for (int i = 0; i < (int) (sr * 0.2); ++i)
        { step1(); if (! eng.testSliding() || std::abs (eng.testFreq() - target) < target * 0.002) { reach = i + 1; break; } }
        printf ("SLIDE: reached target in %d samples = %.1f ms (want ~60 ms); gate still open = %s\n",
                reach, 1000.0 * reach / sr, eng.testGateOpen() ? "yes (legato)" : "no");
        return 0;
    }
    // MELODY TB MODE: the SH-101 engine, with TB MODE on, must gate ~50% of a step and slide 60 ms
    // on a tie (set DL_MELTB=1) - the same TB behaviour as the Bass.
    if (std::getenv ("DL_MELTB"))
    {
        const double sr = 48000.0;
        dlsh101::Engine eng; eng.prepare (sr, 64);
        dlsh101::Params p; p.tbMode = true; p.glide = 0.0f;
        juce::AudioBuffer<float> buf (1, 1);
        auto step1 = [&] { buf.clear(); eng.renderBlock (buf, p, 0.0f); };
        step1();
        const double stepSamples = sr * 60.0 / 120.0 / 4.0;      // 6000 = 16th at 120 BPM
        // GATE: 1-step note -> 50% gate
        eng.noteOn (60, 0.5f * (float) stepSamples);
        int closeAt = -1; for (int i = 0; i < (int) stepSamples * 2; ++i) { step1(); if (! eng.testGateOpen()) { closeAt = i + 1; break; } }
        printf ("MEL TB gate: closed at %.1f ms (want ~62.5)\n", 1000.0 * closeAt / sr);
        // SLIDE: held note then a tie (overlap) -> 60 ms glide
        eng.allOff(); eng.noteOn (48, 0.0f);               // held
        for (int i = 0; i < 3000; ++i) step1();
        eng.noteOn (60, 0.0f);                              // overlap (gate still open) -> tie -> slide
        const double target = 440.0 * std::pow (2.0, (60 - 69) / 12.0);
        int reach = -1; for (int i = 0; i < (int) (sr * 0.2); ++i) { step1(); if (std::abs (eng.testFreq() - target) < target * 0.003) { reach = i + 1; break; } }
        printf ("MEL TB slide: reached target in %.1f ms (want ~60); gate open=%s\n", 1000.0 * reach / sr, eng.testGateOpen() ? "yes" : "no");
        return 0;
    }
    // KEY LOCK: with lock ON, regenerating a melody keeps every voice in the master scale and does
    // NOT disturb the bass (DL_LOCKTEST=1).
    if (std::getenv ("DL_LOCKTEST"))
    {
        using P = DigilordAudioProcessor;
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        setp ("master_lock", 1.0f); setp ("master_key", 5.0f); setp ("master_scale", 4.0f);   // F minor, locked
        setp ("generate_notes", 12.0f); setp ("generate_dens", 1.0f);
        // F natural minor pitch classes: F G Ab Bb C Db Eb = 5,7,8,10,0,1,3
        std::set<int> scalePc = {5,7,8,10,0,1,3};
        auto inScale = [&] (int v) { int bad=0,tot=0; for (int s=0;s<64;++s){ int n=proc.voiceSeq[v][s].load(); if(n>=0){++tot; if(!scalePc.count(n%12))++bad;} } return std::make_pair(tot,bad); };
        proc.uiActiveVoice.store (1); proc.generateNotes();
        std::vector<int> bass0; for (int s=0;s<64;++s) bass0.push_back (proc.voiceSeq[1][s].load());
        proc.uiActiveVoice.store (2);
        for (int t=0;t<3;++t){ proc.generateNotes(); auto [tot,bad]=inScale(2); printf("melody gen %d: %d notes, %d out-of-scale\n",t,tot,bad); }
        std::vector<int> bass1; for (int s=0;s<64;++s) bass1.push_back (proc.voiceSeq[1][s].load());
        printf ("bass unchanged after 3 melody regens: %s\n", (bass0==bass1) ? "YES" : "NO");
        return 0;
    }
    // MELODY-FIRST HARMONY: the melody is the anchor; the bass must follow it, re-rooting each beat on
    // the melody's pitch class, and the melody itself must be left untouched (DL_HARMLOCK=1).
    if (std::getenv ("DL_HARMLOCK"))
    {
        using P = DigilordAudioProcessor;
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        setp ("master_lock", 1.0f); setp ("master_key", 5.0f); setp ("master_scale", 4.0f);   // F minor, locked
        setp ("generate_notes", 12.0f); setp ("generate_dens", 1.0f);
        for (int s = 0; s < P::kRollSteps; ++s)   // clear every voice first
        { for (int v=0;v<5;++v){ proc.voiceSeq[v][s].store(-1); proc.voiceLen[v][s].store(1); }
          for (int k=0;k<3;++k) proc.chordPoly[s][k].store(-1); }
        // Lay a MELODY with a known pitch class on each quarter-beat: F Ab C Eb, repeating.
        const int melPcs[4] = { 5, 8, 0, 3 };
        for (int b = 0; b < 16; ++b) { const int s = b * 4; proc.voiceSeq[2][s].store (60 + melPcs[b % 4]); proc.voiceLen[2][s].store (2); }
        // BASS should now follow the melody.
        proc.uiActiveVoice.store (1); proc.generateNotes();
        int beats=0, rooted=0;
        for (int b=0;b<16;++b){ const int s=b*4; const int n=proc.voiceSeq[1][s].load(); if(n<0) continue; ++beats; if(n%12==melPcs[b%4])++rooted; }
        printf ("BASS follows MELODY: %d/%d beat-downbeats rooted on the melody pitch class\n", rooted, beats);
        // The melody is the anchor: generating the bass must never alter it.
        bool melOk=true; for(int b=0;b<16;++b){ const int s=b*4; if(proc.voiceSeq[2][s].load()!=60+melPcs[b%4]) melOk=false; }
        printf ("MELODY untouched by bass gen: %s\n", melOk?"YES":"NO");
        return 0;
    }
    // ACID MELODY: starts from the uploaded-melody corpus (so the tune is audible), then applies the
    // 303 rules - busy density, pedal-root pulses, octave bounces (DL_MELACID=1).
    if (std::getenv ("DL_MELACID"))
    {
        using P = DigilordAudioProcessor;
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        setp ("master_lock", 1.0f); setp ("master_key", 0.0f); setp ("master_scale", 4.0f);   // C minor
        setp ("generate_notes", 12.0f); setp ("generate_dens", 1.0f); setp ("generate_acid", 1.0f);
        proc.uiActiveVoice.store (2);
        const int vlen = juce::jlimit (1, P::kRollSteps, (int) std::round (proc.apvts.getRawParameterValue ("melody_steps")->load()));
        int sum=0, step0rest=0, iters=20;
        for (int t=0; t<iters; ++t)
        {
            proc.generateNotes();
            int n=0, root=0, acc=0; std::set<int> pcs;
            for (int s=0;s<vlen;++s){ int p=proc.voiceSeq[2][s].load(); if(p>=0){++n; pcs.insert(p%12); if(p%12==0)++root; if(proc.voiceAcc[2][s].load())++acc;} }
            sum += n; if (proc.voiceSeq[2][0].load()<0) ++step0rest;
            if (t<2) printf ("acid mel %d: %d notes/%d steps, %d root, %d distinct pc, %d accents\n", t, n, vlen, root, (int)pcs.size(), acc);
        }
        printf ("ACID MELODY: avg density %.0f%%, step-1 rest %d/%d runs\n", 100.0*sum/(iters*vlen), step0rest, iters);
        return 0;
    }
    // SAVE STATE: the chosen drum kit (built-in index AND the custom-kit flag) must survive a full
    // getStateInformation -> setStateInformation round-trip, i.e. a device reload / default preset
    // (DL_STATETEST=1).
    if (std::getenv ("DL_STATETEST"))
    {
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        // Case A: a built-in sampled kit (KIT 8 = index 2), no custom kit.
        setp ("drum_kit", 2.0f); proc.uiCustomKit.store (false);
        juce::MemoryBlock a; proc.getStateInformation (a);
        setp ("drum_kit", 0.0f); proc.uiCustomKit.store (true);                    // clobber
        proc.setStateInformation (a.getData(), (int) a.getSize());
        printf ("built-in kit reload: drum_kit=%.0f (want 2), customKit=%d (want 0)\n",
                proc.apvts.getRawParameterValue ("drum_kit")->load(), proc.uiCustomKit.load() ? 1 : 0);
        // Case B: the CUSTOM drop-in kit active.
        proc.uiCustomKit.store (true); setp ("drum_kit", 1.0f);
        juce::MemoryBlock b; proc.getStateInformation (b);
        proc.uiCustomKit.store (false); setp ("drum_kit", 3.0f);                   // clobber
        proc.setStateInformation (b.getData(), (int) b.getSize());
        printf ("custom kit reload: customKit=%d (want 1), drum_kit=%.0f (want 1)\n",
                proc.uiCustomKit.load() ? 1 : 0, proc.apvts.getRawParameterValue ("drum_kit")->load());
        // Case C: embedded custom-kit AUDIO (as a Default preset carries it) with NO file paths must
        // survive a whole-state round-trip into a FRESH instance - this is what a saved default lost.
        { const int slot = 2, len = 400; std::vector<float> aud ((size_t) len, 0.5f);
          juce::MemoryOutputStream mos; juce::Base64::convertToBase64 (mos, aud.data(), sizeof (float) * (size_t) len);
          juce::XmlElement dp ("DigilordDrumPattern");
          juce::String grid; for (int i = 0; i < 9 * 32; ++i) grid += '0'; dp.setAttribute ("grid", grid);
          dp.setAttribute ("customKit", 1);
          auto* ck = dp.createNewChildElement ("customKit"); auto* ce = ck->createNewChildElement ("c");
          ce->setAttribute ("slot", slot); ce->setAttribute ("rate", 44100.0); ce->setAttribute ("len", len); ce->setAttribute ("data", mos.toString());
          proc.importDrumPatternFile (dp.toString()); }
        juce::MemoryBlock c; proc.getStateInformation (c);
        { DigilordAudioProcessor p2;                                                // brand-new instance
          p2.setStateInformation (c.getData(), (int) c.getSize());
          auto out = juce::parseXML (p2.exportDrumPatternFile());
          int gotLen = 0; const bool active = out && out->getIntAttribute ("customKit") != 0;
          if (out) if (auto* ck2 = out->getChildByName ("customKit")) for (auto* e : ck2->getChildIterator()) if (e->getIntAttribute ("slot") == 2) gotLen = e->getIntAttribute ("len");
          printf ("embedded kit audio reload (fresh instance): slot2 len=%d (want 400), customKit active=%d (want 1)\n", gotLen, active ? 1 : 0); }
        return 0;
    }
    // MELODY 2 (voice 3) must generate like MELODY (voice 2): phrase-mosaic in NORMAL, acid-melody
    // in ACID, in its own register, octave-clamped (DL_MEL2=1).
    if (std::getenv ("DL_MEL2"))
    {
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        setp ("master_lock", 1.0f); setp ("master_key", 0.0f); setp ("master_scale", 4.0f);
        setp ("generate_notes", 12.0f); setp ("generate_dens", 1.0f); setp ("generate_dens_on", 1.0f);
        const int vlen = juce::jlimit (1, DigilordAudioProcessor::kRollSteps, (int) std::round (proc.apvts.getRawParameterValue ("melody_2_steps")->load()));
        for (int mode = 0; mode < 2; ++mode)
        {
            setp ("generate_acid", mode ? 1.0f : 0.0f);
            proc.uiActiveVoice.store (3); proc.generateNotes();
            int n = 0, maxAbs = 0; const int base = 48;
            for (int s = 0; s < vlen; ++s) { int p = proc.voiceSeq[3][s].load(); if (p >= 0) { ++n; maxAbs = std::max (maxAbs, std::abs (p - base)); } }
            printf ("melody 2 %s: %d notes, max |semis from C3| = %d\n", mode ? "ACID " : "NORMAL", n, maxAbs);
        }
        return 0;
    }
    // GENERATE controls: DENSITY scales note count, NOTES limits the pitch palette (DL_GENCTL=1).
    if (std::getenv ("DL_GENCTL"))
    {
        using P = DigilordAudioProcessor;
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        proc.uiActiveVoice.store (2);                 // MELODY
        const int vlen = juce::jlimit (1, P::kRollSteps, (int) std::round (proc.apvts.getRawParameterValue ("melody_steps")->load()));
        setp ("generate_notes", 12.0f);
        printf ("DENSITY -> note count (vlen=%d):\n", vlen);
        for (int d = 0; d <= 10; d += 2)
        { setp ("generate_dens", d / 10.0f); proc.generateNotes();
          int n = 0; for (int s = 0; s < vlen; ++s) if (proc.voiceSeq[2][s].load() >= 0) ++n;
          printf ("  dens %2d -> %d notes\n", d, n); }
        // DENS OFF: the knob is bypassed, every MIDI note position is kept whatever the knob says
        setp ("generate_dens_on", 0.0f);
        printf ("DENS OFF -> note count (should ignore the knob):\n");
        for (int d : { 0, 5, 10 })
        { setp ("generate_dens", d / 10.0f); proc.generateNotes();
          int n = 0; for (int s = 0; s < vlen; ++s) if (proc.voiceSeq[2][s].load() >= 0) ++n;
          printf ("  knob %2d -> %d notes\n", d, n); }
        setp ("generate_dens_on", 1.0f); setp ("generate_dens", 1.0f);
        printf ("NOTES -> distinct pitch classes:\n");
        for (int nn : { 1, 3, 6, 12 })
        { setp ("generate_notes", (float) nn); proc.generateNotes();
          std::set<int> pcs; for (int s = 0; s < vlen; ++s) { int p = proc.voiceSeq[2][s].load(); if (p >= 0) pcs.insert (p % 12); }
          printf ("  notes %2d -> %d distinct pc\n", nn, (int) pcs.size()); }
        return 0;
    }
    // MELODY phrase-mosaic: lines must be GROUNDED in the corpus (most interval trigrams come from
    // real phrases) yet NEW (no verbatim copy of a file) and varied (DL_MELMK=1).
    if (std::getenv ("DL_MELMK"))
    {
        juce::Random rng (555);
        auto sig = [] (const std::vector<dlmelodymarkov::Note>& v) { std::string s; for (auto& n : v) s += std::to_string (n.step) + ":" + std::to_string (n.offset) + ";"; return s; };
        // corpus signatures (verbatim check) + corpus interval-trigram set (grounding check)
        std::set<std::string> corpus, corpusTri, corpusQuad;
        auto triKey  = [] (int a, int b)        { return std::to_string(a)+","+std::to_string(b); };
        auto quadKey = [] (int a, int b, int c) { return std::to_string(a)+","+std::to_string(b)+","+std::to_string(c); };
        for (auto& seq : dlmelodydb::seqs())
        {
            std::map<int,int> bystep; for (auto& e : seq){ auto it=bystep.find(e.step); if(it==bystep.end()||e.pitch>it->second) bystep[e.step]=e.pitch; }
            std::vector<dlmelodymarkov::Note> v; std::vector<int> offs;
            for (auto& kv : bystep){ v.push_back({kv.first, dlmelodymarkov::clampOff(kv.second-48), 1, 0}); offs.push_back(kv.second); }
            corpus.insert (sig (v));
            for (int i=2;i<(int)offs.size();++i) corpusTri.insert  (triKey  (offs[i-1]-offs[i-2], offs[i]-offs[i-1]));
            for (int i=3;i<(int)offs.size();++i) corpusQuad.insert (quadKey (offs[i-2]-offs[i-3], offs[i-1]-offs[i-2], offs[i]-offs[i-1]));
        }
        int dupes=0, total=50; std::set<std::string> seen; long triHit=0, triTot=0, quadHit=0, quadTot=0; int maxAbs=0;
        for (int t=0;t<total;++t){ auto g=dlmelodymarkov::generate(rng,64); auto gs=sig(g); seen.insert(gs); if(corpus.count(gs))++dupes;
            for (auto& n : g) maxAbs = std::max (maxAbs, std::abs (n.offset));
            for (int i=2;i<(int)g.size();++i){ ++triTot;  if (corpusTri.count  (triKey  (g[i-1].offset-g[i-2].offset, g[i].offset-g[i-1].offset))) ++triHit; }
            for (int i=3;i<(int)g.size();++i){ ++quadTot; if (corpusQuad.count (quadKey (g[i-2].offset-g[i-3].offset, g[i-1].offset-g[i-2].offset, g[i].offset-g[i-1].offset))) ++quadHit; }
            if(t<2){ printf("mel %d (%d notes): ",t,(int)g.size()); for(int i=0;i<(int)g.size()&&i<14;++i) printf("@%d%+d ",g[i].step,g[i].offset); printf("\n"); } }
        printf ("MELMK: %d/%d verbatim; %d distinct; 3-note grounding %.0f%%; 4-note verbatim %.0f%%; max |offset| %d (<=12 clamp)\n",
                dupes, total, (int)seen.size(), triTot? 100.0*triHit/triTot : 0.0, quadTot? 100.0*quadHit/quadTot : 0.0, maxAbs);
        return 0;
    }
    // BASS MARKOV: generated basslines must be NEW (not a corpus sequence) and varied (DL_BASSMK=1).
    if (std::getenv ("DL_BASSMK"))
    {
        juce::Random rng (777);
        auto sig = [] (const std::vector<dlbassmarkov::Note>& v) {
            std::string s; for (auto& n : v) s += std::to_string (n.step) + ":" + std::to_string (n.offset) + (n.accent?"*":"") + ";"; return s; };
        // corpus signatures (lowest onset per step, offset from 36)
        std::set<std::string> corpus;
        for (auto& seq : dlbassdb::seqs()) {
            std::map<int,int> bystep; for (auto& e : seq){ auto it=bystep.find(e.step); if(it==bystep.end()||e.pitch<it->second) bystep[e.step]=e.pitch; }
            std::string s; for (auto& kv : bystep) s += std::to_string(kv.first)+":"+std::to_string(juce::jlimit(-24,24,kv.second-36))+";"; corpus.insert(s);
        }
        int dupes=0, total=50; std::set<std::string> seen;
        for (int t=0;t<total;++t){ auto g=dlbassmarkov::generate(rng,64); auto gs=sig(g); seen.insert(gs);
            std::string bare; for(auto&n:g) bare+=std::to_string(n.step)+":"+std::to_string(n.offset)+";"; if(corpus.count(bare))++dupes;
            if(t<3){ printf("gen %d (%d notes): ",t,(int)g.size()); for(int i=0;i<(int)g.size()&&i<16;++i) printf("@%d%+d%s ",g[i].step,g[i].offset,g[i].accent?"*":""); printf("\n"); } }
        printf ("BASSMK: %d/%d matched a corpus line; %d distinct of %d generated\n", dupes, total, (int)seen.size(), total);
        return 0;
    }
    // DRUM PATTERN remembers the chosen KIT (index + CUSTOM flag) across save/load (set DL_KITSAVE=1).
    if (std::getenv ("DL_KITSAVE"))
    {
        auto setKit = [&] (int k) { if (auto* p = proc.apvts.getParameter ("drum_kit")) p->setValueNotifyingHost (p->convertTo0to1 ((float) k)); };
        auto getKit = [&] { return (int) std::round (proc.apvts.getRawParameterValue ("drum_kit")->load()); };
        // case A: kit index 2, not custom
        setKit (2); proc.uiCustomKit.store (false);
        const juce::String a = proc.exportDrumPatternFile();
        setKit (0); proc.uiCustomKit.store (true);                 // scramble
        proc.importDrumPatternFile (a);
        printf ("saved kit=2,custom=0 -> restored kit=%d custom=%d\n", getKit(), proc.uiCustomKit.load() ? 1 : 0);
        // case B: custom kit active
        setKit (1); proc.uiCustomKit.store (true);
        const juce::String b = proc.exportDrumPatternFile();
        setKit (3); proc.uiCustomKit.store (false);
        proc.importDrumPatternFile (b);
        printf ("saved kit=1,custom=1 -> restored kit=%d custom=%d\n", getKit(), proc.uiCustomKit.load() ? 1 : 0);
        return 0;
    }
    // SLIDE through the sequencer: an OVERLAPPING note must hold the first note's gate and glide to
    // the destination (set DL_SLIDESEQ=1). Replicates the bass trigger + slide-detect logic.
    if (std::getenv ("DL_SLIDESEQ"))
    {
        const double sr = 48000.0;
        dltb303::Engine eng; eng.prepare (sr, 64);
        dltb303::Params p; p.slideMs = 60.0f;
        const double stepSamples = sr * 60.0 / 120.0 / 4.0;       // 6000 = 16th at 120 BPM
        const int kR = 64;
        std::vector<int> seq (kR, -1), len (kR, 1);
        seq[0] = 48; len[0] = 3;                                   // C2, length 3 -> overlaps step 2
        seq[2] = 60; len[2] = 1;                                   // C3 at step 2 -> should SLIDE from C2
        juce::AudioBuffer<float> buf (2, 1);
        auto renderN = [&] (int ns) { for (int i = 0; i < ns; ++i) { buf.setSize (2, 1, false, false, true); buf.clear(); eng.renderBlock (buf, p); } };
        bool sawSlide = false; double freqAtSlideStart = 0, freqAfter60 = 0;
        const double target = 440.0 * std::pow (2.0, (60 - 69) / 12.0);
        int prevNote = -1;
        for (int st = 0; st < 4; ++st)
        {
            if (seq[st] >= 0)
            {
                // slide = a previous note's length reaches over this step
                bool slide = false;
                for (int k = st - 1; k >= 0; --k) if (seq[k] >= 0) { slide = (len[k] > (st - k)); break; }
                int d = 1; for (; st + d < kR; ++d) if (seq[st + d] >= 0) break;
                const bool slidFrom = (st + d < kR) && (len[st] > d);
                const float gateSamples = slidFrom ? 0.0f : ((float) len[st] - 0.5f) * (float) stepSamples;
                eng.noteOn (seq[st], false, slide, false, gateSamples);
                if (slide) { sawSlide = true; freqAtSlideStart = eng.testFreq();
                             renderN ((int) (0.060 * sr)); freqAfter60 = eng.testFreq(); }
                prevNote = seq[st];
            }
            renderN ((int) stepSamples);
        }
        printf ("SLIDE via sequencer: detected=%s  gate held into slide=%s\n",
                sawSlide ? "yes" : "NO", sawSlide ? "yes" : "n/a");
        printf ("  freq at slide start=%.1f Hz (from C2~130.8), after 60ms=%.1f Hz (target C3=%.1f)\n",
                freqAtSlideStart, freqAfter60, target);
        (void) prevNote;
        return 0;
    }
    // BASS ACID generator ratios: ~90% 16ths, ~10% slides, ~30% accents (set DL_BASSGEN=1).
    if (std::getenv ("DL_BASSGEN"))
    {
        using P = DigilordAudioProcessor;
        proc.uiActiveVoice.store (1);                                   // BASS voice
        if (auto* a = proc.apvts.getParameter ("generate_acid")) a->setValueNotifyingHost (1.0f);
        auto* dens = proc.apvts.getParameter ("generate_dens");
        const int vlen = juce::jlimit (1, P::kRollSteps, (int) std::round (proc.apvts.getRawParameterValue ("bass_steps")->load()));
        const int meas = vlen / 16;
        // DENSITY -> exact note count per 16 measure: 0->0, 5->8, 10->16
        for (int d10 = 0; d10 <= 10; ++d10)
        {
            if (dens) dens->setValueNotifyingHost ((float) d10 / 10.0f);
            proc.generateNotes();
            int on = 0; for (int s = 0; s < vlen; ++s) if (proc.voiceSeq[1][s].load() >= 0) ++on;
            printf ("density %2d -> %d notes/measure (want %d)\n", d10, (meas ? on / meas : on), (int) std::round (d10 / 10.0 * 16));
        }
        // slides/accents at a mid density, averaged
        if (dens) dens->setValueNotifyingHost (0.5f);
        long onSum = 0, slideSum = 0, accSum = 0; const int runs = 60;
        for (int t = 0; t < runs; ++t)
        {
            proc.generateNotes();
            std::vector<int> on; for (int s = 0; s < vlen; ++s) if (proc.voiceSeq[1][s].load() >= 0) on.push_back (s);
            onSum += (long) on.size();
            for (size_t i = 0; i < on.size(); ++i)
            {
                const int s = on[i];
                const int nextS = (i + 1 < on.size() ? on[i + 1] : s + vlen);
                if (proc.voiceLen[1][s].load() > nextS - s) ++slideSum;
                if (proc.voiceAcc[1][s].load() > 0)         ++accSum;
            }
        }
        printf ("at density 5: slides=%.1f%% of notes (want ~10), accents=%.1f%% of notes (want ~30)\n",
                100.0 * slideSum / (double) onSum, 100.0 * accSum / (double) onSum);
        return 0;
    }
    // CHORD GENERATOR: the Markov generator must make NEW progressions, not replay a stored one
    // from the corpus (set DL_CHORDGEN=1).
    if (std::getenv ("DL_CHORDGEN"))
    {
        juce::Random rng (12345);
        auto sig = [] (const std::vector<dlchorddb::Chord>& p) {
            std::string s; for (auto& c : p) { s += std::to_string (c.pos) + ":"; for (int n : c.notes) s += std::to_string (n) + ","; s += ";"; } return s; };
        // signatures of every stored progression (quality+root reduced, position-relative) for a fair compare
        auto norm = [] (std::vector<dlchorddb::Chord> p) {
            for (auto& c : p) { int r=0; auto q=dlchordmarkov::qualityOf(c.notes,r); c.notes=q; } return p; };
        std::vector<std::string> corpus; for (auto& p : dlchorddb::kProgs) corpus.push_back (sig (norm (p)));
        int dupes = 0, total = 40; std::set<std::string> seen;
        for (int t = 0; t < total; ++t)
        {
            auto g = dlchordmarkov::generate (rng, 64);
            auto gs = sig (norm (g));
            seen.insert (gs);
            for (auto& cs : corpus) if (gs == cs) { ++dupes; break; }
            if (t < 3)
            {
                printf ("gen %d (%d chords): ", t, (int) g.size());
                for (int i = 0; i < (int) g.size() && i < 8; ++i)
                { printf ("@%d{", g[i].pos); for (int n : g[i].notes) printf ("%d ", n); printf ("} "); }
                printf ("\n");
            }
        }
        printf ("CHORDGEN: %d/%d matched a stored progression; %d distinct of %d generated\n",
                dupes, total, (int) seen.size(), total);
        return 0;
    }
    // DJ filter SOURCE = MIX must filter the WHOLE output incl. reverb (set DL_DJTEST=1).
    if (std::getenv ("DL_DJTEST"))
    {
        const int N = 512;
        std::vector<float> send (N, 0.5f);
        auto revLvl = [&] (int djSource, float djf) {
            dlmaster::Engine fx; fx.prepare (48000.0, 512);
            dlmaster::Params p {}; p.delayOn=false; p.reverbOn=true; p.gateOn=false; p.drive=0; p.stretch=0;
            p.revLevel=0.9f; p.revSize=0.5f; p.revDecay=0.6f; p.revTone=0.5f; p.tempo=120;
            p.djFilter=djf; p.djReso=0.2f; p.djSource=djSource;
            juce::AudioBuffer<float> b (2, N); float pk=0;
            for (int blk=0; blk<10; ++blk) { b.clear();
                fx.process (b, p, 1000.0, false, send.data(), send.data(), nullptr,nullptr);
                for (int i=0;i<N;++i) pk=std::max(pk,std::fabs(b.getSample(0,i))); }
            return pk; };
        // strong HP (+1): MIX and SYNTHS should high-pass the (broadband) reverb to near silence; DRUMS leaves it alone
        printf ("DJ filter +1 HP reverb out: SOURCE=MIX=%.3f, SOURCE=SYNTHS=%.3f, SOURCE=DRUMS=%.3f (MIX & SYNTHS << DRUMS)\n",
                revLvl (2, 1.0f), revLvl (1, 1.0f), revLvl (0, 1.0f));
        return 0;
    }
    // FX GATE on reverb/delay returns: a closed gate must cut the reverb/delay OUT (set DL_GATETEST=1).
    if (std::getenv ("DL_GATETEST"))
    {
        const int N = 512;
        std::vector<float> send (N, 0.5f), gclosed (N, 0.0f), gopen (N, 1.0f);
        auto revOut = [&] (const float* gate) {
            dlmaster::Engine fx; fx.prepare (48000.0, 512);
            dlmaster::Params p {}; p.delayOn=false; p.reverbOn=true; p.gateOn=false; p.djFilter=0; p.drive=0;
            p.stretch=0; p.revLevel=0.8f; p.revSize=0.5f; p.revDecay=0.5f; p.tempo=120;
            juce::AudioBuffer<float> b (2, N); b.clear();
            float pk=0; for (int blk=0; blk<8; ++blk) { b.clear();
                fx.process (b, p, 1000.0, false, send.data(), send.data(), nullptr,nullptr, nullptr,nullptr,nullptr, gate);
                for (int i=0;i<N;++i) pk=std::max(pk,std::fabs(b.getSample(0,i))); }
            return pk; };
        printf ("FX gate: reverb OUT open=%.3f, closed=%.3f (closed should be ~0)\n", revOut (gopen.data()), revOut (gclosed.data()));
        return 0;
    }
    // TAPE LATENCY: confirm the cassette is a parallel wet path - dry main audio is undelayed when
    // tape is OFF, and returns to live after a stretch is used (set DL_TAPELAT=1).
    if (std::getenv ("DL_TAPELAT"))
    {
        dlmaster::Engine fx; fx.prepare (48000.0, 512);
        const double stepSamp = 48000.0 * 60.0 / 120.0 / 4.0;
        auto mkP = [] (float stretch, bool stop) {
            dlmaster::Params p {};
            p.delayOn = false; p.reverbOn = false; p.gateOn = false; p.djFilter = 0.0f; p.drive = 0.0f;
            p.stretch = stretch; p.wow = 0.0f; p.flutter = 0.0f; p.hiss = 0.0f;
            p.tapeStop = stop; p.tapeDragging = false; p.tapeRev = false; p.tapeStutter = 0;
            p.tempo = 120.0; p.ppqStart = 0.0; p.ppqPerSample = 0.0; return p; };
        auto peakIdx = [] (juce::AudioBuffer<float>& b) { int mi = -1; float mv = 1e-4f;
            for (int i = 0; i < b.getNumSamples(); ++i) if (std::fabs (b.getSample (0, i)) > mv) { mv = std::fabs (b.getSample (0, i)); mi = i; }
            return std::pair<int,float> (mi, mv); };
        // A) tape neutral: an impulse at sample 10 must come out at sample 10, amplitude ~1
        { juce::AudioBuffer<float> b (2, 512); b.clear(); b.setSample (0, 10, 1.0f); b.setSample (1, 10, 1.0f);
          auto p = mkP (2.0f, false); fx.process (b, p, stepSamp, false);
          auto pk = peakIdx (b); printf ("A tape OFF   : impulse at %d amp %.3f (expect 10, ~1.0)\n", pk.first, pk.second); }
        // B) engage a big stretch for a while, then turn it OFF (knob 0) and confirm the main returns live
        { juce::AudioBuffer<float> b (2, 512);
          for (int blk = 0; blk < 40; ++blk) { for (int i = 0; i < 512; ++i) { float s = std::sin (2.0f*3.14159f*220.0f*(blk*512+i)/48000.0f); b.setSample(0,i,s); b.setSample(1,i,s);} auto p = mkP (12.0f, false); fx.process (b, p, stepSamp, true); }
          for (int blk = 0; blk < 10; ++blk) { b.clear(); auto p = mkP (0.0f, false); fx.process (b, p, stepSamp, false); }   // stretch OFF (0), settle
          b.clear(); b.setSample (0, 10, 1.0f); b.setSample (1, 10, 1.0f);
          auto p = mkP (0.0f, false); fx.process (b, p, stepSamp, false);
          auto pk = peakIdx (b); printf ("B after use  : impulse at %d amp %.3f (expect 10, ~1.0 - returned to live)\n", pk.first, pk.second); }
        // C) frozen island: record a tone into the buffer with the stretch OFF, then ENGAGE and confirm the
        //    island PRODUCES SOUND from the frozen capture (the live input is silent while engaged).
        {
            juce::AudioBuffer<float> b (2, 512);
            for (int blk = 0; blk < 200; ++blk) { for (int i=0;i<512;++i){ float s=std::sin(2.0f*3.14159f*220.0f*(blk*512+i)/48000.0f); b.setSample(0,i,s); b.setSample(1,i,s);} auto p = mkP (0.0f, false); fx.process (b, p, stepSamp, true); }   // ~2 s recorded, stretch OFF
            float out = 0.0f;
            for (int blk = 0; blk < 20; ++blk) { b.clear(); auto p = mkP (10.0f, false); fx.process (b, p, stepSamp, true); for (int i=0;i<512;++i) out = std::max (out, std::fabs (b.getSample (0, i))); }  // engage with SILENT input
            printf ("C island     : output level %.3f with silent live input (expect > 0 - sound comes from the frozen buffer)\n", out);
        }
        // F) PITCH PRESERVED: record a 220 Hz tone, engage the stretch, confirm the output is still ~220 Hz
        //    (granular grain-repeat), not pitched down like a slowed tape.
        {
            dlmaster::Engine fx2; fx2.prepare (48000.0, 512);
            juce::AudioBuffer<float> b (2, 512);
            for (int blk = 0; blk < 220; ++blk) { for (int i=0;i<512;++i){ float s=std::sin(2.0f*3.14159265f*220.0f*(blk*512+i)/48000.0f); b.setSample(0,i,s); b.setSample(1,i,s);} auto p = mkP (0.0f, false); fx2.process (b, p, stepSamp, true); }
            std::vector<float> out; out.reserve (40 * 512);
            for (int blk = 0; blk < 40; ++blk) { b.clear(); auto p = mkP (10.0f, false); fx2.process (b, p, stepSamp, true);
                if (blk >= 10) for (int i=0;i<512;++i) out.push_back (b.getSample (0, i)); }
            // autocorrelation: find the lag (40..600) with the strongest periodicity = the pitch period
            int bestLag = 0; double bestCorr = -1e9;
            for (int lag = 40; lag < 600; ++lag) { double c=0; for (size_t i=0;i+lag<out.size();++i) c += out[i]*out[i+lag];
                if (c > bestCorr) { bestCorr = c; bestLag = lag; } }
            printf ("F pitch      : stretched output ~%.0f Hz (period %d samp) - expect ~220 Hz (pitch preserved)\n",
                    bestLag ? 48000.0/bestLag : 0.0, bestLag);
        }
        // E) WOW on (tape always engaged) + stretch used then turned to 0: does normal play return undelayed?
        {
            dlmaster::Engine fx2; fx2.prepare (48000.0, 512);
            juce::AudioBuffer<float> b (2, 512);
            auto wowP = [&] (float stretch) { auto p = mkP (stretch, false); p.wow = 0.6f; return p; };
            for (int blk = 0; blk < 60; ++blk) { for (int i=0;i<512;++i){ float s=std::sin(2.0f*3.14159f*220.0f*(blk*512+i)/48000.0f); b.setSample(0,i,s); b.setSample(1,i,s);} auto p = wowP (12.0f); fx2.process (b, p, stepSamp, true); }
            for (int blk = 0; blk < 15; ++blk) { b.clear(); auto p = wowP (0.0f); fx2.process (b, p, stepSamp, false); }   // stretch to 0, wow still on
            b.clear(); b.setSample (0, 10, 1.0f); b.setSample (1, 10, 1.0f);
            auto p = wowP (0.0f); fx2.process (b, p, stepSamp, false);
            auto pk = peakIdx (b);
            printf ("E wow+str0   : impulse at %d amp %.3f (expect ~10 - stretch off = no residual delay)\n", pk.first, pk.second);
        }
        // D) knob turned DOWN toward "off" (0 and 1): does normal play stay undelayed?
        for (float knob : { 0.0f, 1.0f, 2.0f, 3.0f })
        {
            dlmaster::Engine fx2; fx2.prepare (48000.0, 512);
            juce::AudioBuffer<float> b (2, 512);
            for (int blk = 0; blk < 20; ++blk) { b.clear(); if (blk==19){b.setSample(0,10,1.0f);b.setSample(1,10,1.0f);} auto p = mkP (knob, false); fx2.process (b, p, stepSamp, true); }
            auto pk = peakIdx (b);
            printf ("D knob=%.0f    : impulse at %d amp %.3f (%s)\n", knob, pk.first, pk.second, (pk.first==10 && pk.second>0.9f) ? "DRY/undelayed" : "ENGAGED/delayed");
        }
        return 0;
    }
    // MELODY 2 shared preset pools: a Bass preset must map onto melody_2_tb_*, a Melody preset onto
    // melody_2_* (set DL_MEL2PRESET=1).
    if (std::getenv ("DL_MEL2PRESET"))
    {
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        auto getp = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        // TB: author a bass sound, export as a Bass preset, map-load onto melody 2's TB engine
        setp ("bass_cutoff", 0.71f); setp ("bass_reso", 0.42f);
        const juce::String bassP = proc.exportVoicePreset (1);
        setp ("melody_2_tb_cutoff", 0.0f); setp ("melody_2_tb_reso", 0.0f);
        proc.importVoicePresetMapped ("bass_", "melody_2_tb_", bassP);
        printf ("TB : bass_cutoff=%.2f -> melody_2_tb_cutoff=%.2f | bass_reso=%.2f -> melody_2_tb_reso=%.2f\n",
                getp ("bass_cutoff"), getp ("melody_2_tb_cutoff"), getp ("bass_reso"), getp ("melody_2_tb_reso"));
        // SH: author a melody sound, export as a Melody preset, map-load onto melody 2's SH engine
        setp ("melody_cutoff", 0.33f); setp ("melody_reso", 0.55f);
        const juce::String melP = proc.exportVoicePreset (2);
        setp ("melody_2_cutoff", 0.0f); setp ("melody_2_reso", 0.0f);
        proc.importVoicePresetMapped ("melody_", "melody_2_", melP);
        printf ("SH : melody_cutoff=%.2f -> melody_2_cutoff=%.2f | melody_reso=%.2f -> melody_2_reso=%.2f\n",
                getp ("melody_cutoff"), getp ("melody_2_cutoff"), getp ("melody_reso"), getp ("melody_2_reso"));
        // and that TB synth params did NOT leak into the SH load
        printf ("SH leak check: melody_2_tb_cutoff still=%.2f (should be unchanged by the SH load)\n", getp ("melody_2_tb_cutoff"));
        return 0;
    }
    // Whole-state round trip without shadowing the separate kit test switch.
    if (std::getenv ("DL_PATTERNSTATETEST"))
    {
        if (auto* p = proc.apvts.getParameter ("master_drive")) p->setValueNotifyingHost (p->convertTo0to1 (0.73f));
        proc.drumGrid[0][4].store (1); proc.drumGrid[2][9].store (1);
        proc.customGrid[2][9].store (1); proc.customGrid[0][6].store (1);
        proc.voiceSeq[2][6].store (64); proc.voiceLen[2][6].store (3);
        proc.voiceSeq[1][4].store (36); proc.voiceAcc[1][4].store (1);
        juce::MemoryBlock mb; proc.getStateInformation (mb);
        auto restored = std::make_unique<DigilordAudioProcessor>();
        restored->prepareToPlay (44100.0, 512);
        restored->setStateInformation (mb.getData(), (int) mb.getSize());
        const bool ok = restored->drumGrid[0][4].load() == 1 && restored->drumGrid[2][9].load() == 1
            && restored->drumGrid[0][6].load() == 0
            && restored->voiceSeq[2][6].load() == 64 && restored->voiceLen[2][6].load() == 3
            && restored->voiceSeq[1][4].load() == 36 && restored->voiceAcc[1][4].load() == 1
            && std::fabs (restored->apvts.getRawParameterValue ("master_drive")->load() - 0.73f) < 0.001f;
        printf ("DL_PATTERNSTATETEST %s: factory=%d/%d/%d note=%d len=%d bass=%d accent=%d drive=%.3f\n",
                ok ? "PASS" : "FAIL", restored->drumGrid[0][4].load(), restored->drumGrid[2][9].load(),
                restored->drumGrid[0][6].load(), restored->voiceSeq[2][6].load(), restored->voiceLen[2][6].load(),
                restored->voiceSeq[1][4].load(), restored->voiceAcc[1][4].load(),
                restored->apvts.getRawParameterValue ("master_drive")->load());
        // The baseline host state does not serialize custom hit positions.
        // Report the result without making this skin change the save format.
        printf ("DL_PATTERNSTATETEST custom hit recall=%d/%d (informational)\n",
                restored->customGrid[2][9].load(), restored->customGrid[0][6].load());
        return ok ? 0 : 1;
    }
    // Optional offline audio smoke-test: run the sequencer on every voice and
    // generate-notes test: fill the viewed voice and count notes (set DL_GENTEST=1, DL_VOICE=<0..4>).
    if (std::getenv ("DL_GENTEST"))
    {
        const int v = std::getenv ("DL_VOICE") ? atoi (std::getenv ("DL_VOICE")) : 2;
        proc.uiActiveVoice.store (v);
        proc.generateNotes();
        int cnt = 0; for (int s = 0; s < DigilordAudioProcessor::kRollSteps; ++s) if (proc.voiceSeq[v][s].load() >= 0) ++cnt;
        printf ("DL_GENTEST voice=%d notes=%d / %d\n", v, cnt, DigilordAudioProcessor::kRollSteps);
        return 0;
    }
    // TRANSPOSE test: play melody voice with a constant note, measure output pitch for
    // transpose offsets 0 and +12, report the fundamental ratio (set DL_TRANSTEST=1).
    if (std::getenv ("DL_TRANSTEST"))
    {
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        auto measure = [&] (int off) -> double {
            for (const char* b : { "transpose_bar_1","transpose_bar_2","transpose_bar_3","transpose_bar_4" }) setp (b, (float) off);
            setp ("melody_steps", 2.0f);
            setp ("master_lock", 1.0f);
            // isolate the melody: mute everything else so the pitch detector hears only it
            for (const char* m : { "mixer_kick_mute","mixer_rim_mute","mixer_snare_mute","mixer_clap_mute",
                                   "mixer_chat_mute","mixer_ohat_mute","mixer_cowbell_mute","mixer_break_mute",
                                   "mixer_bass_mute","mixer_chords_mute","mixer_melody_2_mute","mixer_sample_mute" }) setp (m, 1.0f);
            for (int s = 0; s < DigilordAudioProcessor::kRollSteps; ++s) proc.voiceSeq[2][s].store (60);  // constant C4
            proc.uiActiveVoice.store (2); proc.uiRun.store (true);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
            std::vector<float> cap;
            for (int blk = 0; blk < 120; ++blk) { buf.clear(); proc.processBlock (buf, midi);
                if (blk >= 40) for (int i = 0; i < 512; ++i) cap.push_back (buf.getSample (0, i)); }
            // pitch: normalized autocorrelation peak over ~80..900 Hz
            const double sr = 48000.0; int lo = (int) (sr / 900), hi = (int) (sr / 80);
            double e0 = 0; for (float x : cap) e0 += (double) x * x;
            double best = -1; int bl = lo;
            for (int lag = lo; lag < hi; ++lag) { double s = 0, e = 0; for (size_t i = lag; i < cap.size(); ++i) { s += cap[i] * cap[i - lag]; e += (double) cap[i] * cap[i]; }
                const double nc = s / (std::sqrt (e * e0) + 1e-9);
                if (nc > best) { best = nc; bl = lag; } }
            return sr / bl;
        };
        const double f0 = measure (0), f12 = measure (12);
        const float barVal = proc.apvts.getRawParameterValue ("transpose_bar_1")->load();
        const float spdVal = proc.apvts.getRawParameterValue ("transpose_speed")->load();
        printf ("DL_TRANSTEST  off0=%.1fHz  off+12=%.1fHz  ratio=%.3f  bar1param=%.2f speed=%.2f\n",
                f0, f12, f12 / f0, barVal, spdVal);
        return 0;
    }
    // SMP audition test: load a sample, trigger a pad audition, confirm it makes sound,
    // then with a LOOP running confirm the audition still sounds (set DL_SMPAUDITION=1).
    if (std::getenv ("DL_SMPAUDITION"))
    {
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        proc.setBreakSample ("/tmp/testsmp.wav");
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
        auto runPeak = [&] (int blocks) { double pk = 0; for (int b = 0; b < blocks; ++b) { buf.clear(); proc.processBlock (buf, midi);
            for (int i = 0; i < 512; ++i) pk = juce::jmax (pk, (double) std::abs (buf.getSample (0, i))); } return pk; };
        runPeak (4);                                   // let the sample load
        setp ("break_divisions", 8.0f); setp ("break_loop_mode", 1.0f);   // SEQ mode (no loop)
        proc.uiSmpAudition.store (3);                  // click pad 3
        const double audPk = runPeak (12);
        setp ("break_loop_mode", 0.0f); proc.uiRun.store (true);           // LOOP mode running
        const double loopPk = runPeak (12);
        proc.uiSmpAudition.store (5);                  // audition while looping
        const double bothPk = runPeak (12);
        printf ("DL_SMPAUDITION  audition(SEQ)=%.3f  loop=%.3f  audition+loop=%.3f\n", audPk, loopPk, bothPk);
        return 0;
    }

    // SONG MODE test: save 2 scenes, arrange blocks, run, report the playing block over time.
    if (std::getenv ("DL_SONGTEST"))
    {
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        setp ("master_drive", 0.2f); proc.saveSongPattern (1);        // scene 1
        setp ("master_drive", 0.9f); proc.saveSongPattern (2);        // scene 2
        proc.songPat[0].store (1); proc.songBars[0].store (1); proc.songTimes[0].store (1);
        proc.songPat[1].store (2); proc.songBars[1].store (1); proc.songTimes[1].store (1);
        proc.uiSongRun.store (2);                                     // LOOP
        proc.uiRun.store (true);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
        int lastPtr = -99;
        printf ("DL_SONGTEST  blocks run; playing-block transitions:\n");
        for (int blk = 0; blk < 400; ++blk)
        {
            buf.clear(); proc.processBlock (buf, midi);
            const int ptr = proc.uiSongPtr.load();
            if (ptr != lastPtr) { lastPtr = ptr; printf ("  blk %3d t=%5.1fs  block=%d  drive=%.2f\n",
                blk, blk * 512.0 / 48000.0, ptr, proc.apvts.getRawParameterValue ("master_drive")->load()); }
        }
        return 0;
    }
    // sweep one param low->high on one voice and report RMS (set DL_PARAMSWEEP=<paramId>, DL_VOICE=<0..4>).
    if (auto* ps = std::getenv ("DL_PARAMSWEEP"))
    {
        const int voice = std::getenv ("DL_VOICE") ? atoi (std::getenv ("DL_VOICE")) : 0;
        auto rmsFor = [&] (float norm) -> double
        {
            if (auto* pr = proc.apvts.getParameter (ps)) pr->setValueNotifyingHost (norm);
            proc.uiActiveVoice.store (voice);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 0);
            double sum = 0.0; int ns = 0;
            for (int blk = 0; blk < 120; ++blk)
            { buf.clear(); proc.processBlock (buf, midi); midi.clear();
              for (int i = 0; i < 512; ++i) { double s = buf.getSample (0, i); sum += s*s; ++ns; } }
            return std::sqrt (sum / juce::jmax (1, ns));
        };
        const double lo = rmsFor (0.0f);
        proc.prepareToPlay (44100.0, 512);           // reset state between sweeps
        const double hi = rmsFor (1.0f);
        printf ("DL_PARAMSWEEP %s voice=%d  lo=%.5f  hi=%.5f  delta=%.5f %s\n",
                ps, voice, lo, hi, std::abs (hi - lo),
                std::abs (hi - lo) > 1.0e-4 ? "CHANGES" : "NO-CHANGE");
        return 0;
    }

    // tape-stop probe: run a beat, engage STOP, print per-block peak (set DL_TAPESTOP=1).
    if (std::getenv ("DL_TAPESTOP"))
    {
        proc.uiRun.store (true);
        if (auto* g = proc.apvts.getParameter ("drums_generate")) g->setValueNotifyingHost (1.0f);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
        const double sr = 48000.0; const double blkMs = 512.0 / sr * 1000.0;
        for (int blk = 0; blk < 60; ++blk)
        {
            if (blk == 20) proc.uiTapeStopped.store (true);   // hit STOP at ~213 ms
            buf.clear(); proc.processBlock (buf, midi);
            double pk = 0.0; for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 512; ++i) pk = juce::jmax (pk, (double) std::abs (buf.getSample (ch, i)));
            printf ("blk %2d  t=%6.1fms  %s peak=%.4f reel=%.3f\n", blk, blk * blkMs,
                    blk == 20 ? "[STOP]" : "      ", pk, (double) proc.uiTapeSpeed.load());
        }
        return 0;
    }
    // verify the output is finite and non-silent (set DL_AUDIOTEST=1).
    if (std::getenv ("DL_AUDIOTEST"))
    {
        proc.uiRun.store (true);
        if (auto* g = proc.apvts.getParameter ("drums_generate")) { g->setValueNotifyingHost (1.0f); }
        if (auto* k = proc.apvts.getParameter ("drum_kit")) { k->setValueNotifyingHost (1.0f); }  // KIT 7 samples
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        double peak = 0.0; bool bad = false;
        for (int voice = 0; voice < 5; ++voice)
        {
            proc.uiActiveVoice.store (voice);
            midi.clear(); midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 0);
            for (int blk = 0; blk < 200; ++blk)
            {
                buf.clear();
                proc.processBlock (buf, midi); midi.clear();
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i)
                    {
                        const float s = buf.getSample (ch, i);
                        if (! std::isfinite (s)) bad = true;
                        peak = juce::jmax (peak, (double) std::abs (s));
                    }
            }
        }
        juce::Logger::outputDebugString (juce::String ("DL_AUDIOTEST peak=") + juce::String (peak, 4)
                                         + (bad ? "  NONFINITE!" : "  ok"));
        printf ("DL_AUDIOTEST peak=%.4f %s\n", peak, bad ? "NONFINITE!" : "ok");
        return bad ? 2 : 0;
    }

    // Verify that the sparse firefly shower remains transport-only.
    if (std::getenv ("DL_RAINTEST"))
    {
        lantern::RainClock c;
        c.initialise (false, false, false, 0);
        const bool idle = ! c.active();
        c.update (true, true, false, 0, 1000.0);
        const bool starts = c.playBurst.active() && c.starting && c.age == 0.0f;
        const auto first = c.playBurst.seed;
        const double endPlay = c.playBurst.started + (double) c.playBurst.duration * 1000.0;
        c.update (true, true, false, 0, 5000.0);
        const bool stillFalling = c.playBurst.active() && c.playBurst.fade() == 1.0f && c.playBurst.seed == first;
        c.update (false, false, false, 0, 5500.0);
        const bool preserves = c.playBurst.active() && c.playBurst.seed == first && c.stopBurst.active();
        const double endStop = c.stopBurst.started + 1000.0 * c.stopBurst.duration;
        c.update (false, false, false, 0, endStop - 400.0);
        const bool fades = c.stopBurst.active() && c.stopBurst.fade() > 0.0f && c.stopBurst.fade() < 0.6f;
        c.update (false, false, false, 0, endStop + 1.0);
        const bool stopEnds = ! c.stopBurst.active();
        bool fullDescent = true, stepped = false;
        float minBorn = 100.0f, maxBorn = 0.0f;
        for (int i = 0; i < lantern::playFireflies; ++i)
        {
            const auto m = lantern::makeFirefly (first, i, true);
            const auto end = m.position (c.playBurst.duration - m.born, i, lantern::playFireflies, 1600.0f);
            fullDescent = fullDescent && end.y > lantern::fireflyScreenHeight + 20.0f && m.speed >= 70.0f && m.speed <= 105.0f;
            minBorn = juce::jmin (minBorn, m.born); maxBorn = juce::jmax (maxBorn, m.born);
            for (int j = 1; j < 20; ++j)
            {
                const auto a = m.position ((float) j / 10.0f, i, lantern::playFireflies, 1600.0f);
                const auto b = m.position ((float) (j - 1) / 10.0f, i, lantern::playFireflies, 1600.0f);
                stepped = stepped || (std::abs (a.x - b.x) >= 3.0f && std::fmod (a.x, 3.0f) == 0.0f && std::fmod (a.y, 3.0f) == 0.0f);
            }
        }
        c.update (false, false, false, 0, juce::jmax (endPlay, endStop) + 50.0);
        const bool ends = ! c.active();
        c.update (false, false, false, 0, juce::jmax (endPlay, endStop) + 500.0);
        const bool noRepeat = ! c.active() && c.playBurst.seed == first;
        const double later = juce::jmax (endPlay, endStop) + 600.0;
        c.trigger (true, later);
        const auto direct = c.seed;
        c.update (true, true, false, 0, later + 33.0);
        const bool dedup = c.seed == direct && c.age < 0.04f;
        const auto repeatSeed = c.playBurst.seed;
        c.trigger (true, later + 200.0);
        const bool noFlood = c.playBurst.seed == repeatSeed && lantern::playFireflies == 12 && lantern::stopFireflies == 6;
        const bool longerTap = minBorn < 0.5f && maxBorn > 5.5f && maxBorn < lantern::playSpawnSeconds
                           && endPlay > 16000.0;
        const bool ok = idle && starts && stillFalling && preserves && fades && stopEnds && fullDescent && stepped && ends && noRepeat && dedup && noFlood && longerTap;
        printf ("DL_RAINTEST idle=%d start=%d beyond4sec=%d preservesPlay=%d stopFade=%d stopEnds=%d fullDescent=%d stepped=%d ends=%d noRepeat=%d dedup=%d noFlood=%d longerTap=%d %s\n",
                idle, starts, stillFalling, preserves, fades, stopEnds, fullDescent, stepped, ends, noRepeat, dedup, noFlood, longerTap, ok ? "PASS" : "FAIL");
        return ok ? 0 : 2;
    }

    if (std::getenv ("DL_WELLTEST"))
    {
        // Exercise actual editor snapshots before and during an audible pattern.
        // Sample the fixed left borders, not playheads or genuine audio meters.
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        setp ("master_volume", 0.8f);
        proc.uiRun.store (false);
        proc.uiActiveVoice.store (1);
        proc.generatePattern();
        for (int j = 0; j < DigilordAudioProcessor::kRollSteps; ++j)
            proc.voiceSeq[1][j].store (j % 4 == 0 ? 36 : -1);
        for (int j = 0; j < 32; ++j) proc.drumGrid[0][j].store (j % 4 == 0 ? 1 : 0);
        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        editor->setBounds (0, 0, editor->getWidth(), editor->getHeight());
        const auto before = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        proc.uiRun.store (true);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
        float audible = 0;
        for (int j = 0; j < 180; ++j)
        {
            buf.clear(); proc.processBlock (buf, midi); midi.clear();
            audible = juce::jmax (audible, buf.getMagnitude (0, buf.getNumSamples()));
        }
        const auto after = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        const float scale = (float) before.getWidth() / 1600.0f;
        const auto border = [&] (const juce::Image& im, int x, int y)
        { return im.getPixelAt (juce::roundToInt (x * scale), juce::roundToInt (y * scale)); };
        const auto red = border (before, 40, 125), cyan = border (before, 40, 425);
        const auto green = border (before, 40, 990), purple = border (before, 40, 720);
        const bool stable = red == border (after, 40, 125) && cyan == border (after, 40, 425)
                         && green == border (after, 40, 990) && purple == border (after, 40, 720);
        const bool correct = red.getRed() > red.getGreen() && cyan.getBlue() > cyan.getRed()
                          && cyan.getGreen() > cyan.getRed() && green.getGreen() > green.getRed()
                          && green.getGreen() > green.getBlue() && purple.getBlue() > purple.getGreen()
                          && purple.getRed() > purple.getGreen();
        bool sectionControls = true;
        for (auto* c : editor->getChildren())
            if (dynamic_cast<juce::Slider*> (c) != nullptr && c->isVisible())
            {
                const auto centre = c->getBounds().getCentre();
                if (juce::Rectangle<int> (40, 66, 1144, 300).contains (centre)) sectionControls &= dl::componentHue (*c) == dl::wellRed;
                if (juce::Rectangle<int> (40, 374, 1066, 282).contains (centre)) sectionControls &= dl::componentHue (*c) == dl::wellCyan;
                if (juce::Rectangle<int> (40, 922, 852, 290).contains (centre)) sectionControls &= dl::componentHue (*c) == dl::wellGreen;
            }
        const bool ok = stable && correct && sectionControls && audible > 0.015f;
        printf ("DL_WELLTEST fixed=%d sectionControls=%d palette=%d red=%08x cyan=%08x green=%08x purple=%08x audio=%.3f %s\n",
                stable, sectionControls, correct, red.getARGB(), cyan.getARGB(), green.getARGB(), purple.getARGB(), audible, ok ? "PASS" : "FAIL");
        return ok ? 0 : 2;
    }

    if (std::getenv ("DL_SMPEDIT"))              // SAMPLE voice EDIT waveform view
    {
        if (auto* p = proc.apvts.getParameter ("roll_sample_view")) p->setValueNotifyingHost (1.0f);
        for (int i = 0; i < DigilordAudioProcessor::kBreakPeaks; ++i)
            proc.rollPeaks[i].store (0.2f + 0.7f * std::abs (std::sin (i * 0.06f)) * std::exp (-i * 0.004f));
        proc.rollPeakCount.store (DigilordAudioProcessor::kBreakPeaks);
    }
    if (std::getenv ("DL_SMPGRID"))              // SMP page, GRID view, sample loaded, triggers placed
    {
        for (int i = 0; i < DigilordAudioProcessor::kBreakPeaks; ++i)
            proc.breakPeaks[i].store (0.2f + 0.7f * std::abs (std::sin (i * 0.06f)) * std::exp (-i * 0.004f));
        proc.breakPeakCount.store (DigilordAudioProcessor::kBreakPeaks);
        if (auto* p = proc.apvts.getParameter ("break_grid_mode")) p->setValueNotifyingHost (0.0f); // GRID
        if (auto* p = proc.apvts.getParameter ("break_divisions"))
            p->setValueNotifyingHost (p->convertTo0to1 (8.0f));
        for (int r = 0; r < 8; ++r)
            for (int s = 0; s < 32; ++s)
                proc.smpCell[r][s].store (((r + s) % 5 == 0) ? 1 : 0);
        proc.running.store (true); proc.currentStep.store (5);
    }
    if (std::getenv ("DL_SONG"))                 // show the SONG MODE grid with a couple of blocks set
    {
        if (std::getenv ("DL_VOICE")) proc.uiActiveVoice.store (atoi (std::getenv ("DL_VOICE")));
        proc.uiSongView.store (1);
        proc.songPat[0].store (4); proc.songBars[0].store (1); proc.songTimes[0].store (1);
        proc.songPat[1].store (2); proc.songBars[1].store (2); proc.songTimes[1].store (3);
        proc.songPat[4].store (1); proc.songBars[4].store (4); proc.songTimes[4].store (2);
        proc.uiSongRun.store (std::getenv("DL_SONGRUN")?atoi(std::getenv("DL_SONGRUN")):2); proc.uiSongPtr.store (1);
    }
    if (std::getenv ("DL_ROLLRUN"))              // arm the sequencer so the roll draws a live playhead
    {
        const auto* choice = std::getenv ("DL_VOICE");
        const int v = choice != nullptr ? juce::jlimit (0, 4, atoi (choice)) : 2;
        proc.uiActiveVoice.store (v);
        for (int s = 0; s < DigilordAudioProcessor::kRollSteps; ++s)
        {
            const int note = (s % 5 == 0) ? 52 : (s % 3 == 0 ? 47 : -1);
            proc.voiceSeq[v][s].store (v == 1 && note >= 0 ? note - 12 : note);
            if (v == 1 && note >= 0) proc.voiceAcc[v][s].store (s % 2 == 0 ? 1 : 0);
        }
        proc.uiRun.store (true);
        juce::AudioBuffer<float> buf (2, 256); juce::MidiBuffer midi;
        for (int blk = 0; blk < 10; ++blk) { buf.clear(); proc.processBlock (buf, midi); }
    }
    if (std::getenv ("DL_EUCTEST"))              // dump the drum Euclidean grid for several densities
    {
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        setp ("drums_euclid", 1.0f);
        printf ("patLen=%d\n", proc.uiDrumPatLen.load());
        for (float dens : { 1.0f, 2.0f, 4.0f, 5.0f, 8.0f, 10.0f })   // DENSITY encoder 0..10
        {
            for (int l = 0; l < 8; ++l) { static const char* ids[8] = { "kick_density","snare_density","midtom_density","rim_density","clap_density","chat_density","ohat_density","cowbell_density" }; setp (ids[l], dens); }
            proc.generatePattern();
            int onsets = 0; for (int s = 0; s < 16; ++s) onsets += proc.drumGrid[0][s].load();
            printf ("dens=%4.1f  onsets/meas=%2d  M1=", dens, onsets);
            for (int s = 0;  s < 16; ++s) printf ("%c", proc.drumGrid[0][s].load() ? 'x' : '.');
            printf ("  M2=");
            for (int s = 16; s < 32; ++s) printf ("%c", proc.drumGrid[0][s].load() ? 'x' : '.');
            printf ("\n");
        }
        // --- LIVE path: EUC on, select kick, turn its density knob, run processBlock ---
        juce::AudioBuffer<float> lb (2, 64); juce::MidiBuffer lm;
        proc.uiActiveDrum.store (0);
        setp ("snare_density", 0.0f);                      // snare empty to see if EUC toggle fills it
        for (int l = 0; l < 9; ++l) for (int s = 0; s < 32; ++s) proc.drumGrid[l][s].store (0);  // clear
        setp ("kick_density", 7.0f);
        for (int b = 0; b < 4; ++b) { lb.clear(); proc.processBlock (lb, lm); }
        int kOn = 0, sOn = 0; for (int s = 0; s < 32; ++s) { kOn += proc.drumGrid[0][s].load(); sOn += proc.drumGrid[1][s].load(); }
        printf ("LIVE after knob-turn: kick onsets=%2d (active lane), snare onsets=%2d (non-active)\n", kOn, sOn);
        printf ("LIVE kick M1="); for (int s = 0;  s < 16; ++s) printf ("%c", proc.drumGrid[0][s].load() ? 'x' : '.');
        printf (" M2=");          for (int s = 16; s < 32; ++s) printf ("%c", proc.drumGrid[0][s].load() ? 'x' : '.'); printf ("\n");
        return 0;
    }
    if (std::getenv ("DL_SLIDETEST"))            // acid + normal bass generate: report slide / accent %
    {
        auto setp = [&] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        proc.uiActiveVoice.store (1);            // BASS
        for (int acid = 1; acid >= 0; --acid)
        {
            setp ("generate_acid", (float) acid);
            int slTot = 0, acTot = 0, nTot = 0; const int runs = 20;
            for (int r = 0; r < runs; ++r)
            {
                proc.generateNotes();
                int n = 0, sl = 0, ac = 0;
                for (int s = 0; s < 32; ++s) if (proc.voiceSeq[1][s].load() >= 0)
                { ++n; if (proc.voiceLen[1][s].load() > 1) ++sl; if (proc.voiceAcc[1][s].load() > 0) ++ac; }
                nTot += n; slTot += sl; acTot += ac;
            }
            printf ("BASS %s: avg notes=%.1f  slides=%.1f%%  accents=%.1f%%\n", acid ? "ACID  " : "NORMAL",
                    (double) nTot / runs, 100.0 * slTot / nTot, 100.0 * acTot / nTot);
        }
        // MELODY: TB MODE off -> clean (no slides/accents); on -> ~25%
        proc.uiActiveVoice.store (2);
        for (int tb = 0; tb <= 1; ++tb)
        {
            setp ("melody_tb_mode", (float) tb);
            int slTot = 0, acTot = 0, nTot = 0; const int runs = 20;
            for (int r = 0; r < runs; ++r)
            {
                proc.generateNotes();
                for (int s = 0; s < 32; ++s) if (proc.voiceSeq[2][s].load() >= 0)
                { ++nTot; if (proc.voiceLen[2][s].load() > 1) ++slTot; if (proc.voiceAcc[2][s].load() > 0) ++acTot; }
            }
            printf ("MELODY TB %s: slides=%.1f%%  accents=%.1f%%\n", tb ? "ON " : "OFF",
                    100.0 * slTot / nTot, 100.0 * acTot / nTot);
        }
        // MELODY 2: SH engine (tb_mode off) must be clean; TB engine gets slides/accents
        proc.uiActiveVoice.store (3);
        for (int eng = 0; eng <= 1; ++eng)
        {
            setp ("melody_2_engine", (float) eng);
            setp ("melody_2_tb_mode", 0.0f);
            int slTot = 0, acTot = 0, nTot = 0; const int runs = 20;
            for (int r = 0; r < runs; ++r)
            {
                proc.generateNotes();
                for (int s = 0; s < 32; ++s) if (proc.voiceSeq[3][s].load() >= 0)
                { ++nTot; if (proc.voiceLen[3][s].load() > 1) ++slTot; if (proc.voiceAcc[3][s].load() > 0) ++acTot; }
            }
            printf ("MELODY2 %s: slides=%.1f%%  accents=%.1f%%\n", eng ? "TB" : "SH",
                    100.0 * slTot / nTot, 100.0 * acTot / nTot);
        }
        return 0;
    }
    if (std::getenv ("DL_GATEWIDTH"))            // dump fx_gate_length value across the encoder travel
    {
        auto* p = proc.apvts.getParameter ("fx_gate_length");
        const auto& rng = dynamic_cast<juce::AudioParameterFloat*> (p)->getNormalisableRange();
        for (double norm : { 0.0, 0.1, 0.25, 0.4, 0.5, 0.75, 1.0 })
            printf ("encoder %4.0f%% -> value %5.2f\n", norm * 100.0, (double) rng.convertFrom0to1 ((float) norm));
        return 0;
    }
    if (std::getenv ("DL_M2ENGINE"))             // Melody 2 engine: 0=SH, 1=TB (test only)
        if (auto* p = proc.apvts.getParameter ("melody_2_engine"))
            p->setValueNotifyingHost (atof (std::getenv ("DL_M2ENGINE")) > 0.5 ? 1.0f : 0.0f);
    if (std::getenv ("DL_CUSTOMKIT"))            // load a custom layer so the purple-over-red shows
    {
        const int len = 300; std::vector<float> aud ((size_t) len, 0.4f);
        juce::MemoryOutputStream mos; juce::Base64::convertToBase64 (mos, aud.data(), sizeof (float) * (size_t) len);
        juce::String grid; for (int l = 0; l < 9; ++l) for (int s = 0; s < 32; ++s)
        { const bool on = (l == 0 && s % 4 == 0) || (l == 5 && s % 4 == 2) || (l == 2 && s % 8 == 0); grid += on ? '1' : '0'; }
        juce::XmlElement dp ("DigilordDrumPattern");
        dp.setAttribute ("grid", grid); dp.setAttribute ("customKit", 1);
        auto* ck = dp.createNewChildElement ("customKit");
        for (int slot : { 0, 2, 5 }) { auto* c = ck->createNewChildElement ("c");
            c->setAttribute ("slot", slot); c->setAttribute ("rate", 44100.0); c->setAttribute ("len", len); c->setAttribute ("data", mos.toString()); }
        proc.importDrumPatternFile (dp.toString());
        proc.uiCustomKit.store (true);
        // purple CUSTOM-layer triggers (own grid): some over red, some standalone
        for (int s = 0; s < 32; ++s)
        { if (s % 4 == 2) proc.customGrid[0][s].store (1);   // lane 0: offbeat (no red there -> purple only)
          if (s % 8 == 0) proc.customGrid[2][s].store (1);   // lane 2: over the red hits
          if (s % 2 == 0) proc.customGrid[5][s].store (1); } // lane 5: mixed
    }
    if (std::getenv ("DL_WELLDEMO") || std::getenv ("DL_WELLRAIN"))
    {
        proc.uiRun.store (false);
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m;
        proc.processBlock (b, m);
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    ed->setBounds (0, 0, ed->getWidth(), ed->getHeight());
    if (const char* fv = std::getenv ("DL_M2FLIP"))   // start on one engine, then CLICK the SH/TB selector to flip
    {
        const bool toTB = atof (fv) > 0.5;
        if (auto* p = proc.apvts.getParameter ("melody_2_engine"))
            { p->setValueNotifyingHost (toTB ? 0.0f : 1.0f); ed->resized(); }   // start on the OTHER engine, lay it out
        // find the SH/TB LedSelector in the editor tree and send it a real mouse click
        LedSelector* engSel = nullptr;
        std::function<void(juce::Component*)> findSel = [&] (juce::Component* c) {
            for (int i = 0; i < c->getNumChildComponents(); ++i) {
                auto* ch = c->getChildComponent (i);
                if (auto* ls = dynamic_cast<LedSelector*> (ch))
                    if (ls->getOptions().size() == 2 && ls->getOptions()[0] == "SH" && ls->getOptions()[1] == "TB") engSel = ls;
                findSel (ch);
            } };
        findSel (ed.get());
        if (engSel) engSel->advance();   // same code path as a user click
    }
    if (std::getenv ("DL_WELLFRAME"))
    {
        auto* well = dynamic_cast<DigilordAudioProcessorEditor*> (ed.get());
        if (well != nullptr)
        {
            juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m;
            proc.uiRun.store (true);
            for (int k = 0; k < 36; ++k)
            {
                b.clear(); proc.processBlock (b, m); m.clear();
                if (k % 3 == 0)
                    well->updateWellRain (std::getenv ("DL_WELLRAIN") ? 1000.0 + (double) k * 62.0 : -1.0);
            }
        }
    }
    if (std::getenv ("DL_WELLDEMO"))
    {
        auto* well = dynamic_cast<DigilordAudioProcessorEditor*> (ed.get());
        if (well == nullptr) return 3;
        auto dir = juce::File ("/tmp/digilord-well-demo"); dir.createDirectory();
        const int blocksPerFrame = 7, frames = 340;
        juce::AudioBuffer<float> b (2, 512), audio (2, frames * blocksPerFrame * 512);
        juce::MidiBuffer m; proc.uiRun.store (false);
        int sample = 0;
        for (int f = 0; f < frames; ++f)
        {
            if (f == 2) proc.uiRun.store (true);
            if (f == 220) proc.uiRun.store (false);
            for (int j = 0; j < blocksPerFrame; ++j)
            {
                b.clear(); proc.processBlock (b, m); m.clear();
                for (int ch = 0; ch < 2; ++ch) audio.copyFrom (ch, sample, b, ch, 0, 512);
                sample += 512;
                if (j % 3 == 0) well->updateWellRain (1000.0 + (double) sample / 44.1);
            }
            auto snap = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            auto out = dir.getChildFile (juce::String::formatted ("frame%03d.png", f));
            out.deleteFile(); juce::FileOutputStream stream (out);
            juce::PNGImageFormat format; if (! format.writeImageToStream (snap, stream)) return 4;
        }
        auto wav = dir.getChildFile ("audio.wav"); wav.deleteFile();
        juce::WavAudioFormat fmt;
        auto writer = std::unique_ptr<juce::AudioFormatWriter> (fmt.createWriterFor (wav.createOutputStream().release(), 44100.0, 2, 16, {}, 0));
        if (! writer || ! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples())) return 5;
        return 0;
    }
    const float snapScale = std::getenv ("DL_SCALE") ? (float) atof (std::getenv ("DL_SCALE")) : 1.0f;
    juce::Image img = ed->createComponentSnapshot (ed->getLocalBounds(), true, snapScale);
    if (std::getenv ("DL_OUTLINE"))
    {
        juce::Graphics g (img);
        std::function<void(juce::Component*, juce::Point<int>)> walk =
          [&] (juce::Component* c, juce::Point<int> off)
        {
            for (int i = 0; i < c->getNumChildComponents(); ++i)
            {
                auto* ch = c->getChildComponent (i);
                if (! ch->isVisible()) continue;
                auto b = ch->getBounds().translated (off.x, off.y);
                g.setColour (juce::Colours::red);
                g.drawRect (b, 1);
                g.setColour (juce::Colours::yellow);
                g.setFont (9.0f);
                g.drawText (ch->getName(), b.getX(), b.getY() - 9, 120, 9,
                            juce::Justification::topLeft);
                walk (ch, off + ch->getPosition());
            }
        };
        walk (ed.get(), {});
    }
    juce::File out ("/tmp/dl_editor.png");
    out.deleteFile();
    juce::FileOutputStream fos (out);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, fos);
    return 0;
}
