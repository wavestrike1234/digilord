#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DigilordLookAndFeel.h"

//==============================================================================
// ARP custom pattern: a row of eight clickable LEDs, each backed by an
// arp_step_N parameter.  Clicking a LED toggles that step on/off.
//==============================================================================
class ArpPatternLeds : public juce::Component
{
public:
    explicit ArpPatternLeds (std::array<juce::RangedAudioParameter*, 8> params)
    {
        for (int i = 0; i < 8; ++i)
        {
            if (params[i] == nullptr) continue;
            attachments[i] = std::make_unique<juce::ParameterAttachment> (*params[i],
                [this, i] (float v) { on[i] = v > 0.5f; repaint(); });
            attachments[i]->sendInitialUpdate();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = ledAt (e.position);
        if (i >= 0 && attachments[i] != nullptr)
            attachments[i]->setValueAsCompleteGesture (on[i] ? 0.0f : 1.0f);
    }

    void paint (juce::Graphics& g) override
    {
        const int n = 8;
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        for (int i = 0; i < n; ++i)
        {
            auto c = ledCentre (i);
            const float r = ledRadius();
            if (on[i])
            {
                g.setColour (juce::Colour (0xffff2a1a).withAlpha (0.35f));
                g.fillEllipse (c.x - r - 3.0f, c.y - r - 3.0f, (r + 3.0f) * 2.0f, (r + 3.0f) * 2.0f);
            }
            g.setColour (on[i] ? juce::Colour (0xffff3326) : juce::Colour (0xff4a1613));
            g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.drawEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f, 0.8f);
            g.setColour (on[i] ? juce::Colours::white : dl::inkDim);
            g.drawText (juce::String (i + 1), juce::Rectangle<float> (c.x - 8.0f, c.y + r + 1.0f, 16.0f, 11.0f),
                        juce::Justification::centred, false);
        }
    }

private:
    float ledRadius() const { return juce::jmin (getWidth() / 16.0f, (getHeight() - 12.0f) * 0.5f, 4.0f); }   // smaller, like the rest of the device
    juce::Point<float> ledCentre (int i) const
    {
        const float step = getWidth() / 8.0f;
        return { step * ((float) i + 0.5f), (getHeight() - 10.0f) * 0.5f };
    }
    int ledAt (juce::Point<float> p) const
    {
        for (int i = 0; i < 8; ++i)
            if (ledCentre (i).getDistanceFrom (p) <= ledRadius() + 4.0f) return i;
        return -1;
    }

    bool on[8] { };
    std::unique_ptr<juce::ParameterAttachment> attachments[8];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArpPatternLeds)
};
