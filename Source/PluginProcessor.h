#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

//==============================================================================
// DIGILORD — groovebox synth. v0.1: internal 16-step sequencer drives a mono
// synth voice (saw + sub through a ladder filter + ADSR) plus kick/snare/hat
// drums. Clocked by the host transport when playing, free-running otherwise.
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
    double getTailLengthSeconds() const override { return 1.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // state the editor reads for its LEDs / step indicator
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
    double stepSamples = 0.0;     // samples per 16th-note step
    double stepCounter = 0.0;
    int    step        = 0;
    bool   isStandalone = false;

    // ---- mono synth voice ----
    bool   voiceOn   = false;
    double oscPhase  = 0.0;
    double subPhase  = 0.0;
    double voiceFreq = 0.0;
    juce::ADSR env;
    juce::ADSR::Parameters envParams;
    juce::dsp::LadderFilter<float> ladder;
    juce::AudioBuffer<float> synthBuf;

    // ---- drum voices ----
    struct DrumVoice { int type = 0; double t = 0.0; double phase = 0.0; bool active = false; };
    DrumVoice kick, snare, hat;
    juce::Random rng;

    // ---- patterns (16 steps) ----
    int bassSeq[16] { 36,-1,39,-1,43,-1,36,-1, 41,-1,36,-1,34,-1,36,-1 };
    int kickSeq[16] { 1,0,0,0, 0,0,0,0, 1,0,0,0, 0,0,1,0 };
    int snrSeq [16] { 0,0,0,0, 1,0,0,0, 0,0,0,0, 1,0,0,0 };
    int hatSeq [16] { 1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,1 };

    void triggerDrum (DrumVoice& d, int type);
    float renderDrum (DrumVoice& d);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DigilordAudioProcessor)
};
