#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "DigilordParams.h"
#include "BinaryData.h"
#include "BeatDB.h"
#include "ChordDb.h"
#include "ChordMarkov.h"
#include "BassDb.h"
#include "BassMarkov.h"
#include "MelodyDb.h"
#include "MelodyMarkov.h"
#include "StyleProfile.h"
#include <algorithm>
#include <vector>

// Master key/scale table, ported verbatim from the Max device (SCALES, variable length):
// 0 minor pentatonic, 1 phrygian, 2 dorian, 3 major, 4 natural minor (matches the SCALE labels).
static const std::vector<int> kDlScales[5] = {
    { 0, 3, 5, 7, 10 },            // 0 minor pentatonic
    { 0, 1, 3, 5, 7, 8, 10 },      // 1 phrygian
    { 0, 2, 3, 5, 7, 9, 10 },      // 2 dorian
    { 0, 2, 4, 5, 7, 9, 11 },      // 3 major
    { 0, 2, 3, 5, 7, 8, 10 } };    // 4 natural minor

//==============================================================================
DigilordAudioProcessor::DigilordAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withOutput ("Mix",      juce::AudioChannelSet::stereo(), true)
          .withOutput ("Kick",     juce::AudioChannelSet::stereo(), false)
          .withOutput ("Snare",    juce::AudioChannelSet::stereo(), false)
          .withOutput ("MidTom",   juce::AudioChannelSet::stereo(), false)
          .withOutput ("Rim",      juce::AudioChannelSet::stereo(), false)
          .withOutput ("Clap",     juce::AudioChannelSet::stereo(), false)
          .withOutput ("ClosedHat",juce::AudioChannelSet::stereo(), false)
          .withOutput ("OpenHat",  juce::AudioChannelSet::stereo(), false)
          .withOutput ("Cowbell",  juce::AudioChannelSet::stereo(), false)
          .withOutput ("Bass",     juce::AudioChannelSet::stereo(), false)
          .withOutput ("Chords",   juce::AudioChannelSet::stereo(), false)
          .withOutput ("Melody",   juce::AudioChannelSet::stereo(), false)
          .withOutput ("Melody2",  juce::AudioChannelSet::stereo(), false)
          .withOutput ("Sample",   juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    isStandalone = (wrapperType == wrapperType_Standalone);

    const int n[16] { 48,-1,51,-1,55,-1,48,-1, 53,-1,48,-1,46,-1,48,-1 };
    for (int v = 0; v < 5; ++v)
        for (int i = 0; i < kRollSteps; ++i)
        {
            voiceSeq[v][i].store (v == 0 ? n[i % 16] : -1);   // chords gets a default line; others empty
            voiceLen[v][i].store (1);                          // every note starts one step long
        }
    for (int r = 0; r < kSmpSlices; ++r) for (int s = 0; s < kSteps; ++s) smpCell[r][s].store (0);  // SMP grid starts empty
    for (int i = 0; i < kSongBlocks; ++i)                          // SONG grid: all blocks empty (dash)
    { songPat[i].store (0); songBars[i].store (1); songTimes[i].store (0); }

    // default drum pattern: lanes 0=Kick 1=Rim 2=Snare 3=Clap 4=C.Hat 5=O.Hat 6=Cowb 7=Samp
    // default pattern over the first bar; it repeats across the 2-bar (32-step) grid
    const int def[9][16] = {
        {1,0,0,0, 0,0,0,0, 1,0,0,0, 0,0,1,0},  // 0 kick
        {0,0,0,0, 1,0,0,0, 0,0,0,0, 1,0,0,0},  // 1 snare
        {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0},  // 2 midtom
        {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0},  // 3 rim
        {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0},  // 4 clap
        {1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,1},  // 5 closed hat
        {0,0,0,0, 0,0,1,0, 0,0,0,0, 0,0,1,0},  // 6 open hat
        {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0},  // 7 cowbell
        {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0},  // 8 SAMPLE
    };
    for (int l = 0; l < 9; ++l)
        for (int i = 0; i < kSteps; ++i)
            drumGrid[l][i].store (def[l][i % 16]);
    for (int l = 0; l < 8; ++l)
        for (int i = 0; i < kSteps; ++i)
            drumRatchet[l][i].store (1);

    // on a FRESH instance, apply any saved "Default" presets for every instrument + drums. When a host
    // later restores a saved project, setStateInformation runs after this and overrides it (as it should).
    applyDefaultPresets();
}

// Load each voice's + drums' "Default.<ext>" preset from the on-disk Presets folder, if present.
// Path matches the editor's voicePresetsDir(): <userAppData>/DIGILORD/Presets/<Voice>/Default.<ext>
void DigilordAudioProcessor::applyDefaultPresets()
{
    static const char* vn[6]  = { "Chords", "Bass", "Melody", "Melody2", "Sample", "Drums" };
    static const char* ext[6] = { "digipreset", "digipreset", "digipreset", "digipreset", "digipreset", "digidrums" };
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                  .getChildFile ("DIGILORD").getChildFile ("Presets");
    for (int v = 0; v < 6; ++v)
    {
        auto f = base.getChildFile (vn[v]).getChildFile (juce::String ("Default.") + ext[v]);
        if (! f.existsAsFile()) continue;
        const juce::String text = f.loadFileAsString();
        if (v == 5) importDrumPatternFile (text);     // drums
        else        importVoicePreset (v, text);       // chords / bass / melody / mel2 / sample
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout
DigilordAudioProcessor::createParameterLayout()
{
    using R = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Build every control straight from the Max-device inventory (DigilordParams.h)
    for (const auto& d : dlp::PARAMS)
    {
        const juce::ParameterID pid (d.id, 1);
        switch (d.kind)
        {
            case dlp::Button:
                params.push_back (std::make_unique<juce::AudioParameterBool> (
                    pid, d.name, d.def > 0.5f));
                break;
            case dlp::Choice:
            {
                const int lo = (int) d.mn, hi = juce::jmax (lo + 1, (int) d.mx);
                params.push_back (std::make_unique<juce::AudioParameterInt> (
                    pid, d.name, lo, hi, juce::jlimit (lo, hi, (int) d.def)));
                break;
            }
            case dlp::Number:   // integer quantity (steps, voices, polyphony...) - snaps 1..N
            {
                const int lo = (int) d.mn, hi = juce::jmax (lo + 1, (int) d.mx);
                params.push_back (std::make_unique<juce::AudioParameterInt> (
                    pid, d.name, lo, hi, juce::jlimit (lo, hi, (int) d.def)));
                break;
            }
            default: // Knob
            {
                R range (d.mn, d.mx);
                // LFO rate knobs: skew toward the low end so they start slow and give fine
                // control there (linear made 1% of the throw already fairly fast)
                const juce::String kid (d.id);
                if (kid.contains ("lfo") && kid.endsWith ("rate"))
                    range = R (d.mn, d.mx, 0.0001f, 0.3f);
                params.push_back (std::make_unique<juce::AudioParameterFloat> (
                    pid, d.name, range, d.def));
                break;
            }
        }
    }

    // VST-only continuous breakdown crossfader (device stores A/B/C/D slots)
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("xfade", 1), "Crossfader", R (0.0f, 1.0f), 0.0f));

    return { params.begin(), params.end() };
}

//==============================================================================
void DigilordAudioProcessor::prepareToPlay (double sr, int samplesPerBlock)
{
    sampleRate  = sr;
    for (int l = 0; l < 8; ++l) { for (int s = 0; s < kSteps; ++s) { drumTuneAuto[l][s].store (5.0f); drumDecayAuto[l][s].store (5.0f); } }   // MEM buffers default to centre
    djEq.prepare (sr, djEqMeter);
    scratch.prepare (sr);
    // default AUTO scratch: record swings once per beat; crossfader gate = a classic transformer-style
    // 16th chop (the "timing database" - one bool per 16th across the bar). Easily retuned later.
    {
        // bold, obviously-rhythmic transformer chop (half the 16ths cut) so the pattern is clearly heard
        static const bool defGate[16] = { true,  false, true,  false,
                                          true,  true,  false, true,
                                          true,  false, true,  false,
                                          true,  true,  false, true };
        for (int i = 0; i < 16; ++i) scratch.gate16[i] = defGate[i];
        scratch.autoRate  = 2.0f;   // record swings twice per beat (8th-note baby scratch)
        scratch.autoScrub = 1.2f;
    }
    stepSamples = sr * 60.0 / 128.0 / 4.0;
    stepCounter = 0.0;
    step = 0; for (int v = 0; v < 5; ++v) seqNoteV[v] = -1;
    for (int i = 0; i < 128; ++i) { recOnsetStep[i] = -1; recOnsetVoice[i] = 0; recOnsetAbs[i] = 0; }
    for (int s = 0; s < kRollSteps; ++s) for (int k = 0; k < kChordPoly; ++k) chordPoly[s][k].store (-1);

    scGainBuf.assign ((size_t) juce::jmax (1, samplesPerBlock), 1.0f);
    scKickL.assign ((size_t) juce::jmax (1, samplesPerBlock), 0.0f);
    scKickR.assign ((size_t) juce::jmax (1, samplesPerBlock), 0.0f);
    fxGateBuf.assign ((size_t) juce::jmax (1, samplesPerBlock), 1.0f);
    juno.prepare (sr, samplesPerBlock);
    junoBuf.setSize (2, samplesPerBlock);
    sh101.prepare (sr, samplesPerBlock);
    sh101Buf.setSize (2, samplesPerBlock);
    tb303.prepare (sr, samplesPerBlock);
    tb303b.prepare (sr, samplesPerBlock);                 // Melody 2 alt TB-303 engine
    m2EnginePrev = getParam ("melody_2_engine") > 0.5f;
    tb303Buf.setSize (2, samplesPerBlock);
    juno2.prepare (sr, samplesPerBlock);
    juno2.mono = true;                      // MELODY 2 SH is monophonic, exactly like MELODY
    juno2Buf.setSize (2, samplesPerBlock);
    sampler.prepare (sr, samplesPerBlock);
    breakSlicer.prepare (sr);
    samplerBuf.setSize (2, samplesPerBlock);
    masterFx.prepare (sr, samplesPerBlock);
    { juce::dsp::ProcessSpec djs { sr, (juce::uint32) juce::jmax (1, samplesPerBlock), 4 };   // ch 0/1 bus, ch 2/3 kick
      djBusLP.prepare (djs); djBusLP.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
      djBusHP.prepare (djs); djBusHP.setType (juce::dsp::StateVariableTPTFilterType::highpass); }
    setLatencySamples (masterFx.stretchLatency());   // tape time-stretch grain latency
    loadKits();
    for (auto& d : drums) d = {};
    for (auto& d : drumsCustom) d = {};
}

void DigilordAudioProcessor::loadKits()
{
    // kit index: 0 KIT DS, 1 KIT 9, 2 KIT 8 (808), 3 KIT 7 (707)
    static const char* lanes[8] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell" };
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    auto loadInto = [&] (int kit, const char* prefix)
    {
        for (int l = 0; l < 8; ++l)
        {
            const juce::String res = juce::String (prefix) + lanes[l] + "_wav";
            int size = 0;
            const void* data = BinaryData::getNamedResource (res.toRawUTF8(), size);
            if (data == nullptr || size <= 0) continue;
            auto is = std::make_unique<juce::MemoryInputStream> (data, (size_t) size, false);
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (std::move (is)));
            if (rd == nullptr) continue;
            auto& dst = kitSample[kit][l];
            dst.setSize (1, (int) rd->lengthInSamples); dst.clear();
            juce::AudioBuffer<float> tmp ((int) rd->numChannels, (int) rd->lengthInSamples);
            rd->read (&tmp, 0, (int) rd->lengthInSamples, 0, true, true);
            for (int ch = 0; ch < tmp.getNumChannels(); ++ch)
                dst.addFrom (0, 0, tmp, ch, 0, tmp.getNumSamples(), 1.0f / tmp.getNumChannels());
            kitFileRate = rd->sampleRate > 0 ? rd->sampleRate : 48000.0;
        }
    };
    loadInto (3, "kit7_");   // KIT 7  = TR-707
    loadInto (2, "kit8_");   // KIT 8  = TR-808
    loadInto (1, "kit9_");   // KIT 9
}

bool DigilordAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto main = layouts.getMainOutputChannelSet();
    if (main != juce::AudioChannelSet::mono() && main != juce::AudioChannelSet::stereo())
        return false;
    // each stem bus must be stereo or disabled (so stereo-only hosts still work)
    for (int b = 1; b < layouts.outputBuses.size(); ++b)
    {
        const auto s = layouts.outputBuses[b];
        if (s != juce::AudioChannelSet::stereo() && s != juce::AudioChannelSet::disabled())
            return false;
    }
    return true;
}

//==============================================================================
// lane: 0 Kick 1 Snare 2 MidTom 3 Rim 4 Clap 5 C.Hat 6 O.Hat 7 Cowbell
void DigilordAudioProcessor::triggerDrum (int lane, float velocity)
{
    auto& d = drums[juce::jlimit (0, 7, lane)];
    d.lane = lane; d.t = 0.0; d.phase = 0.0; d.phase2 = 0.0; d.active = true;
    d.hp = d.lp = 0.0f; d.burst = 0; d.burstT = 0.0;
    d.amp = juce::jlimit (0.0f, 1.0f, velocity);     // velocity 0..1 -> amplitude
    d.useSample = false; d.sPos = 0.0; d.sRate = 1.0f; d.sBuf = nullptr;
    // BOUNCE: per-track retrigger (each lane has its own on/time/sync/rev, like the Max)
    static const char* bchan[8] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell" };
    const juce::String bc = bchan[juce::jlimit (0, 7, lane)];
    if (bc.isNotEmpty() && getParam ((bc + "_bounce").toRawUTF8()) > 0.5f)
    {
        const float bt   = getParam ((bc + "_bounce_time").toRawUTF8());
        const bool  sync = getParam ((bc + "_bounce_sync").toRawUTF8()) > 0.5f;
        const bool  rev  = getParam ((bc + "_bounce_rev").toRawUTF8())  > 0.5f;
        const double q   = curStepSamples * 4.0;                         // samples per beat (q in Max bgaps)
        d.bounceCount = computeBounceGaps (q, bt, sync, rev, d.bounceGaps);
        d.bounceIdx   = 0;
        d.bounceTimer = d.bounceCount > 0 ? d.bounceGaps[0] : 0.0;
        d.bounceRev   = rev;
    }
    else { d.bounceCount = 0; d.bounceIdx = 0; }

    auto pr = [this] (const char* id) { return getParam (id); };
    static const char* pfx[8] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell" };
    const juce::String rpId = juce::String (pfx[juce::jlimit (0, 7, lane)]) + "_random_pitch";
    const float rp = getParam (rpId.toRawUTF8());   // 0..10
    // Max: rp = pow(2, noise() * drp * 0.075) -> up to +-9 semitones per hit
    const float detune = std::pow (2.0f, (rng.nextFloat() * 2.0f - 1.0f) * rp * 0.075f);

    // DECAY knob is a unified 0..10 scale on every drum.
    //  - sampled drums: 0..10 -> amplitude-decay rate for the exp env in renderDrum
    //    (1 ~= 32ms, very short; 10 ~= natural full sample).
    //  - synth drums: 0..10 maps back into each voice's original decay range so the
    //    analog voices behave exactly as before across the knob.
    auto sampleDecRate = [] (float D) {
        const float tauMs = 15.0f * std::pow (2000.0f, juce::jlimit (0.0f, 10.0f, D) / 10.0f);
        return 1000.0f / tauMs;                       // 1/sec, used as exp(-t * decRate)
    };
    auto synthDec = [] (float D, float lo, float hi) {
        return lo * std::pow (hi / lo, juce::jlimit (0.0f, 10.0f, D) / 10.0f);
    };
    // MEM automation: when a lane has recorded TUNE/DECAY automation, play back the value at the current step
    const int astep = juce::jlimit (0, kSteps - 1, step);
    auto decP = [&] (int ln) { ln = juce::jlimit (0, 7, ln);
        return drumAutoHas[ln].load() ? drumDecayAuto[ln][astep].load()
                                       : getParam ((juce::String (pfx[ln]) + "_decay").toRawUTF8()); };
    // TUNE knob is a unified 0..10 scale: 5 = centre (original pitch), 0 = -12 st, 10 = +12 st.
    auto tuneRatio = [] (float D) { return std::pow (2.0f, (juce::jlimit (0.0f, 10.0f, D) - 5.0f) * 0.2f); };
    auto tuneP = [&] (int ln) { ln = juce::jlimit (0, 7, ln);
        const float tv = drumAutoHas[ln].load() ? drumTuneAuto[ln][astep].load()
                                                 : getParam ((juce::String (pfx[ln]) + "_tune").toRawUTF8());
        return tuneRatio (tv); };

    // (the CUSTOM-KIT layer fires separately from its own grid via triggerCustom(); this voice
    //  always plays the built-in kit so the red triggers keep sounding underneath it.)

    // Sampled kits (KIT 7 = index 3 / KIT 8 = index 2): play the embedded sample.
    // KIT FM overrides any loaded kit - when the FM engine is engaged we skip the sample entirely so
    // the FM voices always play (otherwise a sampled kit's useSample flag would block FM).
    const bool fmEngage = getParam ("drum_fm") > 0.5f;
    const int kit = juce::jlimit (0, 3, (int) std::round (getParam ("drum_kit")));
    if (! fmEngage && kitSample[kit][lane].getNumSamples() > 2)
    {
        d.useSample = true;
        d.sBuf = &kitSample[kit][lane];
        // TUNE knob (0..10) -> playback pitch, +/-12 semitones around centre (5)
        const float pitch = tuneP (lane);
        d.sRate = (float) (kitFileRate / sampleRate) * juce::jlimit (0.25f, 4.0f, pitch * detune);
        d.decRate = sampleDecRate (decP (lane));       // DECAY envelope on the kit sample
        return;
    }

    switch (lane)
    {
        case 0: d.freq = 55.0f * tuneP (0) * detune; d.decRate = 1000.0f / synthDec (decP (0), 20.0f, 2000.0f); break;
        case 1: d.freq = 200.0f * tuneP (1) * detune; d.freq2 = d.freq * 1.6f;
                d.decRate = 1000.0f / synthDec (decP (1), 10.0f, 1000.0f); break;
        case 2: d.freq = 120.0f * tuneP (2) * detune; d.decRate = 1000.0f / synthDec (decP (2), 20.0f, 1500.0f); break;
        case 3: d.freq = 1700.0f * tuneP (3) * detune; d.decRate = 40.0f / synthDec (decP (3), 0.3f, 3.0f); break;
        case 4: d.decRate = 24.0f / synthDec (decP (4), 0.3f, 3.0f); break;
        case 5: d.freq = 8000.0f * tuneP (5); d.decRate = 55.0f / synthDec (decP (5), 0.4f, 6.0f); break;   // wide range -> DECAY can sustain the closed hat
        case 6: d.freq = 7000.0f * tuneP (6); d.decRate = 12.0f / synthDec (decP (6), 0.15f, 1.0f); break;
        case 7: d.freq = 540.0f * tuneP (7); d.freq2 = d.freq * 1.5f;
                d.decRate = 18.0f / synthDec (decP (7), 0.15f, 1.0f); break;
        default: break;
    }

    // ---- FM KIT: build the per-voice FM core. Each voice has an optimized config so that with the three
    //      knobs (FM / METAL / DRIVE) at 0 it still sounds like itself; turning them up adds FM body, pushes
    //      the modulator ratio inharmonic (metallic/clangy), and wavefolds the output (aggressive/distorted).
    d.fmOn = getParam ("drum_fm") > 0.5f && ! d.useSample;
    if (d.fmOn)
    {
        struct FmCfg { float base, pDepth, pRate, natIdx, idxRate, natRatio, metalRatio, natFb, noiseMix; };
        static const FmCfg cfg[8] = {
            //  base   pDepth pRate  natIdx idxRate natRatio metalRatio natFb noiseMix
            {   55.0f, 2.2f,  48.0f, 0.15f, 70.0f,  1.0f,    3.3f,      0.00f, 0.00f },  // 0 kick  - deep pitch sweep, clean->clangy
            {  180.0f, 0.25f, 40.0f, 0.00f, 45.0f,  1.83f,   4.7f,      0.20f, 0.60f },  // 1 snare - parallel body (180 + 330Hz) + white-noise wires
            {  120.0f, 1.1f,  26.0f, 0.20f, 40.0f,  1.0f,    2.7f,      0.00f, 0.00f },  // 2 tom   - deep swept sine -> metallic
            { 1700.0f, 0.0f,  30.0f, 1.60f, 120.0f, 1.0f,    5.1f,      0.20f, 0.15f },  // 3 rim   - sharp inharmonic tick
            { 1100.0f, 0.0f,  30.0f, 0.00f, 40.0f,  1.0f,    3.7f,      0.40f, 0.70f },  // 4 clap  - noise bursts (+ FM bite via FM knob)
            { 8000.0f, 0.0f,  30.0f, 2.40f, 80.0f,  1.4f,    7.0f,      0.60f, 0.35f },  // 5 c.hat - bright inharmonic metal
            { 7000.0f, 0.0f,  30.0f, 2.40f, 45.0f,  1.4f,    7.0f,      0.60f, 0.35f },  // 6 o.hat - same, longer
            {  540.0f, 0.0f,  30.0f, 0.80f, 35.0f,  1.5f,    2.4f,      0.00f, 0.00f },  // 7 cowbell- twin-partial bell
        };
        const auto& c = cfg[juce::jlimit (0, 7, lane)];
        // each FM knob can be moved PER TRIGGER by its own LFO: Sine (sampled from the free-running per-voice
        // phase) or Sample&Hold (a fresh random each hit). modP returns the knob's value after modulation.
        auto modP = [&] (const char* p) -> float
        {
            const juce::String base = juce::String (pfx[lane]) + "_" + p;
            const float v     = getParam (base.toRawUTF8());
            const float depth = getParam ((base + "_mod").toRawUTF8());
            if (depth <= 0.001f) return v;
            const int shape = (int) std::round (getParam ((base + "_lfo").toRawUTF8()));   // 0 Sine, 1 S&H
            const float m = (shape == 0)
                          ? std::sin (drumLfoPhase[juce::jlimit (0, 7, lane)] * juce::MathConstants<float>::twoPi)
                          : (rng.nextFloat() * 2.0f - 1.0f);
            return juce::jlimit (0.0f, 10.0f, v + depth * m);
        };
        const float fmA = modP ("fm")    / 10.0f;
        const float met = modP ("metal") / 10.0f;
        const float drv = modP ("drive") / 10.0f;
        d.fmBase      = c.base * tuneP (lane) * detune;
        d.fmRatio     = c.natRatio + met * (c.metalRatio - c.natRatio);
        d.fmIndex     = c.natIdx + fmA * 3.5f;                       // FM knob deepens the modulation
        d.fmIdxRate   = c.idxRate;
        d.fmPEnvDepth = c.pDepth; d.fmPEnvRate = c.pRate;
        d.fmFb        = juce::jlimit (0.0f, 0.95f, c.natFb + met * 0.30f + drv * 0.25f);  // METAL/DRIVE add grit
        d.fmDrive     = drv;
        d.fmNoise     = c.noiseMix;
        d.phaseM      = 0.0; d.fmFbState = 0.0f;
        d.hatSpread   = 1.0f + met * 0.6f;                  // METAL: oscillator clash (hats)
        d.hatQ        = 1.0f + met * 3.0f + fmA * 1.0f;     // METAL/FM: filter resonance (hats + snare noise)
        d.svfL1 = d.svfB1 = d.svfL2 = d.svfB2 = d.hpz = 0.0f;

        // HATS (c.hat / o.hat): alias-free metallic hat - noise-excited inharmonic bandpass resonators +
        // high-passed noise sizzle. FM detunes the partials, METAL raises resonance/brightness, DRIVE grits.
        d.fmHat = (lane == 5 || lane == 6);
        if (d.fmHat)
        {
            d.fmRatio = tuneP (lane) * detune;              // reused as the hat tune multiplier
            d.fmIndex = fmA * 3.5f;                         // FM: inharmonic detune amount
            d.hatQ    = 1.0f + met * 3.0f;                  // METAL: resonance/brightness
            d.svfL1 = d.svfB1 = d.svfL2 = d.svfB2 = d.svfL3 = d.svfB3 = d.lp = d.hpz = 0.0f;   // reset hib/air state
            for (int k = 0; k < 8; ++k) { d.hatS1[k] = 0.0f; d.hatS2[k] = 0.0f; }               // reset the TPT resonator bank
        }
        // RIM SHOT: a wood stick striking a metal rim = a sharp noise CRACK + a short, gritty inharmonic metal
        // knock (two fast-damped resonances), not a clean ring. METAL lengthens/detunes the ring, FM adds bite.
        d.fmRim = (lane == 3);
        if (d.fmRim)
        {
            const float td = tuneP (3) * detune;
            d.fmBase      = 905.0f * td;                     // mode 1 ~905 Hz (matched to the TR-707 rim)
            d.fmRatio     = 1.71f * (1.0f + met * 0.35f);    // mode 2 ~1550 Hz (METAL widens inharmonic)
            d.fmIndex     = fmA * 1.5f;                      // FM cross-mod (bite)
            d.hatQ        = 1.0f + met * 2.0f;               // METAL: ring-length scale
            d.fmDrive     = drv;
            d.phase = d.phase2 = d.phaseM = 0.0; d.fmFbState = 0.0f;
            d.hpz = d.lp = d.svfL1 = d.svfB1 = d.svfL2 = d.svfB2 = d.svfL3 = d.svfB3 = 0.0f;   // modal + excitation-LP state
        }
        // COWBELL: the authentic 808 pair - two square oscillators at 800 Hz and 540 Hz through a bandpass.
        // METAL detunes the pair wider (more clang), FM cross-modulates them (metallic), DRIVE saturates.
        d.fmCow = (lane == 7);
        if (d.fmCow)
        {
            const float td = tuneP (7) * detune;
            d.fmBase  = 800.0f * td;                         // oscillator 1
            d.fmRatio = 540.0f / 800.0f;                     // oscillator 2 as a ratio of osc 1 (0.675) - td cancels (no 0/0)
            d.fmBase  *= (1.0f + met * 0.6f);                // METAL widens osc 1 up -> more clash
            d.fmIndex = fmA * 2.0f;                          // FM cross-mod depth
            d.hatQ    = 1.0f + met * 2.0f + fmA;             // bandpass resonance
            d.fmDrive = drv;
            d.phase = d.phase2 = 0.0; d.svfL1 = d.svfB1 = d.hpz = 0.0f;
        }
        // CLAP: a burst flam + diffuse room tail through a resonant bandpass. Fully elastic: FM sets the number
        // of claps (1 -> a 12-hand crowd), METAL sets their spacing (tight flam -> slow clap), with humanizing
        // jitter that grows as the crowd does, so it ranges from one person to an experimental scatter.
        d.fmClap = (lane == 4);
        if (d.fmClap)
        {
            d.svfL1 = d.svfB1 = d.hpz = 0.0f;
            const int n = juce::jlimit (1, 12, 1 + (int) std::round (fmA * 11.0f));   // FM: 1 -> 12 claps
            const float spacing = 0.005f + met * 0.085f;                             // METAL: 5 ms -> 90 ms apart
            d.clapCount = n;
            float tt = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                d.clapT[i] = tt;
                const float jit = (i == 0) ? 0.0f : (rng.nextFloat() - 0.5f) * spacing * (n > 3 ? 0.6f : 0.25f);
                tt += spacing + juce::jmax (0.0f, jit);
            }
        }
    }
    else { d.fmHat = false; d.fmClap = false; d.fmCow = false; d.fmRim = false; }
}

// CUSTOM-KIT layer: fire the lane's dropped sample on its own voice (parallel to the built-in kit).
void DigilordAudioProcessor::triggerCustom (int lane, float velocity)
{
    lane = juce::jlimit (0, 7, lane);
    auto& cd = drumsCustom[lane];
    auto& cs = customSample[lane];
    if (cs.getNumSamples() <= 2) { cd.active = false; return; }   // empty lane -> nothing to layer
    static const char* pfx[8] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell" };
    const juce::String vp (pfx[lane]);
    // CUSTOM layer has its OWN per-voice controls (independent of the base kit's drums)
    const float D   = getParam ((vp + "_cust_decay").toRawUTF8());
    const float vol = getParam ((vp + "_cust_vol").toRawUTF8()) / 10.0f;                 // VOL: sample level (no mixer)
    const float tuneD = getParam ((vp + "_cust_tune").toRawUTF8());
    const float tune = std::pow (2.0f, (juce::jlimit (0.0f, 10.0f, tuneD) - 5.0f) * 0.2f); // TUNE: +-1 octave playback pitch
    const float tauMs = 15.0f * std::pow (2000.0f, juce::jlimit (0.0f, 10.0f, D) / 10.0f);
    cd = {}; cd.lane = lane; cd.active = true;
    cd.amp = juce::jlimit (0.0f, 1.0f, velocity) * juce::jlimit (0.0f, 1.0f, vol);
    cd.useSample = true; cd.isCustom = true; cd.sBuf = &cs; cd.sPos = 0.0;
    cd.sRate = (float) (customRate[lane] / sampleRate) * juce::jlimit (0.25f, 4.0f, tune);
    cd.decRate = 1000.0f / tauMs;
    cd.fmDrive = getParam ((vp + "_cust_drive").toRawUTF8()) / 10.0f;                     // DRIVE: saturation
    // CUSTOM BOUNCE: per-lane retrigger from the custom bounce params
    if (getParam ((vp + "_cust_bounce").toRawUTF8()) > 0.5f)
    {
        const float bt   = getParam ((vp + "_cust_bounce_time").toRawUTF8());
        const bool  sync = getParam ((vp + "_cust_bounce_sync").toRawUTF8()) > 0.5f;
        const bool  rev  = getParam ((vp + "_cust_bounce_rev").toRawUTF8())  > 0.5f;
        const double q   = curStepSamples * 4.0;
        cd.bounceCount = computeBounceGaps (q, bt, sync, rev, cd.bounceGaps);
        cd.bounceIdx   = 0;
        cd.bounceTimer = cd.bounceCount > 0 ? cd.bounceGaps[0] : 0.0;
        cd.bounceRev   = rev;
    }
}

