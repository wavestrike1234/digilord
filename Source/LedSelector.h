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
    // parameter-backed selector
    LedSelector (juce::RangedAudioParameter& p, juce::StringArray opts)
        : options (std::move (opts))
    {
        setInterceptsMouseClicks (true, false);
        setMouseCursor (juce::MouseCursor::NormalCursor);
        attachment = std::make_unique<juce::ParameterAttachment> (p,
            [this] (float v) { index = juce::jlimit (0, options.size() - 1, (int) std::round (v)); repaint(); });
        attachment->sendInitialUpdate();
    }

    // UI-only selector (manages its own index)
    explicit LedSelector (juce::StringArray opts)
        : options (std::move (opts))
    {
        setInterceptsMouseClicks (true, false);
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    std::function<void (int)> onChange;   // UI-only mode

    // draw the LED list bottom-to-top (lowest option at the bottom), e.g. an
    // octave selector where low notes belong at the bottom and high at the top
    void setReversed (bool b) { reversed = b; repaint(); }

    // when set, the first option is an "off" state with no LED row; the LED list
    // shows options[1..] and lights one only when the current index > 0
    void setHideFirst (bool b) { hideFirst = b; repaint(); }

    // height the LED rows actually occupy (so a caption can hug the control)
    int contentHeight() const
    {
        const int rows = juce::jmax (1, options.size() - (hideFirst ? 1 : 0));
        return juce::jmax (16, (int) (12.0f * (float) rows) + 2);
    }

    // width the button + LEDs + widest label occupy (so a caption can sit over them)
    int contentWidth() const
    {
        const int first = hideFirst ? 1 : 0;
        int longest = 0;
        for (int i = first; i < options.size(); ++i) longest = juce::jmax (longest, options[i].length());
        if (longest == 0) return 28;                 // button + LED only
        return 31 + longest * 7 + 3;                 // button + LED + widest label
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (options.size() < 2) return;
        const int next = (index + 1) % options.size();
        if (attachment) attachment->setValueAsCompleteGesture ((float) next);
        else { index = next; if (onChange) onChange (index); repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        const int first = hideFirst ? 1 : 0;
        const int n = options.size();
        const int rows = n - first;
        const float btnSz = 15.0f, rowH = 12.0f;
        const float listH = rowH * (float) rows;
        auto b = getLocalBounds().toFloat();
        const float midY = b.getCentreY();

        // small square press button on the left
        juce::Rectangle<float> btn (b.getX() + 1.0f, midY - btnSz * 0.5f, btnSz, btnSz);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillRoundedRectangle (btn.translated (0, 1.0f), 2.0f);
        juce::ColourGradient bg (dl::blue.brighter (0.25f), btn.getX(), btn.getY(),
                                 dl::blue.darker (0.35f), btn.getX(), btn.getBottom(), false);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (btn, 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.3f));
        g.drawLine (btn.getX() + 1.5f, btn.getY() + 1.2f, btn.getRight() - 1.5f, btn.getY() + 1.2f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.drawRoundedRectangle (btn, 2.0f, 0.7f);

        // tightly-stacked LED rows just right of the button
        const float lx = btn.getRight() + 5.0f;
        float ly = midY - listH * 0.5f;
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.5f)).boldened());
        for (int i = first; i < n; ++i)
        {
            const int vis = reversed ? (rows - 1 - (i - first)) : (i - first);
            const float cyr = ly + rowH * ((float) vis + 0.5f);
            const bool on = (i == index);
            if (on)
            {
                g.setColour (juce::Colour (0xffff2a1a).withAlpha (0.35f));
                g.fillEllipse (lx - 1.0f, cyr - 4.0f, 8.0f, 8.0f);
            }
            g.setColour (on ? juce::Colour (0xffff3326) : juce::Colour (0xff4a1613));
            g.fillEllipse (lx + 0.0f, cyr - 3.0f, 6.0f, 6.0f);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.drawEllipse (lx + 0.0f, cyr - 3.0f, 6.0f, 6.0f, 0.6f);
            g.setColour (on ? juce::Colours::white : dl::inkDim);
            g.drawText (options[i], juce::Rectangle<float> (lx + 10.0f, cyr - rowH * 0.5f, b.getRight() - (lx + 10.0f), rowH),
                        juce::Justification::centredLeft, false);
        }
    }

private:
    juce::StringArray options;
    int index { 0 };
    bool reversed { false };
    bool hideFirst { false };
    std::unique_ptr<juce::ParameterAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LedSelector)
};
