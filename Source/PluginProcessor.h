#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <deque>
#include <array>
#include "ChordDb.h"
#include "JunoVoice.h"
#include "Sh101Voice.h"
#include "Sh101PolyVoice.h"
#include "DjEq.h"
#include "ScratchEngine.h"
#include "Tb303Voice.h"
#include "SamplePoly.h"
#include "BreakSlicer.h"
#include "MasterFx.h"

//==============================================================================
// DIGILORD — groovebox synth.
// Synth engine: Juno-60 flavoured poly voice (see JunoVoice.h), played by MIDI
// and by an internal 16-step sequencer, plus kick/snare/hat drums.
//==============================================================================
class DigilordAudioProcessor : public juce::AudioProcessor,
                               public juce::ChangeBroadcaster
{
public:
    DigilordAudioProcessor();
    ~DigilordAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "DIGILORD"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }   // drum MIDI out
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // CUSTOM-kit sample paths, persisted inside the apvts state tree
    static constexpr int kCustomKitSlots = 8;
    void setCustomKitSample (int slot, const juce::String& fullPath);
    juce::String getCustomKitSample (int slot) const;

    // piano-roll SAMPLE instrument (one polyphonic sample), persisted in state
    void setRollSample (const juce::String& fullPath);
    juce::String getRollSample() const;

    std::atomic<int>  currentStep { 0 };
    std::atomic<long> seqAbsUi { 0 };            // UI-safe mirror of seqAbs (per-lane playhead)
    std::atomic<float> uiSeqPhase { 0.0f };      // CONTINUOUS 16th-step position for a smooth (non-snapping) UI playhead
    std::atomic<bool> running     { false };
    std::atomic<bool> uiRun       { false };   // RUN button on the panel
    std::atomic<int>  uiRollShift { 0 };       // SHIFT arrows: +1 / -1 step nudges
    std::atomic<int>  uiActiveVoice { 0 };     // selected voice: 0 CHORDS(Juno) 1 BASS 2 MELODY(SH-101)
    std::atomic<int>  uiSkin { 0 };            // UI skin: 0 MODERN, 1 CLASSIC (persisted in state)
    std::atomic<bool> uiVoiceKill[5] { };      // set by generateNotes() -> audio thread stops hanging notes on that voice
    std::atomic<int>  uiActiveDrum  { 0 };     // selected drum lane (for per-track EUC)
    std::atomic<int>  uiLastMelodySrc { -1 };  // NORMAL generate: corpus melody index whose rhythm was used (-1 = none)
    std::atomic<bool> uiCustomKit   { false }; // CUSTOM KIT engaged (dropped samples LAYER over the built-in kit)
    // DRY-MUTE (purple): per mixer channel, true = this mute kills only the DRY signal and keeps the
    // FX sends (reverb/delay still heard). false (default) = a normal full mute kills dry AND sends.
    // Channel order matches mixBase: 0 kick 1 snare 2 midtom 3 rim 4 clap 5 chat 6 ohat 7 cowbell
    //                                8 break 9 bass 10 chords 11 melody 12 melody_2 13 sample
    std::atomic<bool> chanDryMute[14] { };
    bool hasCustomSample (int lane) const { return customSample[juce::jlimit (0, 7, lane)].getNumSamples() > 2; }
    std::atomic<int>  uiSmpSelSlice { 0 };     // slice currently selected (from the audition pads)
    std::atomic<int>  uiSmpAudition { -1 };    // one-shot: audition this slice now, then reset to -1
    std::atomic<int>  uiAuditionNote { -1 };   // play this note on the ACTIVE voice (piano-key click); -1 = note off
    std::atomic<float> uiSmpLoopPos { -1.0f }; // SMP (break slicer) playback position 0..1 (-1 silent)
    std::atomic<float> uiSamplePlayPos { -1.0f }; // SAMPLE player (poly) playback position 0..1 (-1 silent)
    std::atomic<float> uiTempo      { 120.0f };// tempo the sequencer is running at (host-linked); shown on the panel
    std::atomic<int>   uiHostSync   { 0 };     // 1 = following the host transport (Ableton), 0 = standalone clock
    static constexpr int kBreakPeaks = 256;
    std::atomic<float> breakPeaks[kBreakPeaks];// waveform peak envelope for the EDIT view
    std::atomic<int>   breakPeakCount { 0 };
    std::atomic<float> rollPeaks[kBreakPeaks]; // roll SAMPLE voice waveform (EDIT view)
    std::atomic<int>   rollPeakCount { 0 };
    void setBreakSample (const juce::String& path);   // store + request load of the SMP sample
    juce::String getBreakSample() const;
    std::atomic<float> scReduction { 0.0f };   // live sidechain gain-reduction (0..1) for the cassette meter
    std::atomic<int>   uiTransposeIdx { 0 };    // active TRANSPOSE bar (0..3) for the panel LEDs
    std::atomic<int>   uiDrumPatLen { 32 };     // global drum/sequence length (grid handle), 1..32
    std::atomic<bool>  uiRecord { false };      // RECORD armed: live MIDI writes into the note sequence
    std::atomic<bool>  uiSnareRoll { false };   // ROLL button held: continuous 32nd-triplet galloping snare roll
    std::atomic<int>   uiLastRecNote { -1 };    // last live-recorded pitch, for the editor to scroll into view
    // KEY/SCALE auto-detection from the entered notes (Max-style readout; drives generate + lock)
    std::atomic<int>   detectedKey   { -1 };    // -1 = not enough notes, fall back to the master knobs
    std::atomic<int>   detectedScale { -1 };
    void updateKeyDetection();
    // KEY SYSTEM. The MELODY defines the key: it is detected from the played/dropped notes and shown on
    // the KEY (C-centred) and SCALE readouts. Played notes are NEVER force-snapped - they are heard
    // verbatim. Generated parts are GENERATED in that key (effectiveKey/effectiveScale are their root),
    // so they conform without any playback snapping. The KEY knob also transposes: when it is turned away
    // from the detected key, keyTranspose() is the (minimal, in-scale) amount every note is shifted live.
    // The KEY knob value is a signed offset from C (0=C, -1=B, +2=D ...); its pitch class is the target key.
    int  masterKeyRoot()  const { return ((masterKeySemi() % 12) + 12) % 12; }                 // pitch class 0..11 of the knob
    // the KEY knob's LITERAL signed value: semitones from C, -12..+12 (the number the knob displays)
    int  masterKeySemi()  const { return juce::jlimit (-12, 12, (int) std::round (apvts.getRawParameterValue ("master_key")->load())); }
    // the key the stored notes are actually in: the melody's detected key, else C (generated parts are
    // rooted at C in the base case and the KEY knob transposes them live - it is NOT the generation root).
    int  effectiveKey()   const { int d = detectedKey.load(); return d >= 0 ? d : 0; }
    // live transpose. BASE (no detected key): the knob is a literal signed transpose, so far-left (-12) is
    // a full octave below centre C and far-right (+12) a full octave above - matches the C/-1/+1 readout.
    // DETECTED: re-key the dropped material by the minimal +/-6 amount; 0 on the detected key (verbatim).
    int  keyTranspose()   const { const int d = detectedKey.load();
                                  if (d < 0) return masterKeySemi();
                                  int t = ((masterKeyRoot() - d) % 12 + 12) % 12; return t > 6 ? t - 12 : t; }
    int  effectiveScale() const { if (apvts.getRawParameterValue ("master_lock")->load() > 0.5f) return juce::jlimit (0, 4, (int) std::round (apvts.getRawParameterValue ("master_scale")->load()));
                                  int d = detectedScale.load(); return d >= 0 ? d : juce::jlimit (0, 4, (int) std::round (apvts.getRawParameterValue ("master_scale")->load())); }

    // HARMONIC MATCH: rank the baked chord progressions by how well they support the current MELODY
    // (voice 2), comparing in the C-normalized domain, and return one of the best-matching. Used for
    // DB-mode chord generation so the chords actually fit the melody. Empty melody -> a random progression.
    std::vector<dlchorddb::Chord> pickChordProgForMelody (juce::Random& rng, int vlen);
    // live-record note tracking (to capture sustained length on note-off)
    long recOnsetAbs[128]  = { 0 };
    int  recOnsetStep[128];
    int  recOnsetVoice[128];
    std::atomic<bool>  uiTapeStopped { false }; // TAPE STOP engaged (varispeed pulldown to a halt)
    std::atomic<bool>  uiTapeRev     { false }; // TAPE REV
    std::atomic<float> uiTapeStopTime { 2.0f }; // stop/spin-up time (seconds) - long 4x slur so the tape audibly winds down to a halt
    std::atomic<int>   uiTapeStutter { 0 };     // stutter subdivision (0 off..5 = 1/16)
    std::atomic<bool>  uiTapeDragging { false }; // dragging the cassette (varispeed)
    std::atomic<float> uiTapeDragSpeed { 1.0f }; // target speed while dragging (1 = live, 0 = stopped)
    std::atomic<float> uiTapeSpeed { 1.0f };     // actual tape speed (for the reels)
    std::atomic<float> uiReelPhase { 0.0f };     // accumulated reel angle (rad) - reels match the audio exactly
    // DJ SCRATCH effect
    std::atomic<bool>  uiScratchGrabbed { false };// hand is on the record
    std::atomic<float> uiScratchPos    { 0.0f };  // hand POSITION from the grab point (radians); read head tracks it
    std::atomic<bool>  uiScratchAutoScratch { false };  // AUTO SCRATCH: record LFO oscillation
    std::atomic<bool>  uiScratchAutoGate    { false };  // AUTO GATE: crossfader gate-database chop
    std::atomic<bool>  uiScratchShown { false };  // scratch deck slid in -> its crossfader/scratch affect audio
    std::atomic<bool>  uiScratchSmplr { false };  // SMPLR mode: deck plays the SAMPLE instrument's buffer
    std::atomic<float> uiScratchCueReq { -1.0f }; // >=0: hot-cue request (0..1 sample position), consumed by the engine
    std::atomic<float> uiScratchCueSweep { -1.0f }; // >=0: backwards-scratch sweep to this cue (right-click)
    bool scratchCueHitPrev[4] { false, false, false, false };   // rising-edge detect for host-mappable cue triggers
    std::atomic<float> uiScratchSmplrPos { -1.0f }; // engine -> UI: current SMPLR play cursor (0..1), -1 when idle
    std::atomic<float> uiScratchAngle  { 0.0f };  // accumulated platter angle (rad) for the display
    // DJ SCRATCH deck is SHELVED for now: the button is hidden and the engine is skipped entirely (zero DSP,
    // records nothing). All the code/params stay wired - flip this to true to bring the deck back later.
    static constexpr bool kDjEnabled = true;   // DJ deck: accumulates its own continuous record buffer, freezes on grab
    bool scratchWasShown = false;              // edge-detect the slide-out to freeze the tape snapshot
    std::atomic<float> uiScratchXfade  { 1.0f };  // crossfader: 1 = audio open, 0 = cut (hand-set)
    std::atomic<float> uiScratchXfadeNow { 1.0f };// crossfader position in use (so the UI fader auto-moves on techniques)
    std::atomic<float> uiScratchXfadePos { 0.0f };// raw crossfader position: 0 = A .. 1 = B
    std::atomic<float> uiScratchBMix   { 0.0f };  // B-mix: blend record (A) vs rest-of-mix (B), AUTO scratch only
    double scratchBeat { 0.0 };                   // continuous scratch clock (locks to host beat when playing)
    int    scratchRandCount { 0 };                // samples since the last RANDOM LFO-rate re-pick
    float  scratchRandRate  { 2.0f };             // current random auto-LFO rate (cycles per beat)
    juce::Random scratchRng;                      // for the RANDOM auto-LFO speed
    std::atomic<int>   uiTapeStutterKick { 0 };  // increments on each stutter-loop restart (reel hitch)

    // 16-step patterns, shared with the editor (atomic per cell -> lock-free)
    static constexpr int kSteps = 32;      // drum grid: 2 measures (16th notes)
    static constexpr int kRollSteps = 64;  // melodic sequences: up to 4 measures (2 pages of 32)
    // per-voice note sequences: 0 CHORDS 1 BASS 2 MELODY 3 MELODY2 4 SAMPLE.
    // all voices play their own line simultaneously; the piano roll views/edits one.
    std::atomic<int> voiceSeq[5][kRollSteps];   // midi note per step, or -1 for rest
    std::atomic<int> voiceLen[5][kRollSteps];   // note length in steps (>=1) for a note starting here
    std::atomic<int> voiceAcc[5][kRollSteps];   // 1 = accented note starting here (per-step accent, e.g. BASS)
    // CHORDS (voice 0) polyphony for FREE mode: extra notes stacked on the step's primary note
    // in voiceSeq[0] (so you can mouse/record real chords). -1 = empty.
    static constexpr int kChordPoly = 7;
    static constexpr int kGhostRatchet = 50;   // drumRatchet code: single hit at 50% velocity (ghost note)
    std::atomic<int> chordPoly[kRollSteps][kChordPoly];
    static constexpr int kSmpSlices = 16;       // SMP grid rows (one per slice) - DIV up to 16
    std::atomic<int> smpCell[kSmpSlices][kSteps]; // SMP grid: 1 = slice r triggers at step s (polyphonic)
    std::atomic<int> drumGrid[9][kSteps];  // 9 lanes x 32 steps: 8 drums + a SAMPLE row
    std::atomic<int> drumRatchet[8][kSteps] {};  // per-step sub-hit count (1 = single, 3 = triplet ratchet); drag a trigger right to set
    std::atomic<int> customGrid[8][kSteps] {};  // CUSTOM-KIT layer: purple triggers that play dropped samples, on top of the red grid

    // piano-roll CLEAR / COPY / PASTE (ports Max rollclear / rollclip / rollpaste).
    void clearRollVoice (int v);                 // empty the viewed voice's line
    void generateSmpGrid();                      // scatter random slice divisions on the SMP grid
    void copyRollVoice  (int v);                 // remember the viewed voice to the clipboard
    void pasteRollVoice (int v);                 // paste the clipboard into the viewed voice
    // chord tones for the CHORDS voice: a diatonic triad (+octave) on the master key/scale,
    // matching the Max ghost()/chordat() behaviour of baking chords from a single root.
    std::vector<int> chordTones (int root) const;
    std::vector<int> diatonicTriad (int root) const;   // 1-3-5 (+oct) stacked on a root, kept in key/scale
    int lockToScale (int note) const;            // snap a note to the master key/scale (Max lk())

    void generatePattern();                     // GENERATE: build drum grid + note sequence
    void genBeatDrums();                          // GENERATE drums from the Max beat database (ACID-weighted)
    void generateNotes();                        // generate the viewed voice's melodic line
    bool loadMidiToVoice (const juce::File& f, int voice);   // import a MIDI file into a voice's 64-step roll
    bool writeVoiceMidi  (const juce::File& f, int voice);   // export a voice's roll as a type-0 MIDI file
    static int euclidOnsets (float density01);     // DENSITY encoder 0..1 -> 1..16 Euclidean onsets
    void fillEuclidLane (int lane, float density); // EUC: even pulses across one measure, both measures
    void fillDensityLane (int lane, float density); // NORMAL: metric-weighted density fill
    // per-synth file presets (TAL-style Save/Load): serialize just one voice's sound params
    juce::String exportVoicePreset (int v) const;   // v: 0 chords,1 bass,2 melody,3 mel2,4 sample
    bool         importVoicePreset (int v, const juce::String& xml);
    // MELODY 2 reuses the BASS (TB) and MELODY (SH) engines, so it shares their preset pools.
    // Export/import a preset with its parameter prefix remapped between engines (bass_<->melody_2_tb_,
    // melody_<->melody_2_), so a Bass/Melody preset loads onto Melody 2 and vice versa.
    juce::String exportVoicePresetMapped (const juce::String& fromPfx, const juce::String& asPfx) const;
    bool         importVoicePresetMapped (const juce::String& filePfx, const juce::String& toPfx, const juce::String& xml);
    void         applyDefaultPresets();             // on fresh instance: load each voice/drums "Default.*" preset from disk
    static bool  paramBelongsToVoice (int v, const juce::String& id);
    void saveDevicePreset (int slot);           // BREAKDOWN SAVE: store every parameter into a slot (0..3)
    void clearBreakdownScenes();                // BREAKDOWN CLEAR: wipe all saved scenes
    void loadDevicePreset (int slot);           // recall a saved device preset
    void morphBreakdown (float t);              // XFADE: morph all params between the 4 saved scenes (Max morphx)
    void applyBreakdownGrids (const juce::ValueTree& slot);   // switch drum/SMP grids + roll to a scene
    void foldLivePatternIntoState();                          // write live drumGrid/SMP/roll/chordPoly into apvts.state (for whole-state save)
    void restorePresetNamesFromState();                       // read saved preset NAMES back into uiPresetName on a state load
    int  lastMorphScene = -1;                   // which breakdown scene's grids are currently loaded

    // DJ EQ (3-band kill/boost) on the master + 10-band analyzer for the OLED meters
    dldjeq::Engine djEq;
    std::atomic<float> djEqMeter[dldjeq::kBands] { };
    dlscratch::Engine scratch;
    bool devicePresetStored (int slot) const;   // is BREAKDOWN slot 0..3 saved?
    void saveDrumPattern (int slot);            // STORE: save the drum grid to a pattern slot
    void loadDrumPattern (int slot);            // PATTERN dropdown: recall a drum grid
    // TAL-style file patterns for the DRUMS area: grid + drums_* sound params as XML
    juce::String exportDrumPatternFile() const;
    bool         importDrumPatternFile (const juce::String& xml);
    // TAL-style file patterns for the PIANO ROLL: all five voice note sequences + chord poly
    juce::String exportRollPattern() const;
    bool         importRollPattern (const juce::String& xml);
    // Whole-device save state: EVERYTHING (all params, drum/SMP grids, roll, song
    // arrangement, sample references) + embedded sample audio, recallable another day.
    juce::String exportDeviceState();
    bool         importDeviceState (const juce::String& xml);

    // --- SONG MODE: 16 arrangement blocks sequencing full-device pattern snapshots ---
    static constexpr int kSongBlocks = 16;
    std::atomic<int> songPat  [kSongBlocks];    // 0 = empty (dash/end), 1..16 = pattern slot to recall
    std::atomic<int> songBars [kSongBlocks];    // measures the block plays (1..8)
    std::atomic<int> songTimes[kSongBlocks];    // repeats (0..8); block holds BARS x TIMES bars
    juce::String     songName [kSongBlocks];    // saved-pattern NAME shown on each block (message thread only)
    juce::String     uiPresetName[7] = { "Init","Init","Init","Init","Init","Init","Init" };  // per-voice/drum/roll preset NAME, saved with the state so the dropdowns show what you hear
    std::atomic<int> uiSongView { 0 };          // SONG MODE panel showing in place of the roll
    std::atomic<int> uiSongRun  { 0 };          // 0 stopped, 1 play-to-end, 2 loop
    std::atomic<int> uiSongPtr  { -1 };         // block currently playing (panel highlight), -1 none
    void saveSongPattern   (int slot);          // snapshot ALL params + grids + sequences into slot 1..16
    void recallSongPattern (int slot);          // recall a full snapshot
    void writeSongSnapshot (juce::ValueTree s); // serialise the live musical state into a node
    void readSongSnapshot  (juce::ValueTree s); // restore the live musical state from a node
    void savePreSongState();                    // stash the live pattern before song mode takes over
    void restorePreSongState();                 // put the pre-song pattern back when song mode ends
    bool songPatternStored (int slot) const;    // does slot 1..16 hold a saved snapshot?
    bool loadStatePresetIntoSongSlot (int slot, const juce::String& digistateText);  // named preset -> slot
    void pushDrumUndo();                         // snapshot grid before a change (UI thread)
    void undoDrumGrid();                         // UNDO: restore the last snapshot
    void redoDrumGrid();                         // REDO: re-apply the last undone snapshot
    int  computeBounceGaps (double qSamp, float tm, bool sync, bool rev, double* out) const; // Max bgaps()
    void clearGrid()                            // CLEAR GRID: wipe all steps
    {
        for (int l = 0; l < 9; ++l) for (int s = 0; s < kSteps; ++s) drumGrid[l][s].store (0);
        const int v = juce::jlimit (0, 4, uiActiveVoice.load());        // clear only the viewed voice's line
        for (int s = 0; s < kRollSteps; ++s) { voiceSeq[v][s].store (-1); voiceLen[v][s].store (1); voiceAcc[v][s].store (0); }
        if (v == 0) for (int s = 0; s < kRollSteps; ++s) for (int k = 0; k < kChordPoly; ++k) chordPoly[s][k].store (-1);
    }

    float getParam (const char* id) const
    {
        if (auto* p = apvts.getRawParameterValue (id)) return p->load();
        return 0.0f;
    }

    // 0 POLY (Juno), 1 MONO (SH-101), 2 TRANSISTOR (TB-303) - the synth a part (0 chords / 1 bass /
    // 2 melody) is currently set to. Public so the editor can route preset pools by selected synth.
    int  partSynthType (int part) const;
    juce::String partEnginePrefix (int part) const;   // namespace prefix for a part's selected engine

