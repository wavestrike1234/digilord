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
        if (on)
        {
            g.setColour (juce::Colour (0xffff2a1a).withAlpha (0.35f));
            g.fillEllipse (led.expanded (3.0f));
        }
        g.setColour (on ? juce::Colour (0xffff3326) : juce::Colour (0xff4a1613));
        g.fillEllipse (led);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawEllipse (led, 0.8f);
    }

private:
    bool on { false };
    std::unique_ptr<juce::ParameterAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LedToggle)
};