float DigilordAudioProcessor::renderDrum (DrumVoice& d)
{
    const double sr = sampleRate;
    // RATCHET: re-strike at even gaps across the step (equal velocity), independent of BOUNCE
    if (d.ratchetLeft > 0)
    {
        d.ratchetTimer -= 1.0;
        if (d.ratchetTimer <= 0.0)
        {
            d.t = 0.0; d.phase = d.phase2 = 0.0; d.sPos = 0.0; d.active = true;
            d.amp = d.ratchetVel;                              // equal-velocity hits (no decay)
            --d.ratchetLeft;
            d.ratchetTimer += d.ratchetGap;
        }
    }
    // BOUNCE: re-strike on each gap of the Max bgaps() series (runs even past decay)
    if (d.bounceIdx < d.bounceCount)
    {
        d.bounceTimer -= 1.0;
        if (d.bounceTimer <= 0.0)
        {
            d.t = 0.0; d.phase = d.phase2 = 0.0; d.sPos = 0.0; d.active = true;
            d.amp *= 0.82f;                                   // each bounce loses a little energy
            ++d.bounceIdx;
            if (d.bounceIdx < d.bounceCount) d.bounceTimer = d.bounceGaps[d.bounceIdx];
        }
    }
    if (! d.active) return 0.0f;

    // ---- sample playback (kits) ----
    if (d.useSample && d.sBuf != nullptr)
    {
        auto& buf = *d.sBuf;
        const int len = buf.getNumSamples();
        const double rp = d.sPos;
        const int i0 = (int) rp;
        if (i0 >= len - 1) { d.active = false; return 0.0f; }
        const float* b = buf.getReadPointer (0);
        const float fr = (float) (rp - i0);
        float s = b[i0] + (b[i0 + 1] - b[i0]) * fr;
        d.sPos += d.sRate;
        // DECAY envelope attached to the sample: turning DECAY down chokes it to silence
        const float env = (float) std::exp (-d.t * d.decRate);
        d.t += 1.0 / sr;
        if (d.isCustom && d.fmDrive > 0.0f) s = std::tanh (s * (1.0f + d.fmDrive * 6.0f));   // CUSTOM DRIVE: sample saturation
        return s * d.amp * env;
    }

    const double TWO_PI = 2.0 * juce::MathConstants<double>::pi;
    auto sinp = [&] (double ph) { return (float) std::sin (TWO_PI * ph); };
    auto noise = [&] { return rng.nextFloat() * 2.0f - 1.0f; };
    float out = 0.0f;
    const float env = (float) std::exp (-d.t * d.decRate);

    // ---- FM KIT path: 2-operator FM with self-feedback, a fast index "ping" envelope, a carrier pitch
    //      envelope, optional noise body, and a wavefold DRIVE stage. Replaces the analog voice when engaged. ----
    if (d.fmHat)
    {
        // TR-606-MODELED hat (spectrum-matched to the user's 606 sample). The 606 open hat is a dense
        // INHARMONIC partial cluster at 6.3-9.4 kHz with brightness to ~13 kHz and a long two-stage decay.
        // 8 TPT (trapezoidal) state-variable bandpass resonators sit on that cluster - stable all the way to
        // Nyquist (Chamberlin blows up that high). They are driven by CONTINUOUS NOISE at LOW Q, so they form
        // a SMOOTH metallic wash (not sharp ringing tones that distort). METAL sharpens + sustains, FM detunes
        // the partials, DRIVE saturates, DECAY sets the tail (closed=short / open=long).
        static const float pf[8] = { 6300, 6800, 7300, 8000, 8700, 9400, 11000, 13200 };  // 606 partial cluster
        static const float pg[8] = { 1.0f, 0.95f, 0.9f, 0.95f, 0.75f, 0.6f, 0.6f, 0.6f };
        const float met  = juce::jlimit (0.0f, 1.0f, (d.hatQ - 1.0f) / 3.0f);    // 0..1 METAL amount
        const float n    = noise();
        const float tune = juce::jlimit (0.5f, 2.0f, (float) d.fmRatio);         // tune multiplier (set at trigger)
        const float sprd = 1.0f + d.fmIndex * 0.03f;                             // FM: widen the inharmonic spread
        const float Qr   = 22.0f + met * 28.0f;                                 // METAL: 22 -> 50 (clear metallic partials, still blended)
        auto tptBP = [&] (float in, float fc, float Q, float& s1, float& s2) -> float   // stable-to-Nyquist bandpass
        {
            fc = juce::jlimit (200.0f, (float) sr * 0.49f, fc);
            const float g = std::tan (juce::MathConstants<float>::pi * fc / (float) sr);
            const float k = 1.0f / Q;
            const float hp = (in - (k + g) * s1 - s2) / (1.0f + k * g + g * g);
            const float bp = g * hp + s1; s1 = g * hp + bp;
            const float lp = g * bp + s2; s2 = g * bp + lp;
            return bp;
        };
        float metal = 0.0f;                                                      // continuous-noise excitation -> smooth
        for (int k = 0; k < 8; ++k)
            metal += tptBP (n, pf[k] * tune * (k >= 3 ? sprd : 1.0f), Qr, d.hatS1[k], d.hatS2[k]) * pg[k];
        metal *= 0.5f;
        const float hiss = tptBP (n, 12500.0f, 1.3f, d.svfL1, d.svfB1);          // bright sizzle band
        d.lp += 0.5f * (n - d.lp); const float air = n - d.lp;                   // broadband air
        float sig = metal * (0.85f + met * 0.4f) + hiss * 0.4f + air * 0.22f;
        if (d.fmDrive > 0.0f) sig = std::tanh (sig * (1.0f + d.fmDrive * 4.0f));
        // two-stage decay (606 character): a fast front + a long tail. DECAY (decRate) scales the tail; METAL
        // stretches it a touch more. closed hat = fast decRate -> short; open hat = slow decRate -> long.
        const float rFast = juce::jmax ((float) d.decRate * 1.4f, 20.0f);
        const float rSlow = (float) d.decRate * (0.5f - met * 0.28f);
        const float env   = 0.5f * std::exp (-(float) d.t * rFast) + 0.6f * std::exp (-(float) d.t * rSlow);
        out = std::tanh (sig * env * 0.5f);                                      // gentle soft-limit: healthy body, peaks rounded (no hard-clip distortion)
        if (d.t < 0.0010) out += n * 0.35f * (float) (1.0 - d.t / 0.0010);       // soft attack
        d.t += 1.0 / sr;
        if (env < 0.0006f) d.active = false;
        return juce::jlimit (-1.0f, 1.0f, out * d.amp);
    }
    if (d.fmClap)
    {
        // TR-808-style CLAP: white noise through a resonant bandpass (~1 kHz) + high-pass, amplitude-shaped by
        // a sharp spike at EACH stored burst time (count + spacing set by FM/METAL at trigger), then a diffuse
        // room tail after the last burst (length follows DECAY). DRIVE saturates.
        float n = noise();
        const float fcC  = 950.0f + (d.hatQ - 1.0f) * 300.0f;                          // METAL lifts the band
        const float f    = juce::jmin (0.99f, 2.0f * std::sin (juce::MathConstants<float>::pi * fcC / (float) sr));
        const float qC   = juce::jlimit (0.20f, 0.9f, 0.85f - (d.hatQ - 1.0f) * 0.10f);
        const float bpf  = n - d.svfL1 - qC * d.svfB1;
        d.svfB1 += f * bpf; d.svfL1 += f * d.svfB1;
        float bp = d.svfB1;
        d.hpz += 0.03f * (bp - d.hpz); bp -= d.hpz;
        const float t = (float) d.t;
        float env = 0.0f;
        for (int i = 0; i < d.clapCount; ++i)
        { const float dt = t - d.clapT[i]; if (dt >= 0.0f) env = juce::jmax (env, std::exp (-dt * 300.0f)); }
        const float lastT = d.clapCount > 0 ? d.clapT[d.clapCount - 1] : 0.0f;
        const float tailRate = juce::jlimit (5.0f, 45.0f, d.decRate * 0.7f);
        if (t > lastT) env = juce::jmax (env, std::exp (-(t - lastT) * tailRate) * 0.85f);
        float sig = bp * env;
        if (d.fmDrive > 0.0f) sig = std::tanh (sig * (1.0f + d.fmDrive * 4.0f));
        out = sig * 2.1f;
        d.t += 1.0 / sr;
        if (t > lastT + 0.004f && env < 0.0008f) d.active = false;
        return juce::jlimit (-1.0f, 1.0f, out * d.amp);
    }
    if (d.fmRim)
    {
        // RIM SHOT: bright noise CRACK (stick contact) + a woody low knock + a gritty inharmonic metal ring,
        // all very short so it reads as wood-on-metal, not a sustained glassy tone. FM bites, DRIVE roughens.
        // PHYSICAL-MODELING rim: a sharp NOISE IMPULSE (the wooden stick striking) EXCITES two inharmonic modal
        // RESONATORS (the metal hoop) at ~455 + ~1667 Hz. Noise-excited resonance reads as STRUCK, not a pure
        // (glassy) sine. Raw stick noise is blended in up front, then a saturating VCA + high-pass. METAL opens
        // the resonators (longer metallic ring), FM detunes the upper mode, DRIVE saturates.
        const float t = (float) d.t;
        const float ring = d.hatQ;                                                     // METAL: 1..3 -> longer ring
        float exc = noise() * std::exp (-t * 500.0f);                                  // stick knock
        d.lp += 0.34f * (exc - d.lp); exc = d.lp;                                       // roll the stick noise off (~2.8 kHz) - not harsh
        const float qr  = juce::jlimit (0.06f, 0.45f, 0.22f / ring);                    // damping (METAL lowers -> longer)
        auto reson = [&] (float in, float fc, float& lo, float& bp)
        {
            const float f = juce::jmin (0.99f, 2.0f * std::sin (juce::MathConstants<float>::pi * fc / (float) sr));
            const float hpf = in - lo - qr * bp; bp += f * hpf; lo += f * bp; return bp;
        };
        const float r1 = reson (exc, (float) d.fmBase, d.svfL1, d.svfB1);              // ~905 Hz mode
        const float r2 = reson (exc, (float) (d.fmBase * d.fmRatio), d.svfL2, d.svfB2); // ~1550 Hz mode (dominant)
        const float r3 = reson (exc, (float) (d.fmBase * 2.5f), d.svfL3, d.svfB3);      // ~2250 Hz mode
        float sig = exc * 0.22f + r1 * 0.85f + r2 * 1.0f + r3 * 0.4f;                   // 1550 mode forward, like the 707
        sig = std::tanh (sig * (2.6f + d.fmDrive * 6.0f));                              // saturating VCA -> woody bite
        d.hpz += 0.035f * (sig - d.hpz); sig -= d.hpz;                                  // ~270 Hz high-pass
        out = sig * env * 1.3f;
        d.t += 1.0 / sr;
        if (env < 0.0008f) d.active = false;
        return juce::jlimit (-1.0f, 1.0f, out * d.amp);
    }
    if (d.fmCow)
    {
        // TR-808 COWBELL: two square oscillators (800 Hz + 540 Hz) summed through a bandpass. Their inharmonic
        // ratio gives the metallic clang. FM lets osc-1 phase-modulate osc-2; METAL widens + sharpens; DRIVE bites.
        const double f1 = (double) d.fmBase;
        const double f2 = f1 * (double) d.fmRatio;
        const float sq1 = (d.phase  - std::floor (d.phase))  < 0.5 ? 1.0f : -1.0f;
        float pm = d.phase2 + (double) (d.fmIndex * sq1 * 0.15f);                 // FM cross-mod (knob)
        const float sq2 = (pm - std::floor (pm)) < 0.5 ? 1.0f : -1.0f;
        float mix = (sq1 + sq2) * 0.5f;
        d.phase += f1 / sr; d.phase2 += f2 / sr;
        // bandpass ~2640 Hz (the cowbell's voice) + light high-pass
        const float q   = juce::jlimit (0.2f, 1.2f, 1.2f / juce::jmax (0.6f, d.hatQ));
        const float fc  = 2640.0f;
        const float f   = juce::jmin (0.99f, 2.0f * std::sin (juce::MathConstants<float>::pi * fc / (float) sr));
        const float hp  = mix - d.svfL1 - q * d.svfB1; d.svfB1 += f * hp; d.svfL1 += f * d.svfB1;
        float bp = d.svfB1;
        d.hpz += 0.015f * (bp - d.hpz); bp -= d.hpz;
        // sharp attack, exp body decay
        float sig = bp * env;
        if (d.t < 0.0012) sig += (sq1 * 0.5f) * (float) (1.0 - d.t / 0.0012) * env;  // attack click
        if (d.fmDrive > 0.0f) sig = std::tanh (sig * (1.0f + d.fmDrive * 4.0f));
        out = sig * 2.2f;
        d.t += 1.0 / sr;
        if (env < 0.0008f) d.active = false;
        return juce::jlimit (-1.0f, 1.0f, out * d.amp);
    }
    if (d.fmOn && d.lane == 1)
    {
        // TR-808 SNARE (per the user's Operator recipe). PARALLEL (not FM-crossed) structure: two clean sine
        // BODY oscillators - a low ~180 Hz (-3 dB, ~130 ms) + a ~330 Hz overtone (-6 dB, ~90 ms) - carry the
        // weight/punch; a fuller WHITE-NOISE layer (own ~200 ms "snappy" decay, only a light sub-cut - not the
        // old thin 2.9 kHz band) is the wires; a short +24 st PITCH SNAP gives the drumhead click; a ~130 Hz
        // high-pass trims rumble. SNAPPY (fmNoise)=wire level, DECAY=length, FM adds bite, DRIVE saturates.
        const float t  = (float) d.t;
        // DECAY sets the WIRE tail length (the 808 "Snappy"); the BODY keeps its own fixed punchy decay so there
        // is always a solid pitched thump (substance) no matter where SNAPPY/DECAY sit.
        const float wireDec = juce::jlimit (6.0f, 60.0f, (float) d.decRate * 0.5f);
        // PITCH SNAP: +24 st (x4) peak, ~18 ms decay -> the initial drumhead click, routed to both bodies
        const double pEnv = 1.0 + 3.0 * std::exp (-d.t * 55.0);
        const double f1 = (double) d.fmBase * pEnv;                              // ~180 Hz low body
        const double f2 = (double) d.fmBase * (double) d.fmRatio * pEnv;         // ~330 Hz high body
        float mod = (float) std::sin (TWO_PI * d.phaseM + (double) (d.fmFb * d.fmFbState));
        d.fmFbState = 0.5f * mod + 0.5f * d.fmFbState;
        const float idx = d.fmIndex * (0.3f + 0.7f * (float) std::exp (-d.t * (double) d.fmIdxRate));  // 0 at FM knob 0 -> clean parallel
        const float o1 = (float) std::sin (TWO_PI * d.phase  + (double) (idx * mod));
        const float o2 = (float) std::sin (TWO_PI * d.phase2 + (double) (idx * mod * 0.7f));
        d.phase += f1 / sr; d.phase2 += f2 / sr; d.phaseM += f2 / sr;
        const float eA = std::exp (-t * 30.0f);                                 // Osc A ~130 ms (fixed body punch)
        const float eB = std::exp (-t * 46.0f);                                 // Osc B ~90 ms
        float body = o1 * 1.1f * eA + o2 * 0.65f * eB;                          // low body forward (weight/punch)
        body = std::tanh (body * 2.0f);                                        // substance / harmonics
        // snare wires: white noise BAND-LIMITED to a full mid band (~250 Hz HP, ~9 kHz LP) so it is thick, not
        // thin/hissy. Own decay = SNAPPY. Level = SNAPPY knob.
        const float n = noise();
        d.svfL1 += 0.035f * (n - d.svfL1);          float wires = n - d.svfL1;   // HP ~250 Hz
        d.svfL2 += 0.55f  * (wires - d.svfL2);       wires = d.svfL2;            // LP ~9 kHz (tame hiss)
        const float eC = std::exp (-t * wireDec);
        float sig = body * 1.15f + wires * (0.4f + d.fmNoise * 0.6f) * eC;       // body prominent; wires on top
        if (t < 0.006f) sig += (n * 0.5f + o1 * 0.7f) * std::exp (-t * 500.0f) * 1.3f;   // transient SNAP (crack/punch)
        d.hpz += 0.018f * (sig - d.hpz); sig -= d.hpz;                         // ~130 Hz sub-cut high-pass
        if (d.fmDrive > 0.0f) sig = std::tanh (sig * (1.0f + d.fmDrive * 4.0f));
        out = sig * 0.7f;
        d.t += 1.0 / sr;
        if (juce::jmax (eA, eC) < 0.0008f) d.active = false;
        return juce::jlimit (-1.0f, 1.0f, out * d.amp);
    }
    if (d.fmOn)
    {
        const double pEnv = 1.0 + (double) d.fmPEnvDepth * std::exp (-d.t * (double) d.fmPEnvRate);
        const double fCar = (double) d.fmBase * pEnv;
        const double fMod = fCar * (double) d.fmRatio;
        float mod = (float) std::sin (TWO_PI * d.phaseM + (double) (d.fmFb * d.fmFbState));  // self-feedback -> grit/noise
        d.fmFbState = 0.5f * mod + 0.5f * d.fmFbState;                // smoothed feedback (Opal): keeps high FB usable, not screaming
        // anti-alias (Opal n_factor): ease the modulation depth off as the carrier climbs, so cranked FM/METAL
        // stays smooth at high pitch instead of spraying digital aliasing.
        const float nf = juce::jlimit (0.0f, 1.3f, 20.0f * std::pow (juce::jmax (0.0f, 0.5f - (float) (fMod / sr)), 4.0f));
        const float idxEnv = d.fmIndex * (0.3f + 0.7f * (float) std::exp (-d.t * (double) d.fmIdxRate));
        float car = (float) std::sin (TWO_PI * d.phase + (double) (idxEnv * mod * nf));
        d.phase  += fCar / sr;
        d.phaseM += fMod / sr;
        if (d.fmDrive > 0.0f)                                         // DRIVE: wavefold then saturate
        {
            car = (float) std::sin ((double) car * (1.0 + (double) d.fmDrive * 4.0));
            car = std::tanh (car * (1.0f + d.fmDrive * 1.5f));
        }
        float sig = car;
        if (d.fmNoise > 0.0f)                                         // noise body (snare/clap/hats), high-passed
        {
            float n = noise(); d.lp += 0.5f * (n - d.lp); float hp = n - d.lp;
            sig = car * (1.0f - d.fmNoise) + hp * d.fmNoise;
        }
        // mallet/beater attack click for the membrane drums (kick + tom) so they read as struck
        if ((d.lane == 0 || d.lane == 2) && d.t < 0.0025)
            sig += noise() * (d.lane == 0 ? 0.4f : 0.3f) * (float) (1.0 - d.t / 0.0025);
        out = sig * env;
        d.t += 1.0 / sr;
        if (env < 0.0008f) d.active = false;
        return out * d.amp;
    }

    switch (d.lane)
    {
        case 0: { // KICK: pitch-swept sine + click
            const double f = d.freq * (1.0 + 2.2 * std::exp (-d.t * 48.0));
            out = sinp (d.phase); d.phase += f / sr;
            out = std::tanh (out * 1.4f) * env;
            if (d.t < 0.002) out += noise() * 0.5f * (float) (1.0 - d.t / 0.002);
            break; }
        case 1: { // SNARE: two tones + noise body
            out = (sinp (d.phase) + sinp (d.phase2) * 0.7f) * 0.4f;
            d.phase += d.freq / sr; d.phase2 += d.freq2 / sr;
            const float n = noise();
            out = (out + n * 0.8f) * env;
            break; }
        case 2: { // MID TOM: pitch-swept sine
            const double f = d.freq * (1.0 + 0.8 * std::exp (-d.t * 24.0));
            out = sinp (d.phase); d.phase += f / sr; out *= env;
            break; }
        case 3: { // RIM: short resonant tone + noise tick
            out = sinp (d.phase); d.phase += d.freq / sr;
            out = (out * 0.6f + noise() * 0.5f) * env;
            break; }
        case 4: { // CLAP: 3 quick noise bursts then a diffuse tail
            float amp = env;
            if (d.t < 0.03) { const double ph = d.t / 0.010; amp = (float) (0.4 + 0.6 * std::abs (std::sin (ph * 3.14159))); }
            float n = noise();
            // bandpass-ish: hp then lp
            d.hp = 0.6f * (d.hp + n - d.lp); d.lp += 0.18f * (n - d.lp);
            out = (d.hp) * amp;
            break; }
        case 5: { // CLOSED HAT: metallic noise, high-passed, fast decay
            float n = noise();
            d.lp += 0.5f * (n - d.lp); float hp = n - d.lp;
            out = hp * env;
            break; }
        case 6: { // OPEN HAT: like CH but longer
            float n = noise();
            d.lp += 0.5f * (n - d.lp); float hp = n - d.lp;
            out = hp * env;
            break; }
        case 7: { // COWBELL: two detuned squares
            float s1 = (d.phase  - std::floor (d.phase))  < 0.5 ? 1.0f : -1.0f;
            float s2 = (d.phase2 - std::floor (d.phase2)) < 0.5 ? 1.0f : -1.0f;
            d.phase += d.freq / sr; d.phase2 += d.freq2 / sr;
            d.lp += 0.25f * ((s1 * 0.5f + s2 * 0.5f) - d.lp);   // mellow it
            out = d.lp * env;
            break; }
        default: break;
    }

    d.t += 1.0 / sr;
    if (env < 0.0008f) d.active = false;
    return out * d.amp;
}

bool DigilordAudioProcessor::paramBelongsToVoice (int v, const juce::String& id)
{
    // exclude sequence/slot plumbing - a preset is the SOUND only
    if (id.endsWith ("_preset") || id.endsWith ("_preset_store") || id.endsWith ("_steps")) return false;
    switch (v)
    {
        case 0: return id.startsWith ("chords_");
        case 1: return id.startsWith ("bass_");
        case 2: return id.startsWith ("melody_") && ! id.startsWith ("melody_2_");
        case 3: return id.startsWith ("melody_2_");
        case 4: return id.startsWith ("break_") || id.startsWith ("sample_");
        default: return false;
    }
}

juce::String DigilordAudioProcessor::exportVoicePreset (int v) const
{
    juce::XmlElement xml ("DigilordVoicePreset");
    xml.setAttribute ("voice", v);
    static const char* vname[5] = { "CHORDS", "BASS", "MELODY", "MELODY2", "SAMPLE" };
    xml.setAttribute ("voiceName", vname[juce::jlimit (0, 4, v)]);
    for (const auto& d : dlp::PARAMS)
    {
        const juce::String id (d.id);
        if (! paramBelongsToVoice (v, id)) continue;
        if (auto* rv = apvts.getRawParameterValue (id)) xml.setAttribute (id, (double) rv->load());
    }
    // SAMPLE voice: embed the loaded sample itself (path + raw audio) so the preset is self-contained
    if (v == 4)
    {
        xml.setAttribute ("samplePath", getRollSample());
        const int n = sampler.numSamples();
        const float* d = sampler.data();
        if (n > 1 && d != nullptr)
        {
            xml.setAttribute ("sampleLen",  n);
            xml.setAttribute ("sampleRate", sampler.getFileRate());
            juce::MemoryOutputStream mos;
            juce::Base64::convertToBase64 (mos, d, sizeof (float) * (size_t) n);
            xml.setAttribute ("sampleData", mos.toString());
        }
    }
    return xml.toString();
}

bool DigilordAudioProcessor::importVoicePreset (int v, const juce::String& text)
{
    auto xml = juce::parseXML (text);
    if (xml == nullptr || ! xml->hasTagName ("DigilordVoicePreset")) return false;
    for (int i = 0; i < xml->getNumAttributes(); ++i)
    {
        const juce::String id = xml->getAttributeName (i);
        if (! paramBelongsToVoice (v, id)) continue;
        if (auto* p = apvts.getParameter (id))
        {
            const float val = (float) xml->getDoubleAttribute (id);
            p->setValueNotifyingHost (p->convertTo0to1 (val));
        }
    }
    // SAMPLE voice: restore the embedded sample audio (or fall back to the saved path)
    if (v == 4)
    {
        const int n = xml->getIntAttribute ("sampleLen");
        bool loaded = false;
        if (n > 1 && xml->hasAttribute ("sampleData"))
        {
            juce::MemoryOutputStream mos;
            if (juce::Base64::convertFromBase64 (mos, xml->getStringAttribute ("sampleData"))
                && mos.getDataSize() >= sizeof (float) * (size_t) n)
            {
                sampler.loadData ((const float*) mos.getData(), n, xml->getDoubleAttribute ("sampleRate", 48000.0));
                loaded = true;
            }
        }
        const juce::String path = xml->getStringAttribute ("samplePath");
        apvts.state.getOrCreateChildWithName ("rollSample", nullptr).setProperty ("path", path, nullptr);
        if (! loaded && path.isNotEmpty() && juce::File (path).existsAsFile())
            sampler.loadFile (juce::File (path));
        sendChangeMessage();   // refresh the waveform display
    }
    return true;
}

juce::String DigilordAudioProcessor::exportVoicePresetMapped (const juce::String& fromPfx, const juce::String& asPfx) const
{
    juce::XmlElement xml ("DigilordVoicePreset");
    for (const auto& d : dlp::PARAMS)
    {
        const juce::String id (d.id);
        if (! id.startsWith (fromPfx)) continue;
        // SH export (fromPfx "melody_2_") must not pull in the TB-303 synth params
        if (fromPfx == "melody_2_" && id.startsWith ("melody_2_tb_")) continue;
        if (id.endsWith ("_preset") || id.endsWith ("_preset_store") || id.endsWith ("_steps")
            || id.endsWith ("_mute") || id.endsWith ("_solo")
            || id == "melody_2_engine" || id == "melody_2_voice") continue;   // plumbing, not sound
        const juce::String outId = asPfx + id.substring (fromPfx.length());
        if (auto* rv = apvts.getRawParameterValue (id)) xml.setAttribute (outId, (double) rv->load());
    }
    return xml.toString();
}

bool DigilordAudioProcessor::importVoicePresetMapped (const juce::String& filePfx, const juce::String& toPfx, const juce::String& text)
{
    auto xml = juce::parseXML (text);
    if (xml == nullptr || ! xml->hasTagName ("DigilordVoicePreset")) return false;
    for (int i = 0; i < xml->getNumAttributes(); ++i)
    {
        const juce::String id = xml->getAttributeName (i);
        if (! id.startsWith (filePfx)) continue;
        if (id.endsWith ("_mute") || id.endsWith ("_solo")) continue;
        const juce::String dst = toPfx + id.substring (filePfx.length());
        if (auto* p = apvts.getParameter (dst))
        {
            const float val = (float) xml->getDoubleAttribute (id);
            p->setValueNotifyingHost (p->convertTo0to1 (val));
        }
    }
    return true;
}

void DigilordAudioProcessor::saveDevicePreset (int slot)
{
    auto tree = apvts.state.getOrCreateChildWithName ("devicePresets", nullptr);
    auto s = tree.getOrCreateChildWithName ("slot" + juce::String (juce::jlimit (0, 3, slot)), nullptr);
    s.removeAllProperties (nullptr);
    // every parameter (the whole panel) except the breakdown controls themselves
    for (int i = 0; i < dlp::NUM_PARAMS; ++i)
    {
        const juce::String id = dlp::PARAMS[i].id;
        if (id.startsWith ("xfade") || id.startsWith ("song_")) continue;
        if (auto* v = apvts.getRawParameterValue (id)) s.setProperty (id, v->load(), nullptr);
    }
    // the programmed pattern too: drum grid, custom-kit grid, SMP grid, roll sequences, chord poly
    { juce::String d; for (int l = 0; l < 9; ++l) for (int st = 0; st < kSteps; ++st) d += drumGrid[l][st].load() ? '1' : '0';
      s.setProperty ("drumGrid", d, nullptr); }
    { juce::String r; for (int l = 0; l < 8; ++l) for (int st = 0; st < kSteps; ++st) r += juce::String (juce::jlimit (1, 8, drumRatchet[l][st].load()));
      s.setProperty ("drumRatchet", r, nullptr); }
    { juce::String d; for (int l = 0; l < 8; ++l) for (int st = 0; st < kSteps; ++st) d += customGrid[l][st].load() ? '1' : '0';
      s.setProperty ("customGrid", d, nullptr); }
    // MEM automation (tune/decay per step per lane)
    { juce::String h, tv, dv;
      for (int l = 0; l < 8; ++l) h += drumAutoHas[l].load() ? '1' : '0';
      for (int l = 0; l < 8; ++l) for (int st = 0; st < kSteps; ++st)
          { tv += juce::String (drumTuneAuto[l][st].load(), 2) + ","; dv += juce::String (drumDecayAuto[l][st].load(), 2) + ","; }
      s.setProperty ("drumAutoHas", h, nullptr); s.setProperty ("drumTuneAuto", tv, nullptr); s.setProperty ("drumDecayAuto", dv, nullptr); }
    { juce::String d; for (int r = 0; r < kSmpSlices; ++r) for (int st = 0; st < kSteps; ++st) d += smpCell[r][st].load() ? '1' : '0';
      s.setProperty ("smpGrid", d, nullptr); }
    for (int v = 0; v < 5; ++v)
    {
        juce::String sq, ln, ac;
        for (int st = 0; st < kRollSteps; ++st) { if (st) { sq += ','; ln += ','; ac += ','; } sq += juce::String (voiceSeq[v][st].load()); ln += juce::String (voiceLen[v][st].load()); ac += juce::String (voiceAcc[v][st].load()); }
        s.setProperty ("seq" + juce::String (v), sq, nullptr);
        s.setProperty ("len" + juce::String (v), ln, nullptr);
        s.setProperty ("acc" + juce::String (v), ac, nullptr);
    }
    { juce::String cp; for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) { if (st || k) cp += ','; cp += juce::String (chordPoly[st][k].load()); }
      s.setProperty ("cpoly", cp, nullptr); }
    { juce::String sp; for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) { if (st || k) sp += ','; sp += juce::String (sampleChordPoly[st][k].load()); }
      s.setProperty ("scpoly", sp, nullptr); }   // SAMPLE auto-chord DB layer
    lastMorphScene = -1;   // force the grids to re-apply on the next XFADE move
}

// apply just the GRID/ROLL (non-morphable pattern) of one breakdown slot
void DigilordAudioProcessor::applyBreakdownGrids (const juce::ValueTree& s)
{
    if (! s.isValid()) return;
    if (s.hasProperty ("customKitActive")) uiCustomKit.store ((int) s.getProperty ("customKitActive") != 0);   // restore CUSTOM-KIT flag
    if (s.hasProperty ("uiSkin")) uiSkin.store ((int) s.getProperty ("uiSkin"));   // restore the UI skin
    if (s.hasProperty ("drumGrid"))
    { const juce::String d = s.getProperty ("drumGrid").toString();
      if (d.length() >= 9 * kSteps) for (int l = 0; l < 9; ++l) for (int st = 0; st < kSteps; ++st) drumGrid[l][st].store (d[l * kSteps + st] == '1' ? 1 : 0); }
    { const juce::String r = s.getProperty ("drumRatchet").toString();   // per-step ratchet (absent in old saves -> single)
      for (int l = 0; l < 8; ++l) for (int st = 0; st < kSteps; ++st)
          drumRatchet[l][st].store (r.length() >= 8 * kSteps ? juce::jlimit (1, 8, r[l * kSteps + st] - '0') : 1); }
    // MEM automation restore
    { const juce::String h = s.getProperty ("drumAutoHas").toString();
      auto tv = juce::StringArray::fromTokens (s.getProperty ("drumTuneAuto").toString(), ",", "");
      auto dv = juce::StringArray::fromTokens (s.getProperty ("drumDecayAuto").toString(), ",", "");
      for (int l = 0; l < 8; ++l) { drumAutoHas[l].store (h.length() >= 8 && h[l] == '1');
          for (int st = 0; st < kSteps; ++st) { const int idx = l * kSteps + st;
              drumTuneAuto[l][st].store (idx < tv.size() ? tv[idx].getFloatValue() : 5.0f);
              drumDecayAuto[l][st].store (idx < dv.size() ? dv[idx].getFloatValue() : 5.0f); } } }
    { const juce::String d = s.getProperty ("customGrid").toString();   // CUSTOM-KIT layer (absent in old saves -> cleared)
      for (int l = 0; l < 8; ++l) for (int st = 0; st < kSteps; ++st) customGrid[l][st].store (d.length() >= 8 * kSteps && d[l * kSteps + st] == '1' ? 1 : 0); }
    if (s.hasProperty ("smpGrid"))
    { const juce::String d = s.getProperty ("smpGrid").toString();
      if (d.length() >= kSmpSlices * kSteps) for (int r = 0; r < kSmpSlices; ++r) for (int st = 0; st < kSteps; ++st) smpCell[r][st].store (d[r * kSteps + st] == '1' ? 1 : 0); }
    for (int v = 0; v < 5; ++v)
    {
        if (s.hasProperty ("seq" + juce::String (v)))
        { auto a = juce::StringArray::fromTokens (s.getProperty ("seq" + juce::String (v)).toString(), ",", "");
          for (int st = 0; st < kRollSteps && st < a.size(); ++st) voiceSeq[v][st].store (a[st].getIntValue()); }
        if (s.hasProperty ("len" + juce::String (v)))
        { auto a = juce::StringArray::fromTokens (s.getProperty ("len" + juce::String (v)).toString(), ",", "");
          for (int st = 0; st < kRollSteps && st < a.size(); ++st) voiceLen[v][st].store (juce::jmax (1, a[st].getIntValue())); }
        for (int st = 0; st < kRollSteps; ++st) voiceAcc[v][st].store (0);
        if (s.hasProperty ("acc" + juce::String (v)))
        { auto a = juce::StringArray::fromTokens (s.getProperty ("acc" + juce::String (v)).toString(), ",", "");
          for (int st = 0; st < kRollSteps && st < a.size(); ++st) voiceAcc[v][st].store (a[st].getIntValue() > 0 ? 1 : 0); }
    }
    for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) chordPoly[st][k].store (-1);
    if (s.hasProperty ("cpoly"))
    { auto a = juce::StringArray::fromTokens (s.getProperty ("cpoly").toString(), ",", "");
      int i = 0; for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k, ++i) if (i < a.size()) chordPoly[st][k].store (a[i].getIntValue()); }
    for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) sampleChordPoly[st][k].store (-1);
    if (s.hasProperty ("scpoly"))
    { auto a = juce::StringArray::fromTokens (s.getProperty ("scpoly").toString(), ",", "");
      int i = 0; for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k, ++i) if (i < a.size()) sampleChordPoly[st][k].store (a[i].getIntValue()); }
    // restore the embedded CUSTOM-KIT audio (authoritative - runs after reloadCustomKit's path load),
    // so a saved default / project keeps its kit sounds even with no paths or missing files
    if (auto ck = s.getChildWithName ("customKitAudio"); ck.isValid())
        for (auto c : ck)
            if (c.hasType ("c"))
            { const int slot = juce::jlimit (0, 7, (int) c.getProperty ("slot"));
              const int len  = (int) c.getProperty ("len");
              juce::MemoryOutputStream mos;
              if (len > 1 && juce::Base64::convertFromBase64 (mos, c.getProperty ("data").toString())
                  && mos.getDataSize() >= sizeof (float) * (size_t) len)
              { customSample[slot].setSize (1, len);
                std::memcpy (customSample[slot].getWritePointer (0), mos.getData(), sizeof (float) * (size_t) len);
                customRate[slot] = (double) c.getProperty ("rate", 48000.0); } }
}

