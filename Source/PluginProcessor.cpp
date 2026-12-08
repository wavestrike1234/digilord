#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
DigilordAudioProcessor::DigilordAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    isStandalone = (wrapperType == wrapperType_Standalone);

    const int n[16] { 48,-1,51,-1,55,-1,48,-1, 53,-1,48,-1,46,-1,48,-1 };
    const int k[16] { 1,0,0,0, 0,0,0,0, 1,0,0,0, 0,0,1,0 };
    const int s[16] { 0,0,0,0, 1,0,0,0, 0,0,0,0, 1,0,0,0 };
    const int h[16] { 1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,1 };
    for (int i = 0; i < 16; ++i)
    {
        noteSeq[i].store (n[i]); kickSeq[i].store (k[i]);
        snrSeq[i].store (s[i]);  hatSeq[i].store (h[i]);
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout
DigilordAudioProcessor::createParameterLayout()
{
    using P = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto add = [&params] (const char* id, const char* name, R range, float def)
    {
        params.push_back (std::make_unique<P> (id, name, range, def));
    };
    auto u   = [] { return R (0.0f, 1.0f); };                 // unit 0..1
    auto bip = [] { return R (-1.0f, 1.0f); };                // bipolar

    // ---- SYNTHESIZER voice (VCO / VCF / VCA / ENV / SOURCE MIX) ----
    add ("cutoff",  "Cutoff",    R (20.0f, 12000.0f, 1.0f, 0.3f), 1800.0f);
    add ("reso",    "Resonance", u(), 0.28f);
    add ("drive",   "Drive",     u(), 0.25f);
    add ("attack",  "Attack",    R (1.0f, 500.0f, 1.0f, 0.4f),  5.0f);
    add ("decay",   "Decay",     R (1.0f, 1000.0f, 1.0f, 0.4f), 200.0f);
    add ("sustain", "Sustain",   u(), 0.65f);
    add ("release", "Release",   R (1.0f, 2000.0f, 1.0f, 0.4f), 300.0f);
    add ("sub",     "Sub",       u(), 0.7f);
    add ("pulse",   "Pulse",     u(), 0.5f);
    add ("pwm",     "PWM",       u(), 0.25f);
    add ("noise",   "Noise",     u(), 0.0f);
    add ("hpf",     "HPF",       u(), 0.0f);
    add ("chorus",  "Chorus",    u(), 0.5f);     // Juno-60 chorus mix
    add ("porta",   "Portamento",u(), 0.0f);
    add ("transpose","Transpose",R (-24.0f, 24.0f, 1.0f), 0.0f);
    add ("mod",     "Mod",       u(), 0.0f);
    add ("octjump", "Oct Jump",  R (0.0f, 2.0f, 1.0f), 0.0f);
    add ("tbmode",  "TB Mode",   R (0.0f, 1.0f, 1.0f), 0.0f);
    add ("vca",     "VCA",       u(), 0.85f);

    // ---- MIX / MASTER / TRANSPORT ----
    add ("synth",   "Synth Lvl", u(), 0.85f);
    add ("drum",    "Drum Lvl",  u(), 0.9f);
    add ("gain",    "Master",    u(), 0.8f);
    add ("tempo",   "Tempo",     R (40.0f, 200.0f, 0.1f), 128.0f);

    // ---- FX: REVERB / DELAY / GATE ----
    add ("rev_size", "Reverb Size", u(), 0.4f);
    add ("rev_decay","Reverb Decay",u(), 0.5f);
    add ("rev_tone", "Reverb Tone", u(), 0.5f);
    add ("rev_mix",  "Reverb Mix",  u(), 0.0f);
    add ("dly_time", "Delay Time",  u(), 0.375f);
    add ("dly_fb",   "Delay Fdbk",  u(), 0.35f);
    add ("dly_tone", "Delay Tone",  u(), 0.5f);
    add ("dly_mix",  "Delay Mix",   u(), 0.0f);
    add ("gate_rate","Gate Rate",   u(), 0.5f);
    add ("gate_dep", "Gate Depth",  u(), 0.0f);
    add ("gate_shp", "Gate Shape",  u(), 0.5f);
    add ("gate_mix", "Gate Mix",    u(), 1.0f);

    // ---- ARPEGGIO ----
    add ("arp_on",   "Arp On",   R (0.0f, 1.0f, 1.0f), 0.0f);
    add ("arp_rate", "Arp Rate", u(), 0.5f);
    add ("arp_oct",  "Arp Oct",  R (1.0f, 4.0f, 1.0f), 1.0f);
    add ("arp_gate", "Arp Gate", u(), 0.6f);

    // ---- TRANSPOSER (5 steps) ----
    for (int i = 1; i <= 5; ++i)
        add (("tr" + std::to_string (i)).c_str(),
             ("Transpose " + std::to_string (i)).c_str(), bip(), 0.0f);

    // ---- TIME ----
    add ("swing",    "Swing",     u(), 0.5f);
    add ("humanize", "Humanize",  u(), 0.0f);
    add ("steplen",  "Step Len",  u(), 0.5f);

    // ---- DJ FILTER (master) ----
    add ("dj_cut",  "DJ Filter", bip(), 0.0f);   // -1 LP .. 0 off .. +1 HP
    add ("dj_res",  "DJ Reso",   u(), 0.2f);

    // ---- SIDECHAIN ----
    add ("sc_src",  "SC Source", R (0.0f, 3.0f, 1.0f), 0.0f);
    add ("sc_tgt",  "SC Target", R (0.0f, 3.0f, 1.0f), 0.0f);
    add ("sc_rel",  "SC Release",u(), 0.4f);
    add ("sc_dep",  "SC Depth",  u(), 0.0f);

    // ---- MASTER key / scale ----
    add ("key",     "Key",       R (0.0f, 11.0f, 1.0f), 0.0f);
    add ("scale",   "Scale",     R (0.0f, 7.0f, 1.0f),  0.0f);

    // ---- TAPE ----
    add ("tape_wow", "Tape Wow",     u(), 0.2f);
    add ("tape_flut","Tape Flutter", u(), 0.2f);
    add ("tape_sat", "Tape Sat",     u(), 0.2f);
    add ("tape_mix", "Tape Mix",     u(), 0.0f);

    // ---- CROSSFADER (breakdown morph A/B/C/D) ----
    add ("xfade",   "Crossfader", u(), 0.0f);

    return { params.begin(), params.end() };
}

//==============================================================================
void DigilordAudioProcessor::prepareToPlay (double sr, int samplesPerBlock)
{
    sampleRate  = sr;
    stepSamples = sr * 60.0 / 128.0 / 4.0;
    stepCounter = 0.0;
    step = 0; seqNote = -1;

    juno.prepare (sr, samplesPerBlock);
    junoBuf.setSize (2, samplesPerBlock);
    kick = snare = hat = {};
}

bool DigilordAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

//==============================================================================
void DigilordAudioProcessor::triggerDrum (DrumVoice& d, int type)
{
    d.type = type; d.t = 0.0; d.phase = 0.0; d.active = true;
}

float DigilordAudioProcessor::renderDrum (DrumVoice& d)
{
    if (! d.active) return 0.0f;
    const double sr = sampleRate;
    float out = 0.0f;

    if (d.type == 0) // kick
    {
        const double f = 48.0 + 110.0 * std::exp (-d.t * 36.0);
        const float  a = (float) std::exp (-d.t * 15.0);
        out = std::sin ((float) (2.0 * juce::MathConstants<double>::pi * d.phase)) * a;
        d.phase += f / sr;
        if (a < 0.001f) d.active = false;
    }
    else if (d.type == 1) // snare
    {
        const float a = (float) std::exp (-d.t * 20.0);
        const float n = rng.nextFloat() * 2.0f - 1.0f;
        const float tone = std::sin ((float) (2.0 * juce::MathConstants<double>::pi * d.phase)) * 0.4f;
        d.phase += 190.0 / sr;
        out = (n * 0.7f + tone) * a;
        if (a < 0.001f) d.active = false;
    }
    else // hat
    {
        const float a = (float) std::exp (-d.t * 90.0);
        out = (rng.nextFloat() * 2.0f - 1.0f) * a * 0.6f;
        if (a < 0.001f) d.active = false;
    }

    d.t += 1.0 / sr;
    return out;
}

void DigilordAudioProcessor::advanceStep()
{
    step = (step + 1) % 16;
    currentStep.store (step);

    const int note = noteSeq[step].load();
    if (seqNote >= 0) { juno.noteOff (seqNote); seqNote = -1; }
    if (note >= 0)    { juno.noteOn (note); seqNote = note; }

    if (kickSeq[step].load()) triggerDrum (kick, 0);
    if (snrSeq [step].load()) triggerDrum (snare, 1);
    if (hatSeq [step].load()) triggerDrum (hat, 2);
}

//==============================================================================
void DigilordAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                           juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    // --- live MIDI into the Juno engine ---
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn())       juno.noteOn (m.getNoteNumber());
        else if (m.isNoteOff()) juno.noteOff (m.getNoteNumber());
    }

    // --- transport / tempo ---
    double tempo = getParam ("tempo");
    bool hostPlaying = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm()) tempo = *bpm;
            hostPlaying = pos->getIsPlaying();
        }

    const bool seqRun = hostPlaying || isStandalone;
    running.store (seqRun);
    stepSamples = sampleRate * 60.0 / juce::jlimit (40.0, 220.0, tempo) / 4.0;

    if (! seqRun && seqNote >= 0) { juno.noteOff (seqNote); seqNote = -1; }

    // --- Juno params ---
    dljuno::Params jp;
    jp.cutoff = getParam ("cutoff");
    jp.reso   = getParam ("reso");
    jp.sub    = getParam ("sub");
    jp.pulse  = getParam ("pulse");
    jp.pwm    = getParam ("pwm");
    jp.noise  = getParam ("noise");
    jp.hpf    = getParam ("hpf");
    jp.drive  = getParam ("drive");
    jp.atk    = getParam ("attack")  / 1000.0f;
    jp.dec    = getParam ("decay")   / 1000.0f;
    jp.sus    = getParam ("sustain");
    jp.rel    = getParam ("release") / 1000.0f;

    // --- drums into a scratch buffer, advancing the sequencer clock per sample ---
    juce::HeapBlock<float> drumScratch (numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        if (seqRun)
        {
            if (stepCounter <= 0.0) { advanceStep(); stepCounter += stepSamples; }
            stepCounter -= 1.0;
        }
        drumScratch[i] = renderDrum (kick) + renderDrum (snare) + renderDrum (hat);
    }

    // --- Juno synth into its stereo buffer ---
    junoBuf.setSize (2, numSamples, false, false, true);
    junoBuf.clear();
    juno.renderBlock (junoBuf, jp, getParam ("chorus"));

    // --- mix to output ---
    const float synthLvl = getParam ("synth");
    const float drumLvl  = getParam ("drum");
    const float master   = getParam ("gain");
    const int   numCh    = buffer.getNumChannels();
    const float* jL = junoBuf.getReadPointer (0);
    const float* jR = junoBuf.getReadPointer (junoBuf.getNumChannels() > 1 ? 1 : 0);

    for (int i = 0; i < numSamples; ++i)
    {
        const float d = drumScratch[i] * drumLvl;
        const float l = (jL[i] * synthLvl + d) * master;
        const float r = (jR[i] * synthLvl + d) * master;
        if (numCh > 0) buffer.getWritePointer (0)[i] += l;
        if (numCh > 1) buffer.getWritePointer (1)[i] += r;
    }
}

//==============================================================================
juce::AudioProcessorEditor* DigilordAudioProcessor::createEditor()
{
    return new DigilordAudioProcessorEditor (*this);
}

void DigilordAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void DigilordAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DigilordAudioProcessor();
}
