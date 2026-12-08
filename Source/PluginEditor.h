#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "DigilordLookAndFeel.h"
#include <vector>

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

private:
    void timerCallback() override;
    juce::Rectangle<int> cellRect (int row, int col) const;
    std::atomic<int>* rowData (int row) const;

    struct Knob
    {
        juce::Slider slider;
        juce::Label  label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    // A titled panel holding a row (or rows) of knobs.
    struct Panel
    {
        juce::String title;
        juce::Rectangle<int> bounds;      // set in resized()
        std::vector<int> knobIdx;         // indices into `knobs`
        int cols = 0;                     // knobs per row (0 => all on one row)
    };

    int  addKnob (const juce::String& paramId, const juce::String& text);
    Panel& addPanel (const juce::String& title, int cols,
                     std::vector<std::pair<juce::String, juce::String>> items);
    void layoutPanel (const Panel& p);

    DigilordAudioProcessor& proc;
    DigilordLookAndFeel lnf;

    juce::OwnedArray<Knob> knobs;
    std::vector<Panel>     panels;

    // the crossfader is a real vertical fader, not a knob
    juce::Slider xfader;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xfadeAttach;
    juce::Rectangle<int> rXfade, rSeq, rGrid;

    static constexpr int kRows = 4; // NOTE, KICK, SNR, HAT
    int lastStep = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DigilordAudioProcessorEditor)
};