// Fold the LIVE programmed pattern (drum grid, SMP grid, per-voice roll sequences, chord poly)
// into apvts.state under "liveGrids", so a whole-state save (getStateInformation / exportDeviceState)
// carries it: these live in atomic arrays, not parameters, so copyState() alone would drop them.
// Restore is applyBreakdownGrids (apvts.state.getChildWithName ("liveGrids")) - identical layout.
void DigilordAudioProcessor::foldLivePatternIntoState()
{
    auto s = apvts.state.getOrCreateChildWithName ("liveGrids", nullptr);
    s.setProperty ("customKitActive", uiCustomKit.load() ? 1 : 0, nullptr);   // persist the CUSTOM-KIT flag with the state
    s.setProperty ("uiSkin", uiSkin.load(), nullptr);                          // persist the UI skin
    { juce::String d; for (int l = 0; l < 9; ++l) for (int st = 0; st < kSteps; ++st) d += drumGrid[l][st].load() ? '1' : '0';
      s.setProperty ("drumGrid", d, nullptr); }
    { juce::String r; for (int l = 0; l < 8; ++l) for (int st = 0; st < kSteps; ++st) r += juce::String (juce::jlimit (1, 8, drumRatchet[l][st].load()));
      s.setProperty ("drumRatchet", r, nullptr); }
    { juce::String d; for (int r = 0; r < kSmpSlices; ++r) for (int st = 0; st < kSteps; ++st) d += smpCell[r][st].load() ? '1' : '0';
      s.setProperty ("smpGrid", d, nullptr); }
    for (int v = 0; v < 5; ++v)
    {
        juce::String sq, ln, ac;
        for (int st = 0; st < kRollSteps; ++st) { if (st) { sq += ','; ln += ','; ac += ','; } sq += juce::String (voiceSeq[v][st].load()); ln += juce::String (voiceLen[v][st].load()); ac += juce::String (voiceAcc[v][st].load()); }
        s.setProperty ("seq" + juce::String (v), sq, nullptr);
        s.setProperty ("len" + juce::String (v), ln, nullptr);
        s.setProperty ("acc" + juce::String (v), ac, nullptr);
    }
    { juce::String cp; for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) { if (st || k) cp += ','; cp += juce::String (chordPoly[st][k].load()); }
      s.setProperty ("cpoly", cp, nullptr); }
    // Embed the loaded CUSTOM-KIT audio so the whole-state save is SELF-CONTAINED. The customKit tree
    // only holds file PATHS, and those are empty when the kit came from a Default preset's embedded
    // audio (and files can move/vanish), which is why a saved default lost its kit on reload.
    s.removeChild (s.getChildWithName ("customKitAudio"), nullptr);
    { juce::ValueTree ck ("customKitAudio");
      for (int slot = 0; slot < 8; ++slot)
      { const auto& buf = customSample[slot]; if (buf.getNumSamples() < 2) continue;
        juce::MemoryOutputStream mos;
        juce::Base64::convertToBase64 (mos, buf.getReadPointer (0), sizeof (float) * (size_t) buf.getNumSamples());
        juce::ValueTree c ("c");
        c.setProperty ("slot", slot, nullptr); c.setProperty ("rate", customRate[slot], nullptr);
        c.setProperty ("len", buf.getNumSamples(), nullptr); c.setProperty ("data", mos.toString(), nullptr);
        ck.addChild (c, -1, nullptr); }
      if (ck.getNumChildren() > 0) s.addChild (ck, -1, nullptr); }
}

static std::array<int, 9 * 32> dlSnapGrid (std::atomic<int> (&grid)[9][32])
{
    std::array<int, 9 * 32> snap;
    for (int l = 0; l < 9; ++l)
        for (int s = 0; s < 32; ++s) snap[l * 32 + s] = grid[l][s].load();
    return snap;
}

// snapshot / restore the 8-lane CUSTOM-KIT purple layer (kept in lockstep with the red-grid stacks)
static std::array<int, 8 * DigilordAudioProcessor::kSteps> dlSnapCustom (const std::atomic<int> (&g)[8][DigilordAudioProcessor::kSteps])
{
    std::array<int, 8 * DigilordAudioProcessor::kSteps> a;
    for (int l = 0; l < 8; ++l) for (int s = 0; s < DigilordAudioProcessor::kSteps; ++s) a[l * DigilordAudioProcessor::kSteps + s] = g[l][s].load();
    return a;
}
static void dlRestoreCustom (std::atomic<int> (&g)[8][DigilordAudioProcessor::kSteps], const std::array<int, 8 * DigilordAudioProcessor::kSteps>& a)
{
    for (int l = 0; l < 8; ++l) for (int s = 0; s < DigilordAudioProcessor::kSteps; ++s) g[l][s].store (a[l * DigilordAudioProcessor::kSteps + s]);
}

void DigilordAudioProcessor::pushDrumUndo()
{
    drumUndo.push_back (dlSnapGrid (drumGrid));
    customUndo.push_back (dlSnapCustom (customGrid));      // capture the purple layer too
    while (drumUndo.size()   > 10) drumUndo.pop_front();
    while (customUndo.size() > 10) customUndo.pop_front();
    drumRedo.clear(); customRedo.clear();                  // a fresh edit invalidates the redo stack
}

void DigilordAudioProcessor::undoDrumGrid()
{
    if (drumUndo.empty()) return;
    drumRedo.push_back (dlSnapGrid (drumGrid));            // remember current state so REDO can return to it
    customRedo.push_back (dlSnapCustom (customGrid));
    const auto snap = drumUndo.back();   drumUndo.pop_back();
    for (int l = 0; l < 9; ++l)
        for (int s = 0; s < kSteps; ++s)
            drumGrid[l][s].store (snap[l * kSteps + s]);
    if (! customUndo.empty()) { dlRestoreCustom (customGrid, customUndo.back()); customUndo.pop_back(); }
    while (drumRedo.size()   > 10) drumRedo.pop_front();
    while (customRedo.size() > 10) customRedo.pop_front();
}

void DigilordAudioProcessor::redoDrumGrid()
{
    if (drumRedo.empty()) return;
    drumUndo.push_back (dlSnapGrid (drumGrid));            // so UNDO can step back again
    customUndo.push_back (dlSnapCustom (customGrid));
    const auto snap = drumRedo.back();   drumRedo.pop_back();
    for (int l = 0; l < 9; ++l)
        for (int s = 0; s < kSteps; ++s)
            drumGrid[l][s].store (snap[l * kSteps + s]);
    if (! customRedo.empty()) { dlRestoreCustom (customGrid, customRedo.back()); customRedo.pop_back(); }
    while (drumUndo.size()   > 10) drumUndo.pop_front();
    while (customUndo.size() > 10) customUndo.pop_front();
}

// Max bgaps(): a decelerating bounce series. q = samples per beat; tm 0..1 sets the
// initial gap (and total length); sync snaps each gap to a power-of-two beat division;
// rev reverses the order (accelerating). Returns the number of gaps written to out[].
// clock divisions the BOUNCE TIME encoder selects when SYNC is on (fractions of a beat q).
// Indices match the readout labels in the editor: 1/1,1/2,1/4,1/4T,1/8,1/8T,1/16,1/16T,1/32.
static const double kBounceDivBeats[9] = { 4.0, 2.0, 1.0, 2.0/3.0, 0.5, 1.0/3.0, 0.25, 1.0/6.0, 0.125 };

int DigilordAudioProcessor::computeBounceGaps (double q, float tm, bool sync, bool rev, double* out) const
{
    const double minGap = sampleRate * 0.011;                 // 11 ms floor (Max 0xb)
    // SYNC: the encoder picks a clock division -> an even, tempo-locked retrigger at that rate
    if (sync)
    {
        const int idx = juce::jlimit (0, 8, (int) std::round (tm * 8.0));
        const double g = juce::jmax (minGap, kBounceDivBeats[idx] * q);
        const int n = juce::jlimit (2, 16, (int) std::round (2.0 * q / g));   // ~2 beats of retriggers
        for (int i = 0; i < n; ++i) out[i] = g;
        return n;
    }
    const double x = q * (0.1 + tm * 1.4) * 1.2;              // initial gap (free: accelerating bounce)
    double T = 0.0, y = x; int k = 0;                         // total duration (ratio 0.74)
    while (k < 16 && y > minGap) { T += y; y *= 0.74; ++k; }
    double b[16]; double u = 0.0; int n = 0; y = x;           // gaps with easing ratio 0.83 -> 0.74
    for (k = 0; n < 16 && y > minGap; ++k)
    {
        b[n++] = y; u += y;
        y *= 0.83 + (0.74 - 0.83) * juce::jmin (1.0, k / 8.0);
    }
    for (int i = 0; i < n; ++i)
    {
        double g = (u > 0.0) ? b[i] * T / u : b[i];           // normalise so gaps sum to T
        if (sync) { g = q * std::pow (2.0, std::round (std::log2 (g / q))); g = juce::jmax (g, q / 16.0); }
        out[i] = juce::jmax (minGap, g);
    }
    if (rev) std::reverse (out, out + n);
    return n;
}

void DigilordAudioProcessor::saveDrumPattern (int slot)
{
    juce::String enc;
    for (int l = 0; l < 9; ++l)
        for (int s = 0; s < kSteps; ++s)
            enc += drumGrid[l][s].load() ? '1' : '0';
    auto tree = apvts.state.getOrCreateChildWithName ("drumPatterns", nullptr);
    tree.setProperty ("p" + juce::String (juce::jlimit (1, 16, slot)), enc, nullptr);
}

void DigilordAudioProcessor::loadDrumPattern (int slot)
{
    auto tree = apvts.state.getChildWithName ("drumPatterns");
    if (! tree.isValid()) return;
    const juce::String enc = tree.getProperty ("p" + juce::String (juce::jlimit (1, 16, slot))).toString();
    if (enc.length() < 9 * kSteps) return;                    // empty slot: leave grid as-is
    for (int l = 0; l < 9; ++l)
        for (int s = 0; s < kSteps; ++s)
            drumGrid[l][s].store (enc[l * kSteps + s] == '1' ? 1 : 0);
}

juce::String DigilordAudioProcessor::exportDrumPatternFile() const
{
    juce::XmlElement xml ("DigilordDrumPattern");
    juce::String grid;
    for (int l = 0; l < 9; ++l)
        for (int s = 0; s < kSteps; ++s)
            grid += drumGrid[l][s].load() ? '1' : '0';
    xml.setAttribute ("grid", grid);
    for (const auto& d : dlp::PARAMS)
    {
        const juce::String id (d.id);
        // global drum params + each lane's R.PITCH (saved WITH the pattern, per request)
        if (! (id.startsWith ("drums_") || id == "drum_kit" || id.endsWith ("_random_pitch"))) continue;
        if (id == "drums_preset" || id == "drums_preset_store") continue;
        if (auto* rv = apvts.getRawParameterValue (id)) xml.setAttribute (id, (double) rv->load());
    }
    // remember the chosen KIT with the pattern: the drum_kit index (DS/9/8/7) above, plus whether the
    // CUSTOM drop-in kit is active (its samples are embedded below under <customKit>).
    xml.setAttribute ("customKit", uiCustomKit.load() ? 1 : 0);
    xml.setAttribute ("uiSkin", uiSkin.load());
    // also save the SMP grid + break params so the pattern recalls its sliced-sample programming
    {
        juce::String smpg;
        for (int r = 0; r < kSmpSlices; ++r) for (int s = 0; s < kSteps; ++s) smpg += smpCell[r][s].load() ? '1' : '0';
        xml.setAttribute ("smpGrid", smpg);
        for (const auto& d : dlp::PARAMS)
        { const juce::String id (d.id);
          if (id.startsWith ("break_") && id != "break_preset" && id != "break_preset_store")
              if (auto* rv = apvts.getRawParameterValue (id)) xml.setAttribute (id, (double) rv->load()); }
    }
    // embed the SMP/break sample audio (raw float32 mono + rate) so the pattern recalls its sample
    if (breakSlicer.hasSample())
    {
        auto* e = xml.createNewChildElement ("breakSample");
        e->setAttribute ("path", getBreakSample());
        e->setAttribute ("rate", breakSlicer.getFileRate());
        e->setAttribute ("len",  breakSlicer.numSamples());
        juce::MemoryOutputStream mos;
        juce::Base64::convertToBase64 (mos, breakSlicer.data(), sizeof (float) * (size_t) breakSlicer.numSamples());
        e->setAttribute ("data", mos.toString());
    }
    // embed any CUSTOM-KIT sample audio
    { auto* cust = xml.createNewChildElement ("customKit");
      for (int s = 0; s < 8; ++s)
      { const auto& buf = customSample[s]; if (buf.getNumSamples() < 2) continue;
        auto* e = cust->createNewChildElement ("c");
        e->setAttribute ("slot", s); e->setAttribute ("rate", customRate[s]); e->setAttribute ("len", buf.getNumSamples());
        juce::MemoryOutputStream mos;
        juce::Base64::convertToBase64 (mos, buf.getReadPointer (0), sizeof (float) * (size_t) buf.getNumSamples());
        e->setAttribute ("data", mos.toString()); } }
    return xml.toString();
}

bool DigilordAudioProcessor::importDrumPatternFile (const juce::String& text)
{
    auto xml = juce::parseXML (text);
    if (xml == nullptr || ! xml->hasTagName ("DigilordDrumPattern")) return false;
    const juce::String grid = xml->getStringAttribute ("grid");
    if (grid.length() >= 9 * kSteps)
        for (int l = 0; l < 9; ++l)
            for (int s = 0; s < kSteps; ++s)
                drumGrid[l][s].store (grid[l * kSteps + s] == '1' ? 1 : 0);
    for (int i = 0; i < xml->getNumAttributes(); ++i)
    {
        const juce::String id = xml->getAttributeName (i);
        if (! (id.startsWith ("drums_") || id.startsWith ("break_") || id == "drum_kit" || id.endsWith ("_random_pitch"))) continue;
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) xml->getDoubleAttribute (id)));
    }
    // restore the chosen KIT (CUSTOM flag; the drum_kit index was restored in the loop above)
    uiCustomKit.store (xml->getIntAttribute ("customKit", uiCustomKit.load() ? 1 : 0) != 0);
    uiSkin.store (xml->getIntAttribute ("uiSkin", uiSkin.load()));
    // SMP grid
    { const juce::String smpg = xml->getStringAttribute ("smpGrid");
      if (smpg.length() >= kSmpSlices * kSteps)
          for (int r = 0; r < kSmpSlices; ++r) for (int s = 0; s < kSteps; ++s)
              smpCell[r][s].store (smpg[r * kSteps + s] == '1' ? 1 : 0); }
    // restore the embedded SMP/break sample (audio), preventing processBlock from reloading over it
    if (auto* bs = xml->getChildByName ("breakSample"))
    {
        const int len = bs->getIntAttribute ("len");
        juce::MemoryOutputStream mos;
        if (len > 1 && juce::Base64::convertFromBase64 (mos, bs->getStringAttribute ("data"))
            && mos.getDataSize() >= sizeof (float) * (size_t) len)
        {
            breakSlicer.loadData ((const float*) mos.getData(), len, bs->getDoubleAttribute ("rate", 48000.0));
            const juce::String path = bs->getStringAttribute ("path");
            setBreakSample (path);
            loadedBreakSample = path;                 // keep processBlock from clobbering the embedded audio
            const int N = breakSlicer.numSamples(); const float* d = breakSlicer.data();
            if (N > 2 && d != nullptr)
            { for (int i = 0; i < kBreakPeaks; ++i)
              { const int a = (int) ((double) i / kBreakPeaks * N), b = (int) ((double) (i + 1) / kBreakPeaks * N);
                float pk = 0.0f; for (int s = a; s < b && s < N; ++s) pk = juce::jmax (pk, std::abs (d[s]));
                breakPeaks[i].store (pk); }
              breakPeakCount.store (kBreakPeaks); }
        }
    }
    // restore embedded CUSTOM-KIT audio
    if (auto* cust = xml->getChildByName ("customKit"))
        for (auto* e : cust->getChildIterator())
            if (e->hasTagName ("c"))
            { const int slot = juce::jlimit (0, 7, e->getIntAttribute ("slot"));
              const int len  = e->getIntAttribute ("len");
              juce::MemoryOutputStream mos;
              if (len > 1 && juce::Base64::convertFromBase64 (mos, e->getStringAttribute ("data"))
                  && mos.getDataSize() >= sizeof (float) * (size_t) len)
              { customSample[slot].setSize (1, len);
                std::memcpy (customSample[slot].getWritePointer (0), mos.getData(), sizeof (float) * (size_t) len);
                customRate[slot] = e->getDoubleAttribute ("rate", 48000.0); } }
    sendChangeMessage();
    return true;
}

juce::String DigilordAudioProcessor::exportRollPattern() const
{
    juce::XmlElement xml ("DigilordRollPattern");
    for (int v = 0; v < 5; ++v)
    {
        juce::String sq, ln, ac;
        for (int st = 0; st < kRollSteps; ++st)
        { if (st) { sq += ','; ln += ','; ac += ','; }
          sq += juce::String (voiceSeq[v][st].load());
          ln += juce::String (voiceLen[v][st].load());
          ac += juce::String (voiceAcc[v][st].load()); }
        xml.setAttribute ("seq" + juce::String (v), sq);
        xml.setAttribute ("len" + juce::String (v), ln);
        xml.setAttribute ("acc" + juce::String (v), ac);
    }
    juce::String cp;
    for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) { if (st || k) cp += ','; cp += juce::String (chordPoly[st][k].load()); }
    xml.setAttribute ("cpoly", cp);
    return xml.toString();
}

bool DigilordAudioProcessor::importRollPattern (const juce::String& text)
{
    auto xml = juce::parseXML (text);
    if (xml == nullptr || ! xml->hasTagName ("DigilordRollPattern")) return false;
    for (int v = 0; v < 5; ++v)
    {
        const juce::String sk = "seq" + juce::String (v), lk = "len" + juce::String (v), ak = "acc" + juce::String (v);
        if (xml->hasAttribute (sk))
        { auto a = juce::StringArray::fromTokens (xml->getStringAttribute (sk), ",", "");
          for (int st = 0; st < kRollSteps && st < a.size(); ++st) voiceSeq[v][st].store (a[st].getIntValue()); }
        if (xml->hasAttribute (lk))
        { auto a = juce::StringArray::fromTokens (xml->getStringAttribute (lk), ",", "");
          for (int st = 0; st < kRollSteps && st < a.size(); ++st) voiceLen[v][st].store (juce::jmax (1, a[st].getIntValue())); }
        for (int st = 0; st < kRollSteps; ++st) voiceAcc[v][st].store (0);
        if (xml->hasAttribute (ak))
        { auto a = juce::StringArray::fromTokens (xml->getStringAttribute (ak), ",", "");
          for (int st = 0; st < kRollSteps && st < a.size(); ++st) voiceAcc[v][st].store (a[st].getIntValue() > 0 ? 1 : 0); }
    }
    for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) chordPoly[st][k].store (-1);
    if (xml->hasAttribute ("cpoly"))
    { auto a = juce::StringArray::fromTokens (xml->getStringAttribute ("cpoly"), ",", "");
      int i = 0; for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) { if (i < a.size()) chordPoly[st][k].store (a[i].getIntValue()); ++i; } }
    return true;
}

juce::String DigilordAudioProcessor::exportDeviceState()
{
    // fold the live SONG arrangement into the tree (same as getStateInformation)
    {
        auto t = apvts.state.getOrCreateChildWithName ("songArrange", nullptr);
        juce::String pa, ba, ti;
        for (int i = 0; i < kSongBlocks; ++i)
        { if (i) { pa += ','; ba += ','; ti += ','; }
          pa += juce::String (songPat[i].load()); ba += juce::String (songBars[i].load()); ti += juce::String (songTimes[i].load()); }
        t.setProperty ("pat", pa, nullptr); t.setProperty ("bars", ba, nullptr); t.setProperty ("times", ti, nullptr);
    }
    foldLivePatternIntoState();   // fold drum grid + roll sequences in (they are not parameters)
    auto root = std::make_unique<juce::XmlElement> ("DigilordDeviceState");
    if (auto st = apvts.copyState().createXml()) root->addChildElement (st.release());
    // embed CUSTOM-KIT sample audio (raw float32 mono + rate) so a state recalls even if
    // the original files have moved; path-based reload still runs as a fallback on import.
    auto samples = root->createNewChildElement ("embeddedSamples");
    for (int s = 0; s < 8; ++s)
    {
        const auto& buf = customSample[s];
        if (buf.getNumSamples() < 2) continue;
        auto e = samples->createNewChildElement ("cust");
        e->setAttribute ("slot", s);
        e->setAttribute ("rate", customRate[s]);
        e->setAttribute ("len",  buf.getNumSamples());
        juce::MemoryOutputStream mos;
        juce::Base64::convertToBase64 (mos, buf.getReadPointer (0), sizeof (float) * (size_t) buf.getNumSamples());
        e->setAttribute ("data", mos.toString());
    }
    return root->toString();
}

bool DigilordAudioProcessor::importDeviceState (const juce::String& text)
{
    auto root = juce::parseXML (text);
    if (root == nullptr || ! root->hasTagName ("DigilordDeviceState")) return false;
    // 1) restore the full parameter/grid/sequence tree (same path as setStateInformation).
    //    The APVTS state is the first child that is not the embeddedSamples block.
    juce::XmlElement* stateXml = nullptr;
    for (auto* c : root->getChildIterator())
        if (! c->hasTagName ("embeddedSamples")) { stateXml = c; break; }
    if (stateXml != nullptr)
    {
        apvts.replaceState (juce::ValueTree::fromXml (*stateXml));
        reloadCustomKit();                   // re-read samples from their saved paths (fallback)
        if (auto t = apvts.state.getChildWithName ("songArrange"); t.isValid())
        {
            auto pa = juce::StringArray::fromTokens (t.getProperty ("pat").toString(),   ",", "");
            auto ba = juce::StringArray::fromTokens (t.getProperty ("bars").toString(),  ",", "");
            auto ti = juce::StringArray::fromTokens (t.getProperty ("times").toString(), ",", "");
            for (int i = 0; i < kSongBlocks; ++i)
            { if (i < pa.size()) songPat[i].store (juce::jlimit (0, 16, pa[i].getIntValue()));
              if (i < ba.size()) songBars[i].store (juce::jlimit (1, 8, ba[i].getIntValue()));
              if (i < ti.size()) songTimes[i].store (juce::jlimit (0, 8, ti[i].getIntValue())); }
        }
        applyBreakdownGrids (apvts.state.getChildWithName ("liveGrids"));   // restore drum grid + roll sequences
    }
    // 2) restore embedded CUSTOM-KIT audio, overriding the path reload where present
    if (auto* samples = root->getChildByName ("embeddedSamples"))
        for (auto* e : samples->getChildIterator())
            if (e->hasTagName ("cust"))
            {
                const int slot = juce::jlimit (0, 7, e->getIntAttribute ("slot"));
                const int len  = e->getIntAttribute ("len");
                juce::MemoryOutputStream mos;
                if (len > 1 && juce::Base64::convertFromBase64 (mos, e->getStringAttribute ("data"))
                    && mos.getDataSize() >= sizeof (float) * (size_t) len)
                {
                    customSample[slot].setSize (1, len);
                    std::memcpy (customSample[slot].getWritePointer (0), mos.getData(), sizeof (float) * (size_t) len);
                    customRate[slot] = e->getDoubleAttribute ("rate", 48000.0);
                }
            }
    sendChangeMessage();                     // refresh the editor (custom-kit slots, etc.)
    return true;
}

void DigilordAudioProcessor::loadDevicePreset (int slot)
{
    auto tree = apvts.state.getChildWithName ("devicePresets");
    if (! tree.isValid()) return;
    auto s = tree.getChildWithName ("slot" + juce::String (juce::jlimit (0, 3, slot)));
    if (! s.isValid()) return;
    for (int i = 0; i < dlp::NUM_PARAMS; ++i)
    {
        const char* id = dlp::PARAMS[i].id;
        if (! s.hasProperty (id)) continue;
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) s.getProperty (id)));
    }
}

// ---- SONG MODE: a pattern is a full-device snapshot (every parameter plus the
//      drum grid, the SMP grid and all five note sequences). 16 slots, 1..16. ----
bool DigilordAudioProcessor::songPatternStored (int slot) const
{
    auto tree = apvts.state.getChildWithName ("songPatterns");
    if (! tree.isValid()) return false;
    return tree.getChildWithName ("p" + juce::String (juce::jlimit (1, 16, slot))).isValid();
}

void DigilordAudioProcessor::saveSongPattern (int slot)
{
    auto tree = apvts.state.getOrCreateChildWithName ("songPatterns", nullptr);
    auto s = tree.getOrCreateChildWithName ("p" + juce::String (juce::jlimit (1, 16, slot)), nullptr);
    s.removeAllProperties (nullptr);
    // every parameter except the song-arrangement controls (those stay put across recalls)
    for (int i = 0; i < dlp::NUM_PARAMS; ++i)
    {
        const juce::String id = dlp::PARAMS[i].id;
        if (id.startsWith ("song_") || id == "xfade_slot") continue;
        if (auto* v = apvts.getRawParameterValue (id)) s.setProperty (id, v->load(), nullptr);
    }
    // drum grid
    { juce::String d; for (int l = 0; l < 9; ++l) for (int st = 0; st < kSteps; ++st) d += drumGrid[l][st].load() ? '1' : '0';
      s.setProperty ("drumGrid", d, nullptr); }
    { juce::String r; for (int l = 0; l < 8; ++l) for (int st = 0; st < kSteps; ++st) r += juce::String (juce::jlimit (1, 8, drumRatchet[l][st].load()));
      s.setProperty ("drumRatchet", r, nullptr); }
    // SMP grid (slice index per step, comma-separated; -1 = empty)
    { juce::String d; for (int r = 0; r < kSmpSlices; ++r) for (int st = 0; st < kSteps; ++st) d += smpCell[r][st].load() ? '1' : '0';
      s.setProperty ("smpGrid", d, nullptr); }
    // five note sequences: pitch:len pairs
    for (int v = 0; v < 5; ++v)
    {
        juce::String sq, ln, ac;
        for (int st = 0; st < kRollSteps; ++st) { if (st) { sq += ','; ln += ','; ac += ','; } sq += juce::String (voiceSeq[v][st].load()); ln += juce::String (voiceLen[v][st].load()); ac += juce::String (voiceAcc[v][st].load()); }
        s.setProperty ("seq" + juce::String (v), sq, nullptr);
        s.setProperty ("len" + juce::String (v), ln, nullptr);
        s.setProperty ("acc" + juce::String (v), ac, nullptr);
    }
    // CHORDS (voice 0) polyphonic stack (FREE/DB chord notes)
    { juce::String cp;
      for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) { if (st || k) cp += ','; cp += juce::String (chordPoly[st][k].load()); }
      s.setProperty ("cpoly", cp, nullptr); }
    s.setProperty ("patLen", uiDrumPatLen.load(), nullptr);
}

void DigilordAudioProcessor::recallSongPattern (int slot)
{
    auto tree = apvts.state.getChildWithName ("songPatterns");
    if (! tree.isValid()) return;
    auto s = tree.getChildWithName ("p" + juce::String (juce::jlimit (1, 16, slot)));
    if (! s.isValid()) return;
    for (int i = 0; i < dlp::NUM_PARAMS; ++i)
    {
        const juce::String id = dlp::PARAMS[i].id;
        if (id.startsWith ("song_") || id == "xfade_slot") continue;
        if (! s.hasProperty (id)) continue;
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) s.getProperty (id)));
    }
    if (s.hasProperty ("drumGrid"))
    { const juce::String d = s.getProperty ("drumGrid").toString();
      if (d.length() >= 9 * kSteps) for (int l = 0; l < 9; ++l) for (int st = 0; st < kSteps; ++st) drumGrid[l][st].store (d[l * kSteps + st] == '1' ? 1 : 0); }
    { const juce::String r = s.getProperty ("drumRatchet").toString();   // per-step ratchet (absent in old saves -> single)
      for (int l = 0; l < 8; ++l) for (int st = 0; st < kSteps; ++st)
          drumRatchet[l][st].store (r.length() >= 8 * kSteps ? juce::jlimit (1, 8, r[l * kSteps + st] - '0') : 1); }
    if (s.hasProperty ("smpGrid"))
    { const juce::String d = s.getProperty ("smpGrid").toString();
      if (d.length() >= kSmpSlices * kSteps)
          for (int r = 0; r < kSmpSlices; ++r) for (int st = 0; st < kSteps; ++st) smpCell[r][st].store (d[r * kSteps + st] == '1' ? 1 : 0); }
    for (int v = 0; v < 5; ++v)
    {
        if (s.hasProperty ("seq" + juce::String (v)))
        { auto a = juce::StringArray::fromTokens (s.getProperty ("seq" + juce::String (v)).toString(), ",", "");
          for (int st = 0; st < kRollSteps && st < a.size(); ++st) voiceSeq[v][st].store (a[st].getIntValue()); }
        if (s.hasProperty ("len" + juce::String (v)))
        { auto a = juce::StringArray::fromTokens (s.getProperty ("len" + juce::String (v)).toString(), ",", "");
          for (int st = 0; st < kRollSteps && st < a.size(); ++st) voiceLen[v][st].store (juce::jmax (1, a[st].getIntValue())); }
        // accents are optional (older patterns have none) -> default to 0 when absent
        for (int st = 0; st < kRollSteps; ++st) voiceAcc[v][st].store (0);
        if (s.hasProperty ("acc" + juce::String (v)))
        { auto a = juce::StringArray::fromTokens (s.getProperty ("acc" + juce::String (v)).toString(), ",", "");
          for (int st = 0; st < kRollSteps && st < a.size(); ++st) voiceAcc[v][st].store (a[st].getIntValue() > 0 ? 1 : 0); }
    }
    for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k) chordPoly[st][k].store (-1);
    if (s.hasProperty ("cpoly"))
    { auto a = juce::StringArray::fromTokens (s.getProperty ("cpoly").toString(), ",", "");
      int i = 0; for (int st = 0; st < kRollSteps; ++st) for (int k = 0; k < kChordPoly; ++k, ++i)
          if (i < a.size()) chordPoly[st][k].store (a[i].getIntValue()); }
    if (s.hasProperty ("patLen")) uiDrumPatLen.store (juce::jlimit (1, kSteps, (int) s.getProperty ("patLen")));
}

