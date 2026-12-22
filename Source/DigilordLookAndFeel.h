#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

//==============================================================================
// Charcoal powder coat, recessed control wells and molded hardware controls.
//==============================================================================
namespace dl
{
    const juce::Colour chassis   { 0xff303333 };
    const juce::Colour panel      { 0xff232626 };
    const juce::Colour ink        { 0xffeeede7 };
    const juce::Colour inkDim      { 0xffb1b5b1 };
    const juce::Colour orange      { 0xffce7a32 };
    const juce::Colour orangeLit   { 0xffffac57 };
    const juce::Colour red         { 0xffff3a2a };
    const juce::Colour green       { 0xff8cbb8a };
}

class DigilordLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DigilordLookAndFeel()
    {
        setColour (juce::Slider::textBoxTextColourId, dl::ink);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Label::textColourId, dl::ink);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float pos, float startAngle, float endAngle,
                           juce::Slider&) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (3.0f);
        const float cx = bounds.getCentreX(), cy = bounds.getCentreY();
        const float radius = juce::jmin (42.0f, juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f);
        if (radius < 5.0f)
            return;

        const float angle = startAngle + pos * (endAngle - startAngle);
        const auto point = [&] (float a, float r)
        {
            return juce::Point<float> (cx + std::sin (a) * r, cy - std::cos (a) * r);
        };
        const auto disk = [&] (float r)
        {
            return juce::Rectangle<float> (cx - r, cy - r, 2.0f * r, 2.0f * r);
        };

        for (int i = 0; i < 11; ++i)
        {
            const float t = (float) i / 10.0f;
            const float a = startAngle + t * (endAngle - startAngle);
            g.setColour (t <= pos ? dl::orangeLit : dl::inkDim.withAlpha (0.46f));
            g.drawLine (juce::Line<float> (point (a, radius * (i % 5 == 0 ? 0.87f : 0.93f)),
                                          point (a, radius)), 1.1f);
        }

        const float rim = radius * 0.80f;
        g.setColour (juce::Colours::black.withAlpha (0.65f));
        g.fillEllipse (disk (rim + 1.5f).translated (0.0f, 2.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4b5050), cx, cy - rim,
                                                 juce::Colour (0xff111313), cx, cy + rim, false));
        g.fillEllipse (disk (rim));

        for (int i = 0; i < 36; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) i / 36.0f;
            g.setColour ((i % 2 == 0 ? dl::ink : juce::Colours::black).withAlpha (0.27f));
            g.drawLine (juce::Line<float> (point (a, rim * 0.84f), point (a, rim * 0.97f)), 0.9f);
        }

        const float cap = rim * 0.81f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff464b4a), cx, cy - cap,
                                                 juce::Colour (0xff252929), cx, cy + cap, false));
        g.fillEllipse (disk (cap));
        g.setColour (dl::ink.withAlpha (0.20f));
        g.drawEllipse (disk (cap).reduced (0.5f), 1.0f);
        g.setColour (dl::ink);
        g.drawLine (juce::Line<float> (point (angle, cap * 0.40f), point (angle, cap * 0.86f)), 2.3f);
    }
};
