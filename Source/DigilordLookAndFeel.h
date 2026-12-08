#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

//==============================================================================
// Roland MC-style look: cream/beige faceplate, real wood end-cheeks, brushed
// silver knobs with a dark pointer and printed tick ring, black header blocks
// with light text, orange as the active colour.
//==============================================================================
namespace dl
{
    const juce::Colour cream      { 0xffcfd0cd };   // brushed anodized aluminium
    const juce::Colour creamHi     { 0xffdcddda };
    const juce::Colour creamLo     { 0xffbfc0bd };
    const juce::Colour woodDark     { 0xff6a3417 };   // mahogany end-cheeks
    const juce::Colour woodLite      { 0xffa05f33 };
    const juce::Colour panel        { 0xff141414 };  // black header blocks
    const juce::Colour ink           { 0xff1c1c18 };  // dark text on cream
    const juce::Colour headerInk      { 0xfff0ece2 };  // light text on black
    const juce::Colour inkDim         { 0xff6a655c };
    const juce::Colour orange          { 0xffe24e12 };
    const juce::Colour orangeLit        { 0xffff7a2f };
    const juce::Colour red               { 0xffc01808 };
    const juce::Colour green              { 0xff2fae3a };
    const juce::Colour blue               { 0xff2f72b0 };   // device square buttons
    const juce::Colour blueLit             { 0xff4a93d6 };
    const juce::Colour keycap              { 0xffcdc8bb };   // cream/key buttons
    const juce::Colour gridBg             { 0xffcfc9ba };  // light sequencer cells
}

class DigilordLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DigilordLookAndFeel()
    {
        setColour (juce::Label::textColourId, dl::ink);
        setColour (juce::Slider::textBoxTextColourId, dl::ink);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TextButton::textColourOffId, dl::ink);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float pos, float startAngle, float endAngle,
                           juce::Slider&) override
    {
        auto b = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (2.0f);
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float R  = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const float ang = startAngle + pos * (endAngle - startAngle);

        // printed tick ring on the faceplate
        g.setColour (juce::Colour (0xff3b3833));
        const int ticks = 11;
        for (int i = 0; i < ticks; ++i)
        {
            const float a = startAngle + (float) i / (ticks - 1) * (endAngle - startAngle);
            const float r0 = R * 0.98f, r1 = R * 0.80f;
            g.drawLine (cx + std::sin (a) * r1, cy - std::cos (a) * r1,
                        cx + std::sin (a) * r0, cy - std::cos (a) * r0, 1.2f);
        }

        // brushed-aluminium knob body
        const float kr = R * 0.72f;
        g.setColour (juce::Colour (0x40000000));
        g.fillEllipse (cx - kr + 0.8f, cy - kr + 1.4f, kr * 2.0f, kr * 2.0f); // shadow
        juce::ColourGradient grad (juce::Colour (0xffe8e8ea), cx - kr, cy - kr,
                                   juce::Colour (0xff8f8f92), cx + kr, cy + kr, false);
        grad.addColour (0.5, juce::Colour (0xffbfbfc2));
        g.setGradientFill (grad);
        g.fillEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f);
        g.setColour (juce::Colour (0xff6b6b6e));
        g.drawEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f, 1.0f);
        // inner cap
        g.setColour (juce::Colour (0x22000000));
        g.drawEllipse (cx - kr * 0.55f, cy - kr * 0.55f, kr * 1.1f, kr * 1.1f, 1.0f);

        // dark pointer groove
        g.setColour (juce::Colour (0xff202022));
        g.drawLine (cx + std::sin (ang) * (kr * 0.15f), cy - std::cos (ang) * (kr * 0.15f),
                    cx + std::sin (ang) * (kr * 0.92f), cy - std::cos (ang) * (kr * 0.92f), 2.6f);
    }

    juce::Font getLabelFont (juce::Label& l) override
    {
        return juce::Font (juce::FontOptions().withHeight (juce::jmin (11.0f, (float) l.getHeight())));
    }

    static juce::Colour buttonBase (juce::Button& b)
    {
        return b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId)
                                  : b.findColour (juce::TextButton::buttonColourId);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                               const juce::Colour&, bool, bool isDown) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        juce::Colour base = buttonBase (b);
        if (isDown) base = base.darker (0.18f);

        // seat shadow
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        g.fillRoundedRectangle (r.translated (0, 1.0f), 3.0f);
        // glossy cap: bright top -> darker bottom
        juce::ColourGradient grad (base.brighter (0.22f), 0, r.getY(),
                                   base.darker (0.22f), 0, r.getBottom(), false);
        grad.addColour (0.5, base);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, 3.0f);
        // top highlight band
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.fillRoundedRectangle (r.withTrimmedBottom (r.getHeight() * 0.55f).reduced (1.5f, 1.2f), 2.0f);
        // border
        g.setColour (base.darker (0.55f));
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const bool lightText = buttonBase (b).getPerceivedBrightness() < 0.58f;
        g.setColour (lightText ? juce::Colours::white : dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (
            juce::jmin (11.0f, (float) b.getHeight() * 0.56f))).boldened());
        g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, false);
    }
};