// Max dl363_song.js bang(): one call per bar. Holds each block BARS x TIMES bars,
// then advances to the next filled block; at the end it loops (mode 2) or stops (mode 1).
void DigilordAudioProcessor::songEnter (int i)
{
    songPtr = i; songBarCt = 0; uiSongPtr.store (i);
    const int pat = songPat[i].load();
    if (pat >= 1) recallSongPattern (pat);
}

void DigilordAudioProcessor::songTick()
{
    const int rm = uiSongRun.load();
    if (rm == 0) { uiSongPtr.store (-1); return; }
    int last = -1; for (int i = 0; i < kSongBlocks; ++i) if (songPat[i].load() >= 1) last = i;
    if (last < 0) { uiSongRun.store (0); uiSongPtr.store (-1); songStarted = false; return; }
    auto firstFilled = [this] { for (int i = 0; i < kSongBlocks; ++i) if (songPat[i].load() >= 1) return i; return -1; };
    if (! songStarted) { songStarted = true; songEnter (firstFilled()); return; }
    ++songBarCt;
    const int hold = juce::jmax (1, songBars[songPtr].load()) * juce::jmax (1, songTimes[songPtr].load());
    if (songBarCt < hold) return;                       // still holding this block
    int nx = songPtr + 1;
    while (nx <= last && songPat[nx].load() < 1) ++nx;  // skip empty blocks
    if (nx > last) { if (rm == 2) songEnter (firstFilled());        // loop
                     else { uiSongRun.store (0); uiSongPtr.store (-1); songStarted = false; } }  // play-to-end -> stop
    else songEnter (nx);
}

bool DigilordAudioProcessor::devicePresetStored (int slot) const
{
    auto tree = apvts.state.getChildWithName ("devicePresets");
    if (! tree.isValid()) return false;
    return tree.getChildWithName ("slot" + juce::String (juce::jlimit (0, 3, slot))).isValid();
}

// BREAKDOWN crossfader: morph every parameter between the 4 saved scenes (Max morphx).
// Scenes sit at fader positions [0, 1/3, 2/3, 1]; continuous params interpolate, stepped
// ones (Choice/Button) snap at the half-way point. Only saved scenes take part.
void DigilordAudioProcessor::morphBreakdown (float t)
{
    auto tree = apvts.state.getChildWithName ("devicePresets");
    if (! tree.isValid()) return;
    static const double XP[4] = { 0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0 };
    juce::ValueTree slot[4]; bool have[4] = { false, false, false, false };
    for (int n = 0; n < 4; ++n) { slot[n] = tree.getChildWithName ("slot" + juce::String (n)); have[n] = slot[n].isValid(); }
    t = juce::jlimit (0.0f, 1.0f, t);
    int lo = -1, hi = -1;
    for (int n = 0; n < 4; ++n) { if (! have[n]) continue; if (XP[n] <= t) lo = n; if (XP[n] >= t && hi < 0) hi = n; }
    if (lo < 0 && hi < 0) return;                        // nothing saved yet
    if (lo < 0) lo = hi; if (hi < 0) hi = lo;
    const double frac = (hi == lo) ? 0.0 : (t - XP[lo]) / (XP[hi] - XP[lo]);
    for (int i = 0; i < dlp::NUM_PARAMS; ++i)
    {
        const juce::String id = dlp::PARAMS[i].id;
        if (id.startsWith ("xfade") || id.startsWith ("song_")) continue;   // don't morph the morpher
        if (! slot[lo].hasProperty (id) || ! slot[hi].hasProperty (id)) continue;
        const double a = (double) slot[lo].getProperty (id);
        const double b = (double) slot[hi].getProperty (id);
        const bool quant = (dlp::PARAMS[i].kind == dlp::Choice || dlp::PARAMS[i].kind == dlp::Button);
        const double v = quant ? (frac < 0.5 ? a : b) : (a + (b - a) * frac);
        if (auto* p = apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 ((float) v));
    }
    // the beat/notes can't be morphed -> switch them to the dominant scene (only when it changes,
    // so we don't re-parse the pattern on every fader tick). The sample itself never switches.
    const int scene = (frac < 0.5 ? lo : hi);
    if (scene != lastMorphScene) { applyBreakdownGrids (slot[scene]); lastMorphScene = scene; }
}

void DigilordAudioProcessor::generatePattern()
{
    // ---- drum grid: Euclidean, or the Max beat database (ACID-weighted) ----
    static const char* dens[8] = { "kick_density","snare_density","midtom_density","rim_density",
                                   "clap_density","chat_density","ohat_density","cowbell_density" };
    if (getParam ("drums_euclid") > 0.5f)
    {
        for (int lane = 0; lane < 8; ++lane) fillEuclidLane (lane, getParam (dens[lane]) * 0.1f);   // DENSITY 0..10 -> 0..1
        return;   // EUC fills drums only; leave the note sequence as-is
    }
    genBeatDrums();

    // NOTE: drum GENERATE builds the drum grid only. The piano-roll GENERATE button
    // calls generateNotes() separately for the viewed voice.
}

// Port of the Max genbeat(): for each drum voice, weighted-pick a row from the beat
// database (weight = hit-count x acid-weight), optionally shift it, and drop the odd
// ghost note. ACID favours the acid patterns (weight 4) and suppresses them when off.
void DigilordAudioProcessor::genBeatDrums()
{
    const bool acidOn = getParam ("generate_acid") > 0.5f;
    static const int rowLane[7] = { 0, 3, 1, 4, 5, 6, 7 };   // DB row -> my lane (kick,rim,snare,clap,chat,ohat,cowbell)
    auto wFor = [&] (const DlBeat& b) { return acidOn ? (b.acid ? 4.0f : 1.0f) : (b.acid ? 0.001f : 1.0f); };
    auto hits = [] (const char* row) { int h = 0; for (int c = 0; c < kSteps; ++c) if (row[c] == 'x') ++h; return h; };
    auto pickRow = [&] (int m) -> int
    {
        float total = 0.0f;
        for (int p = 0; p < kBeatDBCount; ++p) { const int h = hits (kBeatDB[p].rows[m]); if (h > 0) total += h * wFor (kBeatDB[p]); }
        if (total <= 0.0f) return -1;
        float r = rng.nextFloat() * total;
        for (int p = 0; p < kBeatDBCount; ++p) { const int h = hits (kBeatDB[p].rows[m]); if (h > 0) { r -= h * wFor (kBeatDB[p]); if (r <= 0.0f) return p; } }
        return kBeatDBCount - 1;
    };
    auto clearLane = [&] (int lane) { for (int s = 0; s < kSteps; ++s) drumGrid[lane][s].store (0); };
    auto doRow = [&] (int m)
    {
        const int p = pickRow (m), lane = rowLane[m];
        if (p < 0) { clearLane (lane); return; }
        const char* row = kBeatDB[p].rows[m];
        const int shift = (m != 0 && m != 2 && rng.nextFloat() < 0.2f) ? (rng.nextFloat() < 0.5f ? -1 : 1) : 0;
        for (int s = 0; s < kSteps; ++s)
        {
            bool on = row[((s - shift) % kSteps + kSteps) % kSteps] == 'x';
            if (on && (s % 4 != 0) && rng.nextFloat() < 0.06f) on = false;      // occasional ghost drop
            drumGrid[lane][s].store (on ? 1 : 0);
        }
    };
    clearLane (2);                                   // midtom has no DB row
    doRow (0); doRow (2); doRow (4); doRow (5);        // kick, snare, chat, ohat always
    if (rng.nextFloat() < 0.25f) doRow (1); else clearLane (3);    // rim
    if (rng.nextFloat() < 0.25f) doRow (3); else clearLane (4);    // clap
    if (rng.nextFloat() < 0.30f) doRow (6); else clearLane (7);    // cowbell
}

// Generate a melodic line for the currently-viewed voice (used by GENERATE and the roll "1").
// Import a MIDI file into a voice's 64-step (4-measure) roll. Accepts type-0 or multitrack; for
// multitrack it uses the FIRST track that has notes. Anything past step 64 is ignored.
bool DigilordAudioProcessor::loadMidiToVoice (const juce::File& f, int voice)
{
    voice = juce::jlimit (0, 4, voice);
    juce::FileInputStream in (f);
    if (! in.openedOk()) return false;
    juce::MidiFile mf;
    if (! mf.readFrom (in)) return false;

    const short tf  = mf.getTimeFormat();
    const double ppq = tf > 0 ? (double) tf : 96.0;          // ticks per quarter note
    const double stepTicks = ppq / 4.0;                       // one 16th-note step

    // first viable track (has at least one note-on)
    const juce::MidiMessageSequence* src = nullptr;
    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        auto* seq = mf.getTrack (t);
        for (int e = 0; e < seq->getNumEvents(); ++e)
            if (seq->getEventPointer (e)->message.isNoteOn()) { src = seq; break; }
        if (src != nullptr) break;
    }
    if (src == nullptr) return false;

    juce::MidiMessageSequence s (*src);
    s.updateMatchedPairs();

    for (int st = 0; st < kRollSteps; ++st) { voiceSeq[voice][st].store (-1); voiceLen[voice][st].store (1); voiceAcc[voice][st].store (0); }

    int lastEnd = 0;
    for (int e = 0; e < s.getNumEvents(); ++e)
    {
        auto* ev = s.getEventPointer (e);
        if (! ev->message.isNoteOn()) continue;
        const double startTick = ev->message.getTimeStamp();
        const int step = (int) std::llround (startTick / stepTicks);
        if (step < 0 || step >= kRollSteps) continue;         // only the first 4 measures
        double endTick = startTick + stepTicks;
        if (ev->noteOffObject != nullptr) endTick = ev->noteOffObject->message.getTimeStamp();
        int len = juce::jmax (1, (int) std::llround ((endTick - startTick) / stepTicks));
        len = juce::jmin (len, kRollSteps - step);
        voiceSeq[voice][step].store (ev->message.getNoteNumber());
        voiceLen[voice][step].store (len);
        voiceAcc[voice][step].store (ev->message.getVelocity() > 100 ? 1 : 0);   // loud notes -> accent
        lastEnd = juce::jmax (lastEnd, step + len);
    }
    // set the pattern length to a whole number of measures covering the import (cap 64)
    const int bars = juce::jlimit (1, 4, (lastEnd + 15) / 16);
    static const char* stepsId[5] = { "chords_steps","bass_steps","melody_steps","melody_2_steps","sample_steps" };
    if (auto* p = apvts.getParameter (stepsId[voice]))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) (bars * 16)));
    return true;
}

// Export a voice's 64-step roll as a single-track (type-0) MIDI file at 96 PPQ.
bool DigilordAudioProcessor::writeVoiceMidi (const juce::File& f, int voice)
{
    voice = juce::jlimit (0, 4, voice);
    const int ppq = 96, stepTicks = ppq / 4;
    juce::MidiMessageSequence seq;
    for (int st = 0; st < kRollSteps; ++st)
    {
        const int n = voiceSeq[voice][st].load();
        if (n < 0) continue;
        const int len = juce::jmax (1, voiceLen[voice][st].load());
        const int vel = voiceAcc[voice][st].load() > 0 ? 115 : 92;
        seq.addEvent (juce::MidiMessage::noteOn  (1, juce::jlimit (0, 127, n), (juce::uint8) vel), (double) (st * stepTicks));
        seq.addEvent (juce::MidiMessage::noteOff (1, juce::jlimit (0, 127, n)), (double) ((st + len) * stepTicks));
    }
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);
    f.deleteFile();
    juce::FileOutputStream out (f);
    if (! out.openedOk()) return false;
    return mf.writeTo (out);
}

