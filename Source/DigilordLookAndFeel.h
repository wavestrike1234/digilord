#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#ifndef DL_VIRUS
 #define DL_VIRUS 1
#endif

//==============================================================================
// Two themes, selected at compile time by DL_VIRUS:
//  0 = Roland TR-909: off-white panel, orange section labels, dark-gray knobs
//      with an orange pointer, knurled rim and printed tick ring.
//  1 = Access Virus TI: black background, dark-gray sections with thin white
//      outlines and tab labels, dark knobs with a white pointer, red LEDs.
//==============================================================================
namespace dl
{
#if DL_VIRUS
    const juce::Colour cream      { 0xff202228 };   // section fill (slightly darker blue-gray)
    const juce::Colour creamHi     { 0xff000000 };   // background (black)
    const juce::Colour creamLo     { 0xff000000 };
    const juce::Colour woodDark     { 0xff0a0a0b };
    const juce::Colour woodLite      { 0xff0a0a0b };
    const juce::Colour panel        { 0xff1c1d20 };  // tab label block
    const juce::Colour border       { 0xff8c97a8 };  // blue-gray divider/outline (Access Virus)
    const juce::Colour ink           { 0xffffffff };  // bright white text
    const juce::Colour headerInk      { 0xffffffff };
    const juce::Colour inkDim         { 0xffffffff };
    const juce::Colour orange          { 0xffe11818 };  // red accent/LED
    const juce::Colour orangeLit        { 0xffff3a2a };
#else
    const juce::Colour cream      { 0xffe7e6e2 };   // TR-909 off-white panel
    const juce::Colour creamHi     { 0xffefeeea };
    const juce::Colour creamLo     { 0xffd9d8d3 };
    const juce::Colour woodDark     { 0xff6a3417 };   // mahogany end-cheeks
    const juce::Colour woodLite      { 0xffa05f33 };
    const juce::Colour panel        { 0xff141414 };  // black header blocks
    const juce::Colour ink           { 0xff1c1c18 };  // dark text on cream
    const juce::Colour headerInk      { 0xfff0ece2 };  // light text on black
    const juce::Colour inkDim         { 0xff6a655c };
    const juce::Colour orange          { 0xffe24e12 };
    const juce::Colour orangeLit        { 0xffff7a2f };
#endif
    const juce::Colour red               { 0xffc01808 };
    const juce::Colour green              { 0xff2fae3a };
    const juce::Colour oledBg             { 0xff050607 };   // OLED screen black
    const juce::Colour phos               { 0xffd6e4ff };   // cool-white phosphor
#if DL_VIRUS
    const juce::Colour blue               { 0xff303236 };   // dark buttons
    const juce::Colour blueLit             { 0xff44464a };
    const juce::Colour keycap              { 0xff303236 };
    const juce::Colour gridBg             { 0xff161619 };  // dark sequencer cells
#else
    const juce::Colour blue               { 0xff2f72b0 };   // device square buttons
    const juce::Colour blueLit             { 0xff4a93d6 };
    const juce::Colour keycap              { 0xffcdc8bb };   // cream/key buttons
    const juce::Colour gridBg             { 0xffcfc9ba };  // light sequencer cells
#endif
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

        // tick ring on the faceplate
        const int ticks = 11;
        for (int i = 0; i < ticks; ++i)
        {
            const float a = startAngle + (float) i / (ticks - 1) * (endAngle - startAngle);
          #if DL_VIRUS
            // small white dots around the knob (Virus)
            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.fillEllipse (cx + std::sin (a) * (R * 0.90f) - 0.9f,
                           cy - std::cos (a) * (R * 0.90f) - 0.9f, 1.8f, 1.8f);
          #else
            g.setColour (juce::Colour (0xff3b3833));
            const float r0 = R * 0.98f, r1 = R * 0.80f;
            g.drawLine (cx + std::sin (a) * r1, cy - std::cos (a) * r1,
                        cx + std::sin (a) * r0, cy - std::cos (a) * r0, 1.2f);
          #endif
        }

