#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"   // photoreal key + chassis art (embedded via DigilordSamples)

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

    // ---- photoreal key art (lazy-loaded from embedded PNGs) ----
    juce::Image keySqOff, keySqPress, keyWdOff, keyWdPress, chassisTex;
    void ensureAssets()
    {
        if (keySqOff.isValid()) return;
        keySqOff   = juce::ImageCache::getFromMemory (BinaryData::key_sq_off_png,    BinaryData::key_sq_off_pngSize);
        keySqPress = juce::ImageCache::getFromMemory (BinaryData::key_sq_press_png,  BinaryData::key_sq_press_pngSize);
        keyWdOff   = juce::ImageCache::getFromMemory (BinaryData::key_wd_off_png,    BinaryData::key_wd_off_pngSize);
        keyWdPress = juce::ImageCache::getFromMemory (BinaryData::key_wd_press_png,  BinaryData::key_wd_press_pngSize);
        chassisTex = juce::ImageCache::getFromMemory (BinaryData::chassis_png,       BinaryData::chassis_pngSize);
    }
    const juce::Image& chassis() { ensureAssets(); return chassisTex; }

    // Blit a key: overscan + rounded-clip removes the keycap's chamfer "surround" so the clean matte
    // face fills the button; a soft lower-right drop shadow (light from upper-left) gives it height.
    // The ON/selected state does NOT change the body - only the legend lights (see drawButtonText).
    void paintKey (juce::Graphics& g, juce::Rectangle<float> r, bool wide, bool pressed)
    {
        ensureAssets();
        const juce::Image& img = pressed ? (wide ? keyWdPress : keySqPress)
                                         : (wide ? keyWdOff   : keySqOff);
        const float rad = juce::jmin (12.0f, r.getHeight() * 0.26f);
        if (! img.isValid()) { paintTonverkKey (g, r, rad, false, juce::Colour (0xffe9ecf1)); return; }

        juce::Path cp; cp.addRoundedRectangle (r, rad);
        juce::DropShadow (juce::Colours::black.withAlpha (0.5f), 6, { 2, 4 }).drawForPath (g, cp);
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (cp);
        const float ov = 1.17f;                                   // overscan: crop the chamfer away
        auto dest = r.withSizeKeepingCentre (r.getWidth() * ov, r.getHeight() * ov);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (img, dest, juce::RectanglePlacement::stretchToFit);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float pos, float startAngle, float endAngle,
                           juce::Slider&) override
    {
        auto b = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (2.0f);
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float R  = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const float ang = startAngle + pos * (endAngle - startAngle);

        // ---- OCTATRACK-STYLE ENCODER: dark matte disc, big soft-white dot, lower-right drop shadow ----
        const float kr = R * 0.82f;

        // drop shadow, offset lower-right (light comes from the upper-left) -> reads as a 1/2" encoder
        { juce::Path cp; cp.addEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f);
          juce::DropShadow (juce::Colours::black.withAlpha (0.55f), 7, { 2, 4 }).drawForPath (g, cp); }

        // dark matte body: upper-left a touch lighter, lower-right into shadow
        juce::ColourGradient body (juce::Colour (0xff34363b), cx - kr * 0.7f, cy - kr * 0.7f,
                                   juce::Colour (0xff17181b), cx + kr * 0.7f, cy + kr * 0.7f, false);
        body.addColour (0.55, juce::Colour (0xff26282c));
        g.setGradientFill (body);
        g.fillEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f);

        // soft light catch on the upper-left edge only (no full rim, no glow)
        { juce::Path arc;
          arc.addCentredArc (cx, cy, kr - 0.8f, kr - 0.8f, 0.0f,
                             juce::degreesToRadians (-150.0f), juce::degreesToRadians (-15.0f), true);
          g.setColour (juce::Colour (0xff6c6f76).withAlpha (0.5f));
          g.strokePath (arc, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
        g.setColour (juce::Colour (0xff101114));
        g.drawEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f, 1.0f);

        // big, soft indicator dot near the rim (dimmed off-white - not pure white)
        const float dr = kr * 0.17f;
        const float dx = cx + std::sin (ang) * (kr * 0.60f);
        const float dy = cy - std::cos (ang) * (kr * 0.60f);
        g.setColour (juce::Colour (0xffc2c8d0));
        g.fillEllipse (dx - dr, dy - dr, dr * 2.0f, dr * 2.0f);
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

        if (on)                                           // soft bloom when lit
        {
            g.setColour (c.withAlpha (0.18f));
            for (auto o : { juce::Point<float> (1, 0), { -1, 0 }, { 0, 1 }, { 0, -1 } })
                g.fillPath (p, juce::AffineTransform::translation (o.x, o.y));
        }
        g.setColour (c.withAlpha (on ? 1.0f : 0.68f));
        g.fillPath (p);
    }

    // TONVERK KEY: a flat, uniform matte face in a soft top-left-lit bevel. The light lives only on the
    // edge - a soft lip that holds at the top-left corner and feathers out, and a soft dark J at the
    // bottom-right. When lit, a rim in 'hue'. Built from gradients so it stays a clean swap for PNG art.
    static void paintTonverkKey (juce::Graphics& g, juce::Rectangle<float> r, float rad,
                                 bool on, juce::Colour hue)
    {
        g.setColour (juce::Colours::black.withAlpha (0.45f));                    // soft seat shadow, lower-right
        g.fillRoundedRectangle (r.translated (1.4f, 2.0f), rad);

        juce::ColourGradient bevel (juce::Colour (on ? 0xff46484f : 0xff3c3e45), r.getX(), r.getY(),
                                    juce::Colour (on ? 0xff1b1c20 : 0xff17181c), r.getRight(), r.getBottom(), false);
        bevel.addColour (0.5, juce::Colour (on ? 0xff2c2e33 : 0xff26282d));
        g.setGradientFill (bevel);
        g.fillRoundedRectangle (r, rad);

        const float inset = juce::jlimit (2.0f, 4.5f, r.getHeight() * 0.06f);
        auto face = r.reduced (inset);
        const float frad = juce::jmax (3.0f, rad - inset * 0.7f);
        g.setColour (juce::Colour (on ? 0xff212227 : 0xff1d1e22));               // flat, uniform matte face
        g.fillRoundedRectangle (face, frad);

        // feathered edge light, SCALED to the key: brightest at the corner, three passes of decreasing
        // width/alpha fake the soft blur, and the whole thing fades to nothing toward the far end.
        const float cw = juce::jlimit (0.55f, 1.3f, r.getHeight() * 0.04f);     // core stroke width
        auto edge = [&g, cw] (juce::Point<float> a, juce::Point<float> z, juce::Colour c, float peak)
        {
            auto mk = [&] (float pk) {
                juce::ColourGradient grd (c.withAlpha (pk), a.x, a.y, c.withAlpha (0.0f), z.x, z.y, false);
                grd.addColour (0.42, c.withAlpha (pk * 0.72f));
                grd.addColour (0.80, c.withAlpha (pk * 0.12f));
                return grd; };
            juce::Path p; p.startNewSubPath (a); p.lineTo (z);
            const auto cap = juce::PathStrokeType::curved; const auto end = juce::PathStrokeType::rounded;
            g.setGradientFill (mk (peak * 0.28f)); g.strokePath (p, juce::PathStrokeType (cw * 3.2f, cap, end)); // wide soft halo
            g.setGradientFill (mk (peak * 0.55f)); g.strokePath (p, juce::PathStrokeType (cw * 1.9f, cap, end)); // mid
            g.setGradientFill (mk (peak));         g.strokePath (p, juce::PathStrokeType (cw,        cap, end)); // crisp core
        };
        const juce::Colour lip (0xff7a7d86), jd (0xff0a0b0d);
        const float fx = face.getX(), fy = face.getY(), fr = face.getRight(), fb = face.getBottom();
        const float fw = face.getWidth(), fh = face.getHeight();
        const float ei = juce::jmax (1.0f, frad * 0.5f);                         // where the corner feather starts
        edge ({ fx + 0.7f, fy + ei }, { fx + 0.7f, fb - fh * 0.34f }, lip, 0.46f);   // lip, down the left
        edge ({ fx + ei, fy + 0.7f }, { fr - fw * 0.30f, fy + 0.7f }, lip, 0.46f);   // lip, across the top
        edge ({ fr - 0.7f, fb - ei }, { fr - 0.7f, fy + fh * 0.34f }, jd, 0.40f);    // J, up the right
        edge ({ fr - ei, fb - 0.7f }, { fx + fw * 0.30f, fb - 0.7f }, jd, 0.40f);    // J, across the bottom

        if (on)                                                                 // selected: lit rim + faint halo
        {
            const float rw = juce::jlimit (1.0f, 1.5f, r.getHeight() * 0.05f);
            g.setColour (hue.withAlpha (0.30f));
            g.drawRoundedRectangle (r.expanded (0.6f), rad + 0.6f, rw);
            g.setColour (hue);
            g.drawRoundedRectangle (r.reduced (0.2f), rad, rw);
        }
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                               const juce::Colour&, bool, bool isDown) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.5f);
        // Photoreal key art for every button. The body is identical whether idle or selected - only the
        // legend lights (drawButtonText). Pressed art shows only while the key is physically held down.
        const bool wide = r.getWidth() > r.getHeight() * 1.35f;
        paintKey (g, r, wide, isDown);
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
        // fallback (untagged keys, e.g. mixer M/S, MUTE/SOLO): same matte face, so light label; the
        // accent (on-colour) lights up when active, dim grey-white when idle.
        const bool on = b.getToggleState() || isDown;
        const juce::Colour hue = on ? b.findColour (juce::TextButton::buttonOnColourId)
                                    : juce::Colour (0xffe9ecf1);
        const auto bounds = b.getLocalBounds();
        const auto txt = b.getButtonText();
        g.setFont (juce::Font (juce::FontOptions().withHeight (
            juce::jmin (12.0f, (float) b.getHeight() * 0.56f))).boldened());
        if (on)
        {
            g.setColour (hue.withAlpha (0.16f));
            for (auto o : { juce::Point<int> (1, 0), { -1, 0 }, { 0, 1 }, { 0, -1 } })
                g.drawText (txt, bounds.translated (o.x, o.y), juce::Justification::centred, false);
        }
        g.setColour (hue.withAlpha (on ? 1.0f : 0.68f));
        g.drawText (txt, bounds, juce::Justification::centred, false);
    }
};