void DigilordAudioProcessor::generateNotes()
{
    const float gd   = getParam ("generate_dens");
    const bool  acid = getParam ("generate_acid") > 0.5f;
    const int key = effectiveKey();                 // use the detected key/scale (from entered notes) when available
    const int sc  = effectiveScale();
    const auto& sct = kDlScales[sc];
    const int   slen = (int) sct.size();
    const int span = (int) std::round (getParam ("generate_notes"));   // 1..12 scale steps
    const int gv = juce::jlimit (0, 4, uiActiveVoice.load());   // generate for the viewed voice
    uiVoiceKill[gv].store (true);   // audio thread: stop any hanging notes on this voice before the new pattern plays
    const bool chords = (gv == 0);
    // base octave per voice so notes land in that voice's roll window (bass sits lower)
    static const int gbase[5] = { 48, 36, 48, 48, 48 };
    static const char* gStId[5] = { "chords_steps","bass_steps","melody_steps","melody_2_steps","sample_steps" };
    const int vlen = juce::jlimit (1, kRollSteps, (int) std::round (getParam (gStId[gv])));

    // MELODY 2 generates exactly like MELODY: NORMAL -> the melody-corpus phrase mosaic, ACID -> the
    // 303 acid-melody, both driven by the global NORMAL/ACID. It keeps its OWN register (gbase[3]).
    // The TB engine still gives it the 303 sound + slides (via tbPass), the SH engine a clean line.
    const bool mel2TB = (gv == 3 && getParam ("melody_2_engine") > 0.5f);
    const bool useAcid = acid;
    // TB generation pass (slides + accents, Max tbgen): BASS is always a 303; MELODY only in TB MODE;
    // MELODY 2 on the TB engine or with its TB MODE on. Otherwise the line is clean - no overlaps/accents.
    const bool tbPass = (gv == 1)
                      || (gv == 2 && getParam ("melody_tb_mode")   > 0.5f)
                      || (gv == 3 && (mel2TB || getParam ("melody_2_tb_mode") > 0.5f));

    // ---- GENERATE controls that apply to EVERY voice, run after the notes are placed: ----
    //   NOTES (span, 1..12): how many scale degrees may appear. 1 = root only; >= scale length = the
    //     whole scale. Out-of-palette notes snap to the nearest allowed scale pitch class.
    //   DENSITY (gd, 0..1 shown 0..10): how many of the generated notes survive. 0 = none, 10 = all,
    //     5 = about half - thinned evenly so the rhythmic shape is kept.
    auto applyNotesDensity = [&] (int v)
    {
        std::vector<int> on;
        for (int s = 0; s < vlen; ++s) if (voiceSeq[v][s].load() >= 0) on.push_back (s);
        if (on.empty()) return;
        if (span < slen)                              // NOTES: fold to the first `span` scale degrees
        {
            std::array<bool,12> allow {}; for (int d = 0; d < span; ++d) allow[(size_t)(((key + sct[d]) % 12 + 12) % 12)] = true;
            auto foldPc = [&] (int p)
            {
                if (allow[(size_t)((p % 12 + 12) % 12)]) return p;
                for (int dist = 1; dist < 12; ++dist)
                { if (allow[(size_t)(((p - dist) % 12 + 12) % 12)]) return p - dist;
                  if (allow[(size_t)(((p + dist) % 12 + 12) % 12)]) return p + dist; }
                return p;
            };
            for (int s : on)
            {
                voiceSeq[v][s].store (juce::jlimit (0, 127, foldPc (voiceSeq[v][s].load())));
                if (v == 0) for (int k = 0; k < kChordPoly; ++k)
                { int cp = chordPoly[s][k].load(); if (cp >= 0) chordPoly[s][k].store (juce::jlimit (0, 127, foldPc (cp))); }
            }
        }
        // DENSITY ON/OFF: when OFF, the DENSITY knob is bypassed entirely and every generated note is
        // kept, so the line sits exactly on the MIDI's note positions / spacing (the melody rhythm is
        // taken from one corpus file, so turning density off plays that file's rhythm note-for-note).
        if (getParam ("generate_dens_on") <= 0.5f) return;
        const int n = (int) on.size();               // DENSITY: keep round(gd*n) notes, evenly spaced
        const int keep = juce::jlimit (0, n, (int) std::round ((double) gd * n));
        if (keep < n)
        {
            std::vector<char> keepMask ((size_t) n, 0);
            for (int i = 0; i < keep; ++i) keepMask[(size_t)((long long) i * n / juce::jmax (1, keep))] = 1;
            for (int i = 0; i < n; ++i) if (! keepMask[(size_t) i])
            {
                const int s = on[(size_t) i];
                voiceSeq[v][s].store (-1); voiceLen[v][s].store (1); voiceAcc[v][s].store (0);
                if (v == 0) for (int k = 0; k < kChordPoly; ++k) chordPoly[s][k].store (-1);
            }
        }
    };

    // ---- MELODY-FIRST HARMONY: the melody is the anchor and everything else revolves around it (the
    //      source artist is melodic, not a chord writer). The melody generates completely freely; when
    //      the BASS is generated it FOLLOWS the melody - each beat the bass riff is re-rooted on the
    //      melody's pitch class at that beat, keeping the riff's own shape + octave-jump habits so the
    //      low end supports whatever the melody is doing. No-op if there is no melody present. ----
    auto bassFollowMelody = [&] ()
    {
        std::vector<int> melPc ((size_t) vlen, -1);           // melody pitch-class sounding at each step
        int cur = -1;
        for (int s = 0; s < vlen; ++s) { const int n = voiceSeq[2][s].load(); if (n >= 0) cur = ((n % 12) + 12) % 12; melPc[(size_t) s] = cur; }
        int first = -1; for (int s = 0; s < vlen; ++s) if (melPc[(size_t) s] >= 0) { first = melPc[(size_t) s]; break; }
        if (first < 0) return;                                // no melody -> bass stays free
        for (int s = 0; s < vlen; ++s) if (melPc[(size_t) s] < 0) melPc[(size_t) s] = first;   // back-fill leading rests
        const int tonicPc = ((key % 12) + 12) % 12;
        for (int s = 0; s < vlen; ++s)
        {
            const int nn = voiceSeq[1][s].load(); if (nn < 0) continue;
            const int anchor = melPc[(size_t) ((s / 4) * 4)];                 // this quarter-beat's melody root
            const int delta  = ((anchor - tonicPc + 18) % 12) - 6;           // nearest signed tonic->anchor shift
            if (delta != 0) voiceSeq[1][s].store (juce::jlimit (0, 127, nn + delta));
        }
    };

    // CHORDS + DATABASE mode: SYNTHESISE a new progression with the Markov model built from the
    // chord corpus (ChordMarkov.h) - chord-colour transitions, root movement and rhythm are drawn
    // from the corpus statistics and recombined, so it plays in the corpus's style WITHOUT ever
    // replaying a stored progression verbatim. Mapped to the detected key/scale, each chord held
    // until the next (voiced to a triad on playback).
    if (chords && getParam ("chords_auto_chord") > 1.5f && ! dlchorddb::kProgs.empty())
    {
        for (int s = 0; s < kRollSteps; ++s)
        { voiceSeq[0][s].store (-1); voiceLen[0][s].store (1); voiceAcc[0][s].store (0);
          for (int k = 0; k < kChordPoly; ++k) chordPoly[s][k].store (-1); }
        const auto prog = dlchordmarkov::generate (rng, vlen);
        const int base = gbase[0] + key;
        int lastOnset = -1;
        for (const auto& ev : prog)
        {
            if (ev.pos < 0 || ev.pos >= vlen || ev.notes.empty()) continue;
            // snap each database note to the current key/scale; lowest = primary, rest stacked
            std::vector<int> notes;
            for (int off : ev.notes) notes.push_back (juce::jlimit (0, 127, lockToScale (base + off)));
            std::sort (notes.begin(), notes.end());
            notes.erase (std::unique (notes.begin(), notes.end()), notes.end());
            voiceSeq[0][ev.pos].store (notes[0]);
            voiceLen[0][ev.pos].store (1);
            for (int k = 1; k < (int) notes.size() && k - 1 < kChordPoly; ++k) chordPoly[ev.pos][k - 1].store (notes[k]);
            if (lastOnset >= 0 && ev.pos > lastOnset) voiceLen[0][lastOnset].store (ev.pos - lastOnset);
            lastOnset = ev.pos;
        }
        if (lastOnset >= 0) voiceLen[0][lastOnset].store (juce::jmax (1, vlen - lastOnset));
        applyNotesDensity (0);
        return;
    }

    // SAMPLE auto-chord DATABASE mode: generate an INDEPENDENT progression for the SAMPLE voice,
    // stored as root (voiceSeq[4]) + extra notes (sampleChordPoly). Never touches the chord synth.
    if (gv == 4 && (int) std::round (getParam ("sample_auto_chord")) == 2 && ! dlchorddb::kProgs.empty())
    {
        for (int s = 0; s < kRollSteps; ++s)
        { voiceSeq[4][s].store (-1); voiceLen[4][s].store (1); voiceAcc[4][s].store (0);
          for (int k = 0; k < kChordPoly; ++k) sampleChordPoly[s][k].store (-1); }
        const auto prog = dlchordmarkov::generate (rng, vlen);
        const int base = gbase[4] + key;
        int lastOnset = -1;
        for (const auto& ev : prog)
        {
            if (ev.pos < 0 || ev.pos >= vlen || ev.notes.empty()) continue;
            std::vector<int> notes;
            for (int off : ev.notes) notes.push_back (juce::jlimit (0, 127, lockToScale (base + off)));
            std::sort (notes.begin(), notes.end());
            notes.erase (std::unique (notes.begin(), notes.end()), notes.end());
            voiceSeq[4][ev.pos].store (notes[0]);
            voiceLen[4][ev.pos].store (1);
            for (int k = 1; k < (int) notes.size() && k - 1 < kChordPoly; ++k) sampleChordPoly[ev.pos][k - 1].store (notes[k]);
            if (lastOnset >= 0 && ev.pos > lastOnset) voiceLen[4][lastOnset].store (ev.pos - lastOnset);
            lastOnset = ev.pos;
        }
        if (lastOnset >= 0) voiceLen[4][lastOnset].store (juce::jmax (1, vlen - lastOnset));
        applyNotesDensity (4);
        return;
    }

    // clear the line first
    for (int s = 0; s < kRollSteps; ++s)
    { voiceSeq[gv][s].store (-1); voiceLen[gv][s].store (1); voiceAcc[gv][s].store (0);
      if (chords) for (int k = 0; k < kChordPoly; ++k) chordPoly[s][k].store (-1); }

    // scale degree -> MIDI in this voice's register (degrees run across octaves: slen = one octave up)
    auto degNote = [&] (int deg)
    {
        int o = 0; while (deg < 0) { deg += slen; o -= 12; }
        return juce::jlimit (0, 127, gbase[gv] + key + sct[deg % slen] + 12 * (deg / slen) + o);
    };

    // ---- CHORDS (FREE / AUTO): walk a diatonic root progression on beat boundaries and sustain
    //      each chord to the next change (the Max lays long ringing chords, not 1-step stabs). ----
    if (chords)
    {
        static const int kDegPool[6] = { 0, 3, 4, 1, 5, 2 };     // I IV V ii vi iii feel
        int prevDeg = 0, lastOnset = -1;
        for (int s = 0; s < vlen; s += 4)
        {
            if (s > 0 && rng.nextFloat() > (0.70f + gd * 0.25f)) continue;   // occasional held bar
            // step by a weighted pick around the tonic family
            prevDeg = kDegPool[rng.nextInt (6)] + (rng.nextFloat() < 0.18f ? slen : 0);
            voiceSeq[0][s].store (degNote (prevDeg));
            if (lastOnset >= 0) voiceLen[0][lastOnset].store (juce::jmax (1, s - lastOnset));
            lastOnset = s;
        }
        if (lastOnset < 0) { voiceSeq[0][0].store (degNote (0)); lastOnset = 0; }
        voiceLen[0][lastOnset].store (juce::jmax (1, vlen - lastOnset));
        applyNotesDensity (0);
        return;
    }

    // ---- BASS: the bass is generated ENTIRELY from the bass-corpus Markov (BassMarkov.h / BassDb.h).
    //      The corpus is normalized to C; we add the song key and snap to the scale, so it plays a NEW
    //      line in the corpus's style (never a stored phrase). Slides/accents come from the TB pass. ----
    if (gv == 1)
    {
        const int base = gbase[1] + key;
        const auto line = dlbassmarkov::generate (rng, vlen);
        for (const auto& nn : line)
        {
            if (nn.step < 0 || nn.step >= vlen) continue;
            voiceSeq[1][nn.step].store (juce::jlimit (0, 127, lockToScale (base + nn.offset)));
            voiceLen[1][nn.step].store (juce::jlimit (1, vlen, nn.dur));
            voiceAcc[1][nn.step].store (nn.accent);        // accents come from the corpus gesture, not a re-roll
        }
        // fall through to the TB slide pass below (slides only; accents already set)
    }
    // ---- ACID (Max 303 engine): busy 16th line, mostly the root with sudden octave jumps and a few
    //      scale tones, random ACCENTS, and SLIDES (a tied note into the next step), plus rests. ----
    else if (useAcid && (gv == 2 || gv == 3))
    {
        // ---- ACID MELODY (voice 2 or melody 2): keep the UPLOADED melody audible, then apply the
        //      TB-303 acid rules on top. Start from the melody-corpus line (its contour/phrases), then:
        //      bounce ~30% of notes an octave (keeps the pitch class, so you still hear the tune), dodge
        //      the bar downbeat ~half the time, and fill the gaps with syncopated pedal-root pulses to a
        //      busy 16th density. Accents cluster and favour the high notes. ----
        const int base = gbase[gv] + key;
        for (int s = 0; s < vlen; ++s) { voiceSeq[gv][s].store (-1); voiceLen[gv][s].store (1); voiceAcc[gv][s].store (0); }
        const auto line = dlmelodymarkov::generate (rng, vlen);
        for (const auto& nn : line)
            if (nn.step >= 0 && nn.step < vlen) voiceSeq[gv][nn.step].store (juce::jlimit (0, 127, lockToScale (base + nn.offset)));
        // octave bounce on the melody notes (pitch class kept -> melody stays recognisable)
        for (int s = 0; s < vlen; ++s)
        { const int n = voiceSeq[gv][s].load(); if (n >= 0 && rng.nextFloat() < 0.30f) voiceSeq[gv][s].store (juce::jlimit (0, 127, n + (rng.nextFloat() < 0.70f ? 12 : -12))); }
        // dodge step 1: let the kick punch through, enter on step 2/3
        if (rng.nextFloat() < 0.5f) voiceSeq[gv][0].store (-1);
        // syncopated fills -> high, hypnotic 16th density, weighted off the beat. A fill is either a
        // pedal-root pulse (the acid anchor) or an octave echo of the nearest melody note (keeps that
        // note's pitch class, so the tune still drives the line).
        int lastN = base;
        for (int s = 0; s < vlen; ++s)
        {
            const int cur = voiceSeq[gv][s].load();
            if (cur >= 0) { lastN = cur; continue; }
            const float pfill = ((s % 4) == 0) ? 0.22f : 0.52f;          // more fills on the 'e' and 'a'
            if (rng.nextFloat() < pfill)
            {
                const float u = rng.nextFloat();
                const int add = (u < 0.45f) ? base                               // pedal root
                              : (u < 0.78f) ? lastN + (rng.nextBool() ? 12 : -12) // octave echo of the melody
                              :               base + 12;                          // octave-up root stab
                voiceSeq[gv][s].store (juce::jlimit (0, 127, lockToScale (add)));
            }
        }
        // accents: cluster (charge the filter) and bark at the top of the phrase
        bool prevAcc = false;
        for (int s = 0; s < vlen; ++s)
        { const int n = voiceSeq[gv][s].load(); if (n < 0) { prevAcc = false; continue; }
          const float pa = 0.18f + (prevAcc ? 0.42f : 0.0f) + ((n >= base + 10) ? 0.25f : 0.0f);
          const bool acc = rng.nextFloat() < pa; voiceAcc[gv][s].store (acc ? 1 : 0); prevAcc = acc; }
    }
    else if (useAcid)
    {
        const bool bassAcid = false;   // bass no longer reaches this path (handled above)
        // BASS acid: DENSITY (0..1, shown 0..10) sets the EXACT note count per 16-step measure -
        // 0 -> none, 10 -> all 16, 5 -> 8 - spread evenly across the measure (starts on the
        // downbeat). Other acid voices keep the probabilistic DENSITY feel.
        std::vector<char> onMask;
        if (bassAcid)
        {
            onMask.assign ((size_t) vlen, 0);
            for (int m0 = 0; m0 < vlen; m0 += 16)
            {
                const int mlen = juce::jmin (16, vlen - m0);
                const int k    = (int) std::round (gd * mlen);            // notes this measure
                for (int j = 0; j < k; ++j)
                {
                    const int step = m0 + (int) ((long long) j * mlen / k);   // even spread
                    if (step < vlen) onMask[(size_t) step] = 1;
                }
            }
        }
        const float onP = 0.52f + gd * 0.42f;
        int prevDeg = 0;
        for (int s = 0; s < vlen; ++s)
        {
            const bool downbeat = (s % 4) == 0;
            if (bassAcid) { if (! onMask[(size_t) s]) continue; }         // density mask decides onsets
            else if (rng.nextFloat() > onP + (downbeat ? 0.15f : 0.0f)) continue;   // rest
            const float r = rng.nextFloat();
            int deg;
            if      (r < 0.50f) deg = 0;                          // root (the acid anchor)
            else if (r < 0.70f) deg = slen;                      // octave up - the classic jump
            else if (r < 0.80f) deg = 4 % juce::jmax (1, slen);  // fifth-ish
            else if (r < 0.88f) deg = (slen >= 7 ? 6 : slen - 1); // leading / b7
            else if (r < 0.94f) deg = 2 % juce::jmax (1, slen);  // third-ish
            else                deg = prevDeg + (rng.nextBool() ? 1 : -1);  // chromatic-ish passing run
            deg = juce::jlimit (-slen, 2 * slen, deg);
            voiceSeq[gv][s].store (degNote (deg));         // slides + accents added by the rbass25 pass below
            prevDeg = deg;
        }
    }

    // ---- NORMAL (melodic engine): a scale random-walk bounded by the NOTES range, stepwise motion
    //      with the odd leap, longer notes and sparse accents - a musical line, not a squelch. ----
    // ---- MELODY (voice 2 and MELODY 2 / voice 3): synthesise from the melody-corpus phrase mosaic
    //      (MelodyMarkov.h) - pitch from 3 random corpus melodies, rhythm from the whole corpus. Corpus
    //      is in C -> add key + snap to scale. Each keeps its own register (gbase[gv]). ----
    else if (gv == 2 || gv == 3)
    {
        const int base = gbase[gv] + key;
        // NORMAL: the rhythm is the EXACT onset pattern of ONE randomly picked corpus melody (fresh each
        // generation); pitches are the usual mosaic. DENSITY OFF keeps the whole rhythm (traceable to that
        // one melody); DENSITY ON then pares notes away (sourced from one melody, but no longer recognisable).
        int src = -1;
        const auto line = dlmelodymarkov::generateOneRhythm (rng, vlen, src);
        uiLastMelodySrc.store (src);
        for (const auto& nn : line)
        {
            if (nn.step < 0 || nn.step >= vlen) continue;
            voiceSeq[gv][nn.step].store (juce::jlimit (0, 127, lockToScale (base + nn.offset)));
            voiceLen[gv][nn.step].store (juce::jlimit (1, vlen, nn.dur));
            voiceAcc[gv][nn.step].store (nn.accent);
        }
    }
    else
    {
        const int   range = juce::jlimit (1, 2 * slen, span);     // NOTES = how many scale steps wide
        const float onP   = 0.34f + gd * 0.5f;
        int deg = 0;
        for (int s = 0; s < vlen; ++s)
        {
            const bool downbeat = (s % 4) == 0;
            if (rng.nextFloat() > onP + (downbeat ? 0.15f : 0.0f)) continue;   // rest
            const float r = rng.nextFloat();
            int mv;
            if      (r < 0.26f) mv =  1;
            else if (r < 0.52f) mv = -1;
            else if (r < 0.66f) mv =  2;
            else if (r < 0.80f) mv = -2;
            else if (r < 0.88f) mv =  3;
            else if (r < 0.96f) mv = -3;
            else                mv =  0;
            deg = juce::jlimit (0, range, deg + mv);
            voiceSeq[gv][s].store (degNote (deg));         // slides + accents added by the rbass25 pass below
        }
    }

    applyNotesDensity (gv);   // NOTES palette + DENSITY thinning for every melodic voice

    if (gv == 1) bassFollowMelody();   // melody-first: the bass follows the melody (no-op if no melody)

    // ---- rbass25 / tbgen (Max port): the SLIDE / ACCENT pass. First clamp every note's length to its
    //      gap to the next note (no stray overlaps), then make EXACTLY ~25% of the notes slides (length
    //      = gap+1, only where the gap is short) and ~25% accents (weighted toward downbeats). Runs only
    //      when tbPass is set - a plain MELODY line stays clean (no overlaps, no accents). ----
    if (tbPass)
    {
        std::vector<int> on;
        for (int s = 0; s < vlen; ++s) if (voiceSeq[gv][s].load() >= 0) on.push_back (s);
        const int n = (int) on.size();
        if (n > 0)
        {
            auto gapAt = [&] (int idx)
            { const int s = on[(size_t) idx]; int g = vlen;
              for (int j = 0; j < n; ++j) { const int d = ((on[(size_t) j] - s) % vlen + vlen) % vlen; if (d > 0 && d < g) g = d; }
              return g; };
            for (int idx = 0; idx < n; ++idx)
            { const int g = gapAt (idx); auto& L = voiceLen[gv][on[(size_t) idx]];
              L.store (juce::jmax (1, juce::jmin (L.load(), g))); voiceAcc[gv][on[(size_t) idx]].store (0); }

            // BASS in acid mode has its own ratios by rule: 10% slides, 30% accents. Other TB
            // voices (MELODY / MEL 2 in TB mode) keep the ~25% / ~25% feel.
            const bool  bassAcid = (gv == 1);   // bass (Markov-generated) always gets the 10% slide / 30% accent feel
            const bool  melTb    = (gv == 2 || gv == 3);   // melody + melody 2 tbPass: 10% slides, keep placed accents
            const int   qSlide = (int) std::round (n * ((bassAcid || melTb) ? 0.10 : 0.25));
            // bass accents are set by the Markov (locked to the gesture); melody TB adds none; others 25%
            const int   qAcc   = (int) std::round (n * ((melTb || bassAcid) ? 0.0 : 0.25));
            // SLIDES: only notes whose gap to the next is short (< 8 steps); shuffle, take qSlide
            std::vector<int> cand;
            for (int idx = 0; idx < n; ++idx) if (gapAt (idx) < 8) cand.push_back (idx);
            for (int i = (int) cand.size() - 1; i > 0; --i) std::swap (cand[(size_t) i], cand[(size_t) rng.nextInt (i + 1)]);
            for (int k = 0; k < (int) cand.size() && k < qSlide; ++k)
                voiceLen[gv][on[(size_t) cand[(size_t) k]]].store (gapAt (cand[(size_t) k]) + 1);   // overlap -> slide
            // ACCENTS: weight = downbeat bonus + random; take the top qAcc
            std::vector<std::pair<float,int>> wk;
            for (int idx = 0; idx < n; ++idx)
                wk.push_back ({ 0.5f * ((on[(size_t) idx] % 4) == 0 ? 1.0f : 0.0f) + rng.nextFloat(), idx });
            std::sort (wk.begin(), wk.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
            for (int k = 0; k < qAcc && k < n; ++k) voiceAcc[gv][on[(size_t) wk[(size_t) k].second]].store (1);
        }
    }

    // ---- 2-OCTAVE SPAN CAP: no generated melodic line may span more than 24 semitones, under ANY
    //      combination of settings (ACID, DENSITY, NOTES, octave-bounce, fills). Any note that lands
    //      outside the window is transposed by whole octaves back inside it - the octave shift keeps
    //      the note's pitch class, so it stays in key/scale and the tune reads the same, just tighter.
    //      Window is anchored at the lowest generated note; chords (gv 0) are exempt (triads, not a line).
    if (gv != 0)
    {
        int lo = 128;
        for (int s = 0; s < vlen; ++s) { const int n = voiceSeq[gv][s].load(); if (n >= 0) lo = juce::jmin (lo, n); }
        if (lo <= 127)
        {
            const int hi = lo + 24;                               // ceiling = 2 octaves above the floor
            for (int s = 0; s < vlen; ++s)
            {
                int n = voiceSeq[gv][s].load(); if (n < 0) continue;
                while (n > hi) n -= 12;                            // fold high outliers down an octave at a time
                voiceSeq[gv][s].store (juce::jlimit (0, 127, n));
            }
        }
    }
}

// Max lk(): snap a note to the nearest tone of the master key + scale, when LOCK is on.
// Detect the most likely key + scale from the notes entered across the melodic voices,
// so the readout shows it and GENERATE / lock follow what the user played (Max-style).
void DigilordAudioProcessor::updateKeyDetection()
{
    int cnt[12] = { 0 };                           // how often each pitch class is played (tonic emphasis)
    int firstPC = -1, firstStep = 1 << 30;         // first note entered  -> likely tonic
    int lastPC  = -1, lastStep  = -1;              // last note entered   -> scales usually resolve to the tonic
    int lowPC   = -1, lowPitch  = 1 << 30;         // lowest note (bass)  -> likely the root
    // The key ALWAYS comes from the MELODY track: you define a melody, and bass / chords / etc. are
    // generated to fit it. Detecting from the melody alone (never the active/viewed voice) means that
    // merely switching INST SEL cannot change the key, and the default chords riff can't pull it around.
    auto gather = [&] (int vLo, int vHi)
    {
        for (int i = 0; i < 12; ++i) cnt[i] = 0;
        firstPC = lastPC = lowPC = -1; firstStep = 1 << 30; lastStep = -1; lowPitch = 1 << 30;
        int d = 0;
        for (int v = vLo; v < vHi; ++v)
            for (int s = 0; s < kRollSteps; ++s)
            { const int n = voiceSeq[v][s].load(); if (n >= 0)
                { const int p = (((n % 12) + 12) % 12); if (cnt[p] == 0) ++d; cnt[p]++;
                  if (s < firstStep) { firstStep = s; firstPC = p; }
                  if (s > lastStep)  { lastStep  = s; lastPC  = p; }
                  if (n < lowPitch)  { lowPitch  = n; lowPC   = p; } } }
        return d;
    };
    constexpr int kMelodyVoice = 2;                              // MELODY track is the key source
    const int distinct = gather (kMelodyVoice, kMelodyVoice + 1);
    if (distinct < 3) { detectedKey = -1; detectedScale = -1; return; }   // no melody yet -> no detection

    // A plain diatonic scale fits ALL of its modes equally (C major = D dorian = A minor...), so the note
    // set alone is ambiguous. Resolve it the way a musician hears it: strongly prefer major / natural
    // minor over the exotic modes, and pick the tonic from the first / last / lowest notes played. Scale
    // membership is scored by PRESENCE (not note count) so a repeated bassline can't skew the scale.
    int bestKey = 0, bestScale = 3, bestScore = -1000000;
    for (int sc = 0; sc < 5; ++sc)
    {
        bool tmpl[12];
        for (int key = 0; key < 12; ++key)
        {
            for (int i = 0; i < 12; ++i) tmpl[i] = false;
            for (int d : kDlScales[sc]) tmpl[(key + d) % 12] = true;
            int score = 0;
            for (int i = 0; i < 12; ++i) if (cnt[i] > 0) score += tmpl[i] ? 2 : -3;   // presence in/out of scale
            if (tmpl[key])          score += 2;                           // tonic belongs to the scale
            if (sc == 3 || sc == 4) score += 3;                           // strongly prefer MAJOR / natural MINOR
            if (key == firstPC)     score += 3;                           // first note  = likely tonic
            if (key == lastPC)      score += 2;                           // last note   = likely tonic
            if (key == lowPC)       score += 2;                           // lowest note = likely root
            if (score > bestScore) { bestScore = score; bestKey = key; bestScale = sc; }
        }
    }
    detectedKey = bestKey; detectedScale = bestScale;
}

int DigilordAudioProcessor::lockToScale (int note) const
{
    if (getParam ("master_lock") < 0.5f || note < 0) return note;
    const int key = effectiveKey();
    const int scl = effectiveScale();
    const auto& c = kDlScales[scl];
    const int f = (((note - key) % 12) + 12) % 12;      // pitch class relative to the key
    int g = 0, h = 99;
    for (int d : c) { const int l = std::abs (d - f); if (l < h || (l == h && d < g)) { h = l; g = d; } }
    return note - f + g;
}

// CHORDS voice: build a diatonic triad (root, 3rd, 5th) plus the octave, on the
// master key + scale. Ports the Max ghost()/chordat() idea of baking a chord from a
// single programmed root note, so placing one note in the roll sounds a full chord.
// Stack a diatonic triad (root, 3rd, 5th + octave) on a single root, every tone kept in key/scale.
std::vector<int> DigilordAudioProcessor::diatonicTriad (int root) const
{
    const int key = effectiveKey();
    const int sc  = effectiveScale();
    const auto& sct = kDlScales[sc];
    const int   len = (int) sct.size();

    // locate the root's scale degree, then stack diatonic thirds off it (1-3-5 + octave)
    const int pc = (((root - key) % 12) + 12) % 12;
    int deg = 0, bestd = 99;
    for (int i = 0; i < len; ++i)
    {
        const int d = std::abs ((sct[i] % 12) - pc);
        if (d < bestd) { bestd = d; deg = i; }
    }
    auto degNote = [&] (int dd)
    {
        int oct = 0; while (dd >= len) { dd -= len; oct += 12; }
        return root + (sct[dd] - sct[deg]) + oct;      // interval above the root
    };
    std::vector<int> out { root, degNote (deg + 2), degNote (deg + 4), root + 12 };
    for (auto& t : out) t = juce::jlimit (0, 127, lockToScale (t));   // keep every tone in key
    return out;
}

std::vector<int> DigilordAudioProcessor::chordTones (int root) const
{
    // Only AUTO (mode 1) stacks a diatonic triad on the single root. FREE (0) and DATABASE (2)
    // return just this note - their extra chord notes live in chordPoly (entered, or from the DB).
    if ((int) std::round (getParam ("chords_auto_chord")) != 1)
        return { juce::jlimit (0, 127, lockToScale (root)) };
    return diatonicTriad (root);
}

// CLEAR (rollclear): empty the viewed voice's line.
void DigilordAudioProcessor::clearRollVoice (int v)
{
    v = juce::jlimit (0, 4, v);
    for (int s = 0; s < kRollSteps; ++s) { voiceSeq[v][s].store (-1); voiceLen[v][s].store (1); voiceAcc[v][s].store (0); }
    if (v == 0) for (int s = 0; s < kRollSteps; ++s) for (int k = 0; k < kChordPoly; ++k) chordPoly[s][k].store (-1);
    if (v == 4) for (int s = 0; s < kRollSteps; ++s) for (int k = 0; k < kChordPoly; ++k) sampleChordPoly[s][k].store (-1);
}

// GENERATE (SMP): scatter random slice divisions across the SMP grid (SMP grid only)
void DigilordAudioProcessor::generateSmpGrid()
{
    const int div = juce::jmax (1, (int) std::round (getParam ("break_divisions")));
    for (int r = 0; r < kSmpSlices; ++r) for (int s = 0; s < kSteps; ++s) smpCell[r][s].store (0);
    for (int s = 0; s < kSteps; ++s)
        if (rng.nextFloat() < 0.5f) smpCell[rng.nextInt (div)][s].store (1);   // scatter one slice per hit
}

// COPY (rollclip): remember the viewed voice exactly as shown.
void DigilordAudioProcessor::copyRollVoice (int v)
{
    v = juce::jlimit (0, 4, v);
    for (int s = 0; s < kRollSteps; ++s) { rollClipSeq[s] = voiceSeq[v][s].load(); rollClipLen[s] = voiceLen[v][s].load(); rollClipAcc[s] = voiceAcc[v][s].load(); }
    rollClipValid = true;
}

// PASTE (rollpaste): write the clipboard into the viewed voice.
void DigilordAudioProcessor::pasteRollVoice (int v)
{
    if (! rollClipValid) return;
    v = juce::jlimit (0, 4, v);
    for (int s = 0; s < kRollSteps; ++s) { voiceSeq[v][s].store (rollClipSeq[s]); voiceLen[v][s].store (juce::jmax (1, rollClipLen[s])); voiceAcc[v][s].store (rollClipAcc[s]); }
}

// Number of Euclidean onsets a DENSITY encoder (0..1) selects: a clean 1..16 across the knob,
// so the encoder reads "1-16 onsets per measure" in EUC mode.
int DigilordAudioProcessor::euclidOnsets (float density01)
{
    return juce::jlimit (1, 16, 1 + (int) std::round (juce::jlimit (0.0f, 1.0f, density01) * 15.0f));
}

// Fill one drum lane with an evenly-distributed Euclidean rhythm over ONE measure (16 steps),
// repeated identically across both measures of the 32-step grid. The encoder picks 1..16 onsets.
void DigilordAudioProcessor::fillEuclidLane (int lane, float density, bool custom)
{
    auto put = [&] (int s, int v) { if (custom) customGrid[lane][s].store (v); else drumGrid[lane][s].store (v); };
    const int d = 16;                                    // always one measure, both measures identical
    const int e = euclidOnsets (density);                // 1..16 onsets
    for (int s = 0; s < kSteps; ++s)
    {
        const int f = ((s % d) + d) % d;
        put (s, ((f * e) % d < e) ? 1 : 0);
    }
}

// NORMAL density fill: place round(density*N) hits by metric priority (downbeats first).
void DigilordAudioProcessor::fillDensityLane (int lane, float density, bool custom)
{
    auto put = [&] (int s, int v) { if (custom) customGrid[lane][s].store (v); else drumGrid[lane][s].store (v); };
    const int n = juce::jlimit (1, kSteps, uiDrumPatLen.load());
    const int k = juce::jlimit (0, n, (int) std::round (juce::jlimit (0.0f, 1.0f, density) * n));
    auto wt = [] (int s) { return (s % 16 == 0) ? 0 : (s % 8 == 0) ? 1 : (s % 4 == 0) ? 2 : (s % 2 == 0) ? 3 : 4; };
    std::array<int, (size_t) kSteps> ord {};
    for (int s = 0; s < n; ++s) ord[(size_t) s] = s;
    std::stable_sort (ord.begin(), ord.begin() + n, [&] (int a, int b) { return wt (a) < wt (b); });
    for (int s = 0; s < kSteps; ++s) put (s, 0);
    for (int i = 0; i < k; ++i) put (ord[(size_t) i], 1);
}

dlsample::Params DigilordAudioProcessor::sampleParams() const
{
    dlsample::Params p;
    p.porta     = getParam ("sample_porta") > 0.5f;
    p.portaTime = getParam ("sample_porta_time");
    p.tune      = getParam ("sample_tune");
    p.fine      = getParam ("sample_fine");
    p.keytrack  = getParam ("sample_keytrack") > 0.5f;
    p.start     = getParam ("sample_start");
    p.end       = getParam ("sample_end");
    p.loopStart = getParam ("sample_loop_start");
    p.loopEnd   = getParam ("sample_loop_end");
    p.loop      = getParam ("sample_loop") > 0.5f;
    p.reverse   = getParam ("sample_reverse") > 0.5f;
    p.gain      = getParam ("sample_gain");
    p.cutoff    = getParam ("sample_cutoff");
    p.reso      = getParam ("sample_reso");
    p.envMod    = getParam ("sample_env_mod");
    p.keyf      = getParam ("sample_keyf");
    p.a = getParam ("sample_a"); p.d = getParam ("sample_d");
    p.s = getParam ("sample_s"); p.r = getParam ("sample_r");
    p.vol       = getParam ("sample_vol");
    p.overdrive = getParam ("sample_overdrive");
    p.pan       = getParam ("sample_pan");
    p.poly      = getParam ("sample_poly") < 0.5f;   // 0 = POLY, 1 = MONO
    p.lfoRate   = 0.1f + getParam ("sample_lfo_rate");
    p.lfoAmt    = getParam ("sample_lfo_amt");
    p.lfoVcf    = getParam ("sample_lfo_vcf");
    p.lfoWave   = (int) std::round (getParam ("sample_lfo_wave"));
    return p;
}

void DigilordAudioProcessor::advanceStep()
{
    step = (step + 1) % juce::jlimit (1, kSteps, uiDrumPatLen.load());
    ++seqAbs;
    seqAbsUi.store (seqAbs);
    triggerStep (step);
}

void DigilordAudioProcessor::serviceAudition()
{
    // Clicking a piano key sets uiAuditionNote to that note (-1 on release). Trigger the ACTIVE
    // voice's synth so the key auditions its actual sound; the note is held (sustained) until release.
    const int an = uiAuditionNote.load();
    if (an == lastAuditionNote) return;
    const int v   = juce::jlimit (0, 4, uiActiveVoice.load());
    const bool m2tb = getParam ("melody_2_engine") > 0.5f;
    auto nOff = [&] (int nn)
    {
        if (nn < 0) return;
        switch (v) { case 0: juno.noteOff (nn); break; case 1: tb303.noteOff (nn); break;
                     case 2: sh101.noteOff (nn); break;
                     case 3: if (m2tb) tb303b.noteOff (nn); else juno2.noteOff (nn); break;
                     case 4: sampler.noteOff (nn); break; }
    };
    auto nOn = [&] (int nn)
    {
        if (nn < 0) return;
        switch (v) { case 0: juno.noteOn (nn); break;
                     case 1: tb303.noteOn (nn, false, false, true, 0.0f); break;   // sustain -> hold while key down
                     case 2: sh101.noteOn (nn, 0.0f); break;                        // gateSamples 0 -> hold
                     case 3: if (m2tb) tb303b.noteOn (nn, false, false, true, 0.0f); else juno2.noteOn (nn); break;
                     case 4: sampler.noteOn (nn, sampleParams()); break; }
    };
    nOff (lastAuditionNote);
    nOn (an);
    lastAuditionNote = an;
}

void DigilordAudioProcessor::triggerStep (int s)
{
    step = s;
    currentStep.store (s);
    // MIDI OUT: mirror the sequencer's notes so Ableton can record each voice on its own channel
    //   ch 1 = DRUMS   ch 2 = CHORDS   ch 3 = BASS   ch 4 = MELODY   ch 5 = MEL 2   ch 6 = SAMPLE
    auto emitMidi = [this] (int chan, int note, bool on, int vel = 100)
    {
        note = juce::jlimit (0, 127, note);
        if (on) drumMidiBuf.addEvent (juce::MidiMessage::noteOn  (chan, note, (juce::uint8) juce::jlimit (1, 127, vel)), curTrigOffset);
        else    drumMidiBuf.addEvent (juce::MidiMessage::noteOff (chan, note), curTrigOffset);
    };
    if ((s % 16) == 0 && getParam ("break_loop_mode") < 0.5f && breakSlicer.hasSample())
        breakSlicer.syncLoopToStart();   // LOOP mode: re-lock the 1-measure loop at EACH measure boundary

    // TRANSPOSE sequencer: walk BAR 1-4 at the SPEED rate, offsetting played notes
    static const char* tbar[4] = { "transpose_bar_1","transpose_bar_2","transpose_bar_3","transpose_bar_4" };
    static const int tdiv[5] = { 2, 4, 8, 16, 32 };   // 1/8, 1/4, 1/2, 1 bar, 2 bars (in 1/16 steps)
    const int tHold = tdiv[juce::jlimit (0, 4, (int) std::round (getParam ("transpose_speed")))];
    const int tIdx  = (int) (((seqAbs / tHold) % 4 + 4) % 4);   // runs continuously, bar 1 lands on the "1"
    const int tOff  = (int) std::round (getParam (tbar[tIdx]));
    uiTransposeIdx.store (tIdx);

    // MASTER KEY transpose: shift the melodic output so the (auto-detected) key moves to the key
    // chosen on the KEY knob. This is a LOCK-only feature: it only makes sense while notes are being
    // snapped to the master key/scale. With LOCK OFF the sequencer plays the written notes LITERALLY -
    // no key-based transpose (otherwise a drifting auto-detected key would silently change the pitch
    // of a pattern whose notes never moved).
    // IMPORTANT: no playhead-time transpose. GENERATE already writes every voice's notes in the
    // effective (master, when locked) key, and lockToScale keeps them in the master scale. The old
    // code transposed the whole sequence by (master_key - live detectedKey); because detectedKey is
    // re-derived from the MELODY every block, regenerating the melody changed it and silently shifted
    // EVERY voice (so the bass drifted key when you regenerated a melody, and each new melody came out
    // in a different key). The notes are already in key, so this stays 0.
    const int keyTrans = 0;

    // every voice plays its OWN line at its OWN length (selectors only change the view)
    static const char* stepsId[5] = { "chords_steps","bass_steps","melody_steps","melody_2_steps","sample_steps" };
    auto rollStepFor = [&] (int v) {
        const int len = juce::jlimit (1, kRollSteps, (int) std::round (getParam (stepsId[v])));
        return (int) (((seqAbs % len) + len) % len);
    };

    // --- CHORDS (voice 0): arpeggiator when held notes exist, else its sequence line ---
    // The chords voice is polyphonic: each programmed root is baked into a diatonic
    // triad (chordTones), and a note sustains for its length (voiceLen) before release.
    const bool arpOn = getParam ("chords_arp") > 0.5f;
    // Track the chord currently programmed in the sequence (triad + any stacked/DB notes), with its
    // hold length. This is both what plays directly (ARP off) and what the ARP arpeggiates (ARP on).
    bool chordJustTriggered = false;
    {
        const int st0  = rollStepFor (0);
        const int root = voiceSeq[0][st0].load();
        if (root >= 0)
        {
            seqChordNotes.clear();
            for (int ct : chordTones (root)) seqChordNotes.push_back (ct);
            for (int k = 0; k < kChordPoly; ++k)
            { const int e = chordPoly[st0][k].load(); if (e >= 0) seqChordNotes.push_back (lockToScale (e)); }
            seqHoldV[0] = juce::jmax (1, voiceLen[0][st0].load());
            chordJustTriggered = true;
        }
        else if (! seqChordNotes.empty() && --seqHoldV[0] <= 0)
            seqChordNotes.clear();                       // the chord's hold ended
    }

    if (arpOn)
    {
        // ARP on: don't sustain the chord as a block - arpeggiate it one note at a time.
        for (int h : seqChord0) juno.noteOff (h); seqChord0.clear();
        // source notes: live held MIDI takes priority, otherwise the sequenced chord
        const std::vector<int>& src = ! arpHeld.empty() ? arpHeld : seqChordNotes;
        if (src.empty())
        { for (int h : arpSounding) juno.noteOff (h); arpSounding.clear(); arpLastNote = -1; arpStepAccum = 0.0; }
        else
        {
            // rate as a number of 16th-steps (slow -> fast): 1/2, 1/4, 1/4T, 1/8, 1/8T, 1/16
            static const double rateSteps[6] = { 8.0, 4.0, 8.0 / 3.0, 2.0, 4.0 / 3.0, 1.0 };
            const int ri = juce::jlimit (0, 5, (int) std::round (getParam ("arp_rate")));
            const double rs = rateSteps[ri];
            // Anchor the arp to the MEASURE grid via the absolute step counter: it fires on steps 0, rs,
            // 2*rs ... so at 1/4 it lands on the 1st, 5th, 9th, 13th notes - not the end of each window.
            const bool boundary = ((long long) std::floor ((double) seqAbs / rs)
                                 != (long long) std::floor (((double) seqAbs - 1.0) / rs));
            // Restart the note sequence on the chord hit so the lowest note (UP) lands on the chord.
            if (chordJustTriggered) arpIndex = 0;
            if (boundary || chordJustTriggered)
            {
                for (int h : arpSounding) { juno.noteOff (h); emitMidi (2, h, false); }   // release the previous arp note(s)
                arpSounding.clear();

                std::vector<int> seq = src; std::sort (seq.begin(), seq.end());
                const int pat = (int) std::round (getParam ("chords_arp_pattern"));
                if (pat == 1) std::reverse (seq.begin(), seq.end());             // DOWN
                else if (pat == 2) { auto up = seq; for (int k = (int) seq.size() - 2; k > 0; --k) up.push_back (seq[k]); seq = up; } // UP/DN

                if (pat == 4)                                                    // CHORD: strike all notes together
                    for (int h : seq) { const int n = lockToScale (h) + tOff + keyTrans; juno.noteOn (n); emitMidi (2, n, true); arpSounding.push_back (n); }
                else
                {
                    const int sz = (int) seq.size();
                    const int pick = (pat == 3) ? rng.nextInt (sz)               // RANDOM
                                                : (arpIndex % sz);               // UP / DOWN / UP-DN
                    const int n = lockToScale (seq[pick]) + tOff + keyTrans;
                    juno.noteOn (n); emitMidi (2, n, true); arpSounding.push_back (n); arpLastNote = n; ++arpIndex;
                }
            }
        }
    }
    else
    {
        // ARP off: play the chord as a sustained block (release any lingering arp notes first)
        if (! arpSounding.empty()) { for (int h : arpSounding) { juno.noteOff (h); emitMidi (2, h, false); } arpSounding.clear(); arpLastNote = -1; arpStepAccum = 0.0; }
        if (chordJustTriggered)
        {
            for (int h : seqChord0) { juno.noteOff (h); emitMidi (2, h, false); } seqChord0.clear();
            for (int ctn : seqChordNotes) { const int n = ctn + tOff + keyTrans; juno.noteOn (n); emitMidi (2, n, true); seqChord0.push_back (n); }
        }
        else if (seqChordNotes.empty() && ! seqChord0.empty())
        { for (int h : seqChord0) { juno.noteOff (h); emitMidi (2, h, false); } seqChord0.clear(); }
    }
    // --- BASS / MELODY / MELODY2 / SAMPLE (voices 1..4): each plays its own line,
    //     holding a note for its length before release (long notes drawn in the roll) ---
    auto playVoice = [&] (int v, auto onFn, auto offFn, int extra = 0, bool noSlide = false)
    {
        const int st  = rollStepFor (v);
        const int raw = voiceSeq[v][st].load();
        if (raw >= 0)
        {
            // melodic voices snap to key FIRST, then the TRANSPOSE adds a raw chromatic
            // semitone shift on top (so a +5 transpose really moves up 5, not snapped away);
            // `extra` is a per-voice chromatic offset (MELODY transpose + octave jump)
            const int nn = ((v == 4) ? (raw + tOff) : (lockToScale (raw) + tOff + keyTrans)) + extra;
            // SLIDE: an earlier note whose length reaches over this step overlaps it -> legato glide.
            // Hold the previous note open (no noteOff) so the slide is heard (like the Max roll).
            bool slide = false;
            for (int k = st - 1; k >= juce::jmax (0, st - kRollSteps); --k)
                if (voiceSeq[v][k].load() >= 0) { slide = (voiceLen[v][k].load() > (st - k)); break; }
            // SH mode (monophonic, no auto-slide): a DIFFERENT overlapping note must RETRIGGER the
            // envelope, so drop the legato and close the old gate first. A same-pitch overlap still ties.
            if (noSlide && nn != seqNoteV[v]) slide = false;
            if (! slide && seqNoteV[v] >= 0) offFn (seqNoteV[v]);
            const bool accent = voiceAcc[v][st].load() > 0;   // per-step accent (second click on the grid)
            if (seqNoteV[v] >= 0) emitMidi (v + 2, seqNoteV[v], false);   // MIDI: close the previous note (clean monophonic record)
            onFn (nn, slide, accent); seqNoteV[v] = nn;
            emitMidi (v + 2, nn, true, accent ? 115 : 92);
            seqHoldV[v] = juce::jmax (1, voiceLen[v][st].load());
        }
        else if (seqNoteV[v] >= 0 && --seqHoldV[v] <= 0)
        {
            offFn (seqNoteV[v]); emitMidi (v + 2, seqNoteV[v], false); seqNoteV[v] = -1;
        }
    };
    // BASS: periodic OCT JUMP (+1/+2 oct every N triggers) + SUSTAIN steps (hold until next note)
    int  bassExtra = 0; bool bassSustain = false;
    {
        const int boj      = (int) std::round (getParam ("bass_oct_jump"));                      // 0 off, 1, 2
        const int bojEvery = juce::jmax (1, (int) std::round (getParam ("bass_oct_jump_every")));
        const int bsEvery  = juce::jmax (1, (int) std::round (getParam ("bass_sustain_every")));
        const bool bsOn    = getParam ("bass_sustain") > 0.5f;
        if (voiceSeq[1][rollStepFor (1)].load() >= 0)                                            // a bass note triggers this step
        {
            ++bassOctCount;
            if (boj > 0 && (bassOctCount % bojEvery) == 0) bassExtra += 12 * boj;
            if (bsOn        && (bassOctCount % bsEvery)  == 0) bassSustain = true;
        }
    }
    playVoice (1, [&] (int n, bool slide, bool accent)
    {
        // 303 note gate. A note holds the gate for its DRAWN length and closes 50% into its final
        // step (so a 1-step note = a 32nd-note gate, a 4-step note sustains ~3.5 steps), tempo-scaled.
        // A note that is slid/tied FROM (its length overlaps the NEXT note) or a SUSTAIN step holds
        // the gate open with no auto-close (legato), so the next note glides out of it.
        const int st  = rollStepFor (1);
        const int len = juce::jmax (1, voiceLen[1][st].load());
        int d = 1; for (; st + d < kRollSteps; ++d) if (voiceSeq[1][st + d].load() >= 0) break;
        const bool slidFrom = (st + d < kRollSteps) && (len > d);     // length overlaps the next note -> tie/slide
        const float gateSamples = (slidFrom || bassSustain) ? 0.0f : ((float) len - 0.5f) * (float) stepSamples;
        tb303.noteOn (n, accent, slide, bassSustain, gateSamples);
    }, [&] (int n) { tb303.noteOff (n); }, bassExtra);
    // MELODY: fixed TRANSPOSE (-12/0/+12) + periodic OCT JUMP (randomly +/-1 or +/-2 oct every N)
    int melExtra = ((int) std::round (getParam ("melody_transpose")) - 1) * 12;
    {
        const int moj = (int) std::round (getParam ("melody_oct_jump"));          // 0 off, 1 (+/-1), 2 (+/-2)
        const int every = juce::jmax (1, (int) std::round (getParam ("melody_oct_jump_every")));
        if (voiceSeq[2][rollStepFor (2)].load() >= 0)                             // a melody note triggers this step
        {
            ++melOctCount;
            if (moj > 0 && (melOctCount % every) == 0)
                melExtra += 12 * moj * (rng.nextBool() ? 1 : -1);                 // random jump up OR down
        }
    }
    // MELODY is an SH-101 synth: in SH mode (TB MODE off) it never auto-slides - different overlapping
    // notes retrigger. (TB MODE affects GENERATE only, so leave legato available when it is on.)
    const bool melTbMode  = getParam ("melody_tb_mode") > 0.5f;
    const bool melNoSlide = ! melTbMode;   // SH mode: overlaps retrigger; TB mode: overlaps slide (legato)
    playVoice (2, [&] (int n, bool, bool)
    {
        if (melTbMode)
        {
            // TB MODE note gate (same as the Bass): hold for the drawn length, release 50% into the
            // final step; a tie/slide (length overlaps the next note) holds open so the next note glides.
            const int st  = rollStepFor (2);
            const int len = juce::jmax (1, voiceLen[2][st].load());
            int d = 1; for (; st + d < kRollSteps; ++d) if (voiceSeq[2][st + d].load() >= 0) break;
            const bool slidFrom = (st + d < kRollSteps) && (len > d);
            const float gateSamples = slidFrom ? 0.0f : ((float) len - 0.5f) * (float) stepSamples;
            sh101.noteOn (n, gateSamples);
        }
        else sh101.noteOn (n);
    }, [&] (int n) { sh101.noteOff (n); }, melExtra, melNoSlide);
    const bool m2tb = getParam ("melody_2_engine") > 0.5f;   // Melody 2: TB-303 (1) vs SH-101 (0)
    // Melody 2 on the SH engine (TB MODE off) is monophonic + no auto-slide, exactly like MELODY.
    const bool mel2NoSlide = ! m2tb && getParam ("melody_2_tb_mode") < 0.5f;
    playVoice (3, [&] (int n, bool slide, bool accent) { if (m2tb) tb303b.noteOn (n, accent, slide, false); else juno2.noteOn (n); },
                  [&] (int n) { if (m2tb) tb303b.noteOff (n); else juno2.noteOff (n); }, 0, mel2NoSlide);
    // SAMPLE voice (4): FREE = single note (normal path); AUTO/DB = play a chord from each root, held
    // for the note's length. Uses its OWN sample_auto_chord mode, never the chord synth's.
    const int sacMode = (int) std::round (getParam ("sample_auto_chord"));
    if (sacMode == 0)
    {
        if (! seqSampleChord.empty()) { for (int h : seqSampleChord) sampler.noteOff (h); seqSampleChord.clear(); }   // leaving chord mode
        playVoice (4, [&] (int n, bool, bool) { sampler.noteOn (n, sampleParams()); }, [&] (int n) { sampler.noteOff (n); }, 0, true);
    }
    else
    {
        if (seqNoteV[4] >= 0) { sampler.noteOff (seqNoteV[4]); seqNoteV[4] = -1; }   // release any FREE-mode note
        const int st4  = rollStepFor (4);
        const int root = voiceSeq[4][st4].load();
        if (root >= 0)
        {
            std::vector<int> notes;
            if (sacMode == 1)                                   // AUTO: diatonic triad on the scale-locked root
                notes = diatonicTriad (lockToScale (root));
            else                                                // DB: root + generated/stacked extra notes
            { notes.push_back (juce::jlimit (0, 127, lockToScale (root)));
              for (int k = 0; k < kChordPoly; ++k) { const int e = sampleChordPoly[st4][k].load(); if (e >= 0) notes.push_back (juce::jlimit (0, 127, lockToScale (e))); } }
            for (int h : seqSampleChord) sampler.noteOff (h); seqSampleChord.clear();
            for (int nn : notes) { const int p = juce::jlimit (0, 127, nn + tOff); sampler.noteOn (p, sampleParams()); seqSampleChord.push_back (p); }
            seqHoldV[4] = juce::jmax (1, voiceLen[4][st4].load());
        }
        else if (! seqSampleChord.empty() && --seqHoldV[4] <= 0)
        { for (int h : seqSampleChord) sampler.noteOff (h); seqSampleChord.clear(); }
    }

    // all 8 drum lanes: 0 Kick 1 Snare 2 MidTom 3 Rim 4 Clap 5 C.Hat 6 O.Hat 7 Cowbell
    static const char* laneOn[8]  = { "kick_on","snare_on","midtom_on","rim_on","clap_on","chat_on","ohat_on","cowbell_on" };
    static const char* laneLen[8] = { "kick_length","snare_length","midtom_length","rim_length",
                                      "clap_length","chat_length","ohat_length","cowbell_length" };
    const float accent = getParam ("drum_accent") * 0.1f;               // ACCENT 0..10 -> 0..1
    // Max accent model: v = BASEVEL + ACC*(SCHEME[beat]-BASEVEL). At accent 0 every
    // hit is BASEVEL (100); at accent 1 the four 16ths of a beat are 127/100/75/50 —
    // so HIT 1 rises 100->127 as the dial goes up (it was previously pinned at full).
    static const float scheme[4] = { 127.0f, 100.0f, 75.0f, 50.0f };
    const float baseVel = 100.0f;
    static const int   gmNote[8] = { 36, 38, 45, 37, 39, 42, 46, 56 };  // GM drum notes
    const bool midiOut = getParam ("drums_midi_out") > 0.5f;
    const int patLen = juce::jlimit (1, kSteps, uiDrumPatLen.load());    // global grid length (handle)
    for (int lane = 0; lane < 8; ++lane)
    {
        // POLYMETER: each lane loops over its own length, bounded by the grid length
        const int len = juce::jmin (patLen, juce::jlimit (1, kSteps, (int) std::round (getParam (laneLen[lane]))));
        const int ls  = (int) (((seqAbs % len) + len) % len);
        const bool laneEnabled = getParam (laneOn[lane]) >= 0.5f;
        // ACCENT: flat BASEVEL at 0 -> 127/100/75/50 across the beat at full accent
        const float v   = baseVel + accent * (scheme[ls % 4] - baseVel);
        const float vel = juce::jlimit (0.0f, 1.0f, v / 127.0f);
        // CUSTOM-KIT layer (purple): independent triggers that play the dropped sample ON TOP of the
        // built-in grid - both sounds play. Fires from its OWN grid with its OWN length + accent.
        if (laneEnabled && uiCustomKit.load())
        {
            static const char* custLen[8] = { "kick_cust_length","snare_cust_length","midtom_cust_length","rim_cust_length",
                                              "clap_cust_length","chat_cust_length","ohat_cust_length","cowbell_cust_length" };
            const int   clen = juce::jmin (patLen, juce::jlimit (1, kSteps, (int) std::round (getParam (custLen[lane]))));
            const int   cls  = (int) (((seqAbs % clen) + clen) % clen);
            const float cacc = getParam ("drum_cust_accent") * 0.1f;
            const float cv   = baseVel + cacc * (scheme[cls % 4] - baseVel);
            if (customGrid[lane][cls].load())
                triggerCustom (lane, juce::jlimit (0.0f, 1.0f, cv / 127.0f));
        }
        if (! drumGrid[lane][ls].load()) continue;
        if (! laneEnabled) continue;
        triggerDrum (lane, vel);
        // RATCHET: a step dragged right fires N even sub-hits across the step (triplet = 3)
        {
            const int rN = juce::jlimit (1, 8, drumRatchet[lane][ls].load());
            auto& dv = drums[lane];
            if (rN > 1 && curStepSamples > 1.0)
            {
                dv.ratchetGap   = curStepSamples / (double) rN;   // even sub-division of the step
                dv.ratchetLeft  = rN - 1;                         // hit 1 already fired above
                dv.ratchetTimer = dv.ratchetGap;
                dv.ratchetVel   = vel;                            // equal-velocity sub-hits
            }
            else { dv.ratchetLeft = 0; }
        }
        if (midiOut)
        {
            const int v127 = juce::jlimit (1, 127, (int) std::round (vel * 127.0f));
            drumMidiBuf.addEvent (juce::MidiMessage::noteOn  (1, gmNote[lane], (juce::uint8) v127), curTrigOffset);   // ch 1 = DRUMS
            drumMidiBuf.addEvent (juce::MidiMessage::noteOff (1, gmNote[lane]), curTrigOffset + 24);
        }
        if (lane == 0)                               // the KICK STEP TRIGGER fires the sidechain (not the
        {                                            // kick audio); muting the kick on the mixer defeats it
            static const char* scMix[14] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell",
                                             "break","bass","chords","melody","melody_2","sample" };
            bool anySolo = false;
            for (auto* b : scMix) if (getParam ((juce::String ("mixer_") + b + "_solo").toRawUTF8()) > 0.5f) { anySolo = true; break; }
            const bool kickAudible = getParam ("drums_mute") < 0.5f
                                   && getParam ("mixer_kick_mute") < 0.5f
                                   && getParam ("mixer_kick_volume") > 0.001f
                                   && (! anySolo || getParam ("mixer_kick_solo") > 0.5f);
            if (kickAudible)
            {
                scEnv = 1.0f;                                              // attack: immediate to the full duck / HOLD level
                const float hold01 = juce::jlimit (0.0f, 1.0f, getParam ("sidechain_hold") * 0.1f);
                scHoldCtr = (int) (hold01 * 0.8f * (float) sampleRate);    // HOLD: 0..10 -> 0..800 ms at full duck
            }
        }
    }
    // SMP / BREAK: play every slice triggered at this step (polyphonic drum grid).
    if (breakSlicer.hasSample() && getParam ("break_loop_mode") >= 0.5f)   // SEQ mode
    {
        const int div = juce::jmax (1, (int) std::round (getParam ("break_divisions")));
        const bool  rnd = getParam ("break_random") > 0.5f;
        const bool  rev = getParam ("break_reverse") > 0.5f;
        const float rp  = getParam ("break_random_pitch");
        for (int r = 0; r < div && r < kSmpSlices; ++r)
            if (smpCell[r][s].load())
            {
                const int   sl  = rnd ? rng.nextInt (div) : r;                        // RANDOM: random division per hit
                // only the RANDOM-pitch variation vari-speeds here; the main break_pitch encoder is
                // a time-preserving shift applied to the summed output, so slices stay measure-locked
                const float pit = (rp > 0.001f ? std::pow (2.0f, (rng.nextFloat() * 2.0f - 1.0f) * rp / 12.0f) : 1.0f);
                breakSlicer.playSlice (sl, div, pit, rev, 1.0f, smpMeasureSamples);
                // BOUNCE: schedule a decelerating retrigger series for this slice (like the drum lanes)
                auto& b = smpBounce[r];
                if (getParam ("break_bounce") > 0.5f)
                {
                    const double q = curStepSamples * 4.0;                     // samples per beat
                    b.count = computeBounceGaps (q, getParam ("break_bounce_time"),
                                                 getParam ("break_bounce_sync") > 0.5f,
                                                 getParam ("break_bounce_rev")  > 0.5f, b.gaps);
                    b.idx = 0; b.timer = b.count > 0 ? b.gaps[0] : 0.0;
                    b.slice = sl; b.div = div; b.pit = pit; b.rev = rev; b.gain = 0.82f;
                }
                else b.count = 0;
            }
    }

    // LOOP mode + RANDOM: play the slices in a RANDOM order - trigger a random slice at each
    // slice boundary (every 16/div steps), warped to the grid like the straight loop.
    if (breakSlicer.hasSample() && getParam ("break_loop_mode") < 0.5f && getParam ("break_random") > 0.5f)
    {
        const int div  = juce::jmax (1, (int) std::round (getParam ("break_divisions")));
        const int every = juce::jmax (1, 16 / div);
        if ((s % every) == 0)
        {
            const bool rev = getParam ("break_reverse") > 0.5f;
            breakSlicer.playSlice (rng.nextInt (div), div, 1.0f, rev, 1.0f, smpMeasureSamples);
        }
    }
}