        // TR-909 knob: dark-gray knurled body with an orange pointer line
        const float kr = R * 0.74f;
        // drop shadow
        g.setColour (juce::Colour (0x4d000000));
        g.fillEllipse (cx - kr + 0.8f, cy - kr + 1.6f, kr * 2.0f, kr * 2.0f);
        // dark-gray body (lit upper-left)
        juce::ColourGradient body (juce::Colour (0xff53555b), cx - kr, cy - kr,
                                   juce::Colour (0xff26282c), cx + kr, cy + kr, false);
        body.addColour (0.5, juce::Colour (0xff3b3d42));
        g.setGradientFill (body);
        g.fillEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f);
        // knurled rim: fine teeth, lit from upper-left
        const int nTeeth = 46;
        const float litA = -2.25f;
        for (int i = 0; i < nTeeth; ++i)
        {
            const float a   = (float) i / (float) nTeeth * juce::MathConstants<float>::twoPi;
            const float lit = 0.5f + 0.5f * std::cos (a - litA);
            g.setColour (juce::Colours::white.withAlpha (0.04f + 0.30f * lit));
            g.drawLine (cx + std::sin (a) * (kr * 0.86f), cy - std::cos (a) * (kr * 0.86f),
                        cx + std::sin (a) * (kr * 0.995f), cy - std::cos (a) * (kr * 0.995f), 1.1f);
        }
        g.setColour (juce::Colour (0xff17181b));
        g.drawEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f, 1.0f);
        // soft top sheen on the cap
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillEllipse (cx - kr * 0.66f, cy - kr * 0.82f, kr * 1.32f, kr * 0.9f);

        // pointer line from centre to the rim (orange on 909, white on Virus)
        juce::Path ptr;
        const float pw = juce::jmax (2.2f, kr * 0.16f);
        ptr.addLineSegment ({ cx + std::sin (ang) * (kr * 0.12f),
                              cy - std::cos (ang) * (kr * 0.12f),
                              cx + std::sin (ang) * (kr * 0.86f),
                              cy - std::cos (ang) * (kr * 0.86f) }, pw);
      #if DL_VIRUS
        g.setColour (juce::Colour (0xfff2f2f4));
      #else
        g.setColour (juce::Colour (0xffF26A1B));
      #endif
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
    juce::Font getTextButtonFont (juce::TextButton& b, int buttonHeight) override
    {
        if (b.getProperties().getWithDefault ("bigGlyph", false))
            return juce::Font (juce::FontOptions().withHeight (juce::jmin (26.0f, (float) buttonHeight * 0.95f)));
        return juce::LookAndFeel_V4::getTextButtonFont (b, buttonHeight);
    }

    // Shared: is a backlit button lit (bright) right now? on toggle, press, or the legacy orange "on".
    static bool backlitOn (juce::Button& b, bool isDown)
    {
        const auto bc = b.findColour (juce::TextButton::buttonColourId);
        return b.getToggleState() || isDown || bc == dl::orange || bc == dl::orangeLit;
    }
    static juce::Colour backlitHue (juce::Button& b)
    {
        return juce::Colour ((juce::uint32) (int) b.getProperties().getWithDefault ("hue", (int) 0xffeef1f5));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                               const juce::Colour&, bool, bool isDown) override
    {
        // ---- BLACK BACKLIT style (opt-in via the "backlit" property): matte black face, the glyph
        //      colour (hue) backlit - dim when idle, bright + glow + lit edge when selected. ----
        if (b.getProperties().contains ("backlit"))
        {
            auto r = b.getLocalBounds().toFloat().reduced (1.5f);
            const float rad = juce::jmin (12.0f, r.getHeight() * 0.26f);
            const bool on = backlitOn (b, isDown);
            const juce::Colour hue = backlitHue (b);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRoundedRectangle (r.translated (0.0f, 1.5f), rad);
            juce::ColourGradient grad (juce::Colour (on ? 0xff34363d : 0xff24262b), r.getX(), r.getY(),
                                       juce::Colour (0xff0c0d10), r.getX(), r.getBottom(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r, rad);
            if (on)
            {
                juce::ColourGradient wash (hue.withAlpha (0.22f), r.getCentreX(), r.getCentreY() - r.getHeight() * 0.10f,
                                           hue.withAlpha (0.0f), r.getCentreX(), r.getBottom(), true);
                g.setGradientFill (wash);
                g.fillRoundedRectangle (r, rad);
                g.setColour (hue.withAlpha (0.85f));
                g.drawRoundedRectangle (r, rad, 1.4f);
            }
            else
            {
                g.setColour (juce::Colour (0xff2f3137));
                g.drawRoundedRectangle (r, rad, 1.0f);
            }
            g.setColour (juce::Colours::white.withAlpha (on ? 0.06f : 0.035f));   // faint top sheen
            g.fillRoundedRectangle (r.withTrimmedBottom (r.getHeight() * 0.58f).reduced (2.0f, 1.5f), rad * 0.6f);
            return;
        }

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

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool isDown) override
    {
        if (b.getProperties().contains ("backlit"))
        {
            const bool on = backlitOn (b, isDown);
            const juce::Colour hue = backlitHue (b);
            const auto bounds = b.getLocalBounds();
            const auto txt = b.getButtonText();
            g.setFont (juce::Font (juce::FontOptions().withHeight (
                juce::jmin (14.5f, (float) b.getHeight() * 0.50f))).boldened());   // larger
            if (on)                                            // tight backlit bloom (orthogonal 1px only)
            {
                g.setColour (hue.withAlpha (0.16f));
                for (auto o : { juce::Point<int> (1, 0), { -1, 0 }, { 0, 1 }, { 0, -1 } })
                    g.drawText (txt, bounds.translated (o.x, o.y), juce::Justification::centred, false);
            }
            g.setColour (hue.withAlpha (on ? 1.0f : 0.62f));   // brighter when off
            g.drawText (txt, bounds, juce::Justification::centred, false);
            return;
        }
        const bool lightText = buttonBase (b).getPerceivedBrightness() < 0.58f;
        g.setColour (lightText ? juce::Colours::white : dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (
            juce::jmin (11.0f, (float) b.getHeight() * 0.56f))).boldened());
        g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, false);
    }
};
