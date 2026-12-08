#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "DigilordParams.h"

//==============================================================================
DigilordAudioProcessor::DigilordAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    isStandalone = (wrapperType == wrapperType_Standalone);

    const int n[16] { 48,-1,51,-1,55,-1,48,-1, 53,-1,48,-1,46,-1,48,-1 };
    for (int i = 0; i < 16; ++i) noteSeq[i].store (n[i]);

    // default drum pattern: lanes 0=Kick 1=Rim 2=Snare 3=Clap 4=C.Hat 5=O.Hat 6=Cowb 7=Samp
    const int def[8][16] = {
        {1,0,0,0, 0,0,0,0, 1,0,0,0, 0,0,1,0},  // kick
        {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0},  // rim
        {0,0,0,0, 1,0,0,0, 0,0,0,0, 1,0,0,0},  // snare
        {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0},  // clap
        {1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,1},  // closed hat
        {0,0,0,0, 0,0,1,0, 0,0,0,0, 0,0,1,0},  // open hat
        {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0},  // cowbell
        {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0},  // samp
    };
    for (int l = 0; l < 8; ++l)
        for (int i = 0; i < 16; ++i)
            drumGrid[l][i].store (def[l][i]);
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
            default: // Knob, Number
                params.push_back (std::make_unique<juce::AudioParameterFloat> (
                    pid, d.name, R (d.mn, d.mx), d.def));
                break;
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
    stepSamples = sr * 60.0 / 128.0 / 4.0;
    stepCounter = 0.0;
    step = 0; seqNote = -1;

    juno.prepare (sr, samplesPerBlock);
    junoBuf.setSize (2, samplesPerBlock);
    sh101.prepare (sr, samplesPerBlock);
    sh101Buf.setSize (2, samplesPerBlock);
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
    const int av = uiActiveVoice.load();
    if (seqNote >= 0) { juno.noteOff (seqNote); sh101.noteOff (seqNote); seqNote = -1; }
    if (note >= 0)
    {
        if (av == 2) sh101.noteOn (note);   // MELODY -> SH-101
        else         juno.noteOn (note);    // CHORDS -> Juno
        seqNote = note;
    }

    if (drumGrid[0][step].load()) { triggerDrum (kick, 0); scEnv = 1.0f; }  // Kick (also fires sidechain duck)
    if (drumGrid[2][step].load()) triggerDrum (snare, 1);  // Snare
    if (drumGrid[4][step].load()) triggerDrum (hat, 2);    // Closed hat
}

