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

        // TR-808 knob: black knurled body with a flat orange centre cap
        const float kr = R * 0.74f;
        // drop shadow
        g.setColour (juce::Colour (0x55000000));
        g.fillEllipse (cx - kr + 0.8f, cy - kr + 1.6f, kr * 2.0f, kr * 2.0f);
        // black body
        juce::ColourGradient body (juce::Colour (0xff343438), cx - kr, cy - kr,
                                   juce::Colour (0xff0d0d0f), cx + kr, cy + kr, false);
        body.addColour (0.5, juce::Colour (0xff1a1a1d));
        g.setGradientFill (body);
        g.fillEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f);
        // knurled rim: fine teeth, lit from upper-left
        const int nTeeth = 46;
        const float litA = -2.25f;
        for (int i = 0; i < nTeeth; ++i)
        {
            const float a   = (float) i / (float) nTeeth * juce::MathConstants<float>::twoPi;
            const float lit = 0.5f + 0.5f * std::cos (a - litA);
            g.setColour (juce::Colours::white.withAlpha (0.05f + 0.42f * lit));
            g.drawLine (cx + std::sin (a) * (kr * 0.86f), cy - std::cos (a) * (kr * 0.86f),
                        cx + std::sin (a) * (kr * 0.995f), cy - std::cos (a) * (kr * 0.995f), 1.1f);
        }
        g.setColour (juce::Colour (0xff050506));
        g.drawEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f, 1.0f);

        // flat orange centre cap with a thin dark bezel
        const float orr = kr * 0.60f;
        g.setColour (juce::Colour (0xff0e0e10));
        g.fillEllipse (cx - orr - 1.6f, cy - orr - 1.6f, (orr + 1.6f) * 2.0f, (orr + 1.6f) * 2.0f);
        g.setColour (juce::Colour (0xffF24E1E));
        g.fillEllipse (cx - orr, cy - orr, orr * 2.0f, orr * 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.14f));   // soft top sheen
        g.fillEllipse (cx - orr * 0.7f, cy - orr * 0.85f, orr * 1.4f, orr * 0.9f);

        // chunky dark pointer notch from centre outward
        juce::Path ptr;
        const float pw = juce::jmax (2.5f, kr * 0.22f);
        ptr.addLineSegment ({ cx, cy,
                              cx + std::sin (ang) * (kr * 0.94f),
                              cy - std::cos (ang) * (kr * 0.94f) }, pw);
        g.setColour (juce::Colour (0xff0b0b0c));
        g.fillPath (ptr);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearVertical)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0, 0, style, s);
            return;
        }
        const float cx = (float) x + (float) width * 0.5f;

        // ARP repeat faders: light cap with finger-grip ridges on a silver bed
        if (s.getProperties().getWithDefault ("gripFader", false))
        {
            juce::Rectangle<float> slot (cx - 1.5f, (float) y + 4.0f, 3.0f, (float) height - 8.0f);
            g.setColour (juce::Colour (0xff3a3a3d));
            g.fillRoundedRectangle (slot, 1.5f);
            const float capW = juce::jlimit (12.0f, 18.0f, (float) width), capH = 18.0f;
            juce::Rectangle<float> cap (cx - capW * 0.5f, sliderPos - capH * 0.5f, capW, capH);
            g.setColour (juce::Colours::black.withAlpha (0.40f));
            g.fillRoundedRectangle (cap.translated (0.0f, 1.5f), 2.0f);
            juce::ColourGradient cg (juce::Colour (0xfff2f2f4), cap.getX(), cap.getY(),
                                     juce::Colour (0xffb7b7bb), cap.getX(), cap.getBottom(), false);
            g.setGradientFill (cg);
            g.fillRoundedRectangle (cap, 2.0f);
            g.setColour (juce::Colour (0xff6c6c70));
            g.drawRoundedRectangle (cap, 2.0f, 0.8f);
            // finger-grip ridges: paired light/dark grooves above & below centre
            for (int k = -2; k <= 2; ++k)
            {
                const float gy = cap.getCentreY() + (float) k * 3.0f;
                g.setColour (juce::Colour (0xff86868a));
                g.fillRect (cap.getX() + 2.0f, gy - 0.9f, cap.getWidth() - 4.0f, 0.9f);
                g.setColour (juce::Colours::white.withAlpha (0.65f));
                g.fillRect (cap.getX() + 2.0f, gy, cap.getWidth() - 4.0f, 0.9f);
            }
            return;
        }

        // recessed slot
        juce::Rectangle<float> slot (cx - 2.0f, (float) y + 4.0f, 4.0f, (float) height - 8.0f);
        g.setColour (juce::Colour (0xff232022));
        g.fillRoundedRectangle (slot, 2.0f);
        g.setColour (juce::Colour (0xff4a443e));
        g.drawRoundedRectangle (slot, 2.0f, 0.6f);

        // Jupiter-8 travel scale: tick marks on both sides (when there is room)
        if (width >= 38)
        {
            const int nTicks = 7;
            const float top = (float) y + 7.0f, bot = (float) y + (float) height - 7.0f;
            g.setColour (juce::Colours::white.withAlpha (0.60f));
            for (int i = 0; i < nTicks; ++i)
            {
                const float ty = top + (bot - top) * (float) i / (float) (nTicks - 1);
                g.fillRect (cx - 15.0f, ty - 0.75f, 8.0f, 1.5f);
                g.fillRect (cx +  7.0f, ty - 0.75f, 8.0f, 1.5f);
            }
        }

        // dark beveled-corner fader cap (Roland Jupiter-8)
        const float capW = juce::jlimit (14.0f, 24.0f, (float) width - 2.0f), capH = 15.0f;
        const float b = 3.0f;
        juce::Rectangle<float> cap (cx - capW * 0.5f, sliderPos - capH * 0.5f, capW, capH);
        auto octagon = [b] (juce::Rectangle<float> r)
        {
            juce::Path p;
            p.startNewSubPath (r.getX() + b, r.getY());
            p.lineTo (r.getRight() - b, r.getY());
            p.lineTo (r.getRight(),      r.getY() + b);
            p.lineTo (r.getRight(),      r.getBottom() - b);
            p.lineTo (r.getRight() - b,  r.getBottom());
            p.lineTo (r.getX() + b,      r.getBottom());
            p.lineTo (r.getX(),          r.getBottom() - b);
            p.lineTo (r.getX(),          r.getY() + b);
            p.closeSubPath();
            return p;
        };
        // drop shadow
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillPath (octagon (cap.translated (0.0f, 2.0f)));
        // body: dark vertical gradient
        juce::ColourGradient cg (juce::Colour (0xff343236), cap.getX(), cap.getY(),
                                 juce::Colour (0xff0d0c0e), cap.getX(), cap.getBottom(), false);
        cg.addColour (0.5, juce::Colour (0xff1b1a1d));
        g.setGradientFill (cg);
        g.fillPath (octagon (cap));
        // lit top bevel + dark base edge
        g.setColour (juce::Colours::white.withAlpha (0.30f));
        g.drawLine (cap.getX() + b, cap.getY() + 0.6f, cap.getRight() - b, cap.getY() + 0.6f, 1.1f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawLine (cap.getX() + b, cap.getBottom() - 0.6f, cap.getRight() - b, cap.getBottom() - 0.6f, 1.1f);
        // white indicator line across the middle
        g.setColour (juce::Colour (0xfff2f2f4));
        g.fillRect (cap.getX() - 1.0f, cap.getCentreY() - 1.0f, cap.getWidth() + 2.0f, 2.0f);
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

    // chamfered square keycap seen from directly above: dark side-walls around a
    // raised, glossy top face with a lit top-left bevel and shadowed bottom-right.
    void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                               const juce::Colour&, bool, bool isDown) override
    {
        auto full = b.getLocalBounds().toFloat().reduced (0.5f);
        juce::Colour base = buttonBase (b);
        const float inset = juce::jlimit (3.0f, 7.0f, full.getHeight() * 0.20f);

        // drop shadow on the faceplate
        g.setColour (juce::Colours::black.withAlpha (0.30f));
        g.fillRoundedRectangle (full.translated (0.0f, 1.6f), 4.0f);

        // side walls (chamfer): lighter at the top, shadowed at the bottom
        juce::ColourGradient wall (base.darker (0.12f), 0, full.getY(),
                                   base.darker (0.62f), 0, full.getBottom(), false);
        g.setGradientFill (wall);
        g.fillRoundedRectangle (full, 4.0f);

        // raised, domed (convex) cherry-keycap top face
        auto cap = isDown ? full.reduced (inset + 1.0f) : full.reduced (inset);
        juce::Colour capC = isDown ? base.darker (0.12f) : base;
        juce::ColourGradient top (capC.brighter (0.34f), 0, cap.getY(),
                                  capC.darker (0.20f), 0, cap.getBottom(), false);
        top.addColour (0.4, capC.brighter (0.08f));
        g.setGradientFill (top);
        g.fillRoundedRectangle (cap, 3.5f);

        // convex dome: soft bright blob fading downward from the upper centre
        auto dome = cap.reduced (cap.getWidth() * 0.12f, cap.getHeight() * 0.10f)
                       .withTrimmedBottom (cap.getHeight() * 0.40f);
        juce::ColourGradient dg (juce::Colours::white.withAlpha (isDown ? 0.14f : 0.32f),
                                 dome.getCentreX(), dome.getY(),
                                 juce::Colours::white.withAlpha (0.0f), dome.getCentreX(), dome.getBottom(), false);
        g.setGradientFill (dg);
        g.fillRoundedRectangle (dome, 3.0f);

        // bevel: bright top/left edge, dark bottom/right edge
        juce::Path tl; tl.startNewSubPath (cap.getX() + 1.0f, cap.getBottom() - 2.0f);
        tl.lineTo (cap.getX() + 1.0f, cap.getY() + 2.0f);
        tl.lineTo (cap.getRight() - 2.0f, cap.getY() + 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.42f));
        g.strokePath (tl, juce::PathStrokeType (1.2f));
        juce::Path br; br.startNewSubPath (cap.getRight() - 1.0f, cap.getY() + 2.0f);
        br.lineTo (cap.getRight() - 1.0f, cap.getBottom() - 2.0f);
        br.lineTo (cap.getX() + 2.0f, cap.getBottom() - 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        g.strokePath (br, juce::PathStrokeType (1.2f));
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
