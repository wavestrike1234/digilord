#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DigilordLookAndFeel.h"
#include <vector>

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
    const juce::StringArray& getOptions() const { return options; }   // (test harness: identify a selector)

    // draw the LED list bottom-to-top (lowest option at the bottom), e.g. an
    // octave selector where low notes belong at the bottom and high at the top
    void setReversed (bool b) { reversed = b; repaint(); }

    // Optional custom display order: order[valueIndex] = visual row (0 = top). Lets a value
    // sit anywhere in the list without changing its stored value (so adding a new option need
    // not renumber the others). Overrides setReversed when non-empty.
    void setOrder (std::vector<int> o) { order = std::move (o); repaint(); }

    // when set, the first option is an "off" state with no LED row; the LED list
    // shows options[1..] and lights one only when the current index > 0
    void setHideFirst (bool b) { hideFirst = b; repaint(); }

    // height the LED rows actually occupy (so a caption can hug the control)
    // global size scale for these LED toggle switches
    static constexpr float kS = 1.2f;

    int contentHeight() const
    {
        const int rows = juce::jmax (1, options.size() - (hideFirst ? 1 : 0));
        return juce::jmax ((int) (16.0f * kS), (int) (12.0f * kS * (float) rows) + 2);
    }

    // width the button + LEDs + widest label occupy (so a caption can sit over them)
    int contentWidth() const
    {
        const int first = hideFirst ? 1 : 0;
        int longest = 0;
        for (int i = first; i < options.size(); ++i) longest = juce::jmax (longest, options[i].length());
        const int lead = (int) (15.0f * kS) + 10;              // base button + LED column offset
        if (longest == 0) return lead + (int) (12.0f * kS);    // button + LED only
        return lead + (int) (8.0f * kS) + (int) ((float) longest * 7.0f * kS) + 4;   // + widest label
    }

    void mouseDown (const juce::MouseEvent&) override { advance(); }

    // Step to the next option, exactly as a click does. Public so a test harness can drive it.
    void advance()
    {
        if (options.size() < 2) return;
        const int next = (index + 1) % options.size();
        if (attachment) { attachment->setValueAsCompleteGesture ((float) next); index = next; repaint(); }
        else { index = next; repaint(); }
        if (onChange) onChange (next);   // fire in BOTH modes so the host can react to a click (e.g. relayout)
    }

    void paint (juce::Graphics& g) override
    {
        const int first = hideFirst ? 1 : 0;
        const int n = options.size();
        const int rows = n - first;
        const float baseBtn = 15.0f * kS, rowH = 12.0f * kS;
        const float ledCol = 10.0f;                 // LED column offset past the base button (fixed, so LEDs align)
        const float clear  = 5.0f;                  // minimum gap between the square and the LEDs
        const float listH = rowH * (float) rows;
        auto b = getLocalBounds().toFloat();
        const float midY = b.getCentreY();

        // square press button on the left — grown a little where there is room, but kept
        // a clear gap short of the LED column (so the square never touches the LEDs) and
        // within the control height. The LED column is fixed, so labels never shift.
        float btnSz = juce::jmin (baseBtn * 1.2f, b.getHeight() - 1.0f);
        btnSz = juce::jmin (btnSz, baseBtn + ledCol - clear);
        btnSz = juce::jmax (btnSz, baseBtn);
        const bool classic = (dl::skin == dl::Classic);
        juce::Rectangle<float> btn (b.getX() + 1.0f, midY - btnSz * 0.5f, btnSz, btnSz);
        if (classic)
        {
            // raised "high" button like M / S (grey face, light from upper-left)
            auto bi = btn.toNearestInt();
            g.setColour (dl::cream);  g.fillRect (bi);
            DigilordLookAndFeel::classicBevel (g, bi, false);
        }
        else
        {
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
        }

        // tightly-stacked LED rows on a fixed column (so they align, and sit clear of
        // the square whatever its grown size)
        const float lx = b.getX() + 1.0f + baseBtn + ledCol;
        float ly = midY - listH * 0.5f;
        g.setFont (classic ? dl::classicFont (10.5f * kS)
                           : juce::Font (juce::FontOptions().withHeight (9.5f * kS)).boldened());
        for (int i = first; i < n; ++i)
        {
            const int vis = (! order.empty() && (i - first) < (int) order.size())
                              ? order[i - first]
                              : (reversed ? (rows - 1 - (i - first)) : (i - first));
            const float cyr = ly + rowH * ((float) vis + 0.5f);
            const bool on = (i == index);
            if (classic)
            {
                // filled black dot when on, open circle when off
                g.setColour (juce::Colours::white); g.fillEllipse (lx, cyr - 3.0f * kS, 6.0f * kS, 6.0f * kS);
                g.setColour (juce::Colours::black);
                if (on) g.fillEllipse (lx, cyr - 3.0f * kS, 6.0f * kS, 6.0f * kS);
                else    g.drawEllipse (lx, cyr - 3.0f * kS, 6.0f * kS, 6.0f * kS, 1.0f);
            }
            else
            {
                if (on)
                {
                    g.setColour (juce::Colour (0xffff2a1a).withAlpha (0.35f));
                    g.fillEllipse (lx - 1.0f * kS, cyr - 4.0f * kS, 8.0f * kS, 8.0f * kS);
                }
                g.setColour (on ? juce::Colour (0xffff3326) : juce::Colour (0xff4a1613));
                g.fillEllipse (lx, cyr - 3.0f * kS, 6.0f * kS, 6.0f * kS);
                g.setColour (juce::Colours::black.withAlpha (0.5f));
                g.drawEllipse (lx, cyr - 3.0f * kS, 6.0f * kS, 6.0f * kS, 0.6f);
            }
            g.setColour (classic ? juce::Colours::black : (on ? juce::Colours::white : dl::inkDim));
            g.drawText (classic ? dl::classicCase (options[i]) : options[i],
                        juce::Rectangle<float> (lx + 8.0f * kS, cyr - rowH * 0.5f, b.getRight() - (lx + 8.0f * kS), rowH),
                        juce::Justification::centredLeft, false);
        }
    }

private:
    juce::StringArray options;
    int index { 0 };
    bool reversed { false };
    bool hideFirst { false };
    std::vector<int> order;                 // optional value -> visual-row map
    std::unique_ptr<juce::ParameterAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LedSelector)
};
