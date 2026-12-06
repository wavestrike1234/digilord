#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
DigilordAudioProcessor::DigilordAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    isStandalone = (wrapperType == wrapperType_Standalone);
}

juce::AudioProcessorValueTreeState::ParameterLayout
DigilordAudioProcessor::createParameterLayout()
{
    using P = juce::AudioParameterFloat;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<P> ("gain",    "Master",    juce::NormalisableRange<float>(0.0f, 1.0f), 0.8f));
    params.push_back (std::make_unique<P> ("cutoff",  "Cutoff",    juce::NormalisableRange<float>(20.0f, 12000.0f, 1.0f, 0.3f), 1800.0f));
    params.push_back (std::make_unique<P> ("reso",    "Resonance", juce::NormalisableRange<float>(0.0f, 1.0f), 0.3f));
    params.push_back (std::make_unique<P> ("drive",   "Drive",     juce::NormalisableRange<float>(0.0f, 1.0f), 0.25f));
    params.push_back (std::make_unique<P> ("attack",  "Attack",    juce::NormalisableRange<float>(1.0f, 500.0f, 1.0f, 0.4f), 5.0f));
    params.push_back (std::make_unique<P> ("decay",   "Decay",     juce::NormalisableRange<float>(1.0f, 1000.0f, 1.0f, 0.4f), 180.0f));
    params.push_back (std::make_unique<P> ("sustain", "Sustain",   juce::NormalisableRange<float>(0.0f, 1.0f), 0.6f));
    params.push_back (std::make_unique<P> ("release", "Release",   juce::NormalisableRange<float>(1.0f, 1500.0f, 1.0f, 0.4f), 220.0f));
    params.push_back (std::make_unique<P> ("synth",   "Synth Lvl", juce::NormalisableRange<float>(0.0f, 1.0f), 0.8f));
    params.push_back (std::make_unique<P> ("drum",    "Drum Lvl",  juce::NormalisableRange<float>(0.0f, 1.0f), 0.9f));
    params.push_back (std::make_unique<P> ("tempo",   "Tempo",     juce::NormalisableRange<float>(40.0f, 200.0f, 0.1f), 128.0f));

    return { params.begin(), params.end() };
}

//==============================================================================
void DigilordAudioProcessor::prepareToPlay (double sr, int samplesPerBlock)
{
    sampleRate  = sr;
    stepSamples = sr * 60.0 / 128.0 / 4.0;
    stepCounter = 0.0;
    step = 0;

    env.setSampleRate (sr);

    juce::dsp::ProcessSpec spec { sr, (juce::uint32) samplesPerBlock, 1 };
    ladder.prepare (spec);
    ladder.setMode (juce::dsp::LadderFilterMode::LPF24);
    ladder.reset();

    synthBuf.setSize (1, samplesPerBlock);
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
        const double f  = 48.0 + 110.0 * std::exp (-d.t * 36.0);
        const float  a  = (float) std::exp (-d.t * 15.0);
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

    const int note = bassSeq[step];
    if (note >= 0)
    {
        voiceFreq = 440.0 * std::pow (2.0, (note - 69) / 12.0);
        voiceOn = true;
        env.noteOn();
    }
    else
    {
        env.noteOff();
    }

    if (kickSeq[step]) triggerDrum (kick, 0);
    if (snrSeq [step]) triggerDrum (snare, 1);
    if (hatSeq [step]) triggerDrum (hat, 2);
}

//==============================================================================
void DigilordAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                           juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    // --- transport / tempo ---
    double tempo = getParam ("tempo");
    bool hostPlaying = false;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm())      tempo = *bpm;
            hostPlaying = pos->getIsPlaying();
        }
    }
    const bool seqRun = hostPlaying || isStandalone;
    running.store (seqRun);
    stepSamples = sampleRate * 60.0 / juce::jlimit (40.0, 220.0, tempo) / 4.0;

    // --- envelope params ---
    envParams.attack  = getParam ("attack")  / 1000.0f;
    envParams.decay   = getParam ("decay")   / 1000.0f;
    envParams.sustain = getParam ("sustain");
    envParams.release = getParam ("release") / 1000.0f;
    env.setParameters (envParams);

    // --- render synth into mono buffer, drums into local accumulation ---
    synthBuf.setSize (1, numSamples, false, false, true);
    synthBuf.clear();
    float* sb = synthBuf.getWritePointer (0);

    juce::HeapBlock<float> drumScratch (numSamples);
    for (int i = 0; i < numSamples; ++i) drumScratch[i] = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        if (seqRun)
        {
            if (stepCounter <= 0.0)
            {
                advanceStep();
                stepCounter += stepSamples;
            }
            stepCounter -= 1.0;
        }

        // synth oscillator (saw + square sub)
        float s = 0.0f;
        const float e = env.getNextSample();
        if (e > 0.0001f)
        {
            const float saw = 2.0f * (float) oscPhase - 1.0f;
            const float sub = (subPhase < 0.5 ? 1.0f : -1.0f);
            s = (saw * 0.6f + sub * 0.5f) * e;
            oscPhase += voiceFreq / sampleRate;
            if (oscPhase >= 1.0) oscPhase -= 1.0;
            subPhase += (voiceFreq * 0.5) / sampleRate;
            if (subPhase >= 1.0) subPhase -= 1.0;
        }
        sb[i] = s;

        drumScratch[i] = renderDrum (kick) + renderDrum (snare) + renderDrum (hat);
    }

    // --- filter the synth ---
    ladder.setCutoffFrequencyHz (juce::jlimit (20.0f, 16000.0f, getParam ("cutoff")));
    ladder.setResonance (juce::jlimit (0.0f, 0.95f, getParam ("reso")));
    ladder.setDrive (1.0f + getParam ("drive") * 6.0f);
    {
        juce::dsp::AudioBlock<float> block (synthBuf);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        ladder.process (ctx);
    }

    // --- mix to stereo output ---
    const float synthLvl = getParam ("synth");
    const float drumLvl  = getParam ("drum");
    const float master   = getParam ("gain");
    const int   numCh    = buffer.getNumChannels();

    for (int i = 0; i < numSamples; ++i)
    {
        float out = (sb[i] * synthLvl + drumScratch[i] * drumLvl) * master;
        for (int ch = 0; ch < numCh; ++ch)
            buffer.getWritePointer (ch)[i] += out;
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
