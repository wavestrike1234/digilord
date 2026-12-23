#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DigilordLookAndFeel.h"

//==============================================================================
// A single on/off LED (no label): lit when the backing parameter is on, dark
// when off.  Click to toggle.  Used for simple switch params like DCO PULSE/SAW.
//==============================================================================
class LedToggle : public juce::Component
{
public:
    explicit LedToggle (juce::RangedAudioParameter& p)
    {
        setInterceptsMouseClicks (true, false);
        setMouseCursor (juce::MouseCursor::NormalCursor);
        attachment = std::make_unique<juce::ParameterAttachment> (p,
            [this] (float v) { on = v > 0.5f; repaint(); });
        attachment->sendInitialUpdate();
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (attachment) attachment->setValueAsCompleteGesture (on ? 0.0f : 1.0f);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        const float d = juce::jmin (b.getWidth(), b.getHeight()) * 0.62f;
        auto led = juce::Rectangle<float> (d, d).withCentre (b.getCentre());
        DigilordLookAndFeel::drawLed (g, led, on, dl::componentHue (*this));
    }

private:
    bool on { false };
    std::unique_ptr<juce::ParameterAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LedToggle)
};
