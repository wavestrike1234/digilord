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
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    juce::Rectangle<int> stepColumn (int col) const;
    juce::Rectangle<int> drumCell (int row, int col) const;
    juce::Rectangle<int> noteCell (int note, int col) const;
    void updateDisplayHover (juce::Point<int>);
    std::atomic<int>* rowData (int row) const; // which processor pattern a grid row edits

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
    juce::Rectangle<int> rJuno, rSynth, rEnv, rMix, rSeq, rDisplay, rSteps, rPitch, rDrums;

    static constexpr int kSteps = 16, kDrums = 3;
    static constexpr int kLowNote = 46, kHighNote = 60;
    int lastStep = -1, hoverStep = -1, hoverLane = -1;
    bool lastRunning = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DigilordAudioProcessorEditor)
};