//==============================================================================
void DigilordAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                           juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();
    drumMidiBuf.clear();                               // collects this block's drum MIDI
    updateKeyDetection();                              // refresh detected key/scale from the entered notes

    // advance each voice's FM-mod LFO phase (free-running; sampled at trigger time by triggerDrum)
    {
        static const char* lfpfx[8] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell" };
        const double dt = (double) numSamples / juce::jmax (1.0, sampleRate);
        const float bpm = juce::jlimit (20.0f, 300.0f, uiTempo.load() > 1.0f ? uiTempo.load() : 120.0f);
        for (int v = 0; v < 8; ++v)
        {
            const juce::String base (lfpfx[v]);
            float rate;                                               // LFO rate in Hz
            if (getParam ((base + "_mod_sync").toRawUTF8()) > 0.5f)
            {
                // SYNC: the knob position picks a clock division; the LFO cycles once per division, tempo-locked
                static const float beats[6] = { 4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 0.125f };   // 1/1 1/2 1/4 1/8 1/16 1/32
                const float raw  = getParam ((base + "_mod_rate").toRawUTF8());
                const float norm = (raw - 0.05f) / (20.0f - 0.05f);
                const int   idx  = juce::jlimit (0, 5, (int) std::round (norm * 5.0f));
                rate = (bpm / 60.0f) / beats[idx];
            }
            else
            {
                rate = juce::jlimit (1.0f, 20.0f, std::round (getParam ((base + "_mod_rate").toRawUTF8())));   // Hz, no decimal
            }
            drumLfoPhase[v] += (float) (rate * dt);
            drumLfoPhase[v] -= std::floor (drumLfoPhase[v]);
        }
    }

    // --- load the SAMPLE voice's sample if the UI changed it ---
    {
        const juce::String rp = getRollSample();
        if (rp != loadedRollSample)
        {
            loadedRollSample = rp;
            if (rp.isNotEmpty()) sampler.loadFile (juce::File (rp));
            const int N = sampler.numSamples();
            const float* d = sampler.data();
            if (rp.isNotEmpty() && N > 2 && d != nullptr)
            {
                for (int i = 0; i < kBreakPeaks; ++i)
                {
                    const int a = (int) ((double) i / kBreakPeaks * N), b = (int) ((double) (i + 1) / kBreakPeaks * N);
                    float pk = 0.0f; for (int s = a; s < b && s < N; ++s) pk = juce::jmax (pk, std::abs (d[s]));
                    rollPeaks[i].store (pk);
                }
                rollPeakCount.store (kBreakPeaks);
            }
            else rollPeakCount.store (0);
        }
    }
    // --- load the SMP/BREAK slicer sample if it changed, then cache a peak envelope ---
    {
        const juce::String bp = getBreakSample();
        if (bp != loadedBreakSample)
        {
            loadedBreakSample = bp;
            if (bp.isNotEmpty()) breakSlicer.loadFile (juce::File (bp)); else breakSlicer.clear();
            const int N = breakSlicer.numSamples();
            const float* d = breakSlicer.data();
            if (N > 2 && d != nullptr)
            {
                for (int i = 0; i < kBreakPeaks; ++i)
                {
                    const int a = (int) ((double) i / kBreakPeaks * N), b = (int) ((double) (i + 1) / kBreakPeaks * N);
                    float pk = 0.0f; for (int s = a; s < b && s < N; ++s) pk = juce::jmax (pk, std::abs (d[s]));
                    breakPeaks[i].store (pk);
                }
                breakPeakCount.store (kBreakPeaks);
            }
            else breakPeakCount.store (0);
        }
        // audition a slice on demand (one-shot from the UI pads)
        const int au = uiSmpAudition.exchange (-1);
        if (au >= 0)
            breakSlicer.playSlice (au, juce::jmax (1, (int) std::round (getParam ("break_divisions"))),
                                   getParam ("break_pitch"), getParam ("break_reverse") > 0.5f, 1.0f);
        // LOOP mode loops the whole sample while running; SEQ mode uses the grid
        const bool loopMode = getParam ("break_loop_mode") < 0.5f;   // LOOP mode: continuous loop
        // RANDOM in LOOP mode plays random slices (triggered per step below) instead of a straight loop
        const bool loopRandom = loopMode && getParam ("break_random") > 0.5f;
        if (loopMode && ! loopRandom && running.load()) breakSlicer.startLoop (getParam ("break_pitch"), getParam ("break_reverse") > 0.5f);
        else                                            breakSlicer.stopLoop();
    }
    // (SMP waveform cursor is set from the bar phase below, not the sample read position, so
    //  it sweeps the window once per measure regardless of pitch - like the Max device)
    dlsample::Params smp = sampleParams();

    // --- live MIDI into the selected voice's engine ---
    const int activeVoice = uiActiveVoice.load();
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const bool arpOn = getParam ("chords_arp") > 0.5f;
        if (m.isNoteOn())
        {
            const int nn = m.getNoteNumber();
            if (uiRecord.load() && running.load())        // RECORD: quantize into the viewed voice's line
            {
                static const char* stId[5] = { "chords_steps","bass_steps","melody_steps","melody_2_steps","sample_steps" };
                const int av = juce::jlimit (0, 4, activeVoice);
                const int len = juce::jlimit (1, kRollSteps, (int) std::round (getParam (stId[av])));
                const int rs = (int) (((seqAbs % len) + len) % len);
                const bool freeChords = (av == 0 && getParam ("chords_auto_chord") < 0.5f);
                if (freeChords && voiceSeq[0][rs].load() >= 0 && voiceSeq[0][rs].load() != nn)
                {
                    // CHORDS FREE: the step already has a note -> stack this one as a chord note
                    bool have = false;
                    for (int k = 0; k < kChordPoly; ++k) if (chordPoly[rs][k].load() == nn) { have = true; break; }
                    if (! have) for (int k = 0; k < kChordPoly; ++k) if (chordPoly[rs][k].load() < 0) { chordPoly[rs][k].store (nn); break; }
                }
                else
                {
                    voiceSeq[av][rs].store (nn); voiceLen[av][rs].store (1); voiceAcc[av][rs].store (0);
                    // a new onset truncates any earlier note that was still running into this step, so a
                    // legato-played line records literally (adjacent notes) instead of overlapping -> slide
                    for (int d = 1; d < len; ++d)
                    { const int ps = ((rs - d) % len + len) % len;
                      if (voiceSeq[av][ps].load() >= 0) { if (voiceLen[av][ps].load() > d) voiceLen[av][ps].store (d); break; } }
                    // remember the onset so note-off can write the held length (sustain)
                    recOnsetStep[nn & 127] = rs; recOnsetVoice[nn & 127] = av; recOnsetAbs[nn & 127] = seqAbs;
                }
                uiLastRecNote.store (nn);                           // let the editor scroll it into view
            }
            if (activeVoice == 0 && arpOn) { arpHeld.push_back (nn); continue; }   // captured by the arp
            const int ln = lockToScale (nn);   // live melodic play snaps to key/scale
            const int mTrans = ((int) std::round (getParam ("melody_transpose")) - 1) * 12;   // MELODY TRANSPOSE (+/-1 oct), live too
            switch (activeVoice) { case 0: juno.noteOn (ln); break; case 1: tb303.noteOn (ln); break;
                                   case 2: sh101.noteOn (ln + mTrans); break;
                                   case 3: if (getParam ("melody_2_engine") > 0.5f) tb303b.noteOn (ln); else juno2.noteOn (ln); break;
                                   case 4: sampler.noteOn (nn, smp); break; }
        }
        else if (m.isNoteOff())
        {
            const int nn = m.getNoteNumber();
            // RECORD: close the held note, writing its length (number of steps held) for sustain
            if (recOnsetStep[nn & 127] >= 0)
            {
                static const char* rStId[5] = { "chords_steps","bass_steps","melody_steps","melody_2_steps","sample_steps" };
                const int rv  = juce::jlimit (0, 4, recOnsetVoice[nn & 127]);
                const int vlen = juce::jlimit (1, kRollSteps, (int) std::round (getParam (rStId[rv])));
                const int onset = recOnsetStep[nn & 127];
                int held = juce::jlimit (1, vlen, (int) (seqAbs - recOnsetAbs[nn & 127]) + 1);
                // never let a recorded note overlap the NEXT note on the line - that overlap is what the
                // roll reads as a SLIDE, and holding a note legato shouldn't silently add one. Cap the
                // length at the gap to the next note so a recorded line never auto-slides.
                int gap = vlen;
                for (int d = 1; d <= vlen; ++d) { const int s = (onset + d) % vlen; if (voiceSeq[rv][s].load() >= 0) { gap = d; break; } }
                voiceLen[rv][onset].store (juce::jmax (1, juce::jmin (held, gap)));
                recOnsetStep[nn & 127] = -1;
            }
            if (activeVoice == 0 && arpOn)
            {
                arpHeld.erase (std::remove (arpHeld.begin(), arpHeld.end(), nn), arpHeld.end());
                if (arpHeld.empty()) { for (int h : arpSounding) juno.noteOff (h); arpSounding.clear(); arpLastNote = -1; arpStepAccum = 0.0; }
                continue;
            }
            const int ln = lockToScale (nn);   // match the locked note used on note-on
            const int mTrans = ((int) std::round (getParam ("melody_transpose")) - 1) * 12;   // match the transposed note-on
            switch (activeVoice) { case 0: juno.noteOff (ln); break; case 1: tb303.noteOff (ln); break;
                                   case 2: sh101.noteOff (ln + mTrans); break;
                                   case 3: if (getParam ("melody_2_engine") > 0.5f) tb303b.noteOff (ln); else juno2.noteOff (ln); break;
                                   case 4: sampler.noteOff (nn); break; }
        }
    }

    // --- transport / tempo (tied to the host: follows Ableton's tempo and
    //     play/stop; the RUN button is only an internal clock for standalone) ---
    double tempo = 120.0;
    bool hostPlaying = false, hasHostTransport = false;
    double ppqStart = 0.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            hasHostTransport = true;
            if (auto bpm = pos->getBpm()) tempo = *bpm;
            hostPlaying = pos->getIsPlaying();
            if (auto ppq = pos->getPpqPosition()) ppqStart = *ppq;
        }
    uiTempo.store ((float) tempo);                      // panel readout
    uiHostSync.store (hasHostTransport ? 1 : 0);

    // TEMPO-SYNC the SMP/break LOOP: stretch the sample to span exactly ONE MEASURE at the
    // host tempo, whatever its length (like the Max device). It then loops once per measure,
    // so over the 2-measure drum pattern the break plays through twice, measure-aligned.
    if (getParam ("break_loop_mode") < 0.5f && running.load() && tempo > 1.0)
    {
        const double samplesPerMeasure = getSampleRate() * 60.0 / tempo * 4.0;   // 4 beats = 1 bar
        breakSlicer.syncLoopRate (samplesPerMeasure, 1.0f);   // one play per measure; pitch is a separate time-preserving shift
    }

    // GENERATE button (rising edge) -> build a fresh drum grid + note sequence
    {
        const bool now = getParam ("drums_generate") > 0.5f;
        if (now && ! genPrev) generatePattern();
        genPrev = now;
    }

    // GENERATE on a melodic voice (set by generateNotes on the UI thread) -> stop any hanging notes on
    // that voice BEFORE the fresh line plays, so a sustained/slid note can't stick across the regen.
    for (int v = 0; v < 5; ++v)
        if (uiVoiceKill[v].exchange (false))
        {
            switch (v)
            {
                case 0: juno.allOff(); seqChord0.clear(); seqChordNotes.clear();
                        arpSounding.clear(); arpLastNote = -1; arpStepAccum = 0.0; break;
                case 1: tb303.allOff();  break;
                case 2: sh101.allOff();  break;
                case 3: juno2.allOff(); tb303b.allOff(); break;   // release both Melody 2 engines
                case 4: sampler.allOff(); break;
            }
            seqNoteV[v] = -1; seqHoldV[v] = 0;
        }

    // DENSITY dial fills the SELECTED lane only (per-track, like the Max): EUC -> euclidean,
    // NORMAL -> metric-weighted density. Fills on the density/length change or when EUC is toggled on.
    {
        static const char* eDens[8] = { "kick_density","snare_density","midtom_density","rim_density",
                                        "clap_density","chat_density","ohat_density","cowbell_density" };
        static const char* cDens[8] = { "kick_cust_density","snare_cust_density","midtom_cust_density","rim_cust_density",
                                        "clap_cust_density","chat_cust_density","ohat_cust_density","cowbell_cust_density" };
        const int  al = uiActiveDrum.load();
        const int  eLen = juce::jlimit (1, kSteps, uiDrumPatLen.load());
        if (al >= 0 && al < 8)
        {
            if (uiCustomKit.load())   // CUSTOM mode: DENSITY/EUC generate the CUSTOM (purple) grid, from custom params
            {
                const bool eucOn = getParam ("drums_cust_euclid") > 0.5f;
                const float d = getParam (cDens[al]) * 0.1f;
                const bool eucJustOn = eucOn && ! cEucPrev;
                const bool densChanged = (al == cEucLanePrev) && std::abs (d - cEucDensPrev) > 0.0015f;
                const bool lenChanged  = (al == cEucLanePrev) && (eLen != cEucLenPrev);
                if (eucJustOn || densChanged || lenChanged)
                {
                    if (eucOn) fillEuclidLane (al, d, true);
                    else       fillDensityLane (al, d, true);
                }
                cEucDensPrev = d; cEucLanePrev = al; cEucLenPrev = eLen; cEucPrev = eucOn;
            }
            else
            {
                const bool eucOn = getParam ("drums_euclid") > 0.5f;
                const float d = getParam (eDens[al]) * 0.1f;                       // DENSITY 0..10 -> 0..1
                const bool eucJustOn = eucOn && ! eucPrev;
                const bool densChanged = (al == eucLanePrev) && std::abs (d - eucDensActivePrev) > 0.0015f;
                const bool lenChanged  = (al == eucLanePrev) && (eLen != eucLenPrev);
                if (eucJustOn || densChanged || lenChanged)
                {
                    if (eucOn) fillEuclidLane (al, d);
                    else       fillDensityLane (al, d);
                }
                eucDensActivePrev = d; eucLanePrev = al; eucLenPrev = eLen; eucPrev = eucOn;
            }
        }
    }

    // RUN/PLAY arms the device; the host transport gates it. In a host it runs
    // only when PLAY is lit AND Ableton is playing, and stops when Ableton stops.
    // Standalone (no host transport) runs purely from the RUN button.
    const bool armed = uiRun.load();
    const bool seqRun = hasHostTransport ? (hostPlaying && armed) : armed;
    running.store (seqRun);

    // SONG MODE: restart the arrangement whenever the run mode is (re)engaged, and
    // disarm the engine when it stops so the next start begins at the first block.
    {
        const int rm = uiSongRun.load();
        if (rm != 0 && songRunPrev == 0) { songStarted = false; songBarPrev = -1; }
        if (rm == 0 || ! seqRun)          { songStarted = false; }
        songRunPrev = rm;
    }
    // TIME grid: straight 16ths (4/beat), triplet (6/beat), or half-time (2/beat)
    const int timeMode = (int) std::round (getParam ("time_mode"));
    const double stepsPerBeat = (timeMode == 1) ? 6.0 : (timeMode == 2) ? 2.0 : 4.0;
    stepSamples = sampleRate * 60.0 / juce::jlimit (40.0, 220.0, tempo) / stepsPerBeat;
    smpMeasureSamples = sampleRate * 240.0 / juce::jlimit (40.0, 220.0, tempo);   // 1 bar = 4 beats (SMP grid warp)
    curStepSamples = stepSamples;                     // for bounce sync
    if (! seqRun) lastAbsStep = -1;                  // re-arm host sync on the next play
    const double ppqPerSample = (tempo / 60.0) / sampleRate;   // beats per sample

    if (! seqRun && seqRunPrev)   // the moment the transport / PLAY stops
    {
        // Force EVERY voice fully off - including any note the SUSTAIN feature is holding
        // open (its sequencer note-off already fired, so seqNoteV is -1 and a plain noteOff
        // wouldn't close a sustained gate). allOff() overrides sustain and starts the release.
        // Done only on the stop EDGE so live MIDI play-through still works while stopped.
        juno.allOff();   tb303.allOff();   sh101.allOff();   juno2.allOff();   tb303b.allOff();   sampler.allOff();
        seqChord0.clear(); seqChordNotes.clear();
        arpSounding.clear(); arpLastNote = -1; arpStepAccum = 0.0;
        for (int v = 0; v < 5; ++v) { seqNoteV[v] = -1; seqHoldV[v] = 0; }
    }
    seqRunPrev = seqRun;

    // Melody 2 engine flip (TB<->SH): release notes on BOTH engines so none hang on the old one
    const bool m2eng = getParam ("melody_2_engine") > 0.5f;
    if (m2eng != m2EnginePrev) { juno2.allOff(); tb303b.allOff(); seqNoteV[3] = -1; seqHoldV[3] = 0; }
    m2EnginePrev = m2eng;

    // --- ANALOG: amount dial + a slow shared pitch drift (random walk) applied to all synths.
    // Max: ancents = analog * wander * 45 (shared drift); per-note random is done in each engine.
    const float analogAmt = getParam ("master_analog");
    if (--analogWanderCount <= 0) { analogWanderTarget = analogRng.nextFloat() * 2.0f - 1.0f; analogWanderCount = (int) (getSampleRate() * 0.11); }
    analogWander += (analogWanderTarget - analogWander) * 0.0009f;
    const float analogDriftCents = analogAmt * analogWander * 45.0f;

    // --- CHORDS voice -> Juno engine ---
    dljuno::Params jp;
    jp.analogAmt = analogAmt; jp.analogDrift = analogDriftCents;
    jp.range  = (int) std::round (getParam ("chords_range"));          // DCO RANGE 16'/8'/4'
    jp.glide  = getParam ("chords_portamento");                        // PORTAMENTO time
    jp.porta  = getParam ("chords_porta_on") > 0.5f || getParam ("chords_portamento") > 0.001f;  // PORTA ON, or just turn the knob up
    jp.cutoff = 30.0f + getParam ("chords_vcf_freq") * 12000.0f;
    jp.reso   = getParam ("chords_vcf_res");
    jp.sub    = getParam ("chords_sub");
    jp.saw    = getParam ("chords_saw");                                // DCO SAW level (was ignored)
    jp.pulse  = getParam ("chords_pulse");
    jp.pwm    = getParam ("chords_pwm");
    jp.pwmMode= (int) std::round (getParam ("chords_pwm_mode"));        // 0 LFO, 1 MAN, 2 ENV
    jp.noise  = getParam ("chords_noise");
    jp.autoPan= getParam ("chords_autopan") / 10.0f;   // AUTOPAN 0..10 -> 0..1 per-voice stereo spread
    jp.hpf    = getParam ("chords_hpf");
    jp.hpfRes = getParam ("chords_hpf_res");                            // smooth HPF resonance
    jp.drive  = getParam ("master_drive");
    // MOD LFO -> DCO pitch / VCF
    jp.lfoRate= getParam ("chords_lfo_rate");
    jp.lfoWave= (int) std::round (getParam ("chords_lfo_wave"));
    jp.dcoLfo = getParam ("chords_dco_lfo");                            // DCO LFO -> vibrato
    jp.vcfLfo = getParam ("chords_vcf_lfo");                            // LFO -> cutoff
    jp.vcfEnv = getParam ("chords_vcf_env");                            // ENV -> cutoff
    jp.vcfKybd= getParam ("chords_vcf_kybd");                           // keyboard tracking
    jp.envPol = getParam ("chords_env_polarity") > 0.5f;               // ENV polarity
    jp.vcaMode= (int) std::round (getParam ("chords_vca_mode"));       // 0 ENV, 1 GATE (organ)
    // Exponential ADSR time CONSTANTS (seconds), calibrated to the reference notes:
    // decay D=50% -> ~0.34s tau (1% ~1.5s); release R=78% -> ~3.9s tau (1% ~18s)
    { const float ca = getParam ("chords_attack"), cd = getParam ("chords_decay"), cr = getParam ("chords_release");
      jp.atk = 0.0006f + ca * ca * 0.4f;
      jp.dec = 0.004f  + cd * cd * 1.35f;
      jp.sus = getParam ("chords_sustain");
      jp.rel = 0.004f  + cr * cr * 6.4f; }

    // --- MELODY voice -> SH-101 engine ---
    dlsh101::Params sp;
    sp.analogAmt = analogAmt; sp.analogDrift = analogDriftCents;
    // CUTOFF: 0..1 encoder -> 30 Hz..16 kHz exponentially (SH-101-style sweep, not linear/too fast)
    sp.cutoff  = juce::jlimit (30.0f, 16000.0f, 30.0f * std::pow (16000.0f / 30.0f, getParam ("melody_cutoff")));
    sp.reso    = getParam ("melody_reso");
    sp.envAmt  = getParam ("melody_env");
    sp.keyf    = getParam ("melody_keyf");
    sp.saw     = getParam ("melody_saw");
    sp.pulse   = getParam ("melody_pls");
    sp.sub     = getParam ("melody_sub");
    sp.noise   = getParam ("melody_noi");
    sp.pw      = getParam ("melody_pw");
    sp.pwm     = getParam ("melody_pwm");
    sp.pwmSrc  = (int) std::round (getParam ("melody_pwmsrc"));
    sp.subOct  = (int) std::round (getParam ("melody_suboct"));
    sp.range   = (int) std::round (getParam ("melody_range"));
    sp.atk     = getParam ("melody_a");     // raw 0..1 (SH-101 env scales internally)
    sp.dec     = getParam ("melody_d");
    sp.sus     = getParam ("melody_s");
    sp.rel     = getParam ("melody_r");
    sp.glide   = getParam ("melody_glide");
    sp.lfoRate = getParam ("melody_rate");
    sp.lfoWave = (int) std::round (getParam ("melody_lfo_wave"));
    sp.mod     = getParam ("melody_vib");           // VIB: LFO -> pitch
    sp.lfoVcf  = getParam ("melody_vcf_mod");       // VCF MOD: LFO -> cutoff
    sp.lfoRetrig = getParam ("melody_lfo_clock") > 0.5f;   // FREE/RET
    sp.lfoSync = getParam ("melody_lfo_sync")  > 0.5f;     // HZ/SYNC
    sp.tempo   = (float) uiTempo.load();
    sp.vca     = (int) std::round (getParam ("melody_vca"));        // 0 ENV, 1 GATE
    sp.envTrig = (int) std::round (getParam ("melody_env_trig"));   // 0 GATE+TRIG, 1 GATE, 2 LFO
    sp.tbMode  = getParam ("melody_tb_mode") > 0.5f;   // TB MODE: 303-style envelope + slide replaces the SH env/portamento

    // --- BASS voice -> TB-303 engine ---
    dltb303::Params bp;
    bp.analogAmt = analogAmt; bp.analogDrift = analogDriftCents;
    bp.cutoff = getParam ("bass_cutoff");
    bp.reso   = getParam ("bass_reso");
    bp.envMod = getParam ("bass_env_mod");
    bp.decay  = getParam ("bass_decay");
    bp.accent = getParam ("bass_accent");
    bp.drive  = getParam ("bass_drive");
    bp.slideMs= getParam ("bass_slide");
    bp.wave   = (int) std::round (getParam ("bass_wave"));
    bp.osc2   = getParam ("bass_osc2_pitch");
    bp.osc2on = getParam ("bass_osc") > 0.5f;              // OSC2 enable
    bp.pano   = getParam ("bass_pano");                     // PANO (osc1 L / osc2 R spread)
    bp.rr     = getParam ("bass_rr") > 0.5f;               // RR round-robin stereo
    bp.overdrive = getParam ("bass_overdrive");
    bp.mod    = (int) std::round (getParam ("bass_mod"));   // 0 calibrated 303, 1 MOD
    bp.lfo1Rate  = getParam ("bass_lfo1_rate");             // MOD LFO1 -> filter cutoff
    bp.lfo1Amt   = getParam ("bass_lfo1_amt");
    bp.lfo1Shape = (int) std::round (getParam ("bass_lfo1_sandh"));   // 0 sine / 1 S&H
    bp.lfo2Rate  = getParam ("bass_lfo2_rate");             // MOD LFO2 -> resonance
    bp.lfo2Amt   = getParam ("bass_lfo2_amt");

    // --- MELODY 2 voice -> polyphonic SH-101 engine (same voice as MELODY, poly) ---
    dlsh101poly::Params jp2;
    jp2.analogAmt = analogAmt; jp2.analogDrift = analogDriftCents;
    jp2.cutoff  = juce::jlimit (30.0f, 16000.0f, 30.0f * std::pow (16000.0f / 30.0f, getParam ("melody_2_cutoff")));
    jp2.reso    = getParam ("melody_2_reso");
    jp2.envAmt  = getParam ("melody_2_env");
    jp2.keyf    = getParam ("melody_2_keyf");
    jp2.saw     = getParam ("melody_2_saw");
    jp2.pulse   = getParam ("melody_2_pls");
    jp2.sub     = getParam ("melody_2_sub");
    jp2.noise   = getParam ("melody_2_noi");
    jp2.pw      = getParam ("melody_2_pw");
    jp2.pwm     = getParam ("melody_2_pwm");
    jp2.pwmSrc  = (int) std::round (getParam ("melody_2_pwmsrc"));
    jp2.subOct  = (int) std::round (getParam ("melody_2_suboct"));
    jp2.range   = (int) std::round (getParam ("melody_2_range"));
    jp2.atk     = getParam ("melody_2_a");     // raw 0..1 (SH-101 env scales internally)
    jp2.dec     = getParam ("melody_2_d");
    jp2.sus     = getParam ("melody_2_s");
    jp2.rel     = getParam ("melody_2_r");
    jp2.glide   = getParam ("melody_2_glide");
    jp2.lfoRate = getParam ("melody_2_rate");
    jp2.lfoWave = (int) std::round (getParam ("melody_2_lfo_wave"));
    jp2.mod     = getParam ("melody_2_vib");
    jp2.lfoVcf  = getParam ("melody_2_vcf_mod");
    jp2.lfoRetrig = getParam ("melody_2_lfo_clock") > 0.5f;
    jp2.lfoSync = getParam ("melody_2_lfo_sync")  > 0.5f;
    jp2.tempo   = (float) uiTempo.load();
    jp2.vca     = (int) std::round (getParam ("melody_2_vca"));
    jp2.envTrig = (int) std::round (getParam ("melody_2_env_trig"));
    jp2.tbMode  = false;   // MELODY 2 SH engine keeps its own SH envelope + portamento (TB MODE = GENERATE only)

    // ===== mixer channel strips (vol / pan / mute / solo) =====
    // channel order matches the UI: Kick,Rim,Snare,Clap,C.Hat,O.Hat,Cowbell,Break,Bass,Chords,Melody,Melody2,Sample
    static const char* mixBase[14] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell",
                                       "break","bass","chords","melody","melody_2","sample" };
    bool anySolo = false;
    for (auto* b : mixBase) if (getParam ((juce::String ("mixer_") + b + "_solo").toRawUTF8()) > 0.5f) anySolo = true;
    // gL/gR = DRY output gains (zeroed by any mute); sL/sR = FX-SEND source gains (zeroed only on a
    // FULL mute - a DRY mute (purple) keeps them so reverb/delay are still heard)
    struct Strip { float gL = 1.0f, gR = 1.0f, sL = 1.0f, sR = 1.0f; };
    auto chanIdx = [&] (const char* base) -> int {
        for (int i = 0; i < 14; ++i) if (juce::String (mixBase[i]) == base) return i; return -1; };
    auto strip = [&] (const char* base) -> Strip
    {
        const juce::String pre = juce::String ("mixer_") + base + "_";
        const bool mute = getParam ((pre + "mute").toRawUTF8()) > 0.5f;
        const bool solo = getParam ((pre + "solo").toRawUTF8()) > 0.5f;
        const int  idx  = chanIdx (base);
        const bool dryMute = idx >= 0 && chanDryMute[idx].load();   // purple: keep the sends
        float v = getParam ((pre + "volume").toRawUTF8());
        float pan = getParam ((pre + "pan").toRawUTF8());
        const float a = (pan * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi;
        const float baseL = v * std::cos (a) * 1.4142f, baseR = v * std::sin (a) * 1.4142f;
        const bool suppressed = anySolo && ! solo;
        const bool dryOff  = suppressed || mute;                    // dry silenced on any mute
        const bool sendOff = suppressed || (mute && ! dryMute);     // sends silenced only on a FULL mute
        return { dryOff ? 0.0f : baseL,  dryOff ? 0.0f : baseR,
                 sendOff ? 0.0f : baseL, sendOff ? 0.0f : baseR };
    };
    // drum lane -> mixer base ("" = no strip, plays at unity/centre)
    static const char* drumChan[8] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell" };
    Strip drumStrip[8];
    for (int l = 0; l < 8; ++l)
        drumStrip[l] = strip (drumChan[l]);   // every drum (MidTom included) has its own mixer channel
    const Strip sB = strip ("bass"), sC = strip ("chords"), sM = strip ("melody"),
                sM2 = strip ("melody_2"), sS = strip ("sample"), sBrk = strip ("break");

    // --- FX send buses (reverb / delay): each channel contributes via its send knob ---
    juce::HeapBlock<float> revSendL (numSamples), revSendR (numSamples), delSendL (numSamples), delSendR (numSamples);
    juce::FloatVectorOperations::clear (revSendL, numSamples); juce::FloatVectorOperations::clear (revSendR, numSamples);
    juce::FloatVectorOperations::clear (delSendL, numSamples); juce::FloatVectorOperations::clear (delSendR, numSamples);
    auto sendAmt = [&] (const char* base, const char* which) {
        return getParam ((juce::String ("mixer_") + base + "_" + which).toRawUTF8()); };
    float drumRev[8], drumDel[8];
    for (int l = 0; l < 8; ++l)
    {
        drumRev[l] = sendAmt (drumChan[l], "reverb");
        drumDel[l] = sendAmt (drumChan[l], "delay");
    }
    const float bRev = sendAmt ("bass","reverb"),   bDel = sendAmt ("bass","delay");
    const float cRev = sendAmt ("chords","reverb"), cDel = sendAmt ("chords","delay");
    const float mRev = sendAmt ("melody","reverb"), mDel = sendAmt ("melody","delay");
    const float m2Rev= sendAmt ("melody_2","reverb"),m2Del= sendAmt ("melody_2","delay");
    const float sRev = sendAmt ("sample","reverb"), sDel = sendAmt ("sample","delay");
    const float brkRev = sendAmt ("break","reverb"), brkDel = sendAmt ("break","delay");

    // --- stem output buses: bus 0 = main mix, buses 1..13 = per-instrument stems ---
    // stem idx: 0 kick 1 snare 2 midtom 3 rim 4 clap 5 chat 6 ohat 7 cowbell
    //           8 bass 9 chords 10 melody 11 melody2 12 sample
    float* stemL[13] = {}; float* stemR[13] = {};
    for (int k = 0; k < 13; ++k)
    {
        const int busIdx = k + 1;
        if (busIdx < getBusCount (false))
            if (auto* bus = getBus (false, busIdx))
                if (bus->isEnabled())
                {
                    auto bb = getBusBuffer (buffer, false, busIdx);
                    if (bb.getNumChannels() >= 2) { stemL[k] = bb.getWritePointer (0); stemR[k] = bb.getWritePointer (1); }
                }
    }

    // --- drums: clock + per-lane render with channel strip, into a stereo bus ---
    juce::HeapBlock<float> drumL (numSamples), drumR (numSamples);
    // the KICK is captured separately so it can bypass the sidechain (it TRIGGERS the duck but
    // its own audio must pass through un-ducked)
    juce::HeapBlock<float> kickL (numSamples), kickR (numSamples);
    const float drive = 1.0f + getParam ("drum_drive") * 0.4f;    // DRIVE 0..10 -> 1..5
    const float driveNorm = std::tanh (drive);
    // --- SMP/break rhythmic GATE: tempo-synced tremolo gate on the break channel ---
    const float bPitch    = getParam ("break_pitch");   // time-preserving pitch shift (not a speed change)
    const int   smpPitchAlgo = (int) std::round (getParam ("break_pitch_algo"));   // 0 AK (grainy), 1 MDRN (clean)
    const bool  bGateOn   = getParam ("break_gate") > 0.5f;
    // RATE 0..8 -> cycles per beat (musical divisions, shown as note values in the UI)
    static const float gateCps[9] = { 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f };
    const int   bGateIdx  = juce::jlimit (0, 8, (int) std::round (getParam ("break_gate_rate")));
    const float bGateFreq = (float) (tempo / 60.0) * gateCps[bGateIdx];       // Hz
    const float bGateInc  = bGateFreq / (float) juce::jmax (1.0, getSampleRate());
    const float bGateShape = juce::jlimit (0.0f, 0.98f, getParam ("break_gate_length"));   // LEN = LFO "Shape"
    const float bGateRise  = 1.0f / (0.001f * (float) getSampleRate() + 1.0f);             // ~1ms attack declick
    for (int i = 0; i < numSamples; ++i)
    {
        curTrigOffset = i;                             // sample offset for any MIDI this step emits
        if (seqRun)
        {
            if (hasHostTransport)
            {
                // follow Ableton's timeline, mapping the grid like the Max tickmain():
                //  straight = 16ths (4/beat), half = 8ths (2/beat), triplet = 8th-note
                //  triplets (3/beat) reading steps 0,1,2 / 4,5,6 / ... (every 4th skipped)
                const double ppqNow = ppqStart + ppqPerSample * i;
                long tickIdx; int stepIdx;
                if (timeMode == 1)                                   // TRIPLET
                {
                    const long b = (long) std::floor (ppqNow * 3.0);
                    const long c = (long) std::floor ((double) b / 3.0);
                    tickIdx = b; stepIdx = (int) (c * 4 + (b - c * 3));
                }
                else
                {
                    const double per = (timeMode == 2) ? 2.0 : 4.0;  // half = 8ths, straight = 16ths
                    // SWING: delay each offbeat (odd) step by up to half a step so the shuffle
                    // works under host transport too (the internal clock already swings below).
                    const double sw = getParam ("master_swing") * 0.5;   // 0..0.5 of a step
                    const double x  = ppqNow * per;                      // continuous step position
                    if (sw > 1.0e-4)
                    {
                        const long   pair = (long) std::floor (x / 2.0);
                        const double frac = x - (double) pair * 2.0;     // 0..2 within an on/off pair
                        tickIdx = pair * 2 + ((frac < 1.0 + sw) ? 0 : 1); // extend the even step, delay the odd
                    }
                    else
                        tickIdx = (long) std::floor (x);
                    stepIdx = (int) tickIdx;
                }
                if (tickIdx != lastAbsStep) { lastAbsStep = tickIdx; seqAbs = stepIdx; seqAbsUi.store (seqAbs);
                    const int pl = juce::jlimit (1, kSteps, uiDrumPatLen.load());
                    triggerStep ((int) (((stepIdx % pl) + pl) % pl));
                    const long bar = (long) std::floor (ppqNow / 4.0);   // 4 beats per bar
                    if (bar != songBarPrev) { songBarPrev = bar; if (uiSongRun.load()) songTick(); } }
            }
            else if (stepCounter <= 0.0)
            {
                advanceStep();
                const double sw = getParam ("master_swing") * 0.5;      // shuffle the offbeats
                stepCounter += stepSamples * ((step % 2 == 0) ? (1.0 + sw) : (1.0 - sw));
                const long bar = (long) std::floor ((double) seqAbs / (4.0 * stepsPerBeat));
                if (bar != songBarPrev) { songBarPrev = bar; if (uiSongRun.load()) songTick(); }
            }
            if (! hasHostTransport) stepCounter -= 1.0;
        }
        float dl = 0.0f, dr = 0.0f;
        kickL[i] = 0.0f; kickR[i] = 0.0f;
        for (int l = 0; l < 8; ++l)
        {
            float s = renderDrum (drums[l]) + renderDrum (drumsCustom[l]);   // built-in + CUSTOM-KIT layer
            if (! std::isfinite (s)) { s = 0.0f; drums[l].active = false; drumsCustom[l].active = false; }   // FM-safety: never let a NaN/Inf poison the master bus
            if (s != 0.0f)
            {
                s = std::tanh (s * drive) / driveNorm;
                const float ls = s * drumStrip[l].gL, rs = s * drumStrip[l].gR;
                const float lsnd = s * drumStrip[l].sL, rsnd = s * drumStrip[l].sR;   // send source (survives a DRY mute)
                dl += ls; dr += rs;
                if (l == 0) { kickL[i] = ls; kickR[i] = rs; }           // KICK: keep a separate copy
                if (stemL[l]) { stemL[l][i] = ls; stemR[l][i] = rs; }   // per-lane drum stem
                revSendL[i] += lsnd * drumRev[l]; revSendR[i] += rsnd * drumRev[l];   // FX sends
                delSendL[i] += lsnd * drumDel[l]; delSendR[i] += rsnd * drumDel[l];
            }
        }
        // SMP BOUNCE: fire each scheduled retrigger as its gap elapses (decaying level)
        for (auto& b : smpBounce)
            if (b.idx < b.count)
            {
                b.timer -= 1.0;
                if (b.timer <= 0.0)
                {
                    breakSlicer.playSlice (b.slice, b.div, b.pit, b.rev, b.gain, smpMeasureSamples);
                    b.gain *= 0.82f;
                    if (++b.idx < b.count) b.timer = b.gaps[b.idx];
                }
            }
        // SMP / BREAK slice player (polyphonic) -> its own mixer channel -> drum bus
        float bs = breakSlicer.process();
        bs = breakSlicer.pitchShift (bs, bPitch, smpPitchAlgo);   // PITCH: shift pitch, keep timing (AK / MDRN algo)
        // rhythmic GATE (tempo-synced): advance phase, open for the first `duty` of each cycle
        if (bGateOn)
        {
            // PHASE-LOCK the gate to the transport so each cycle restarts exactly on the beat
            // grid (like Ableton's locked LFO) - this is what makes it single out on-grid hits.
            // ONLY while the transport is PLAYING: when it's stopped the host ppq is frozen, so
            // locking would freeze the gate (possibly stuck closed = silent). Free-run otherwise.
            if (hasHostTransport && hostPlaying)
            {
                const double gp = (ppqStart + ppqPerSample * (double) i) * gateCps[bGateIdx];
                bGatePhase = (float) (gp - std::floor (gp));   // 0 at every division boundary
            }
            else { bGatePhase += bGateInc; if (bGatePhase >= 1.0f) bGatePhase -= 1.0f; }  // free-run
            // Ableton "Down" LFO shape -> volume: each cycle starts at FULL and falls to ZERO,
            // so the level is fully shut at the bottom of every cycle (a real gate, not a dip).
            // LEN morphs the fall curve via an exponent on (1 - phase):
            //   low LEN  -> big exponent  -> drops almost instantly = a NEEDLE (brief click of sound)
            //   LEN ~0.5 -> exponent 1    -> a straight saw RAMP down
            //   high LEN -> small exponent-> holds near full then drops = a SQUARE-ish gate
            // (1-p)^g always hits 0 at p=1, guaranteeing 100% silence in the down stage.
            const float p   = bGatePhase;
            const float gExp = std::pow (2.0f, (0.5f - bGateShape) * 6.0f);   // ~6.5 (needle) .. 1 (ramp) .. 0.12 (square)
            const float target = std::pow (juce::jmax (0.0f, 1.0f - p), gExp);
            // the LFO shape IS the volume: follow it EXACTLY on the way down so the level reaches
            // 0 when the shape is 0 (true silence); only the upward reset is ramped (~1ms) to declick
            if (target >= bGateEnv) bGateEnv = juce::jmin (target, bGateEnv + bGateRise);
            else                    bGateEnv = target;
            bs *= bGateEnv;
        }
        else bGateEnv = 1.0f;
        const float bsl = bs * sBrk.gL, bsr = bs * sBrk.gR;        // SMP channel: mute/solo/vol/pan
        const float bslS = bs * sBrk.sL, bsrS = bs * sBrk.sR;      // send source (survives a DRY mute)
        revSendL[i] += bslS * brkRev; revSendR[i] += bsrS * brkRev;  // SMP/break -> reverb send
        delSendL[i] += bslS * brkDel; delSendR[i] += bsrS * brkDel;  // SMP/break -> delay send
        dl += bsl; dr += bsr;
        drumL[i] = dl; drumR[i] = dr;
    }

    // --- CONTINUOUS playhead phase for a smooth (non-snapping) UI cursor ---
    // Stored once per block from the host timeline (or the free-run step counter), matching
    // how seqAbs is derived, but keeping the fractional part so the overlay can interpolate.
    if (seqRun)
    {
        double phaseCont;
        if (hasHostTransport)
        {
            const double ppqEnd = ppqStart + ppqPerSample * (double) juce::jmax (0, numSamples - 1);
            if (timeMode == 1)                                   // TRIPLET (match the stepIdx mapping)
            {
                const double x = ppqEnd * 3.0;
                const long   b = (long) std::floor (x);
                const long   c = (long) std::floor ((double) b / 3.0);
                phaseCont = (double) (c * 4 + (b - c * 3)) + (x - (double) b);
            }
            else
            {
                const double per = (timeMode == 2) ? 2.0 : 4.0; // half = 8ths, straight = 16ths
                phaseCont = ppqEnd * per;
            }
        }
        else   // free-run: current step + fraction remaining until the next step
        {
            const double frac = juce::jlimit (0.0, 1.0, 1.0 - stepCounter / juce::jmax (1.0, stepSamples));
            phaseCont = (double) seqAbs + frac;
        }
        uiSeqPhase.store ((float) phaseCont);
        // SMP waveform cursor = bar phase (phaseCont runs 0..16 per measure in every time mode),
        // so the cursor sweeps the one-measure window once, at constant speed, whatever the
        // break_pitch / varispeed is doing to the audio read rate.
        double mp = std::fmod ((double) phaseCont, 16.0); if (mp < 0.0) mp += 16.0;
        float smpPos = (float) (mp / 16.0);
        if (getParam ("break_reverse") > 0.5f) smpPos = 1.0f - smpPos;   // cursor sweeps right->left in REVERSE
        uiSmpLoopPos.store (smpPos);
    }
    else uiSmpLoopPos.store (-1.0f);     // hide the cursor when stopped

    serviceAudition();   // piano-key audition on the active voice (play/stop before rendering)

    // --- synth voices into their stereo buffers ---
    junoBuf.setSize (2, numSamples, false, false, true);  junoBuf.clear();
    juno.renderBlock (junoBuf, jp, getParam ("chords_chorus") > 0.5f ? 0.5f : 0.0f);
    sh101Buf.setSize (2, numSamples, false, false, true); sh101Buf.clear();
    sh101.renderBlock (sh101Buf, sp, 0.0f);
    tb303Buf.setSize (2, numSamples, false, false, true); tb303Buf.clear();
    tb303.renderBlock (tb303Buf, bp);

    // --- Bass DJ-filter HIGHPASS (verbatim Max gen~: TPT SVF HP, resonance, LFO on
    //     cutoff, and a makeup gain so sweeping the HP up doesn't drop the level) ---
    {
        const float hpf   = juce::jlimit (0.0f, 1.0f, getParam ("bass_hpf"));
        const float hpres = juce::jlimit (0.0f, 1.0f, getParam ("bass_hp_res"));
        const float hplfo = juce::jlimit (0.1f, 10.0f, getParam ("bass_hp_lfo"));   // LFO rate in Hz (0.1..10)
        const float hpdep = juce::jlimit (0.0f, 1.0f, getParam ("bass_hp_depth"));
        const double sr = sampleRate;
        float* bl = tb303Buf.getWritePointer (0);
        float* br = tb303Buf.getWritePointer (1);
        for (int i = 0; i < numSamples; ++i)
        {
            bHpLph = std::fmod (bHpLph + (float) (hplfo / sr), 1.0f);   // LFO frequency = hplfo Hz
            const float hppos = juce::jlimit (0.0f, 1.0f, hpf + std::sin (juce::MathConstants<float>::twoPi * bHpLph) * hpdep * 0.5f * (hplfo > 0.001f ? 1.0f : 0.0f));
            const float hpamt = juce::jlimit (0.0f, 1.0f, (hppos - 0.02f) * 25.0f);
            const float hpfc  = 20.0f * std::pow (500.0f, hppos);
            const float hpg   = std::tan (juce::MathConstants<float>::pi * juce::jlimit (20.0f, (float) (sr * 0.45), hpfc) / (float) sr);
            const float hpk   = 2.0f - 1.85f * hpres;
            const float hpa1  = 1.0f / (1.0f + hpg * (hpg + hpk));
            const float hpa2  = hpg * hpa1, hpa3 = hpg * hpa2;
            float xl = bl[i];
            { const float v3 = xl - bHpZ2L; const float v1 = hpa1 * bHpZ1L + hpa2 * v3; const float v2 = bHpZ2L + hpa2 * bHpZ1L + hpa3 * v3;
              bHpZ1L = 2.0f * v1 - bHpZ1L; bHpZ2L = 2.0f * v2 - bHpZ2L;
              const float hp = xl - hpk * v1 - v2; xl = xl + (hp - xl) * hpamt; }
            float xr = br[i];
            { const float v3 = xr - bHpZ2R; const float v1 = hpa1 * bHpZ1R + hpa2 * v3; const float v2 = bHpZ2R + hpa2 * bHpZ1R + hpa3 * v3;
              bHpZ1R = 2.0f * v1 - bHpZ1R; bHpZ2R = 2.0f * v2 - bHpZ2R;
              const float hp = xr - hpk * v1 - v2; xr = xr + (hp - xr) * hpamt; }
            const float hpmk = 1.0f + hpamt * (hppos * 1.55f);     // makeup gain (volume compensation)
            bl[i] = xl * hpmk; br[i] = xr * hpmk;
        }
    }
    juno2Buf.setSize (2, numSamples, false, false, true); juno2Buf.clear();
    if (getParam ("melody_2_engine") > 0.5f)
    {
        // MELODY 2 = TB-303 (a 2nd Bass): build its own params from melody_2_tb_* and render
        dltb303::Params bp2;
        bp2.analogAmt = analogAmt; bp2.analogDrift = analogDriftCents;
        bp2.cutoff = getParam ("melody_2_tb_cutoff");
        bp2.reso   = getParam ("melody_2_tb_reso");
        bp2.envMod = getParam ("melody_2_tb_env_mod");
        bp2.decay  = getParam ("melody_2_tb_decay");
        bp2.accent = getParam ("melody_2_tb_accent");
        bp2.drive  = getParam ("melody_2_tb_drive");
        bp2.slideMs= getParam ("melody_2_tb_slide");
        bp2.wave   = (int) std::round (getParam ("melody_2_tb_wave"));
        bp2.osc2   = getParam ("melody_2_tb_osc2_pitch");
        bp2.osc2on = getParam ("melody_2_tb_osc") > 0.5f;
        bp2.pano   = getParam ("melody_2_tb_pano");
        bp2.rr     = getParam ("melody_2_tb_rr") > 0.5f;
        bp2.overdrive = getParam ("melody_2_tb_overdrive");
        bp2.mod    = (int) std::round (getParam ("melody_2_tb_mod"));
        bp2.lfo1Rate  = getParam ("melody_2_tb_lfo1_rate");
        bp2.lfo1Amt   = getParam ("melody_2_tb_lfo1_amt");
        bp2.lfo1Shape = (int) std::round (getParam ("melody_2_tb_lfo1_sandh"));
        bp2.lfo2Rate  = getParam ("melody_2_tb_lfo2_rate");
        bp2.lfo2Amt   = getParam ("melody_2_tb_lfo2_amt");
        tb303b.renderBlock (juno2Buf, bp2);
        // Bass-style DJ HIGHPASS (own filter state), then VOL - "exactly like the Bass synth"
        {
            const float hpf   = juce::jlimit (0.0f, 1.0f, getParam ("melody_2_tb_hpf"));
            const float hpres = juce::jlimit (0.0f, 1.0f, getParam ("melody_2_tb_hp_res"));
            const float hplfo = juce::jlimit (0.1f, 10.0f, getParam ("melody_2_tb_hp_lfo"));   // LFO rate in Hz (0.1..10)
            const float hpdep = juce::jlimit (0.0f, 1.0f, getParam ("melody_2_tb_hp_depth"));
            const float vol   = getParam ("melody_2_tb_volume");
            const double sr = sampleRate;
            float* bl = juno2Buf.getWritePointer (0); float* br = juno2Buf.getWritePointer (1);
            for (int i = 0; i < numSamples; ++i)
            {
                b2HpLph = std::fmod (b2HpLph + (float) (hplfo / sr), 1.0f);   // LFO frequency = hplfo Hz
                const float hppos = juce::jlimit (0.0f, 1.0f, hpf + std::sin (juce::MathConstants<float>::twoPi * b2HpLph) * hpdep * 0.5f * (hplfo > 0.001f ? 1.0f : 0.0f));
                const float hpamt = juce::jlimit (0.0f, 1.0f, (hppos - 0.02f) * 25.0f);
                const float hpfc  = 20.0f * std::pow (500.0f, hppos);
                const float hpg   = std::tan (juce::MathConstants<float>::pi * juce::jlimit (20.0f, (float) (sr * 0.45), hpfc) / (float) sr);
                const float hpk   = 2.0f - 1.85f * hpres;
                const float hpa1  = 1.0f / (1.0f + hpg * (hpg + hpk));
                const float hpa2  = hpg * hpa1, hpa3 = hpg * hpa2;
                float xl = bl[i];
                { const float v3 = xl - b2HpZ2L; const float v1 = hpa1 * b2HpZ1L + hpa2 * v3; const float v2 = b2HpZ2L + hpa2 * b2HpZ1L + hpa3 * v3;
                  b2HpZ1L = 2.0f * v1 - b2HpZ1L; b2HpZ2L = 2.0f * v2 - b2HpZ2L;
                  const float hp = xl - hpk * v1 - v2; xl = xl + (hp - xl) * hpamt; }
                float xr = br[i];
                { const float v3 = xr - b2HpZ2R; const float v1 = hpa1 * b2HpZ1R + hpa2 * v3; const float v2 = b2HpZ2R + hpa2 * b2HpZ1R + hpa3 * v3;
                  b2HpZ1R = 2.0f * v1 - b2HpZ1R; b2HpZ2R = 2.0f * v2 - b2HpZ2R;
                  const float hp = xr - hpk * v1 - v2; xr = xr + (hp - xr) * hpamt; }
                const float hpmk = 1.0f + hpamt * (hppos * 1.55f);
                bl[i] = xl * hpmk * vol; br[i] = xr * hpmk * vol;
            }
        }
    }
    else
        juno2.renderBlock (juno2Buf, jp2, getParam ("melody_2_tb_mode") > 0.5f ? 0.4f : 0.0f);
    samplerBuf.setSize (2, numSamples, false, false, true); samplerBuf.clear();
    sampler.renderBlock (samplerBuf, smp);
    uiSamplePlayPos.store (sampler.playPos());   // SAMPLE player cursor position for the waveform display

    // --- per-voice level trims (the voice-panel VCA controls) ---
    // CHORDS LEVEL: unity at 12 o'clock (0.5) so there's boost headroom for quiet,
    // mostly-closed-filter patches. 0 = silence, 0.5 = unity (1.0x), 1.0 = +40% (1.4x).
    const float chordsKnob = getParam ("chords_vca_level");
    const float chordsLvl  = chordsKnob <= 0.5f ? chordsKnob * 2.0f
                                                : 1.0f + (chordsKnob - 0.5f) * 0.8f;
    const float melodyLvl = juce::Decibels::decibelsToGain (juce::jlimit (-70.0f, 6.0f, getParam ("melody_level")));
    const float mel2Lvl   = juce::Decibels::decibelsToGain (juce::jlimit (-70.0f, 6.0f, getParam ("melody_2_level")));
    const float bassLvl   = getParam ("bass_volume");
    const float master    = getParam ("master_volume");
    const int   numCh     = buffer.getNumChannels();
    auto rd = [] (const juce::AudioBuffer<float>& b, int ch) { return b.getReadPointer (b.getNumChannels() > ch ? ch : 0); };
    const float* jL = rd (junoBuf, 0);  const float* jR = rd (junoBuf, 1);
    const float* sL = rd (sh101Buf, 0); const float* sR = rd (sh101Buf, 1);
    const float* bL = rd (tb303Buf, 0); const float* bR = rd (tb303Buf, 1);
    const float* m2L = rd (juno2Buf, 0);const float* m2R = rd (juno2Buf, 1);
    const float* spL = rd (samplerBuf, 0); const float* spR = rd (samplerBuf, 1);

    // --- group (panel-header) mute/solo: drums + 5 synth voices ---
    const bool dM = getParam ("drums_mute")   > 0.5f, dS  = getParam ("drums_solo")   > 0.5f;
    const bool cM = getParam ("chords_mute")  > 0.5f, cS  = getParam ("chords_solo")  > 0.5f;
    const bool bM = getParam ("bass_mute")    > 0.5f, bS  = getParam ("bass_solo")    > 0.5f;
    const bool mM = getParam ("melody_mute")  > 0.5f, mS  = getParam ("melody_solo")  > 0.5f;
    const bool m2M= getParam ("melody_2_mute")> 0.5f, m2S = getParam ("melody_2_solo")> 0.5f;
    const bool spM= getParam ("sample_mute")  > 0.5f, spS = getParam ("sample_solo")  > 0.5f;
    const bool anyGrpSolo = dS || cS || bS || mS || m2S || spS;
    auto grp = [anyGrpSolo] (bool mute, bool solo) { return (mute || (anyGrpSolo && ! solo)) ? 0.0f : 1.0f; };
    const float gGrpD  = grp (dM, dS),  gGrpC = grp (cM, cS), gGrpB = grp (bM, bS),
                gGrpM  = grp (mM, mS),  gGrpM2 = grp (m2M, m2S), gGrpS = grp (spM, spS);

    // --- sidechain duck --- kick trigger -> A/R envelope (instant attack, RELEASE recovery) -> volume
    const float scDepth01 = juce::jlimit (0.0f, 1.0f, getParam ("sidechain_depth")   * 0.1f);   // 0..10 -> 0..1 duck depth
    const float scRel01   = juce::jlimit (0.0f, 1.0f, getParam ("sidechain_release") * 0.1f);   // 0..10
    const float scRelMs   = 20.0f * std::pow (250.0f, scRel01);   // 0 -> ~20 ms (snap back), 10 -> ~5 s (holds: only kick)
    const float scCoef    = std::exp (-1.0f / (float) (scRelMs * 0.001 * sampleRate));
    // TARGET: 0 MIX, 1 DRUMS, 2 BASS, 3 CHORDS, 4 MELODY, 5 MEL2, 6 SAMPLE, 7 SYNTHS
    const int  scTarget = juce::jlimit (0, 7, (int) std::round (getParam ("sidechain_target")));
    const bool scMixMode = (scTarget == 0);   // MIX: compress the whole post-FX mix (reverb/delay/drive), kick + tape exempt
    float scPeak = 0.0f;

    // --- DJ filter SOURCE: 0 DRUMS, 1 SYNTHS filter their bus here (pre-FX); 2 MIX filters the whole
    //     output at the END of the master FX chain (see masterFx). ---
    const int   djSrc  = juce::jlimit (0, 2, (int) std::round (getParam ("dj_source")));
    const float djAmt  = (getParam ("dj_filter") - 5.0f) * 0.2f;        // 0..10 (5 = off) -> -1 LP .. +1 HP
    const float djReso = 0.2f + getParam ("dj_filter_reso") * 0.1f * 1.2f;   // 0..10 -> resonance
    const bool  djBusOn = (djSrc != 2) && std::abs (djAmt) > 0.001f;   // per-bus filtering active
    if (djBusOn)
    {
        if (djAmt < 0.0f) { djBusLP.setCutoffFrequency (juce::jlimit (30.0f, 20000.0f, 20000.0f * std::pow (0.0012f, -djAmt))); djBusLP.setResonance (djReso); }
        else              { djBusHP.setCutoffFrequency (juce::jlimit (20.0f, 18000.0f, 20.0f * std::pow (900.0f, djAmt)));     djBusHP.setResonance (djReso); }
    }

    // --- FX GATE: a simple square-wave volume modulator. RATE sets how fast it pulses, WIDTH the
    // duty cycle (0 = always closed/silent .. 10 = squares touching/always open), DEPTH how much the
    // closed phase cuts the volume. TARGET gtsel: 0 = Mix (drums+bass+synths), 1 = Music, 2 = Synths.
    // pulses/bar, slowest -> fastest, straight + dotted(.) + triplet(T):
    // 1/1, 1/2., 1/2, 1/4., 1/2T, 1/4, 1/8., 1/4T, 1/8, 1/16., 1/8T, 1/16, 1/16T, 1/32
    static const double gsubT[14] = { 1.0, 4.0/3.0, 2.0, 8.0/3.0, 3.0, 4.0, 16.0/3.0, 6.0,
                                      8.0, 32.0/3.0, 12.0, 16.0, 24.0, 32.0 };
    const bool   gateOn = getParam ("fx_gate_mute") > 0.5f;
    const int    gpatI  = juce::jlimit (0, 13, (int) std::round (getParam ("fx_gate_pattern")));
    const double gsub   = gsubT[gpatI];
    const float  gWidth = juce::jlimit (0.0f, 1.0f, getParam ("fx_gate_length") * 0.1f);   // WIDTH 0..10 -> duty 0..1
    const float  gDep   = getParam ("fx_gate_depth") * 0.1f;   // 0..10 encoder -> 0..1 cut amount
    const int    gtsel  = juce::jlimit (0, 2, (int) std::round (getParam ("fx_gate_target")));

    for (int i = 0; i < numSamples; ++i)
    {
        const float duck = scDepth01 * scEnv;
        const float d = 1.0f - duck;
        float gC = 1, gM = 1, gB = 1, gM2 = 1, gS = 1, gD = 1, gMix = 1;
        // MIX mode ducks the FULL post-FX mix later (scGainBuf, applied inside the master FX just before
        // the tape); the per-bus targets duck their bus here, pre-FX, as before.
        scGainBuf[(size_t) i] = scMixMode ? d : 1.0f;
        if (! scMixMode)
            switch (scTarget)
            {
                case 1: gD  = d; break;                              // DRUMS
                case 2: gB  = d; break;                              // BASS
                case 3: gC  = d; break;                              // CHORDS
                case 4: gM  = d; break;                              // MELODY
                case 5: gM2 = d; break;                              // MEL2
                case 6: gS  = d; break;                              // SAMPLE
                case 7: gC = gM = gB = gM2 = gS = d; break;          // SYNTHS
                default: break;
            }

        // per-instrument stems (post level/pan, pre sidechain + group + master FX)
        const float cl = jL[i] * chordsLvl * sC.gL,  cr = jR[i] * chordsLvl * sC.gR;
        const float ml = sL[i] * melodyLvl * sM.gL,  mr = sR[i] * melodyLvl * sM.gR;
        const float bl = bL[i] * bassLvl   * sB.gL,  br = bR[i] * bassLvl   * sB.gR;
        const float n2l= m2L[i]* mel2Lvl   * sM2.gL, n2r= m2R[i]* mel2Lvl   * sM2.gR;
        const float pl = spL[i]* sS.gL,              pr = spR[i]* sS.gR;
        // send-source copies (use the SEND gains -> survive a DRY/purple mute so the wet is still heard)
        const float clS = jL[i]*chordsLvl*sC.sL, crS = jR[i]*chordsLvl*sC.sR;
        const float mlS = sL[i]*melodyLvl*sM.sL, mrS = sR[i]*melodyLvl*sM.sR;
        const float blS = bL[i]*bassLvl*sB.sL,   brS = bR[i]*bassLvl*sB.sR;
        const float n2lS= m2L[i]*mel2Lvl*sM2.sL, n2rS= m2R[i]*mel2Lvl*sM2.sR;
        const float plS = spL[i]*sS.sL,          prS = spR[i]*sS.sR;
        if (stemL[9])  { stemL[9][i]  = cl;  stemR[9][i]  = cr;  }   // chords
        if (stemL[10]) { stemL[10][i] = ml;  stemR[10][i] = mr;  }   // melody
        if (stemL[8])  { stemL[8][i]  = bl;  stemR[8][i]  = br;  }   // bass
        if (stemL[11]) { stemL[11][i] = n2l; stemR[11][i] = n2r; }   // melody2
        if (stemL[12]) { stemL[12][i] = pl;  stemR[12][i] = pr;  }   // sample
        // voice FX sends (added to the drum sends already accumulated this sample). Duck them in step
        // with the dry (per-instrument g + the MIX gMix) so the reverb/delay TAILS pump too - otherwise
        // the un-ducked wet return fills the sidechain gap and a reverberant SAMPLE patch seems not to duck.
        revSendL[i] += (clS*gC*cRev + mlS*gM*mRev + blS*gB*bRev + n2lS*gM2*m2Rev + plS*gS*sRev) * gMix;
        revSendR[i] += (crS*gC*cRev + mrS*gM*mRev + brS*gB*bRev + n2rS*gM2*m2Rev + prS*gS*sRev) * gMix;
        delSendL[i] += (clS*gC*cDel + mlS*gM*mDel + blS*gB*bDel + n2lS*gM2*m2Del + plS*gS*sDel) * gMix;
        delSendR[i] += (crS*gC*cDel + mrS*gM*mDel + brS*gB*bDel + n2rS*gM2*m2Del + prS*gS*sDel) * gMix;

        // FX gate gain for this sample (bar-phase pattern, same math as the Max device)
        float gSy = 1.0f, gBs = 1.0f, gDr = 1.0f, gMaster = 1.0f;
        {
            const double gBeatPos = ppqStart + (double) i * ppqPerSample;
            const double gBarPh = gBeatPos * 0.25 - std::floor (gBeatPos * 0.25);   // 0..1 per 4/4 bar
            const double gpos = gBarPh * gsub;
            const float  gfr  = (float) (gpos - std::floor (gpos));          // 0..1 within each pulse
            // square wave: OPEN for the first WIDTH fraction of each pulse, CLOSED (cut by DEPTH) after
            const float gtg = (gfr < gWidth) ? 1.0f : (1.0f - gDep);
            fxGateSm += (gtg - fxGateSm) * 0.0045f;
            const float gg = gateOn ? fxGateSm : 1.0f;
            // TARGET (Max enum: 0=Mix, 1=Music, 2=Synths). The synths ALWAYS gate; the bass joins
            // at Mix+Music; the drums only at Mix. There is no separate master-bus gate in the Max.
            gSy     = gg;                                            // chords / melody / mel2 / sample
            gBs     = (gtsel <= 1) ? gg : 1.0f;                      // bass - gated at Mix(0) + Music(1)
            gDr     = (gtsel == 0) ? gg : 1.0f;                      // drums + break - gated at Mix(0) only
            gMaster = 1.0f;                                          // (Max has no whole-mix gate target)
            fxGateBuf[(size_t) i] = gg;                              // gate the reverb/delay RETURNS in step (see masterFx)
        }

        // synth bus (everything non-drum) and drum bus kept separate so the DJ filter SOURCE can hit
        // just one of them before the master FX (SOURCE = MIX filters the whole output later instead).
        float synL = 0.0f, synR = 0.0f;
        synL += cl  * gC  * gGrpC  * gSy; synR += cr  * gC  * gGrpC  * gSy;  // CHORDS (synth)
        synL += ml  * gM  * gGrpM  * gSy; synR += mr  * gM  * gGrpM  * gSy;  // MELODY (synth)
        synL += bl  * gB  * gGrpB  * gBs; synR += br  * gB  * gGrpB  * gBs;  // BASS
        synL += n2l * gM2 * gGrpM2 * gSy; synR += n2r * gM2 * gGrpM2 * gSy;  // MELODY 2 (synth)
        synL += pl  * gS  * gGrpS  * gSy; synR += pr  * gS  * gGrpS  * gSy;  // SAMPLE (synth)
        // DRUMS: the kick is exempt from the sidechain (gD = DRUMS duck, gMix = MIX duck); the rest
        // of the drum bus ducks normally. Both still get the drum group gain + FX gate.
        const float restL = drumL[i] - kickL[i], restR = drumR[i] - kickR[i];
        float drmL = restL * gD * gGrpD * gDr, drmR = restR * gD * gGrpD * gDr;   // non-kick drums + break (ducked)
        if (djBusOn)
        {
            if (djSrc == 0)        // DRUMS: filter the (non-kick) drum bus
            {
                if (djAmt < 0.0f) { drmL = djBusLP.processSample (0, drmL); drmR = djBusLP.processSample (1, drmR); }
                else              { drmL = djBusHP.processSample (0, drmL); drmR = djBusHP.processSample (1, drmR); }
            }
            else if (djSrc == 1)   // SYNTHS: filter the synth bus
            {
                if (djAmt < 0.0f) { synL = djBusLP.processSample (0, synL); synR = djBusLP.processSample (1, synR); }
                else              { synL = djBusHP.processSample (0, synL); synR = djBusHP.processSample (1, synR); }
            }
        }
        float l = synL + drmL, r = synR + drmR;
        l *= gMix * gMaster; r *= gMix * gMaster;   // gMaster = FX gate on the whole mix (TARGET = MASTER)
        // kick is ALWAYS EXEMPT from the sidechain: it punches through clean and un-ducked, no matter how
        // deep the duck is. (The kick STEP triggers the duck; the kick AUDIO never ducks; a muted kick
        // fires no duck at all.) In MIX mode the duck happens post-FX, so the kick is held out and added
        // back after the duck (inside the master FX, just before the tape) - otherwise it is added here.
        float kOutL = kickL[i] * gGrpD * gDr * gMaster;
        float kOutR = kickR[i] * gGrpD * gDr * gMaster;
        if (djBusOn && djSrc == 0)   // DRUMS source filters the KICK too (own filter channels 2/3)
        {
            if (djAmt < 0.0f) { kOutL = djBusLP.processSample (2, kOutL); kOutR = djBusLP.processSample (3, kOutR); }
            else              { kOutL = djBusHP.processSample (2, kOutL); kOutR = djBusHP.processSample (3, kOutR); }
        }
        if (scMixMode) { scKickL[(size_t) i] = kOutL; scKickR[(size_t) i] = kOutR; }
        else           { l += kOutL; r += kOutR; scKickL[(size_t) i] = scKickR[(size_t) i] = 0.0f; }

        if (numCh > 0) buffer.getWritePointer (0)[i] += l;
        if (numCh > 1) buffer.getWritePointer (1)[i] += r;
        scPeak = juce::jmax (scPeak, duck);
        // envelope: HOLD at full while the hold counter runs, then RELEASE (exponential)
        if (scHoldCtr > 0) { --scHoldCtr; scEnv = 1.0f; } else scEnv *= scCoef;
    }
    scReduction.store (scPeak);

    // ===== master bus FX: DJ filter / gate / delay / reverb / tape / drive =====
    dlmaster::Params mp;
    mp.djFilter  = (getParam ("dj_filter") - 5.0f) * 0.2f;   // 0..10 (5 = off) -> -1 LP .. +1 HP
    mp.djReso    = getParam ("dj_filter_reso") * 0.1f;        // 0..10 -> 0..1
    mp.djSource  = djSrc;
    mp.gateOn    = false;   // FX gate is applied PER-BUS in the mix loop below (Max TARGET routing), not on the master
    mp.delayOn   = getParam ("fx_tape_mute") < 0.5f;   // mute buttons: on when NOT muted
    mp.delayTime = getParam ("fx_tape_time");
    mp.delayFb   = getParam ("fx_tape_feedback");
    mp.delayAge  = getParam ("fx_tape_age");
    mp.delayLevel= getParam ("fx_tape_level");
    mp.pingpong  = getParam ("fx_ping_pong") > 0.5f;
    mp.delaySync = getParam ("fx_tape_sync") > 0.5f;   // S(ync) / T(ime)
    mp.ppqStart = ppqStart; mp.ppqPerSample = ppqPerSample;   // transport for the beat-locked gate
    mp.reverbOn  = getParam ("fx_reverb_mute") < 0.5f;
    mp.reverbType = (int) std::round (getParam ("fx_reverb_type"));   // 0 SPRING, 1 PLATE
    mp.revSize   = getParam ("fx_reverb_size");
    mp.revDecay  = getParam ("fx_reverb_decay");
    mp.revTone   = getParam ("fx_reverb_tone");
    mp.revLevel  = getParam ("fx_reverb_level");
    mp.wow       = getParam ("tape_wow");
    mp.flutter   = getParam ("tape_flutter");
    mp.hiss      = getParam ("tape_hiss");
    mp.analog    = getParam ("master_analog");
    mp.stretch   = getParam ("tape_stretch");
    mp.tapeStop  = uiTapeStopped.load() || getParam ("tape_stop") > 0.5f;        // merge mouse + host-mappable params
    mp.tapeRev   = uiTapeRev.load()     || getParam ("tape_reverse") > 0.5f;
    mp.tapeStopTime = uiTapeStopTime.load();
    { int stut = uiTapeStutter.load();
      if (stut == 0)
      {   if      (getParam ("tape_stut_16")  > 0.5f) stut = 1;
          else if (getParam ("tape_stut_8")   > 0.5f) stut = 2;
          else if (getParam ("tape_stut_4")   > 0.5f) stut = 3;
          else if (getParam ("tape_stut_2")   > 0.5f) stut = 4;
          else if (getParam ("tape_stut_bar") > 0.5f) stut = 5; }
      mp.tapeStutter = stut; }
    mp.tempo        = tempo;
    mp.tapeDragging = uiTapeDragging.load();
    mp.tapeDragSpeed = uiTapeDragSpeed.load();
    mp.breakdown = 0.0f;   // XFADE now morphs parameters (BREAKDOWN scenes), not a filter sweep
    mp.drive     = getParam ("master_drive");
    // master FX + volume + soft-clip apply to the MAIN mix bus only (stems stay dry)
    auto mainBus = getBusBuffer (buffer, false, 0);
    // MIX-mode sidechain: duck the whole post-FX mix (reverb/delay/drive) just before the tape, kick +
    // tape exempt. In per-bus mode these are neutral (gain 1, kick already summed) so the FX run normally.
    masterFx.process (mainBus, mp, stepSamples, seqRun, revSendL, revSendR, delSendL, delSendR,
                      scMixMode ? scGainBuf.data() : nullptr,
                      scMixMode ? scKickL.data()   : nullptr,
                      scMixMode ? scKickR.data()   : nullptr,
                      fxGateBuf.data());
    uiTapeSpeed.store (masterFx.tapeSpeed());        // drive the cassette reels
    uiReelPhase.store ((float) masterFx.tapeReelPhase());   // actual reel angle (matches the audio)
    uiTapeStutterKick.store (masterFx.tapeStutterKicks());   // reel hitch on each stutter loop
    mainBus.applyGain (juce::jlimit (0.0f, 1.0f, master));
    // DJ EQ (3-band kill/boost) + 10-band analyzer for the OLED meters, on the final main bus
    djEq.setEq (getParam ("dj_eq_lo"), getParam ("dj_eq_mid"), getParam ("dj_eq_hi"));
    if (mainBus.getNumChannels() >= 2)
        djEq.process (mainBus.getWritePointer (0), mainBus.getWritePointer (1), mainBus.getNumSamples());
    else if (mainBus.getNumChannels() == 1)
        djEq.process (mainBus.getWritePointer (0), mainBus.getWritePointer (0), mainBus.getNumSamples());

    // DJ SCRATCH: MANUAL (hand on the record) or AUTOMATIC (algorithm locked to the clock).
    // Shelved for now (kDjEnabled=false): skip the whole block so the engine does ZERO work and records
    // nothing into the buffer. Flip DigilordAudioProcessor::kDjEnabled to true to revive the deck.
    if (kDjEnabled)
    {
        // The whole deck - AUTO scratch, AUTO gate AND the manual grab - is live only while the device is
        // PLAYING: seqRun is (host transport playing AND the RUN/PLAY button armed) in a host, or just the
        // RUN button in standalone. When PLAY is off (or the host is stopped) everything freezes: the record
        // parks and the audio passes straight through. No point scratching a track that isn't playing.
        // Only do any work while the deck is slid out - otherwise the block is skipped entirely (ZERO cost,
        // audio passes straight through). While shown, the deck ACCUMULATES its own continuous record buffer
        // (just like the tape) and only FREEZES that buffer when the record is grabbed/auto-scratched.
        const bool shown = uiScratchShown.load();
        // FLIP edges: freeze the buffer as-is the instant we slide out to VINYL; resume recording on the way back.
        if (shown && ! scratchWasShown) scratch.freezeSelf();
        if (! shown && scratchWasShown) scratch.thaw();
        scratchWasShown = shown;
        // SMPLR mode: point the deck at the SAMPLE instrument's buffer; relay any pending hot-cue jump
        scratch.smplr = getParam ("scratch_smplr") > 0.5f;
        if (scratch.smplr) scratch.setSmplrSample (sampler.data(), sampler.numSamples(), sampler.getFileRate());
        { const float cue = uiScratchCueReq.exchange (-1.0f); if (cue >= 0.0f) scratch.smplrCueReq = cue; }
        { const float sw  = uiScratchCueSweep.exchange (-1.0f); if (sw >= 0.0f) scratch.smplrSweepReq = sw; }
        if (shown)
        {
        // turntable: a mouse grab OR the host-mappable GRAB button, with the hand angle from the mouse or the JOG param
        const bool paramGrab = getParam ("scratch_grab") > 0.5f;
        const bool grab    = (uiScratchGrabbed.load() || paramGrab) && (seqRun || scratch.smplr);
        const bool autoScr = getParam ("scratch_auto_scratch") > 0.5f && seqRun && ! scratch.smplr;   // no LFO in SMPLR mode
        const float scratchHand = uiScratchGrabbed.load() ? uiScratchPos.load()
                                : (getParam ("scratch_jog") - 0.5f) * juce::MathConstants<float>::twoPi * 2.0f;   // JOG -> +/-2 revs
        const bool autoGt  = uiScratchAutoGate.load()    && seqRun;
        const double beatsPerSample = juce::jlimit (40.0, 220.0, tempo) / 60.0 / juce::jmax (1.0, sampleRate);
        // scratch clock: lock to the song beat when the transport plays, free-run otherwise, so the
        // automatic record motion and the crossfader gate land on the 16th-note grid
        if (seqRun && hasHostTransport) scratchBeat = ppqStart;
        const double beatPos0 = scratchBeat;
        const float  handGate = uiScratchXfade.load();
        const bool   active   = uiScratchShown.load();          // only affect audio while the deck is slid in
        // AUTO record LFO (triangle) rate. SYNC: a tempo-locked division incl. triplets. HZ: a free rate in
        // cycles/sec. RANDOM: re-pick a division every 0.5 s. All expressed as cycles-per-beat for the engine.
        static const float divRate[9] = { 0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f };
        //                                 1/1    1/2   1/4  1/4T  1/8  1/8T  1/16 1/16T 1/32   (cycles/beat)
        const bool  syncMode = getParam ("scratch_lfo_sync") > 0.5f;
        const float rateRaw  = getParam ("scratch_lfo_div");   // 0..1 knob
        const bool  lfoRand  = getParam ("scratch_lfo_random") > 0.5f;
        const double tempoSafe = juce::jlimit (40.0, 220.0, tempo);
        if (lfoRand && autoScr)
        {
            scratchRandCount += mainBus.getNumSamples();
            if (scratchRandCount >= (int) (0.5 * sampleRate))   // new random speed every 0.5 s
            { scratchRandCount = 0; scratchRandRate = divRate[scratchRng.nextInt (9)]; }
            scratch.autoRate = scratchRandRate;
        }
        else if (syncMode)
        {
            scratch.autoRate = divRate[juce::jlimit (0, 8, (int) std::round (rateRaw * 8.0f))];
            scratchRandCount = 0;
        }
        else   // HZ (free): 0..1 -> 0.1 .. 50 Hz exponential, converted to cycles/beat (tempo cancels in the engine)
        {
            const float hz = 0.1f * std::pow (500.0f, rateRaw);
            scratch.autoRate = hz * 60.0f / (float) tempoSafe;
            scratchRandCount = 0;
        }
        scratch.autoCentreSec = 0.1f + getParam ("scratch_recenter") * 9.0f;   // RECENTER: 0.1 .. ~9 s back in the buffer
        scratch.autoScrub = 0.5f + getParam ("scratch_lfo_depth") * 17.5f;     // DEPTH: at max the swing is ONE FULL record rotation (peak-to-peak 1.8 s)
        scratch.autoShape = getParam ("scratch_lfo_shape");                     // SHAPE: triangle -> shark fin
        // LINK: tie DEPTH to the LFO so pitch stays constant. pitch = slope = amplitude x rate, so a deeper
        // (bigger amplitude) swing must take proportionally LONGER - scale the rate by (min amplitude /
        // current), 1.0 at min depth down to ~1/36 at max, so the LFO slows as depth grows and the slope
        // (pitch) is unchanged. With LINK off, DEPTH and the LFO are independent (depth changes pitch).
        if (getParam ("scratch_lfo_link") > 0.5f)
            scratch.autoRate *= 0.5f / scratch.autoScrub;
        const bool  bMix  = getParam ("scratch_bmix") > 0.5f;   // B-mix: crossfader blends deck (A) vs dry main mix (B)
        // host-mappable cue triggers: a rising edge on scratch_cueN_hit jumps SMPLR playback to marker N
        { static const char* hitP[4] = { "scratch_cue1_hit", "scratch_cue2_hit", "scratch_cue3_hit", "scratch_cue4_hit" };
          static const char* posP[4] = { "scratch_cue1", "scratch_cue2", "scratch_cue3", "scratch_cue4" };
          for (int i = 0; i < 4; ++i)
          { const bool hi = getParam (hitP[i]) > 0.5f;
            if (hi && ! scratchCueHitPrev[i]) scratch.smplrCueReq = getParam (posP[i]);
            scratchCueHitPrev[i] = hi; } }
        const float xfPos = uiScratchXfadePos.load();      // raw crossfader 0 = A .. 1 = B
        if (mainBus.getNumChannels() >= 2)
            scratch.process (mainBus.getWritePointer (0), mainBus.getWritePointer (1), mainBus.getNumSamples(),
                             grab, scratchHand, handGate, autoScr, autoGt, active, beatPos0, beatsPerSample, bMix, xfPos, seqRun);
        else if (mainBus.getNumChannels() == 1)
            scratch.process (mainBus.getWritePointer (0), mainBus.getWritePointer (0), mainBus.getNumSamples(),
                             grab, scratchHand, handGate, autoScr, autoGt, active, beatPos0, beatsPerSample, bMix, xfPos, seqRun);
        scratchBeat += beatsPerSample * mainBus.getNumSamples();   // advance the free clock
        uiScratchXfadeNow.store (scratch.curGate);                 // let the UI crossfader follow the gate in AUTO
        uiScratchSmplrPos.store (scratch.smplr ? scratch.smplrNormPos() : -1.0f);   // cursor -> UI
        }   // if (shown)
        else if (! scratch.smplr)
        {
            // Deck parked on the TAPE: keep feeding the record buffer with the live mix (active = false ->
            // audio passes through UNTOUCHED, zero scratch effect) so the NEXT flip to vinyl freezes the
            // audio that is playing at that instant. Cheap: just a circular write per sample.
            const double bps = juce::jlimit (40.0, 220.0, tempo) / 60.0 / juce::jmax (1.0, sampleRate);
            if (mainBus.getNumChannels() >= 2)
                scratch.process (mainBus.getWritePointer (0), mainBus.getWritePointer (1), mainBus.getNumSamples(),
                                 false, 0.0f, 1.0f, false, false, false, 0.0, bps, false, 0.0f, seqRun);
            else if (mainBus.getNumChannels() == 1)
                scratch.process (mainBus.getWritePointer (0), mainBus.getWritePointer (0), mainBus.getNumSamples(),
                                 false, 0.0f, 1.0f, false, false, false, 0.0, bps, false, 0.0f, seqRun);
        }
    }
    // DJ SCRATCH platter angle for the display: the record only MOVES when scratched - it rocks back and
    // forth with the AUTO-SCRATCH LFO (left side up on the rise), follows the hand when grabbed, else holds.
    {
        if (scratch.smplr && uiScratchShown.load())
            uiScratchAngle.store ((float) scratch.smplrAngle);                       // SMPLR: platter spins at 33 1/3 rpm while playing
        else if (getParam ("scratch_auto_scratch") > 0.5f && uiScratchShown.load())
            // RECENTER rotates the CENTRE of the auto-scratch around the record (0..10 -> one full turn),
            // so the marker points at whatever spot in the buffer the oscillation is now centred on; the
            // LFO swing rocks around that centre.
            uiScratchAngle.store (getParam ("scratch_recenter") * juce::MathConstants<float>::twoPi
                                  + scratch.autoPos * scratch.autoScrub * 0.1745f);
        // (grabbed -> the display uses handAngle directly; idle -> the stored angle just holds)
    }
    for (int ch = 0; ch < mainBus.getNumChannels(); ++ch)
    {
        auto* w = mainBus.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            w[i] = std::tanh (w[i] * 1.2f) * 0.84f;
    }

    // --- drum MIDI out: send this block's drum hits (clamped within the block) ---
    for (const auto meta : drumMidiBuf)
        midi.addEvent (meta.getMessage(), juce::jmin (meta.samplePosition, numSamples - 1));
}

