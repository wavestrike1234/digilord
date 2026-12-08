#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DigilordLookAndFeel.h"

//==============================================================================
// Virus-style multi-press selector: a press button beside a vertical list of
// labelled LEDs.  Each press cycles to the next option and lights its LED.
// Backed by a ranged parameter whose value equals the option index (Bool/Int).
//==============================================================================
class LedSelector : public juce::Component
{
public:
    LedSelector (juce::RangedAudioParameter& p, juce::StringArray opts)
        : param (p), options (std::move (opts)),
          attachment (p, [this] (float v) { index = juce::jlimit (0, options.size() - 1, (int) std::round (v)); repaint(); })
    {
        setInterceptsMouseClicks (true, false);
        attachment.sendInitialUpdate();
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (options.size() < 2) return;
        const int next = (index + 1) % options.size();
        attachment.setValueAsCompleteGesture ((float) next);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();

        // press button (chamfered keycap) on the left
        const float bw = juce::jmin (20.0f, b.getWidth() * 0.34f);
        auto btn = b.removeFromLeft (bw).reduced (1.0f);
        juce::ColourGradient bg (dl::blue.brighter (0.25f), btn.getX(), btn.getY(),
                                 dl::blue.darker (0.35f), btn.getX(), btn.getBottom(), false);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillRoundedRectangle (btn.translated (0, 1.0f), 3.0f);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (btn, 3.0f);
        g.setColour (juce::Colours::white.withAlpha (0.28f));
        g.drawLine (btn.getX() + 2, btn.getY() + 1.5f, btn.getRight() - 2, btn.getY() + 1.5f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        g.drawText ("SEL", btn, juce::Justification::centred, false);

        // LED rows with labels
        b.removeFromLeft (4.0f);
        const int n = options.size();
        const float rh = b.getHeight() / (float) n;
        g.setFont (juce::Font (juce::FontOptions().withHeight (juce::jmin (10.0f, rh - 2.0f))).boldened());
        for (int i = 0; i < n; ++i)
        {
            auto row = b.removeFromTop (rh);
            auto led = row.removeFromLeft (10.0f);
            const bool on = (i == index);
            const juce::Point<float> c { led.getCentreX(), led.getCentreY() };
            if (on)   // glow
            {
                g.setColour (juce::Colour (0xffff2a1a).withAlpha (0.35f));
                g.fillEllipse (c.x - 5.0f, c.y - 5.0f, 10.0f, 10.0f);
            }
            g.setColour (on ? juce::Colour (0xffff3326) : juce::Colour (0xff4a1613));
            g.fillEllipse (c.x - 3.2f, c.y - 3.2f, 6.4f, 6.4f);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.drawEllipse (c.x - 3.2f, c.y - 3.2f, 6.4f, 6.4f, 0.6f);
            g.setColour (on ? juce::Colours::white : dl::inkDim);
            g.drawText (options[i], row, juce::Justification::centredLeft, false);
        }
    }

private:
    juce::RangedAudioParameter& param;
    juce::StringArray options;
    int index { 0 };
    juce::ParameterAttachment attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LedSelector)
};
