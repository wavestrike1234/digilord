#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

//==============================================================================
// MC-505 inspired look: silver chassis, black recessed panels, black knobs with
// a white pointer and a light tick ring, orange as the active-value colour.
//==============================================================================
namespace dl
{
    const juce::Colour chassis   { 0xffc6c6c0 };
    const juce::Colour panel      { 0xff141414 };
    const juce::Colour ink        { 0xffeceae4 };
    const juce::Colour inkDim      { 0xff9a9a94 };
    const juce::Colour orange      { 0xffe24e12 };
    const juce::Colour orangeLit   { 0xffff7a2f };
    const juce::Colour red         { 0xffff3a2a };
    const juce::Colour green       { 0xff36d24a };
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
        auto bounds = juce::Rectangle<float> (x, y, width, height).reduced (3.0f);
        const auto cx = bounds.getCentreX();
        const auto cy = bounds.getCentreY();
        const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const float angle = startAngle + pos * (endAngle - startAngle);

        // tick ring
        g.setColour (juce::Colour (0xff8f8f8a));
        const int ticks = 11;
        for (int i = 0; i < ticks; ++i)
        {
            const float a = startAngle + (float) i / (ticks - 1) * (endAngle - startAngle);
            const float r0 = radius * 0.98f, r1 = radius * 0.80f;
            juce::Line<float> line (cx + std::sin (a) * r1, cy - std::cos (a) * r1,
                                    cx + std::sin (a) * r0, cy - std::cos (a) * r0);
            g.drawLine (line, 1.4f);
        }

        // knob body
        const float kr = radius * 0.70f;
        juce::ColourGradient grad (juce::Colour (0xff555555), cx, cy - kr,
                                   juce::Colour (0xff191919), cx, cy + kr, false);
        g.setGradientFill (grad);
        g.fillEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f);
        g.setColour (juce::Colours::black);
        g.drawEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f, 1.0f);

        // pointer
        g.setColour (juce::Colour (0xfff0f0ec));
        const float pr0 = kr * 0.15f, pr1 = kr * 0.92f;
        juce::Line<float> ptr (cx + std::sin (angle) * pr0, cy - std::cos (angle) * pr0,
                               cx + std::sin (angle) * pr1, cy - std::cos (angle) * pr1);
        g.drawLine (ptr, 2.4f);
    }
};