//==============================================================================
juce::AudioProcessorEditor* DigilordAudioProcessor::createEditor()
{
    return new DigilordAudioProcessorEditor (*this);
}

void DigilordAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // persist the SONG arrangement (per-block pattern / bars / times)
    {
        auto t = apvts.state.getOrCreateChildWithName ("songArrange", nullptr);
        juce::String pa, ba, ti;
        for (int i = 0; i < kSongBlocks; ++i)
        { if (i) { pa += ','; ba += ','; ti += ','; }
          pa += juce::String (songPat[i].load()); ba += juce::String (songBars[i].load()); ti += juce::String (songTimes[i].load()); }
        t.setProperty ("pat", pa, nullptr); t.setProperty ("bars", ba, nullptr); t.setProperty ("times", ti, nullptr);
    }
    foldLivePatternIntoState();   // fold drum grid + roll sequences in (they are not parameters)
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void DigilordAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
        reloadCustomKit();                   // re-read dropped custom-kit samples from saved paths
        // restore the SONG arrangement
        if (auto t = apvts.state.getChildWithName ("songArrange"); t.isValid())
        {
            auto pa = juce::StringArray::fromTokens (t.getProperty ("pat").toString(),   ",", "");
            auto ba = juce::StringArray::fromTokens (t.getProperty ("bars").toString(),  ",", "");
            auto ti = juce::StringArray::fromTokens (t.getProperty ("times").toString(), ",", "");
            for (int i = 0; i < kSongBlocks; ++i)
            { if (i < pa.size()) songPat[i].store (juce::jlimit (0, 16, pa[i].getIntValue()));
              if (i < ba.size()) songBars[i].store (juce::jlimit (1, 8, ba[i].getIntValue()));
              if (i < ti.size()) songTimes[i].store (juce::jlimit (0, 8, ti[i].getIntValue())); }
        }
        applyBreakdownGrids (apvts.state.getChildWithName ("liveGrids"));   // restore drum grid + roll sequences
        sendChangeMessage();                 // let an open editor refresh custom-kit slots
    }
}