private:
    void advanceStep();
    void triggerStep (int s);
    void serviceAudition();                 // play/stop the piano-key audition note on the active voice

    // --- per-part selectable synth routing (parts 0 chords / 1 bass / 2 melody) ---
    void partNoteOn  (int part, int n, bool accent, bool slide, bool sustain, float gate);
    void partNoteOff (int part, int n);
    void partAllOff  (int part);            // silence every engine class for this part
    int  partSynthPrev[4] { 0, 2, 1, 1 };   // last-seen type per part (native defaults), for engine-switch panics
    int  lastAuditionNote = -1;             // audio-thread: note currently held by the audition
    long lastAbsStep = -1;                        // host-synced 16th-note index last fired
    bool seqRunPrev = false;                      // was the sequencer running last block (for stop-edge detection)
    bool m2EnginePrev = false;                     // Melody 2 engine last block (release both on a TB<->SH flip)
    long seqAbs = 0;                              // monotonic step counter (for per-lane polymeter)
    dlsample::Params sampleParams() const;
    bool genPrev = false;                        // rising-edge latch for the GENERATE button

    // SONG MODE engine (audio thread): advance one arrangement block per bar
    long songBarPrev = -1;                        // last bar index the song engine saw
    int  songRunPrev = 0;                         // rising-edge latch on uiSongRun
    int  songPtr = 0, songBarCt = 0;              // current block + bars elapsed in it
    bool songStarted = false;
    // per-sample smoothed mixer gains (kills mute/solo pops + breakdown-morph zipper on the channels)
    struct MixSmooth { float gL = 1.0f, gR = 1.0f, sL = 1.0f, sR = 1.0f; };
    MixSmooth mixSm[14];
    bool mixSmReady = false;
    bool preSongRunState = false;                 // uiRun value before song mode engaged (restored on exit)
    bool preSongCaptured = false;                 // a pre-song snapshot is stashed and awaits restore
    bool songPendingStart = false;                // song PLAY pressed, waiting for the launch boundary
    bool songPendingDownbeat = false;             // true -> launch (and engage RUN) on the host '1'; false -> at the roll top
    long songHostBarPrev = -1;                    // host bar index, for downbeat detection while armed
    int  songFirstFilled() const;                 // first arrangement block that holds a pattern (-1 none)
    void songTick();                              // one bar: hold / advance / loop / stop
    void songEnter (int i);                       // jump to block i and recall its pattern
    bool eucPrev = false;                         // EUC mode latch (fill on enable)
    int  eucLenPrev = 0;                          // pattern length when EUC last filled
    float eucDensPrev[8] { -1,-1,-1,-1,-1,-1,-1,-1 };  // per-lane density when EUC last filled
    float eucDensActivePrev = -1.0f; int eucLanePrev = -1;   // per-track density fill tracking

    // chord arpeggiator (CHORDS voice)
    std::vector<int> arpHeld;                     // currently held notes
    std::vector<int> arpSounding;                 // arp notes currently playing (for note-off, incl. CHORD)
    int  arpIndex = 0, arpLastNote = -1;
    double arpStepAccum = 0.0;                     // step accumulator for the ARP RATE clock division

    double sampleRate  = 44100.0;
    double stepSamples = 0.0;
    double smpMeasureSamples = 0.0;   // samples in one bar at the host tempo (SMP grid warp target)
    float  fxGateSm = 1.0f;           // smoothed FX gate gain (per-bus gate, Max-style TARGET routing)
    double stepCounter = 0.0;
    int    step        = 0;
    int    seqNoteV[5] { -1, -1, -1, -1, -1 };   // per-voice held note for note-off
    int    melOctCount = 0;                       // MELODY OCT JUMP: trigger counter
    int    bassOctCount = 0;                      // BASS OCT JUMP / SUSTAIN: trigger counter
    int    mel2OctCount = 0;                      // MELODY 2 OCT JUMP / SUSTAIN: trigger counter
    int    chordsOctCount = 0;                    // CHORDS-on-TRANSISTOR OCT JUMP: trigger counter
    // ANALOG: slow shared pitch-drift random walk (per-note random lives in each engine)
    juce::Random analogRng;
    float  analogWander = 0.0f, analogWanderTarget = 0.0f;
    int    analogWanderCount = 0;
    int    seqHoldV[5] { 0, 0, 0, 0, 0 };        // steps remaining before the held note is released
    std::vector<int> seqChord0;                  // CHORDS voice: all tones currently sounding (polyphonic)
    std::vector<int> seqChordNotes;              // CHORDS voice: the current chord's notes (arp source when no MIDI held)
    // piano-roll clipboard (message thread): one voice's line, copied for PASTE
    int    rollClipAcc[kRollSteps] = { 0 };
    int    rollClipSeq[kRollSteps];
    int    rollClipLen[kRollSteps];
    bool   rollClipValid = false;
    bool   isStandalone = false;
    float  scEnv       = 0.0f;   // sidechain ducking envelope (audio thread)
    int    scHoldCtr   = 0;      // samples remaining in the HOLD phase (envelope stays full before releasing)
    std::vector<float> scGainBuf, scKickL, scKickR;   // MIX-mode: per-sample duck gain + exempt kick, applied post-FX (pre-tape)
    std::vector<float> fxGateBuf;                      // per-sample FX-gate gain, applied to the reverb/delay returns

    dljuno::Engine juno;                        // CHORDS voice
    juce::AudioBuffer<float> junoBuf;
    dlsh101::Engine sh101;                      // MELODY voice
    juce::AudioBuffer<float> sh101Buf;
    dltb303::Engine tb303;                      // BASS voice (TB-303)
    juce::AudioBuffer<float> tb303Buf;
    // Max bass DJ-filter HP (TPT SVF highpass + resonance + makeup gain + LFO) state
    struct DjHpState { float z1L = 0, z2L = 0, z1R = 0, z2R = 0, lph = 0; };
    DjHpState djHp[4];   // TB-303 DJ-HP filter state, one per part bus (chords/bass/melody/melody2)
    dltb303::Engine tb303b;                     // MELODY 2 alt engine: 2nd TB-303 (TB mode)
    float b2HpZ1L = 0.0f, b2HpZ2L = 0.0f, b2HpZ1R = 0.0f, b2HpZ2R = 0.0f, b2HpLph = 0.0f;   // Melody 2 TB HP filter state
    // SMP/break rhythmic GATE (tempo-synced tremolo gate) state
    float bGatePhase = 0.0f, bGateEnv = 0.0f;
    dlsh101poly::Engine juno2;                  // MELODY 2 voice (polyphonic SH-101)
    juce::AudioBuffer<float> juno2Buf;
    // --- Per-part selectable synth: each musical part can be driven by a POLY (Juno),
    //     MONO (SH-101) or TRANSISTOR (TB-303) engine. The part's native engine above is
    //     reused for its default type; these are the alternate (non-native) instances, so
    //     every part has an independent voice of each engine class (no cross-part collisions).
    //     Bus mapping is unchanged: chords->junoBuf, bass->tb303Buf, melody->sh101Buf.
    dlsh101::Engine c_sh;  dltb303::Engine c_tb;   // CHORDS part as MONO / TRANSISTOR
    dljuno::Engine  b_ju;  dlsh101::Engine b_sh;   // BASS part as POLY / MONO
    dljuno::Engine  m_ju;  dltb303::Engine m_tb;   // MELODY part as POLY / TRANSISTOR
    dljuno::Engine  m2_ju;                         // MELODY 2 part as POLY (MONO=juno2, TRANSISTOR=tb303b)
    dlsample::Engine sampler;                   // SAMPLE voice (poly sample player)
    BreakSlicer       breakSlicer;              // SMP page slice player (own sample, independent)
    // SMP BOUNCE: per-slice retrigger series (Max bgaps()), mirrors the drum-lane BOUNCE
    struct SmpBounce { double gaps[16] { 0 }; double timer = 0.0; int count = 0, idx = 0, slice = 0, div = 1; float pit = 1.0f, gain = 1.0f; bool rev = false; };
    SmpBounce         smpBounce[kSmpSlices];
    juce::AudioBuffer<float> samplerBuf;
    juce::String loadedRollSample;              // path currently loaded into the sampler
    juce::String loadedBreakSample;             // path currently loaded into the break slicer
    dlmaster::Engine masterFx;                  // DJ filter / gate / delay / reverb / tape
    juce::dsp::StateVariableTPTFilter<float> djBusLP, djBusHP;   // DJ filter when SOURCE = DRUMS / SYNTHS (per-bus, pre-FX)

    // ---- drum voices: 8 lanes (Kick,Snare,MidTom,Rim,Clap,C.Hat,O.Hat,Cowbell) ----
    struct DrumVoice
    {
        int   lane = 0; bool active = false;
        double t = 0.0, phase = 0.0, phase2 = 0.0;
        float freq = 100.0f, freq2 = 150.0f, decRate = 10.0f, amp = 0.0f;
        float hp = 0.0f, lp = 0.0f;                 // simple noise filter states
        int   burst = 0; double burstT = 0.0;        // clap retrigger bursts
        bool  useSample = false; double sPos = 0.0; float sRate = 1.0f;   // sample playback (kits)
        const juce::AudioBuffer<float>* sBuf = nullptr;
        double bounceGaps[16] { 0 }; int bounceCount = 0, bounceIdx = 0;   // BOUNCE: Max bgaps() series
        double bounceTimer = 0.0; bool bounceRev = false;
        int    ratchetLeft = 0; double ratchetTimer = 0.0, ratchetGap = 0.0; float ratchetVel = 0.0f;  // RATCHET: N even sub-hits within a step
        float  ratchetFade = 1.0f;   // per sub-hit velocity multiplier (1.0 = even; <1 = fading roll)
        bool   silent = false;       // forced silence (e.g. empty CUSTOM lane) - no render, no ratchet/bounce re-hits
        double startDelay = 0.0;     // ANALOG humanize: samples to wait before the hit sounds (0 = on-grid)
        float  lastOut = 0.0f;       // last output sample (for the retrigger de-click)
        float  declick = 0.0f;       // residual of the previous hit, bled out so a retrigger doesn't cut abruptly
        float  declickCoef = 0.0f;   // one-pole fade coefficient for the residual
    };
    DrumVoice drums[8];
    DrumVoice drumsCustom[8];   // CUSTOM-KIT layer: dropped samples play IN ADDITION to the built-in kit
    std::deque<std::array<int, 9 * kSteps>> drumUndo;   // up to 10 grid snapshots (UNDO)
    std::deque<std::array<int, 9 * kSteps>> drumRedo;   // snapshots popped by UNDO (REDO)
    std::deque<std::array<int, 8 * kSteps>> customUndo; // CUSTOM-KIT purple layer, stepped in lockstep
    std::deque<std::array<int, 8 * kSteps>> customRedo; //   with drumUndo/drumRedo so UNDO covers both
    juce::MidiBuffer drumMidiBuf;                 // drum hits emitted as MIDI (GM notes)
    int curTrigOffset = 0;                         // sample offset of the step being triggered
    double rollBeatAcc = 0.0; long snareRollIdx = -1;    // grid-locked ROLL clock: beat accumulator + last fired grid index
    double curStepSamples = 2756.0;                // samples per 16th-note (for bounce sync)
    juce::Random rng;

    // embedded drum-kit samples [kit index 0..3 = DS/9/8/7][lane] (empty = synthesize)
    juce::AudioBuffer<float> kitSample[4][8];
    double kitFileRate = 48000.0;
    juce::AudioBuffer<float> customSample[8];     // CUSTOM KIT: user-dropped samples, one per lane
    double customRate[8] { 48000,48000,48000,48000,48000,48000,48000,48000 };
    void loadCustomSampleFile (int slot, const juce::String& path);   // read a dropped file into a lane
    void reloadCustomKit();                                            // reload all lanes from saved paths
    void loadKits();

    void triggerDrum (int lane, float accent, double startDelay = 0.0);
    double analogDelay (double stepSamples, bool first, bool last);   // ANALOG humanize: signed timing nudge as a non-negative start-delay
    void triggerCustom (int lane, float velocity);   // fire the CUSTOM-KIT layer voice (dropped sample) for a lane
    float renderDrum (DrumVoice& d);         // wrapper: renders the voice + bleeds the de-click residual
    float renderDrumCore (DrumVoice& d);     // the raw voice render

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DigilordAudioProcessor)
};
