#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>

#ifndef DL_VIRUS
 #define DL_VIRUS 1
#endif

//==============================================================================
// Desktop Classic: neutral molded gray with black vector ink.
// Legacy names are retained for the existing semantic roles.
//==============================================================================
namespace dl
{
    inline const juce::Colour background  { 0xffbcbcbc };
    inline const juce::Colour surface     { 0xffc4c4c4 };
    inline const juce::Colour selected    { 0xffa3a3a3 };
    inline const juce::Colour lineDim     { 0xff777777 };
    inline const juce::Colour line        { 0xff303030 };
    inline const juce::Colour lineBright  { 0xff101010 };
    inline const juce::Colour ink         { 0xff080808 };
    inline const juce::Colour inkDim      { 0xff303030 };
    inline const juce::Colour headerInk   { 0xff080808 };

    inline const juce::Colour cream      = surface;
    inline const juce::Colour creamHi    = background;
    inline const juce::Colour creamLo    = background;
    inline const juce::Colour woodDark   = background;
    inline const juce::Colour woodLite   = surface;
    inline const juce::Colour panel      = surface;
    inline const juce::Colour border     = lineDim;
    inline const juce::Colour orange     { 0xff151515 };
    inline const juce::Colour orangeLit  { 0xff202020 };
    inline const juce::Colour red        { 0xff181818 };
    inline const juce::Colour green      { 0xff242424 };
    inline const juce::Colour oledBg     { 0xffe5e5e5 };
    inline const juce::Colour phos       { 0xff222222 };
    inline const juce::Colour blue       = surface;
    inline const juce::Colour blueLit    = lineBright;
    inline const juce::Colour keycap     = surface;
    inline const juce::Colour gridBg     = background;
    inline juce::FontOptions classicOptions (float height, bool bold = false)
    {
        static const juce::Typeface::Ptr regular = juce::Typeface::createSystemTypefaceFor (
            BinaryData::ClassicPixelRegular_ttf, BinaryData::ClassicPixelRegular_ttfSize);
        static const juce::Typeface::Ptr heavy = juce::Typeface::createSystemTypefaceFor (
            BinaryData::ClassicPixelBold_ttf, BinaryData::ClassicPixelBold_ttfSize);
        return juce::FontOptions (bold ? heavy : regular).withHeight (height);
    }
    inline juce::Font classicFont (float height, bool bold = false)
    {
        return juce::Font (classicOptions (height, bold));
    }

    // OctaMED-inspired 2-tone relief. The neighboring edge pair provides the
    // indentation illusion without a gradient, black perimeter, or extra bezel.
    inline void bevel (juce::Graphics& g, juce::Rectangle<float> r, bool raised,
                       float weight, juce::Colour face, bool fill = true)
    {
        if (r.getWidth() <= 1.0f || r.getHeight() <= 1.0f) return;
        const float w = juce::jlimit (0.7f, juce::jmin (r.getWidth(), r.getHeight()) / 3.0f, weight);
        const float x = r.getX(), y = r.getY(), right = r.getRight(), bottom = r.getBottom();
        if (fill) { g.setColour (face); g.fillRect (r); }
        const juce::Colour high (0xfff1f1f1), low (0xff696969);
        // The upper and left edges catch light on raised keys; recesses reverse them.
        g.setColour (raised ? high : low);
        g.fillRect (x, y, r.getWidth(), w);
        g.fillRect (x, y, w, r.getHeight());
        g.setColour (raised ? low : high);
        g.fillRect (x + w, bottom - w, r.getWidth() - w, w);
        g.fillRect (right - w, y + w, w, r.getHeight() - w);
    }

