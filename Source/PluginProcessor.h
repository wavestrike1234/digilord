#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "JunoVoice.h"

//==============================================================================
// DIGILORD — groovebox synth.
// Synth engine: Juno-60 flavoured poly voice (see JunoVoice.h), played by MIDI
// and by an internal 16-step sequencer, plus kick/snare/hat drums.
//==============================================================================
class DigilordAudioProcessor : public juce::AudioProcessor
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
    bool producesMidi() const override { return false; }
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

    std::atomic<int>  currentStep { 0 };
    std::atomic<bool> running     { false };

private:
    float getParam (const char* id) const
    {
        if (auto* p = apvts.getRawParameterValue (id)) return p->load();
        return 0.0f;
    }

    void advanceStep();

    double sampleRate  = 44100.0;
    double stepSamples = 0.0;
    double stepCounter = 0.0;
    int    step        = 0;
    int    seqNote     = -1;
    bool   isStandalone = false;

    dljuno::Engine juno;
    juce::AudioBuffer<float> junoBuf;

    // ---- drum voices ----
    struct DrumVoice { int type = 0; double t = 0.0; double phase = 0.0; bool active = false; };
    DrumVoice kick, snare, hat;
    juce::Random rng;

    // ---- patterns (16 steps) ----
    int noteSeq[16] { 48,-1,51,-1,55,-1,48,-1, 53,-1,48,-1,46,-1,48,-1 };
    int kickSeq[16] { 1,0,0,0, 0,0,0,0, 1,0,0,0, 0,0,1,0 };
    int snrSeq [16] { 0,0,0,0, 1,0,0,0, 0,0,0,0, 1,0,0,0 };
    int hatSeq [16] { 1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,1 };

    void triggerDrum (DrumVoice& d, int type);
    float renderDrum (DrumVoice& d);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DigilordAudioProcessor)
};
