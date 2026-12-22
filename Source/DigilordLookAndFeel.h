#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#ifndef DL_VIRUS
 #define DL_VIRUS 1
#endif

//==============================================================================
// Active theme: charcoal hardware finish with matte Tonverk-inspired controls.
//==============================================================================
namespace dl
{
#if DL_VIRUS
    const juce::Colour cream      { 0xff242625 };   // section fill (slightly darker blue-gray)
    const juce::Colour creamHi     { 0xff000000 };   // background (black)
    const juce::Colour creamLo     { 0xff000000 };
    const juce::Colour woodDark     { 0xff0a0a0b };
    const juce::Colour woodLite      { 0xff0a0a0b };
    const juce::Colour panel        { 0xff212322 };  // tab label block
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
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height)
                                .reduced (2.0f);
        const float cx = bounds.getCentreX(), cy = bounds.getCentreY();
        const float kr = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.42f;
        if (kr < 2.0f)
            return;

        const auto disc = [=] (float r) { return juce::Rectangle<float> (cx - r, cy - r, r * 2.0f, r * 2.0f); };
        const float drop = juce::jmin (2.0f, kr * 0.13f);
        g.setColour (juce::Colours::black.withAlpha (0.58f));
        g.fillEllipse (disc (kr + 0.6f).translated (0.0f, drop));

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff434645), cx, cy - kr,
                                                 juce::Colour (0xff151716), cx, cy + kr, false));
        g.fillEllipse (disc (kr));

        // Short grip flutes belong to the sidewall, never to the chassis.
        for (int i = 0; i < 32; ++i)
        {
            const float a = (float) i * juce::MathConstants<float>::twoPi / 32.0f;
            const float sn = std::sin (a), cs = std::cos (a);
            g.setColour (juce::Colours::black.withAlpha (0.40f));
            g.drawLine (cx + sn * kr * 0.86f, cy - cs * kr * 0.86f,
                        cx + sn * kr * 0.98f, cy - cs * kr * 0.98f, 0.75f);
        }

        const float cap = kr * 0.87f;
        g.setColour (juce::Colour (0xff272a29));
        g.fillEllipse (disc (cap));
        g.setColour (juce::Colour (0xff575b58).withAlpha (0.52f));
        g.drawEllipse (disc (cap).reduced (0.35f), 0.7f);

        // The only white indicator is the position mark on the cap itself.
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float sn = std::sin (angle), cs = std::cos (angle);
        juce::Path pointer;
        pointer.addLineSegment ({ cx + sn * cap * 0.56f, cy - cs * cap * 0.56f,
                                  cx + sn * cap * 0.87f, cy - cs * cap * 0.87f },
                                juce::jlimit (1.2f, 2.4f, cap * 0.12f));
        g.setColour (juce::Colour (0xfff3f3ee));
        g.fillPath (pointer);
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

    // White musical-note glyph for the time-feel buttons: 0 = two 16th notes, 1 = triplet, 2 = half note.
    static void drawNoteGlyph (juce::Graphics& g, juce::Button& b, int type, bool on)
    {
        auto r = b.getLocalBounds().toFloat();
        g.setColour (juce::Colours::white.withAlpha (on ? 1.0f : 0.80f));
        const float hw = r.getHeight() * 0.13f, hh = r.getHeight() * 0.10f;   // notehead half-size
        const float stem = r.getHeight() * 0.40f, sw = juce::jmax (1.2f, hw * 0.42f);
        auto head = [&] (float x, float y, bool filled)
        {
            juce::Path p; p.addEllipse (x - hw, y - hh, hw * 2.0f, hh * 2.0f);
            p.applyTransform (juce::AffineTransform::rotation (-0.32f, x, y));
            if (filled) g.fillPath (p); else g.strokePath (p, juce::PathStrokeType (hh * 0.72f));
        };
        if (type == 2)   // HALF NOTE
        {
            const float x = r.getCentreX() - hw * 0.5f, y = r.getCentreY() + stem * 0.42f;
            head (x, y, false);
            g.drawLine (x + hw * 0.9f, y - hh * 0.3f, x + hw * 0.9f, y - stem, sw);
        }
        else if (type == 0)   // TWO 16TH NOTES (double beam)
        {
            const float y = r.getCentreY() + stem * 0.40f;
            const float x1 = r.getCentreX() - r.getWidth() * 0.17f, x2 = r.getCentreX() + r.getWidth() * 0.17f;
            head (x1, y, true); head (x2, y, true);
            const float sx1 = x1 + hw * 0.9f, sx2 = x2 + hw * 0.9f, top = y - stem;
            g.drawLine (sx1, y - hh * 0.3f, sx1, top, sw);
            g.drawLine (sx2, y - hh * 0.3f, sx2, top, sw);
            g.drawLine (sx1 - sw * 0.5f, top, sx2 + sw * 0.5f, top, hh * 0.85f);                 // beam 1
            g.drawLine (sx1 - sw * 0.5f, top + hh * 1.5f, sx2 + sw * 0.5f, top + hh * 1.5f, hh * 0.85f);   // beam 2
        }
        else   // TRIPLET: three beamed notes + "3"
        {
            const float y = r.getCentreY() + stem * 0.46f;
            const float x0 = r.getCentreX() - r.getWidth() * 0.23f, dx = r.getWidth() * 0.23f;
            float sx[3]; const float top = y - stem;
            for (int i = 0; i < 3; ++i) { const float x = x0 + dx * i; head (x, y, true); sx[i] = x + hw * 0.9f; g.drawLine (sx[i], y - hh * 0.3f, sx[i], top, sw); }
            g.drawLine (sx[0] - sw * 0.5f, top, sx[2] + sw * 0.5f, top, hh * 0.85f);              // beam
            g.setFont (juce::Font (juce::FontOptions().withHeight (r.getHeight() * 0.30f)).boldened());
            g.drawText ("3", juce::Rectangle<float> (sx[0], top - r.getHeight() * 0.36f, sx[2] - sx[0], r.getHeight() * 0.30f),
                        juce::Justification::centred, false);
        }
    }

    // Transport symbols for the cassette + generator keys: 0 PLAY (right triangle), 1 STOP (square),
    // 2 REC (circle), 3 REV (left triangle). Drawn in the key's hue, dim when idle, bright + bloom when lit.
    static void drawTransportGlyph (juce::Graphics& g, juce::Button& b, int type, juce::Colour c, bool on)
    {
        auto r = b.getLocalBounds().toFloat();
        const float s  = juce::jmin (r.getWidth(), r.getHeight()) * 0.30f;
        const float cx = r.getCentreX(), cy = r.getCentreY();
        juce::Path p;
        if (type == 0 || type == 3)                       // PLAY / REV triangle
        {
            const float d = (type == 3) ? -1.0f : 1.0f;
            p.startNewSubPath (cx - d * s * 0.82f, cy - s);
            p.lineTo          (cx + d * s * 0.98f, cy);
            p.lineTo          (cx - d * s * 0.82f, cy + s);
            p.closeSubPath();
        }
        else if (type == 1)                               // STOP square
            p.addRoundedRectangle (juce::Rectangle<float> (s * 1.7f, s * 1.7f).withCentre ({ cx, cy }), s * 0.18f);
        else                                              // REC circle
            p.addEllipse (juce::Rectangle<float> (s * 1.8f, s * 1.8f).withCentre ({ cx, cy }));

        g.setColour (c.withAlpha (0.18f));
            for (auto o : { juce::Point<float> (1, 0), { -1, 0 }, { 0, 1 }, { 0, -1 } })
                g.fillPath (p, juce::AffineTransform::translation (o.x, o.y));
        }
        g.setColour (c.withAlpha (on ? 1.0f : 0.68f));
        g.fillPath (p);
    }

    // Flat keycap face, narrow perimeter bevel and restrained active-state light.
    static void paintTonverkKey (juce::Graphics& g, juce::Rectangle<float> r, float rad,
                                 bool on, juce::Colour hue)
    {
        const float h = juce::jmin (r.getWidth(), r.getHeight());
        if (h < 3.0f)
            return;

        rad = juce::jmin (rad, h * 0.17f);
        const float inset = juce::jlimit (0.55f, 2.4f, h * 0.075f);
        const auto face = r.reduced (inset);
        const float innerRad = juce::jmax (0.35f, rad - inset * 0.62f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (r.translated (0.0f, juce::jmin (1.15f, h * 0.075f)), rad);

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5c605d), r.getX(), r.getY(),
                                                 juce::Colour (0xff111312), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, rad);
        g.setColour (on ? juce::Colour (0xff383b38) : juce::Colour (0xff2e312f));
        g.fillRoundedRectangle (face, innerRad);

        if (on)
        {
            g.setColour (hue.withAlpha (0.69f));
            g.drawRoundedRectangle (face.reduced (0.35f), innerRad, juce::jmin (1.25f, h * 0.085f));
        }
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                               const juce::Colour&, bool, bool isDown) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.5f);
        const float rad = juce::jmin (12.0f, r.getHeight() * 0.26f);
        // Backlit keys use their declared hue; every other button gets the same key, accent from its
        // on-colour (so the mixer M/S and the MUTE/SOLO keys keep orange/blue). No more glossy keycaps.
        if (b.getProperties().contains ("backlit"))
            paintTonverkKey (g, r, rad, backlitOn (b, isDown), backlitHue (b));
        else
            paintTonverkKey (g, r, rad, b.getToggleState() || isDown,
                             b.findColour (juce::TextButton::buttonOnColourId));
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool isDown) override
    {
        if (b.getProperties().contains ("noteglyph"))
        {
            drawNoteGlyph (g, b, (int) b.getProperties()["noteglyph"], backlitOn (b, isDown));
            return;
        }
        if (b.getProperties().contains ("xport"))
        {
            drawTransportGlyph (g, b, (int) b.getProperties()["xport"], backlitHue (b), backlitOn (b, isDown));
            return;
        }
        if (b.getProperties().contains ("backlit"))
        {
            const bool on = backlitOn (b, isDown);
            const juce::Colour hue = backlitHue (b);
            const auto bounds = b.getLocalBounds();
            const auto txt = b.getButtonText();
            g.setFont (juce::Font (juce::FontOptions().withHeight (
                juce::jmin (17.0f, (float) b.getHeight() * 0.62f))).boldened());   // larger - fills the button
            g.setColour (hue.withAlpha (0.16f));
                for (auto o : { juce::Point<int> (1, 0), { -1, 0 }, { 0, 1 }, { 0, -1 } })
                    g.drawText (txt, bounds.translated (o.x, o.y), juce::Justification::centred, false);
            }
            g.setColour (hue.withAlpha (on ? 1.0f : 0.62f));   // brighter when off
            g.drawText (txt, bounds, juce::Justification::centred, false);
            return;
        }
        // fallback (untagged keys, e.g. mixer M/S, MUTE/SOLO): same matte face, so light label; the
        // accent (on-colour) lights up when active, dim grey-white when idle.
        const bool on = b.getToggleState() || isDown;
        const juce::Colour hue = on ? b.findColour (juce::TextButton::buttonOnColourId)
                                    : juce::Colour (0xffe9ecf1);
        const auto bounds = b.getLocalBounds();
        const auto txt = b.getButtonText();
        g.setFont (juce::Font (juce::FontOptions().withHeight (
            juce::jmin (12.0f, (float) b.getHeight() * 0.56f))).boldened());
        g.setColour (hue.withAlpha (on ? 1.0f : 0.68f));
        g.drawText (txt, bounds, juce::Justification::centred, false);
    }
};