//==============================================================================
void DigilordAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                           juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    // --- live MIDI into the selected voice's engine (CHORDS->Juno, MELODY->SH-101) ---
    const int activeVoice = uiActiveVoice.load();
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn())       { if (activeVoice == 2) sh101.noteOn (m.getNoteNumber());  else juno.noteOn (m.getNoteNumber()); }
        else if (m.isNoteOff()) { if (activeVoice == 2) sh101.noteOff (m.getNoteNumber()); else juno.noteOff (m.getNoteNumber()); }
    }

    // --- transport / tempo ---
    double tempo = 120.0;
    bool hostPlaying = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm()) tempo = *bpm;
            hostPlaying = pos->getIsPlaying();
        }

    const bool seqRun = hostPlaying || uiRun.load();
    running.store (seqRun);
    stepSamples = sampleRate * 60.0 / juce::jlimit (40.0, 220.0, tempo) / 4.0;

    if (! seqRun && seqNote >= 0) { juno.noteOff (seqNote); sh101.noteOff (seqNote); seqNote = -1; }

    // --- CHORDS voice -> Juno engine ---
    dljuno::Params jp;
    jp.cutoff = 30.0f + getParam ("chords_vcf_freq") * 12000.0f;
    jp.reso   = getParam ("chords_vcf_res");
    jp.sub    = getParam ("chords_sub");
    jp.pulse  = getParam ("chords_pulse");
    jp.pwm    = getParam ("chords_pwm");
    jp.noise  = getParam ("chords_noise");
    jp.hpf    = getParam ("chords_hpf");
    jp.drive  = getParam ("master_drive");
    jp.atk    = 0.001f + getParam ("chords_attack")  * 0.4f;
    jp.dec    = 0.010f + getParam ("chords_decay")   * 0.6f;
    jp.sus    = getParam ("chords_sustain");
    jp.rel    = 0.010f + getParam ("chords_release") * 0.8f;

    // --- MELODY voice -> SH-101 engine ---
    dlsh101::Params sp;
    sp.cutoff  = juce::jlimit (30.0f, 16000.0f, getParam ("melody_cutoff"));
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
    sp.atk     = 0.001f + getParam ("melody_a") * 0.4f;
    sp.dec     = 0.010f + getParam ("melody_d") * 0.6f;
    sp.sus     = getParam ("melody_s");
    sp.rel     = 0.010f + getParam ("melody_r") * 0.8f;
    sp.glide   = getParam ("melody_glide");
    sp.lfoRate = 0.1f + getParam ("melody_rate");
    sp.lfoWave = (int) std::round (getParam ("melody_lfo_wave"));
    sp.mod     = getParam ("melody_vib");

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

    // --- CHORDS (Juno) + MELODY (SH-101) into their stereo buffers ---
    junoBuf.setSize (2, numSamples, false, false, true);  junoBuf.clear();
    juno.renderBlock (junoBuf, jp, getParam ("chords_chorus") > 0.5f ? 0.5f : 0.0f);
    sh101Buf.setSize (2, numSamples, false, false, true); sh101Buf.clear();
    sh101.renderBlock (sh101Buf, sp, 0.0f);

    // --- mix to output ---
    const float chordsLvl = getParam ("chords_vca_level");
    const float melodyLvl = juce::Decibels::decibelsToGain (juce::jlimit (-70.0f, 6.0f, getParam ("melody_level")));
    const float drumLvl   = 0.9f;
    const float master    = getParam ("master_volume");
    const int   numCh     = buffer.getNumChannels();
    const float* jL = junoBuf.getReadPointer (0);
    const float* jR = junoBuf.getReadPointer (junoBuf.getNumChannels() > 1 ? 1 : 0);
    const float* sL = sh101Buf.getReadPointer (0);
    const float* sR = sh101Buf.getReadPointer (sh101Buf.getNumChannels() > 1 ? 1 : 0);

    // --- sidechain duck: kick-triggered envelope with exponential release ---
    const float scDepth   = getParam ("sidechain_depth");
    const float scRelMs   = juce::jlimit (10.0f, 1000.0f, getParam ("sidechain_release"));
    const float scCoef    = std::exp (-1.0f / (float) (scRelMs * 0.001 * sampleRate));
    const int   scTarget  = (int) std::round (getParam ("sidechain_target"));  // 0 synths 1 drums 2 all 3 off
    float scPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float duck = (scTarget == 3) ? 0.0f : scDepth * scEnv;   // 0..depth gain reduction
        const float gSyn = (scTarget == 1) ? 1.0f : (1.0f - duck);     // ducks synths (and 'all')
        const float gDrm = (scTarget == 0 || scTarget == 3) ? 1.0f : (1.0f - duck); // ducks drums for 'drums'/'all'
        const float d = drumScratch[i] * drumLvl * gDrm;
        const float l = ((jL[i] * chordsLvl + sL[i] * melodyLvl) * gSyn + d) * master;
        const float r = ((jR[i] * chordsLvl + sR[i] * melodyLvl) * gSyn + d) * master;
        if (numCh > 0) buffer.getWritePointer (0)[i] += l;
        if (numCh > 1) buffer.getWritePointer (1)[i] += r;
        scPeak = juce::jmax (scPeak, duck);
        scEnv *= scCoef;
    }
    scReduction.store (scPeak);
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
    {
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
        sendChangeMessage();                 // let an open editor refresh custom-kit slots
    }
}

void DigilordAudioProcessor::setCustomKitSample (int slot, const juce::String& fullPath)
{
    auto tree = apvts.state.getOrCreateChildWithName ("customKit", nullptr);
    tree.setProperty ("slot" + juce::String (slot), fullPath, nullptr);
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