    // Common logical pixel lattice, comparable to each bitmap typeface cell.
    // Curves are actually rasterised into this resolution, then scaled with
    // nearest-neighbour. The hard alpha cutoff removes modern smoothing.
    static constexpr float classicPixelPitch = 1.65f;
    template <typename Painter>
    inline void pixelCanvas (juce::Graphics& destination, juce::Rectangle<float> area,
                             Painter&& painter, bool opaque = false)
    {
        if (area.isEmpty()) return;
        const int w = juce::jmax (1, juce::roundToInt (area.getWidth() / classicPixelPitch));
        const int h = juce::jmax (1, juce::roundToInt (area.getHeight() / classicPixelPitch));
        juce::Image img (juce::Image::ARGB, w, h, true);
        {
            juce::Graphics g (img);
            g.addTransform (juce::AffineTransform::translation (-area.getX(), -area.getY())
                             .scaled ((float) w / area.getWidth(), (float) h / area.getHeight()));
            painter (g);
        }
        {
            juce::Image::BitmapData pixels (img, juce::Image::BitmapData::readWrite);
            // Tiny artwork uses a 1990s-style finite gray ramp. On the
            // transparent glyph layers only harden alpha; leave the ink colour.
            static constexpr int levels[] { 8, 32, 64, 96, 120, 150, 163, 188, 197, 221, 241, 255 };
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    auto c = pixels.getPixelColour (x, y);
                    if (c.getAlpha() < 106) { pixels.setPixelColour (x, y, juce::Colours::transparentBlack); continue; }
                    if (opaque)
                    {
                        const int gray = (int) c.getRed();
                        int best = levels[0];
                        for (auto v : levels) if (std::abs (gray - v) < std::abs (gray - best)) best = v;
                        c = juce::Colour ((juce::uint8) best, (juce::uint8) best, (juce::uint8) best);
                    }
                    else c = c.withAlpha (1.0f);
                    pixels.setPixelColour (x, y, c);
                }
        }
        juce::Graphics::ScopedSaveState restore (destination);
        destination.setOpacity (1.0f);
        destination.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        destination.drawImage (img, area);
    }

    inline void pixelStroke (juce::Graphics& g, const juce::Path& p, juce::Colour ink, float width)
    {
        if (p.isEmpty()) return;
        pixelCanvas (g, p.getBounds().expanded (width + 1.0f), [&] (juce::Graphics& raster)
        {
            raster.setColour (ink);
            raster.strokePath (p, juce::PathStrokeType (width));
        });
    }

}

class DigilordLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DigilordLookAndFeel()
    {
        setColour (juce::Label::textColourId, dl::ink);
        setColour (juce::Slider::backgroundColourId, dl::lineDim);
        setColour (juce::Slider::trackColourId, dl::line);
        setColour (juce::Slider::thumbColourId, dl::lineBright);
        setColour (juce::Slider::textBoxTextColourId, dl::ink);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xffdddddd));
        setColour (juce::Slider::textBoxOutlineColourId, dl::lineDim);
        setColour (juce::Slider::textBoxHighlightColourId, dl::lineDim);
        setColour (juce::TextButton::buttonColourId, dl::surface);
        setColour (juce::TextButton::buttonOnColourId, dl::selected);
        setColour (juce::TextButton::textColourOffId, dl::inkDim);
        setColour (juce::TextButton::textColourOnId, juce::Colour (0xffeeeeee));
        setColour (juce::ToggleButton::textColourId, dl::ink);
        setColour (juce::ToggleButton::tickColourId, dl::lineBright);
        setColour (juce::ToggleButton::tickDisabledColourId, dl::lineDim);
        setColour (juce::ComboBox::backgroundColourId, dl::background);
        setColour (juce::ComboBox::outlineColourId, dl::line);
        setColour (juce::ComboBox::focusedOutlineColourId, dl::lineBright);
        setColour (juce::ComboBox::textColourId, dl::ink);
        setColour (juce::ComboBox::arrowColourId, dl::lineBright);
        setColour (juce::PopupMenu::backgroundColourId, dl::background);
        setColour (juce::PopupMenu::textColourId, dl::ink);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, dl::selected);
        setColour (juce::PopupMenu::highlightedTextColourId, dl::ink);
        setColour (juce::TextEditor::backgroundColourId, dl::background);
        setColour (juce::TextEditor::textColourId, dl::ink);
        setColour (juce::TextEditor::outlineColourId, dl::lineDim);
        setColour (juce::TextEditor::focusedOutlineColourId, dl::lineBright);
        setColour (juce::TextEditor::highlightColourId, dl::lineDim);
        setColour (juce::TextEditor::highlightedTextColourId, dl::ink);
        setColour (juce::CaretComponent::caretColourId, dl::lineBright);
        setColour (juce::ScrollBar::thumbColourId, dl::line);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float pos, float startAngle, float endAngle,
                           juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height)
                                .reduced (2.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.44f;
        if (radius < 2.0f) return;

        // Early desktop-audio dial: a tiny bitmap of a raised gray cap, not
        // a black outlined symbol. Match the tracker font's logical pixels and
        // the molded panel's upper-left light / lower-right shadow.
        const auto dial = juce::Rectangle<float> (2.0f * radius, 2.0f * radius)
                             .withCentre (bounds.getCentre());
        const int n = juce::jmax (5, juce::roundToInt (dial.getWidth() / dl::classicPixelPitch));
        juce::Image bitmap (juce::Image::ARGB, n, n, true);
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float sn = std::sin (angle), cs = std::cos (angle);
        const bool engaged = slider.isMouseOverOrDragging();
        const bool enabled = slider.isEnabled();
        {
            juce::Image::BitmapData px (bitmap, juce::Image::BitmapData::writeOnly);
            const float halfPixel = 1.0f / (float) n; // in unit-radius coordinates
            for (int row = 0; row < n; ++row)
                for (int col = 0; col < n; ++col)
                {
                    const float u = (2.0f * ((float) col + 0.5f) / (float) n) - 1.0f;
                    const float v = (2.0f * ((float) row + 0.5f) / (float) n) - 1.0f;
                    const float r = std::sqrt (u*u + v*v);
                    if (r > 1.0f) continue;

                    // Finite gray ramp: the rim is light at 10 o'clock and
                    // dark at 4 o'clock, just like the square desktop buttons.
                    const float light = -(u + v) * 0.70710678f;
                    int shade;
                    if (r > 0.70f)
                        shade = light > 0.35f ? 244 : light > 0.0f ? 218
                              : light > -0.36f ? 141 : 91;
                    else
                        shade = light > 0.32f ? 226 : light > -0.22f ? 209 : 185;

                    if (engaged && enabled && r <= 0.70f)
                        shade = juce::jmin (241, shade + 12);

                    // A short recessed position notch, not a full-radius
                    // pointer or a central circle. The deepest gray is only
                    // used for the notch; no pure black anywhere in the cap.
                    const float along = u * sn - v * cs;
                    const float across = u * cs + v * sn;
                    if (along >= 0.29f && along <= 0.78f)
                    {
                        if (std::abs (across) <= juce::jmax (0.09f, halfPixel * 1.08f))
                            shade = 68;
                        else if (across > 0.0f && across < halfPixel * 2.0f)
                            shade = 241;
                    }
                    if (! enabled) shade = (shade + 3 * 188) / 4;
                    const auto gray = (juce::uint8) shade;
                    px.setPixelColour (col, row, juce::Colour (gray, gray, gray));
                }
        }
        juce::Graphics::ScopedSaveState restore (g);
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        g.drawImage (bitmap, dial);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float minPos, float maxPos,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style == juce::Slider::LinearBarVertical || style == juce::Slider::LinearBar)
        {
            // Invisible drag handles are overlaid by the editor's own displayed values.
            if (s.findColour (juce::Slider::trackColourId).isTransparent()
                && s.findColour (juce::Slider::thumbColourId).isTransparent()
                && s.findColour (juce::Slider::backgroundColourId).isTransparent())
                return;
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minPos, maxPos, style, s);
            return;
        }
        if (style != juce::Slider::LinearVertical && style != juce::Slider::LinearHorizontal)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minPos, maxPos, style, s);
            return;
        }
        if (width < 4 || height < 4) return;

        const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        const bool vertical = style == juce::Slider::LinearVertical;
        const bool engaged = s.isMouseOverOrDragging();
        const auto centre = r.getCentre();
        const auto rail = vertical ? juce::Line<float> { centre.x, r.getY() + 3.0f, centre.x, r.getBottom() - 3.0f }
                                   : juce::Line<float> { r.getX() + 3.0f, centre.y, r.getRight() - 3.0f, centre.y };
        const auto pt = vertical ? juce::Point<float> (centre.x, sliderPos) : juce::Point<float> (sliderPos, centre.y);
        g.setColour (dl::lineDim);
        g.drawLine (rail, 1.0f);
        g.setColour (dl::line);
        g.drawLine (juce::Line<float> { vertical ? rail.getEnd() : rail.getStart(), pt }, 1.15f);
        if (vertical && width >= 38)
        {
            g.setColour (dl::lineDim);
            for (int i = 0; i < 7; ++i)
            {
                const float tickY = r.getY() + 7.0f + (r.getHeight() - 14.0f) * (float) i / 6.0f;
                g.drawHorizontalLine ((int) tickY, centre.x - 14.0f, centre.x - 9.0f);
                g.drawHorizontalLine ((int) tickY, centre.x + 9.0f, centre.x + 14.0f);
            }
        }
        const auto cap = vertical ? juce::Rectangle<float> (juce::jmin (21.0f, r.getWidth() - 1.0f), 11.0f).withCentre (pt)
                                  : juce::Rectangle<float> (11.0f, juce::jmin (21.0f, r.getHeight() - 1.0f)).withCentre (pt);
        paintTonverkKey (g, cap, 2.0f, engaged, dl::lineBright);
        g.setColour (dl::ink);
        if (vertical) g.drawLine (cap.getX() + 3.0f, pt.y, cap.getRight() - 3.0f, pt.y, 1.0f);
        else          g.drawLine (pt.x, cap.getY() + 3.0f, pt.x, cap.getBottom() - 3.0f, 1.0f);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool down,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox& box) override
    {
        const auto bounds = juce::Rectangle<float> ((float) width, (float) height).reduced (0.75f);
        paintTonverkKey (g, bounds, 2.0f, down || box.hasKeyboardFocus (true), dl::lineBright);
        const float cx = (float) buttonX + (float) buttonW * 0.5f;
        const float cy = (float) buttonY + (float) buttonH * 0.5f;
        juce::Path arrow;
        arrow.startNewSubPath (cx - 4.0f, cy - 2.0f); arrow.lineTo (cx, cy + 2.0f);
        arrow.lineTo (cx + 4.0f, cy - 2.0f);
        dl::pixelStroke (g, arrow, box.isEnabled() ? dl::ink : dl::lineDim, 2.0f);
    }

    void drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h,
                      bool on, bool enabled, bool highlight, bool down) override
    {
        const auto r = juce::Rectangle<float> (x, y, w, h).reduced (1.5f);
        paintTonverkKey (g, r, 2.0f, (on || down || highlight) && enabled, dl::lineBright);
        if (on)
        {
            juce::Path tick;
            tick.startNewSubPath (r.getX() + r.getWidth() * 0.23f, r.getCentreY());
            tick.lineTo (r.getX() + r.getWidth() * 0.44f, r.getBottom() - r.getHeight() * 0.25f);
            tick.lineTo (r.getRight() - r.getWidth() * 0.20f, r.getY() + r.getHeight() * 0.26f);
            dl::pixelStroke (g, tick, enabled ? dl::ink : dl::line, 2.0f);
        }
    }

    void drawLabel (juce::Graphics& g, juce::Label& l) override
    {
        juce::LookAndFeel_V4::drawLabel (g, l);
        if (dynamic_cast<juce::Slider*> (l.getParentComponent()) != nullptr
            && ! l.findColour (juce::Label::backgroundColourId).isTransparent())
            dl::bevel (g, l.getLocalBounds().toFloat(), false, 1.1f, dl::surface, false);
    }

    juce::Font getLabelFont (juce::Label& l) override
    {
        return juce::Font (dl::classicOptions (juce::jmin (12.0f, (float) l.getHeight())));
    }

    juce::Font getComboBoxFont (juce::ComboBox& b) override
    {
        return juce::Font (dl::classicOptions (juce::jmin (13.0f, (float) b.getHeight() * 0.76f)));
    }

    juce::Font getPopupMenuFont() override
    {
        return juce::Font (dl::classicOptions (13.0f));
    }

    static juce::Colour buttonBase (juce::Button& b)
    {
        return b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId)
                                  : b.findColour (juce::TextButton::buttonColourId);
    }

    juce::Font getTextButtonFont (juce::TextButton& b, int buttonHeight) override
    {
        if (b.getProperties().getWithDefault ("bigGlyph", false))
            return juce::Font (dl::classicOptions (juce::jmin (26.0f, (float) buttonHeight * 0.95f)));
        return juce::LookAndFeel_V4::getTextButtonFont (b, buttonHeight);
    }

    // A legacy semantic colour can indicate that a button is selected without toggling.
    static bool backlitOn (juce::Button& b, bool isDown)
    {
        const auto bc = b.findColour (juce::TextButton::buttonColourId);
        return b.getToggleState() || isDown || bc == dl::orange || bc == dl::selected
            || (b.getProperties().contains ("backlit") && bc.getPerceivedBrightness() < 0.45f);
    }

    static juce::Colour backlitHue (juce::Button& b)
    {
        juce::ignoreUnused (b);
        return dl::lineBright;
    }

    // Musical-note glyphs for two 16ths, triplet, and half note.
    static void drawNoteGlyph (juce::Graphics& g, juce::Button& b, int type, bool on)
    {
        dl::pixelCanvas (g, b.getLocalBounds().toFloat(), [&] (juce::Graphics& pixel)
        { drawNoteGlyphPixels (pixel, b, type, on); });
    }

    static void drawNoteGlyphPixels (juce::Graphics& g, juce::Button& b, int type, bool on)
    {
        auto r = b.getLocalBounds().toFloat();
        g.setColour (on ? juce::Colour (0xffeeeeee) : dl::ink);
        const float hw = r.getHeight() * 0.13f, hh = r.getHeight() * 0.10f;   // notehead half-size
        const float stem = r.getHeight() * 0.40f, sw = juce::jmax (2.0f, hw * 0.42f);
        auto head = [&] (float x, float y, bool filled)
        {
            juce::Path p; p.addEllipse (x - hw, y - hh, hw * 2.0f, hh * 2.0f);
            p.applyTransform (juce::AffineTransform::rotation (-0.32f, x, y));
            if (filled) g.fillPath (p); else g.strokePath (p, juce::PathStrokeType (juce::jmax (2.0f, hh * 0.72f)));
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
            g.setFont (juce::Font (dl::classicOptions (r.getHeight() * 0.30f, true)));
            g.drawText ("3", juce::Rectangle<float> (sx[0], top - r.getHeight() * 0.36f, sx[2] - sx[0], r.getHeight() * 0.30f),
                        juce::Justification::centred, false);
        }
    }

    // Transport symbols for the cassette + generator keys: 0 PLAY (right triangle), 1 STOP (square),
    // 2 REC (circle), 3 REV (left triangle). Drawn in the key's hue, dim when idle, bright when lit.
    static void drawTransportGlyph (juce::Graphics& g, juce::Button& b, int type, juce::Colour c, bool on)
    {
        auto r = b.getLocalBounds().toFloat();
        const bool label = r.getHeight() >= 26.0f && r.getWidth() >= 36.0f;
        const float s = juce::jmin (r.getWidth(), r.getHeight()) * (label ? 0.20f : 0.28f);
        const float cx = r.getCentreX(), cy = r.getCentreY() - (label ? r.getHeight() * 0.12f : 0.0f);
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
            p.addRectangle (juce::Rectangle<float> (s * 1.7f, s * 1.7f).withCentre ({ cx, cy }));
        else                                              // REC circle
            p.addEllipse (juce::Rectangle<float> (s * 1.8f, s * 1.8f).withCentre ({ cx, cy }));

        const auto ink = on ? juce::Colour (0xffeeeeee) : dl::ink;
        dl::pixelCanvas (g, p.getBounds().expanded (1.0f), [&] (juce::Graphics& pixel)
        { pixel.setColour (ink); pixel.fillPath (p); });
        g.setColour (ink);
        if (label)
        {
            static const char* labels[] = { "Play", "Stop", "Record", "Rev" };
            g.setFont (juce::Font (dl::classicOptions (10.0f, true)));
            g.drawFittedText (labels[juce::jlimit (0, 3, type)], b.getLocalBounds().removeFromBottom (15).reduced (3, 1),
                              juce::Justification::centred, 1, 0.8f);
        }
    }

    // Classic rectangular plastic key. Unequal edge weights convey depth.
    static void paintTonverkKey (juce::Graphics& g, juce::Rectangle<float> r, float rad,
                                 bool on, juce::Colour hue)
    {
        juce::ignoreUnused (rad, hue);
        if (juce::jmin (r.getWidth(), r.getHeight()) < 3.0f) return;
        dl::bevel (g, r, ! on, 2.0f, on ? juce::Colour (0xffa8a8a8) : dl::surface);

    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                               const juce::Colour& bc, bool isOver, bool isDown) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const bool on = backlitOn (b, isDown);
        // Latched or held buttons use visibly recessed edges.
        const bool transport = b.getProperties().contains ("xport");
        const bool active = b.isEnabled() && (on || isDown);
        const auto lineColour = on && !transport ? backlitHue (b) : dl::lineBright;
        paintTonverkKey (g, r, 2.1f, active, lineColour);
        // OctaMED uses inverted black active faces inside the depressed relief.
        if (on && b.isEnabled() && r.getWidth() > 6.0f && r.getHeight() > 6.0f)
        {
            g.setColour (juce::Colour (0xff181818));
            g.fillRect (r.reduced (2.0f));
        }
        if (!transport && !on && bc == dl::selected && r.getWidth() > 8.0f && r.getHeight() > 8.0f)
        {
            g.setColour (dl::lineDim);
            g.drawLine (r.getX() + 4.0f, r.getBottom() - 2.5f, r.getRight() - 4.0f, r.getBottom() - 2.5f, 0.75f);
        }
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool isDown) override
    {
        const bool on = backlitOn (b, isDown);
        if (b.getProperties().contains ("noteglyph"))
        {
            drawNoteGlyph (g, b, (int) b.getProperties()["noteglyph"], on);
            return;
        }
        if (b.getProperties().contains ("xport"))
        {
            drawTransportGlyph (g, b, (int) b.getProperties()["xport"], backlitHue (b), on);
            return;
        }
        const auto bounds = b.getLocalBounds().reduced (2, 0);
        const auto& txt = b.getButtonText();
        const bool big = b.getProperties().getWithDefault ("bigGlyph", false);
        const float cap = big ? 24.0f : (b.getProperties().contains ("backlit") ? 15.0f : 12.0f);
        g.setFont (juce::Font (dl::classicOptions (
            juce::jmin (cap, (float) b.getHeight() * (big ? 0.86f : 0.58f)), true)));
        const auto labelColour = on && b.isEnabled() ? juce::Colour (0xffeeeeee) : dl::ink;
        g.setColour (labelColour.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.62f));
        g.drawFittedText (txt, bounds, juce::Justification::centred, 1, 0.67f);
    }

    static void drawLed (juce::Graphics& g, juce::Rectangle<float> lamp, bool on)
    {
        if (lamp.getWidth() < 2.0f || lamp.getHeight() < 2.0f) return;
        g.setColour (dl::background);
        g.fillRect (lamp);
        g.setColour (on ? dl::lineBright : dl::lineDim);
        const float w = juce::jlimit (0.7f, 1.25f, lamp.getWidth() * 0.12f);
        g.drawRect (lamp, w);
        if (on)
        {
            g.setColour (dl::ink);
            g.fillRect (lamp.reduced (w * 0.5f));
        }
    }
};
