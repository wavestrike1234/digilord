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
    const juce::StringArray& getOptions() const { return options; }   // (test harness: identify a selector)

    // draw the LED list bottom-to-top (lowest option at the bottom), e.g. an
    // octave selector where low notes belong at the bottom and high at the top
    void setReversed (bool b) { reversed = b; repaint(); }

    // when set, the first option is an "off" state with no LED row; the LED list
    // shows options[1..] and lights one only when the current index > 0
    void setHideFirst (bool b) { hideFirst = b; repaint(); }

    // height the LED rows actually occupy (so a caption can hug the control)
    // global size scale for these LED toggle switches (20% larger)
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
        if (longest == 0) return (int) (28.0f * kS);           // button + LED only
        return (int) (31.0f * kS) + (int) ((float) longest * 7.0f * kS) + 3;   // button + LED + widest label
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
        const float btnSz = 15.0f * kS, rowH = 12.0f * kS;
        const float listH = rowH * (float) rows;
        auto b = getLocalBounds().toFloat();
        const float midY = b.getCentreY();

        // Outline key and cycle chevron to the left of the choices.
        juce::Rectangle<float> btn (b.getX() + 1.0f, midY - btnSz * 0.5f, btnSz, btnSz);
        DigilordLookAndFeel::paintTonverkKey (g, btn, 2.0f, isMouseOverOrDragging(), dl::lineBright);
        const float cx = btn.getCentreX(), cy = btn.getCentreY(), d = btnSz * 0.19f;
        g.setColour (dl::lineBright);
        g.drawLine (cx - d, cy - d, cx + d, cy, 1.1f);
        g.drawLine (cx + d, cy, cx - d, cy + d, 1.1f);

        // tightly-stacked LED rows just right of the button
        const float lx = btn.getRight() + 3.0f * kS;
        float ly = midY - listH * 0.5f;
        g.setFont (juce::Font (juce::FontOptions().withName (juce::Font::getDefaultMonospacedFontName()).withHeight (9.5f * kS)).boldened());
        for (int i = first; i < n; ++i)
        {
            const int vis = reversed ? (rows - 1 - (i - first)) : (i - first);
            const float cyr = ly + rowH * ((float) vis + 0.5f);
            const bool on = (i == index);
            DigilordLookAndFeel::drawLed (g, { lx, cyr - 3.0f * kS, 6.0f * kS, 6.0f * kS }, on);
            g.setColour (on ? dl::ink : dl::inkDim);
            g.drawText (options[i], juce::Rectangle<float> (lx + 8.0f * kS, cyr - rowH * 0.5f, b.getRight() - (lx + 8.0f * kS), rowH),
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
