#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "DigilordLookAndFeel.h"

//==============================================================================
class DigilordAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer
{
public:
    explicit DigilordAudioProcessorEditor (DigilordAudioProcessor&);
    ~DigilordAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    struct Knob
    {
        juce::Slider slider;
        juce::Label  label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    Knob& addKnob (const juce::String& paramId, const juce::String& text);

    DigilordAudioProcessor& proc;
    DigilordLookAndFeel lnf;

    juce::OwnedArray<Knob> knobs;

    // section rectangles filled in resized()
    juce::Rectangle<int> rJuno, rSynth, rEnv, rMix, rSeq;

    int lastStep = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DigilordAudioProcessorEditor)
};