void DigilordAudioProcessor::setCustomKitSample (int slot, const juce::String& fullPath)
{
    auto tree = apvts.state.getOrCreateChildWithName ("customKit", nullptr);
    tree.setProperty ("slot" + juce::String (slot), fullPath, nullptr);
    loadCustomSampleFile (slot, fullPath);        // actually read the audio so it plays
}

// Read a dropped audio file into a CUSTOM KIT lane buffer (mono-summed).
void DigilordAudioProcessor::loadCustomSampleFile (int slot, const juce::String& path)
{
    slot = juce::jlimit (0, 7, slot);
    customSample[slot].setSize (0, 0);            // empty by default (silent lane)
    if (path.isEmpty()) return;
    juce::File f (path);
    if (! f.existsAsFile()) return;
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
    if (rd == nullptr || rd->lengthInSamples < 2) return;
    juce::AudioBuffer<float> tmp ((int) rd->numChannels, (int) rd->lengthInSamples);
    rd->read (&tmp, 0, (int) rd->lengthInSamples, 0, true, true);
    auto& dst = customSample[slot];
    dst.setSize (1, (int) rd->lengthInSamples); dst.clear();
    for (int ch = 0; ch < tmp.getNumChannels(); ++ch)
        dst.addFrom (0, 0, tmp, ch, 0, tmp.getNumSamples(), 1.0f / juce::jmax (1, tmp.getNumChannels()));
    customRate[slot] = rd->sampleRate > 0 ? rd->sampleRate : 48000.0;
}

void DigilordAudioProcessor::reloadCustomKit()
{
    for (int s = 0; s < 8; ++s) loadCustomSampleFile (s, getCustomKitSample (s));
}

juce::String DigilordAudioProcessor::getCustomKitSample (int slot) const
{
    auto tree = apvts.state.getChildWithName ("customKit");
    return tree.isValid() ? tree.getProperty ("slot" + juce::String (slot)).toString() : juce::String();
}

void DigilordAudioProcessor::setRollSample (const juce::String& fullPath)
{
    apvts.state.getOrCreateChildWithName ("rollSample", nullptr).setProperty ("path", fullPath, nullptr);
}

void DigilordAudioProcessor::setBreakSample (const juce::String& fullPath)
{
    apvts.state.getOrCreateChildWithName ("breakSmp", nullptr).setProperty ("path", fullPath, nullptr);
}

juce::String DigilordAudioProcessor::getBreakSample() const
{
    auto tree = apvts.state.getChildWithName ("breakSmp");
    return tree.isValid() ? tree.getProperty ("path").toString() : juce::String();
}

juce::String DigilordAudioProcessor::getRollSample() const
{
    auto tree = apvts.state.getChildWithName ("rollSample");
    return tree.isValid() ? tree.getProperty ("path").toString() : juce::String();
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DigilordAudioProcessor();
}
