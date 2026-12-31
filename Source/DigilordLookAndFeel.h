#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"   // pre-rendered button filmstrips (embedded via DigilordSamples)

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
    // Palette is now runtime-switchable so the plugin can carry alternate SKINS.
    // These hold the MODERN (default dark) values; applySkin() swaps them.
    inline juce::Colour cream      { 0xff202228 };   // section fill
    inline juce::Colour creamHi     { 0xff000000 };   // background
    inline juce::Colour creamLo     { 0xff000000 };
    inline juce::Colour woodDark     { 0xff0a0a0b };
    inline juce::Colour woodLite      { 0xff0a0a0b };
    inline juce::Colour panel        { 0xff1c1d20 };  // tab label block
    inline juce::Colour border       { 0xff8c97a8 };  // divider/outline
    inline juce::Colour ink           { 0xffffffff };  // text
    inline juce::Colour headerInk      { 0xffffffff };
    inline juce::Colour inkDim         { 0xffffffff };
    inline juce::Colour orange          { 0xffe11818 };  // accent/LED
    inline juce::Colour orangeLit        { 0xffff3a2a };
    inline juce::Colour red               { 0xffc01808 };
    inline juce::Colour green              { 0xff2fae3a };
    inline juce::Colour oledBg             { 0xff050607 };   // screen background
    inline juce::Colour phos               { 0xffd6e4ff };   // screen phosphor
    inline juce::Colour blue               { 0xff303236 };   // buttons
    inline juce::Colour blueLit             { 0xff44464a };
    inline juce::Colour keycap              { 0xff303236 };
    inline juce::Colour gridBg             { 0xff161619 };   // sequencer cells

    enum Skin { Modern = 0, Classic = 1 };
    inline int skin = Modern;                 // active skin (set by applySkin)

    // CLASSIC descriptions read "Capital then lower case" (Mac Chicago style). Short all-caps
    // tokens (<=3 chars: VCF, LFO, ENV, BD, ON...) stay as acronyms; longer words get title case.
    inline juce::String classicCase (const juce::String& s)
    {
        if (skin != Classic) return s;
        juce::String out, word;
        auto flush = [&]
        {
            if (word.isEmpty()) return;
            bool hasDigit = false; for (auto c : word) if (juce::CharacterFunctions::isDigit (c)) hasDigit = true;
            const bool realWord = (word.toUpperCase() == "WOW");  // short real words that aren't acronyms
            if (! realWord && (word.length() <= 3 || hasDigit)) out += word;     // acronym / number token stays as-is
            else out += word.substring (0, 1).toUpperCase() + word.substring (1).toLowerCase();
            word.clear();
        };
        for (int i = 0; i < s.length(); ++i)
        {
            auto c = s[i];
            if (juce::CharacterFunctions::isLetter (c) || juce::CharacterFunctions::isDigit (c)) word += juce::String::charToString (c);
            else { flush(); out += juce::String::charToString (c); }
        }
        flush();
        return out;
    }

    // Preferred CLASSIC face name (routing name for explicit fonts): the embedded ChicagoFLF
    // is returned by the LookAndFeel's getTypefaceForFont, so the name just needs to route there.
    inline juce::String classicFaceName() { return juce::Font::getDefaultMonospacedFontName(); }

    // The embedded ChicagoFLF typeface (bundled in BinaryData), loaded once.
    inline juce::Typeface::Ptr classicTypeface()
    {
        static juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor (
            BinaryData::ChicagoFLF_ttf, (size_t) BinaryData::ChicagoFLF_ttfSize);
        return tf;
    }

    // A Font bound directly to the embedded ChicagoFLF typeface (so raw g.setFont uses it).
    inline juce::Font classicFont (float height)
    {
        if (auto tf = classicTypeface())
            return juce::Font (tf).withHeight (height);
        return juce::Font (juce::FontOptions (classicFaceName(), height, juce::Font::bold));
    }

    // The embedded Divine typeface (MODERN header logo), loaded once.
    inline juce::Typeface::Ptr divineTypeface()
    {
        static juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor (
            BinaryData::Divine_ttf, (size_t) BinaryData::Divine_ttfSize);
        return tf;
    }

    inline juce::Font divineFont (float height)
    {
        if (auto tf = divineTypeface())
            return juce::Font (tf).withHeight (height);
        return juce::Font (juce::FontOptions().withHeight (height));
    }

    inline void applySkin (int s)
    {
        skin = s;
        auto C = [] (juce::uint32 v) { return juce::Colour (v); };
        if (s == Classic)
        {
            // CLASSIC: early-90s neutral greyscale (Atari GEM / Sonic Foundry / Cubase)
            cream = C(0xffbcbcbc); creamHi = C(0xffbcbcbc); creamLo = C(0xffbcbcbc);   // flat neutral grey
            woodDark = C(0xff000000); woodLite = C(0xff000000);                        // window border frame
            panel = C(0xffbcbcbc);                                                     // panels == same grey, bevel tells them apart
            border = C(0xff000000);                                                   // black outlines
            ink = C(0xff000000); headerInk = C(0xff000000); inkDim = C(0xff000000);    // black text
            orange = C(0xff000000); orangeLit = C(0xff000000);                         // LEDs -> filled black
            red = C(0xff000000); green = C(0xff000000);
            oledBg = C(0xffffffff); phos = C(0xff000000);                              // white screens, black ink
            blue = C(0xffbcbcbc); blueLit = C(0xffffffff);                             // flat grey buttons
            keycap = C(0xffbcbcbc); gridBg = C(0xffffffff);                            // white grid
        }
        else
        {
            cream = C(0xff202228); creamHi = C(0xff000000); creamLo = C(0xff000000);
            woodDark = C(0xff0a0a0b); woodLite = C(0xff0a0a0b);
            panel = C(0xff1c1d20); border = C(0xff8c97a8);
            ink = C(0xffffffff); headerInk = C(0xffffffff); inkDim = C(0xffffffff);
            orange = C(0xffe11818); orangeLit = C(0xffff3a2a);
            red = C(0xffc01808); green = C(0xff2fae3a);
            oledBg = C(0xff050607); phos = C(0xffd6e4ff);
            blue = C(0xff303236); blueLit = C(0xff44464a);
            keycap = C(0xff303236); gridBg = C(0xff161619);
        }
    }
}

class DigilordLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DigilordLookAndFeel() { refreshColours(); }

    // re-pull palette colours after a skin switch
    void refreshColours()
    {
        setColour (juce::Label::textColourId, dl::ink);
        setColour (juce::Slider::textBoxTextColourId, dl::ink);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TextButton::textColourOffId, dl::ink);
        setColour (juce::TextButton::textColourOnId, dl::skin == dl::Classic ? juce::Colours::black : juce::Colours::white);
    }

    // CLASSIC skin uses a monospaced (pixel-ish) system face for everything
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& font) override
    {
        if (dl::skin == dl::Classic)
            if (auto tf = dl::classicTypeface()) return tf;    // embedded ChicagoFLF for all text
        return juce::LookAndFeel_V4::getTypefaceForFont (font);
    }

    // CLASSIC: a slider's value readout becomes a SUNKEN white number field (early-90s dialog style)
    void drawLabel (juce::Graphics& g, juce::Label& label) override
    {
        if (dl::skin == dl::Classic)
        {
            if (dynamic_cast<juce::Slider*> (label.getParentComponent()) != nullptr)
            {
                auto r = label.getLocalBounds();                 // "low" sunken white number field
                g.setColour (juce::Colours::white); g.fillRect (r);
                classicBevel (g, r, true);
                g.setColour (juce::Colours::black);
                g.setFont (dl::classicFont (juce::jmin (12.0f, (float) r.getHeight() * 0.82f)));
                g.drawText (label.getText(), r.reduced (2, 0), juce::Justification::centred, false);
                return;
            }
            // caption label: title-case, keep its own colour/justification
            g.fillAll (label.findColour (juce::Label::backgroundColourId));
            g.setColour (label.findColour (juce::Label::textColourId));
            g.setFont (dl::classicFont (label.getFont().getHeight()));
            g.drawFittedText (dl::classicCase (label.getText()), label.getLocalBounds().reduced (label.getBorderSize().getLeftAndRight() / 2, 0),
                              label.getJustificationType(), 1, 0.58f);
            return;
        }
        juce::LookAndFeel_V4::drawLabel (g, label);
    }

    // CLASSIC combo box: "low" sunken white info field + "high" raised grey arrow button (like a GEM dropdown)
    void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox& box) override
    {
        const bool tabStyle = (bool) box.getProperties().getWithDefault ("tabStyle", false);
        if (dl::skin == dl::Classic)
        {
            if (tabStyle)   // dropdown that lives in a folder-tab: blend into the cream tab, black text + chevron
            {
                g.setColour (juce::Colours::black);
                g.setFont (dl::classicFont (14.6f));   // same face/size as the Classic section tabs
                g.drawText (dl::classicCase (box.getText()), juce::Rectangle<int> (6, 0, width - 18, height),
                            juce::Justification::centredLeft, false);
                box.setColour (juce::ComboBox::textColourId, juce::Colours::transparentBlack);
                const float cx = (float) width - 10.0f, cy = (float) height * 0.5f;
                juce::Path tri;
                tri.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
                g.setColour (juce::Colours::black); g.fillPath (tri);
                return;
            }
            auto r = juce::Rectangle<int> (0, 0, width, height);
            const int aw = juce::jlimit (16, 22, height);
            auto arrB = r.removeFromRight (aw);
            g.setColour (juce::Colours::white); g.fillRect (r);       // info field (low)
            classicBevel (g, r, true);
            g.setColour (dl::cream); g.fillRect (arrB);               // arrow button (high)
            classicBevel (g, arrB, isButtonDown);
            g.setColour (juce::Colours::black);
            auto af = arrB.toFloat().withSizeKeepingCentre (7.0f, 4.0f);
            juce::Path tri;
            tri.addTriangle (af.getX(), af.getY(), af.getRight(), af.getY(), af.getCentreX(), af.getBottom());
            g.fillPath (tri);
            return;
        }
        // Tab-style dropdown: reads as a section-tab heading (no field/outline), white bold text +
        // a small white chevron, so the synth selector matches the folder-tabs it sits in.
        if (tabStyle)
        {
            juce::ignoreUnused (buttonX, buttonY, buttonW, buttonH, isButtonDown);
            // Draw the heading text here with the SAME font as the section folder-tabs (panelBox),
            // so it matches exactly; the ComboBox's own Label is made transparent so it doesn't
            // re-draw it in a lighter weight.
            juce::Font tf (juce::FontOptions().withHeight (13.0f)); tf = tf.boldened();
            g.setColour (juce::Colours::white);
            g.setFont (tf);
            g.drawText (box.getText(), juce::Rectangle<int> (3, 0, width - 14, height),
                        juce::Justification::centredLeft, false);
            box.setColour (juce::ComboBox::textColourId, juce::Colours::transparentBlack);
            const float cx = (float) width - 9.0f, cy = (float) height * 0.5f + 0.5f;
            juce::Path tri;
            tri.startNewSubPath (cx - 3.5f, cy - 2.0f);
            tri.lineTo (cx,        cy + 2.5f);
            tri.lineTo (cx + 3.5f, cy - 2.0f);
            g.setColour (juce::Colours::white.withAlpha (0.8f));
            g.strokePath (tri, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            return;
        }
        // MODERN: one unified dropdown style for every ComboBox - the SIDECHAIN look
        // (translucent black field, thin phosphor outline, phosphor chevron).
        juce::ignoreUnused (buttonX, buttonY, buttonW, buttonH, isButtonDown);
        auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (bounds, 3.0f);
        g.setColour (dl::phos.withAlpha (0.5f));
        g.drawRoundedRectangle (bounds, 3.0f, 1.0f);
        const float cx = (float) width - 12.0f, cy = (float) height * 0.5f;
        juce::Path tri;
        tri.startNewSubPath (cx - 4.0f, cy - 2.5f);
        tri.lineTo (cx,        cy + 2.5f);
        tri.lineTo (cx + 4.0f, cy - 2.5f);
        g.setColour (dl::phos);
        g.strokePath (tri, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        box.setColour (juce::ComboBox::textColourId, dl::ink);   // keep the label readable on the dark field
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        if (dl::skin == dl::Classic)
        {
            if ((bool) box.getProperties().getWithDefault ("tabStyle", false))
            {
                label.setBounds (6, 0, box.getWidth() - 16, box.getHeight());
                label.setJustificationType (juce::Justification::centredLeft);
                label.setFont (dl::classicFont (14.6f));
                return;
            }
            const int aw = juce::jlimit (16, 22, box.getHeight());
            label.setBounds (1, 1, box.getWidth() - aw - 2, box.getHeight() - 2);
            label.setFont (dl::classicFont (juce::jmin (15.0f, (float) box.getHeight() * 0.70f)));
            return;
        }
        if ((bool) box.getProperties().getWithDefault ("tabStyle", false))
        {
            label.setBounds (2, 0, box.getWidth() - 14, box.getHeight());   // fill, leave room for the chevron
            label.setJustificationType (juce::Justification::centredLeft);
            juce::Font tf (juce::FontOptions().withHeight (13.0f)); tf = tf.boldened();   // match panelBox section tabs
            label.setFont (tf);
            label.setMinimumHorizontalScale (1.0f);
            return;
        }
        juce::LookAndFeel_V4::positionComboBoxText (box, label);
    }

    juce::Font getComboBoxFont (juce::ComboBox& box) override
    {
        if (dl::skin == dl::Classic)
            return dl::classicFont ((bool) box.getProperties().getWithDefault ("tabStyle", false)
                                        ? 14.6f : juce::jmin (15.0f, (float) box.getHeight() * 0.70f));
        if ((bool) box.getProperties().getWithDefault ("tabStyle", false))
        { juce::Font tf (juce::FontOptions().withHeight (13.0f)); tf = tf.boldened(); return tf; }   // match the folder-tab headings
        return juce::LookAndFeel_V4::getComboBoxFont (box);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float pos, float startAngle, float endAngle,
                           juce::Slider&) override
    {
        auto b = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (2.0f);
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float R  = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const float ang = startAngle + pos * (endAngle - startAngle);

        if (dl::skin == dl::Classic)
        {
            // "high" raised dial: grey face, light from upper-left (white upper-left arc,
            // black lower-right arc), black pointer line
            const float kr = R * 0.88f;
            g.setColour (dl::cream);
            g.fillEllipse (cx - kr, cy - kr, kr * 2.0f, kr * 2.0f);
            const float pi = juce::MathConstants<float>::pi;
            auto arc = [&] (float a0, float a1, juce::Colour col)
            {
                juce::Path p; const int N = 28;
                for (int i = 0; i <= N; ++i)
                { const float a = a0 + (a1 - a0) * (float) i / (float) N;
                  const float px = cx + std::sin (a) * kr, py = cy - std::cos (a) * kr;
                  if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py); }
                g.setColour (col); g.strokePath (p, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };
            arc (5.0f * pi / 4.0f, 9.0f * pi / 4.0f, juce::Colours::white);   // upper-left highlight (thick)
            arc (pi / 4.0f,        5.0f * pi / 4.0f, juce::Colours::black);   // lower-right shadow (thick)
            g.setColour (juce::Colours::black);
            g.drawLine (cx, cy, cx + std::sin (ang) * kr * 0.84f, cy - std::cos (ang) * kr * 0.84f, 3.0f);
            return;
        }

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

    // Transport symbols: 0 PLAY (right triangle), 1 STOP (square), 2 REC (filled dot), 3 REV (left
    // triangle). Drawn in the key's hue, dim when idle, bright + a tight bloom when lit.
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
        else                                              // REC dot
            p.addEllipse (juce::Rectangle<float> (s * 1.7f, s * 1.7f).withCentre ({ cx, cy }));

        if (on)                                           // soft bloom when lit
        {
            g.setColour (c.withAlpha (0.18f));
            for (auto o : { juce::Point<float> (1, 0), { -1, 0 }, { 0, 1 }, { 0, -1 } })
                g.fillPath (p, juce::AffineTransform::translation (o.x, o.y));
        }
        g.setColour (c.withAlpha (on ? 1.0f : 0.80f));
        g.fillPath (p);
    }

    // Pre-rendered button filmstrip (6 frames stacked: off/dim/lit up, then off/dim/lit down).
    // Loaded once and cached by name via the embedded binary data.
    static juce::Image stripFor (const juce::String& name)
    {
        int sz = 0;
        const char* data = BinaryData::getNamedResource ((name + "_png").toRawUTF8(), sz);
        if (data == nullptr || sz == 0) return {};
        return juce::ImageCache::getFromMemory (data, sz);   // ImageCache de-dupes by data
    }

    // Two-frame max-brightness button pack: separate off/on images (not stacked). Pick by state.
    static juce::Image stripFor2 (const juce::String& name, bool on)
    {
        int sz = 0;
        const char* data = BinaryData::getNamedResource ((name + (on ? "_on_png" : "_off_png")).toRawUTF8(), sz);
        if (data == nullptr || sz == 0) return {};
        return juce::ImageCache::getFromMemory (data, sz);
    }

    // Map a filmstrip name to a short text label for the CLASSIC (text) skin.
    static juce::String classicStripLabel (const juce::String& s)
    {
        if (s == "tl_play"  || s == "t_play")    return "PLAY";
        if (s == "tl_record"|| s == "t_record")  return "REC";
        if (s == "tl_reverse"|| s == "t_reverse")return "REV";
        if (s == "tl_stop"  || s == "t_stop")    return "STOP";
        if (s == "gen1")    return "1";
        if (s == "geninf")  return juce::String::fromUTF8 ("\xE2\x88\x9E");   // infinity symbol
        if (s == "clr_smp") return "CLR SMP";
        if (s == "smpl")    return "SMPL";
        if (s == "m_off")   return "M OFF";
        if (s == "s_off")   return "S OFF";
        if (s == "mute" || s == "mute_purple") return "M";
        if (s == "solo")    return "S";
        if (s == "roll")    return "ROLL";
        if (s == "rev_off") return "REV OFF";
        if (s == "del_off") return "DEL OFF";
        if (s == "arp_on" || s == "on_blue") return "ON";
        if (s == "pp")      return "PP";
        if (s == "key_lock")return "KEY LOCK";
        if (s == "pencil")  return "EDIT";
        if (s == "vinyl")   return "VINYL";
        if (s == "auto")    return "AUTO";
        if (s == "nav_left")return "<";
        if (s == "nav_right")return ">";
        if (s == "tape_1bar") return "1 BAR";
        if (s.startsWith ("tape_1_")) return "1/" + s.substring (7);
        if (s.startsWith ("kit_")) return "KIT " + s.substring (4).toUpperCase();
        if (s == "custom")  return "CUSTOM";
        if (s == "straight")return "1/4";
        if (s == "triplet") return "3";
        if (s == "half")    return "1/2";
        return s.toUpperCase();   // bd/sd/mt/... and the edit keys read as their names
    }

    // early-90s 3D edge. raised = white top/left + black bottom/right; sunken = the reverse.
    static void classicBevel (juce::Graphics& g, juce::Rectangle<int> r, bool sunken, float t = 2.0f)
    {
        const float x = (float) r.getX(), y = (float) r.getY(), w = (float) r.getWidth(), h = (float) r.getHeight();
        const juce::Colour lite (0xffffffff), dark (0xff000000);
        g.setColour (sunken ? dark : lite);
        g.fillRect (x, y, w, t);                    // top
        g.fillRect (x, y, t, h);                    // left
        g.setColour (sunken ? lite : dark);
        g.fillRect (x, y + h - t, w, t);            // bottom
        g.fillRect (x + w - t, y, t, h);            // right
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                               const juce::Colour&, bool, bool isDown) override
    {
        if (dl::skin == dl::Classic)
        {
            const bool on = backlitOn (b, isDown) || isDown;
            auto r = b.getLocalBounds();
            if (b.getProperties().contains ("dropdown"))
            {
                // two parts: a "low" sunken white info field + a "high" raised arrow button on the right
                const int aw = juce::jlimit (16, 22, r.getHeight());
                auto arrB = r.removeFromRight (aw);
                g.setColour (juce::Colours::white); g.fillRect (r);       // info field (low, white)
                classicBevel (g, r, true);
                g.setColour (dl::cream); g.fillRect (arrB);               // arrow button (high)
                classicBevel (g, arrB, isDown);                          // sunken only while pressed
                return;
            }
            // coloured hot-cue buttons keep their colour in CLASSIC (raised, or sunken when pressed)
            if (b.getProperties().contains ("cuecol"))
            {
                g.setColour (juce::Colour ((juce::uint32) (int) b.getProperties()["cuecol"]));
                g.fillRect (r);
                classicBevel (g, r, isDown);
                return;
            }
            // MUTE in CLASSIC uses NO colour: FULL mute = solid black (handled by the normal "on" branch
            // below); DRY (FX-only) mute = a NORMAL face marked only by a bold black OUTLINE.
            if (on && b.getProperties()["strip"].toString() == "mute_purple")
            {
                g.setColour (dl::cream); g.fillRect (r);          // normal (un-muted) face...
                classicBevel (g, r, false);                       // ...raised, not sunken
                g.setColour (juce::Colours::black);
                g.drawRect (r.reduced (1), 2);                    // ...marked by a bold outline = DRY mute
                return;
            }
            // raised bevelled button (light from upper-left); solid black when selected/pressed
            if (on)
            {
                g.setColour (juce::Colours::black); g.fillRect (r);
                classicBevel (g, r, true);           // sunken frame around the lit button
            }
            else
            {
                g.setColour (dl::cream); g.fillRect (r);
                classicBevel (g, r, false);          // raised
            }
            return;
        }
        // ---- TWO-FRAME PACK (opt-in via "strip2"): off/on max-brightness rubber caps ----
        if (b.getProperties().contains ("strip2"))
        {
            const auto bc = b.findColour (juce::TextButton::buttonColourId);
            const bool isOn = b.getToggleState() || bc == dl::orange || bc == dl::orangeLit || isDown;
            auto img = stripFor2 (b.getProperties()["strip2"].toString(), isOn);
            if (img.isValid())
            {
                auto db = b.getLocalBounds().toFloat();
                const float fa = (float) img.getWidth() / (float) img.getHeight();
                float tw = db.getWidth(), th = tw / fa;
                if (th > db.getHeight()) { th = db.getHeight(); tw = th * fa; }
                const float tx = db.getX() + (db.getWidth()  - tw) * 0.5f;
                const float ty = db.getY() + (db.getHeight() - th) * 0.5f;
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (img, tx, ty, tw, th, 0, 0, img.getWidth(), img.getHeight(), false);
                return;
            }
        }
        // ---- PRE-RENDERED ART (opt-in via the "strip" property): pick the frame from the filmstrip by
        //      light state (dim at rest, lit when active) and press. Label/symbol is baked into the art. ----
        if (b.getProperties().contains ("strip"))
        {
            const juce::String sn = b.getProperties()["strip"].toString();
            const auto bc2 = b.findColour (juce::TextButton::buttonColourId);
            const bool on2 = b.getToggleState() || bc2 == dl::orange || bc2 == dl::orangeLit || isDown;   // light while pressed
            // NEW Matched-Selector-62 pack (off = white, on = baked colour). Falls back to the old filmstrip.
            if (auto img2 = stripFor2 (sn, on2); img2.isValid())
            {
                auto db = b.getLocalBounds().toFloat();
                const float fa = (float) img2.getWidth() / (float) img2.getHeight();
                float tw = db.getWidth(), th = tw / fa;
                if (th > db.getHeight()) { th = db.getHeight(); tw = th * fa; }
                const float tx = db.getX() + (db.getWidth()  - tw) * 0.5f;
                const float ty = db.getY() + (db.getHeight() - th) * 0.5f;
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (img2, tx, ty, tw, th, 0, 0, img2.getWidth(), img2.getHeight(), false);
                return;
            }
            auto img = stripFor (sn);
            if (img.isValid())
            {
                const int fw = img.getWidth(), fh = img.getHeight() / 6;
                // light level is independent of the press row: 0 off (no colour), 1 dim (hover), 2 lit (on)
                const auto bc = b.findColour (juce::TextButton::buttonColourId);
                const bool isOn = b.getToggleState() || bc == dl::orange || bc == dl::orangeLit;
                const int light = isOn ? 2 : 0;   // two states only: 0 off (no colour), 2 lit (on)
                const int frame = light + 3 * (isDown ? 1 : 0);
                // fit the frame inside the button KEEPING its aspect ratio (never stretch)
                auto db = b.getLocalBounds().toFloat();
                const float fa = (float) fw / (float) fh;             // frame aspect
                float tw = db.getWidth(), th = tw / fa;               // try full width
                if (th > db.getHeight()) { th = db.getHeight(); tw = th * fa; }  // else clamp to height
                const float tx = db.getX() + (db.getWidth()  - tw) * 0.5f;
                const float ty = db.getY() + (db.getHeight() - th) * 0.5f;
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (img, tx, ty, tw, th, 0, frame * fh, fw, fh, false);
                return;
            }
        }
        // MODERN dropdown/name buttons (preset + pattern "Init" selectors) match the ComboBox style
        // exactly: translucent black field, thin phosphor outline, phosphor chevron.
        if (b.getProperties().contains ("dropdown"))
        {
            auto bb = b.getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRoundedRectangle (bb, 3.0f);
            g.setColour (dl::phos.withAlpha (0.5f));
            g.drawRoundedRectangle (bb, 3.0f, 1.0f);
            const float cx = bb.getRight() - 12.0f, cy = bb.getCentreY();
            juce::Path tri;
            tri.startNewSubPath (cx - 4.0f, cy - 2.5f);
            tri.lineTo (cx,        cy + 2.5f);
            tri.lineTo (cx + 4.0f, cy - 2.5f);
            g.setColour (dl::phos);
            g.strokePath (tri, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            return;
        }
        // ---- BLACK BACKLIT style (opt-in via the "backlit" property): matte black face, the glyph
        //      colour (hue) backlit - dim when idle, bright + glow + lit edge when selected. ----
        if (b.getProperties().contains ("backlit"))
        {
            // FLAT BLACK button: no gloss, no interior wash. The only light leaving the button is the
            // lettering (drawn in drawButtonText) and the rim, which lights up in the hue when selected.
            auto r = b.getLocalBounds().toFloat().reduced (1.5f);
            const float rad = juce::jmin (12.0f, r.getHeight() * 0.26f);
            const bool on = backlitOn (b, isDown);
            const juce::Colour hue = backlitHue (b);
            g.setColour (juce::Colours::black.withAlpha (0.5f));                  // seat it on the panel (shadow, not light)
            g.fillRoundedRectangle (r.translated (0.0f, 1.2f), rad);
            g.setColour (juce::Colour (0xff0a0b0d));                              // flat matte black face
            g.fillRoundedRectangle (r, rad);
            if (on)                                                              // lit: interior glow + lit rim + halo
            {
                g.setColour (hue.withAlpha (0.30f));                             // interior wash so the whole cap reads as lit
                g.fillRoundedRectangle (r, rad);
                g.setColour (hue.withAlpha (0.40f));
                g.drawRoundedRectangle (r.expanded (0.8f), rad + 0.8f, 1.6f);
                g.setColour (hue);
                g.drawRoundedRectangle (r, rad, 1.8f);
            }
            else
            {
                g.setColour (juce::Colour (0xff232529));                          // dim dark rim (duller when off)
                g.drawRoundedRectangle (r, rad, 1.0f);
            }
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
        if (dl::skin == dl::Classic)
        {
            const bool on = backlitOn (b, isDown) || isDown;
            juce::String t;
            if (b.getProperties().contains ("strip"))                     // strip label wins over hidden text
                t = classicStripLabel (b.getProperties()["strip"].toString());
            else if (b.getProperties().contains ("strip2"))
                t = b.getProperties()["strip2"].toString() == "vinyl_tape_switch"
                      ? b.getButtonText()                                   // TAPE<->VINYL: live label, not a baked one
                      : classicStripLabel (b.getProperties()["strip2"].toString());
            else
                t = b.getButtonText();
            if (b.getProperties().contains ("noteglyph")) t = "N";
            auto bounds = b.getLocalBounds();
            const bool dropdown = b.getProperties().contains ("dropdown");
            if (dropdown)
            {
                const int aw = juce::jlimit (16, 22, b.getHeight());
                auto arrB = bounds.removeFromRight (aw);                    // raised arrow button
                g.setColour (juce::Colours::black);                        // down-arrow
                auto af = arrB.toFloat().withSizeKeepingCentre (7.0f, 4.0f);
                juce::Path tri;
                tri.addTriangle (af.getX(), af.getY(), af.getRight(), af.getY(), af.getCentreX(), af.getBottom());
                g.fillPath (tri);
                g.setColour (juce::Colours::black);                        // info text on the white field
                g.setFont (dl::classicFont (juce::jmin (15.0f, (float) b.getHeight() * 0.70f)));
                g.drawFittedText (dl::classicCase (t), bounds.reduced (5, 0), juce::Justification::centred, 1, 1.0f);
                return;
            }
            // DRY mute wears a normal (light) face, so its "M" must stay black even though the button is "on"
            const bool dryMuteFace = on && b.getProperties()["strip"].toString() == "mute_purple";
            g.setColour (b.getProperties().contains ("cuecol") ? juce::Colours::white
                         : (dryMuteFace ? juce::Colours::black : (on ? juce::Colours::white : juce::Colours::black)));
            g.setFont (dl::classicFont (juce::jmin (17.0f, (float) b.getHeight() * 0.74f)));   // fills the button
            g.drawFittedText (dl::classicCase (t), bounds, juce::Justification::centred, 1, 1.0f);
            return;
        }
        if (b.getProperties().contains ("strip")) return;   // label is baked into the filmstrip art
        if (b.getProperties().contains ("strip2"))
        {
            const auto bc2 = b.findColour (juce::TextButton::buttonColourId);
            const bool on2 = b.getToggleState() || bc2 == dl::orange || bc2 == dl::orangeLit;
            if (stripFor2 (b.getProperties()["strip2"].toString(), on2).isValid()) return;   // art present -> baked label
            // art missing (stale binary data): fall through and draw the text as a fallback
        }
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
            // dropdown/name selectors: combobox-style plain ink label (chevron is drawn in the background)
            if (b.getProperties().contains ("dropdown"))
            {
                g.setColour (dl::ink);
                g.setFont (juce::Font (juce::FontOptions().withHeight (juce::jmin (15.0f, (float) b.getHeight() * 0.6f))).boldened());
                g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (7, 0).withTrimmedRight (14),
                                  juce::Justification::centredLeft, 1, 0.85f);
                return;
            }
            const bool on = backlitOn (b, isDown);
            const juce::Colour hue = backlitHue (b);
            auto bounds = b.getLocalBounds();
            const bool dropdown = b.getProperties().contains ("dropdown");
            juce::Rectangle<int> arrB;
            if (dropdown)                                      // reserve a strip on the right for the arrow
                arrB = bounds.removeFromRight (juce::jlimit (12, 20, b.getHeight()));
            const auto txt = b.getButtonText();
            g.setFont (juce::Font (juce::FontOptions().withHeight (
                juce::jmin (17.0f, (float) b.getHeight() * 0.62f))).boldened());   // larger - fills the button
            // drawFittedText (not drawText) so a long label compresses slightly to fit instead of clipping
            if (on)                                            // tight backlit bloom (orthogonal 1px only)
            {
                g.setColour (hue.withAlpha (0.16f));
                for (auto o : { juce::Point<int> (1, 0), { -1, 0 }, { 0, 1 }, { 0, -1 } })
                    g.drawFittedText (txt, bounds.translated (o.x, o.y), juce::Justification::centred, 1, 0.72f);
            }
            g.setColour (hue.withAlpha (on ? 1.0f : 0.32f));   // clearly brighter when on, duller when off
            g.drawFittedText (txt, bounds, juce::Justification::centred, 1, 0.72f);
            if (dropdown)                                      // down-arrow -> reads as a dropdown
            {
                auto a = arrB.toFloat().withSizeKeepingCentre (juce::jmin (9.0f, arrB.getWidth() * 0.7f),
                                                               juce::jmin (6.0f, arrB.getHeight() * 0.3f));
                juce::Path tri;
                tri.addTriangle (a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
                g.setColour (hue.withAlpha (on ? 0.95f : 0.6f));
                g.fillPath (tri);
            }
            return;
        }
        const bool lightText = buttonBase (b).getPerceivedBrightness() < 0.58f;
        g.setColour (lightText ? juce::Colours::white : dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (
            juce::jmin (11.0f, (float) b.getHeight() * 0.56f))).boldened());
        g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, false);
    }
};
