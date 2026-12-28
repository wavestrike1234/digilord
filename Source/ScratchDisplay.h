#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DigilordLookAndFeel.h"
#include "BinaryData.h"

//==============================================================================
// OLED line-drawing of a DJ turntable (matches the cassette TapeDisplay style):
// a platter/record with grooves + centre label, and a tone-arm with head-shell
// and needle pivoting from the TOP onto the record. Grab the record with the
// mouse to scratch it: the drag rotates the platter and reports a scrub speed.
// When not grabbed the platter follows the DSP's accumulated angle (so auto
// scratch techniques and normal spin come through).
//==============================================================================
class ScratchDisplay : public juce::Component
{
public:
    ScratchDisplay()
    {
        vblank = juce::VBlankAttachment (this, [this] { onFrame(); });
    }

    // the platter follows this angle (radians) from the DSP when not being hand-scratched
    std::function<float()> anglePhaseSource;
    void setEffectActive (bool a) { if (a != fxActive) { fxActive = a; repaint(); } }

    // hand scratch: reports a scrub speed (1 = normal forward play, 0 = stopped, negative = reverse)
    std::function<void (float)> onScratch;       // called continuously while dragging
    std::function<void()>       onScratchEnd;    // released -> hand off the platter

    void mouseDown (const juce::MouseEvent& e) override
    {
        // GRAB ZONE: only the band on the LEFT of the record - from the left edge of the label out to the
        // rim. (Inside the record disc, left of the label.) Clicks elsewhere don't grab.
        const float dx = e.position.x - centre.x, dy = e.position.y - centre.y;
        const float lr = radius * 0.33f;                       // label radius
        if (std::sqrt (dx * dx + dy * dy) > radius || e.position.x > centre.x - lr) return;
        grabbed = true;
        handAngle = 0.0f;                          // every grab starts the stripe dead-centre (no carry-over)
        lastPos = e.position;
        if (onScratch) onScratch (0.0f);          // touch: stop the platter under the hand
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! grabbed) return;
        // VERTICAL drag on the left of the record spins it, like pushing/pulling the rim: push UP = clockwise
        // (forward), pull DOWN = counter-clockwise (reverse). How far you move is how far it turns, free in
        // both directions. ~one revolution per platter diameter of travel.
        const float k = (radius > 1.0f) ? (juce::MathConstants<float>::pi / radius) : 0.01f;
        handAngle += (lastPos.y - e.position.y) * k;   // up (y decreases) -> +ve -> clockwise -> forward
        lastPos = e.position;
        // report POSITION, not speed: the engine moves the read head to match the hand, so pitch = hand
        // velocity. The engine smooths this signal (like an LFO) so the play stays clean.
        if (onScratch) onScratch (handAngle);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { if (! grabbed) return; grabbed = false; if (onScratchEnd) onScratchEnd(); }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        // OLED bezel + screen (identical treatment to the cassette display)
        g.setColour (juce::Colour (0xff101113));
        g.fillRoundedRectangle (b, 6.0f);
        g.setColour (dl::phos.withAlpha (0.35f));
        g.drawRoundedRectangle (b.reduced (1.2f), 6.0f, 1.2f);
        auto scr = b.reduced (5.0f);
        g.setColour (dl::oledBg);
        g.fillRoundedRectangle (scr, 4.0f);

        const juce::Colour ph = (dl::skin != dl::Classic && (fxActive || grabbed)) ? juce::Colour (0xffb266ff) : dl::phos;

        // ---- the deck is Patrick's schematic PNG, embedded and used as an ALPHA MASK so it takes the
        //      panel colour via fillAlphaChannelWithCurrentBrush: white-ish normally, purple while
        //      scratching - exactly like the previous line-drawing did. ----
        static const juce::Image deckMask = []
        {
            int sz = 0;
            const void* d = BinaryData::getNamedResource ("turntable_png", sz);
            juce::Image raw = (d != nullptr) ? juce::ImageFileFormat::loadFrom (d, (size_t) sz) : juce::Image();
            if (! raw.isValid()) return juce::Image();
            const int w = raw.getWidth(), h = raw.getHeight();
            juce::Image m (juce::Image::ARGB, w, h, true);
            const juce::Image::BitmapData sp (raw, juce::Image::BitmapData::readOnly);
            juce::Image::BitmapData dp (m, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const auto c = sp.getPixelColour (x, y);
                    const int mn = juce::jmin ((int) c.getRed(), (int) c.getGreen(), (int) c.getBlue());
                    dp.setPixelColour (x, y, juce::Colours::white.withAlpha ((juce::uint8) juce::jlimit (0, 255, 255 - mn)));
                }
            return m;
        }();

        if (deckMask.isValid())
        {
            const float iw = (float) deckMask.getWidth(), ih = (float) deckMask.getHeight();
            auto area = scr.reduced (3.0f);
            const float rot = juce::MathConstants<float>::halfPi;   // turntable rotated 90 deg clockwise
            // after a 90 deg turn the footprint is ih wide x iw tall -> fit to that
            const float s  = juce::jmin (area.getWidth() / ih, area.getHeight() / iw);
            // image centred at origin, rotated, scaled, then moved to the area centre
            auto tf = juce::AffineTransform::translation (-iw * 0.5f, -ih * 0.5f)
                          .rotated (rot).scaled (s).translated (area.getCentreX(), area.getCentreY());
            g.setColour (ph);     // dl::phos normally, purple when fxActive/grabbed - tints the whole drawing
            g.drawImageTransformed (deckMask, tf, true);

            // platter centre/radius taken from the drawing (image fractions) for scratch hit-testing,
            // plus a thin spin marker on the label so movement is visible on the static artwork.
            // record centre (image fractions): measured directly from turntable.png - the spindle dot
            // sits at (0.501, 0.566). The stripe pivots on THIS point and is mapped through the SAME
            // transform (tf) as the artwork, so it is locked to the record and cannot drift off-centre.
            float sx = iw * 0.5009f, sy = ih * 0.5663f;
            tf.transformPoint (sx, sy);
            centre = { sx, sy };
            radius = iw * 0.455f * s;                              // record radius (unchanged by rotation)
            const float ang = grabbed ? handAngle : dspAngle;
            const float lr  = radius * 0.33f;
            // orientation STRIPE on the record; rotated with the graphic so it still tracks spin/scratch.
            const float th = ang - juce::MathConstants<float>::halfPi + rot;
            const float r0 = lr * 1.08f, r1 = radius * 0.92f;
            g.setColour (ph.withAlpha (grabbed ? 0.98f : 0.85f));
            g.drawLine (centre.x + std::cos (th) * r0, centre.y + std::sin (th) * r0,
                        centre.x + std::cos (th) * r1, centre.y + std::sin (th) * r1, 5.0f);
        }
    }

private:
    void onFrame()
    {
        if (! grabbed && anglePhaseSource) dspAngle = anglePhaseSource();
        // position-based scratch: held still -> handAngle doesn't change -> the engine reads nothing new,
        // so there is no "keeps playing" drift and no idle hack needed.
        repaint();
    }

    juce::VBlankAttachment vblank;
    juce::Point<float> centre { 0, 0 };
    float radius { 1.0f };
    float dspAngle { 0.0f };      // platter angle from the DSP (free spin / auto scratch)
    float handAngle { 0.0f };     // platter angle while hand-scratching
    juce::Point<float> lastPos { 0.0f, 0.0f };   // mouse position at the previous drag event
    bool  grabbed { false };
    bool  fxActive { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScratchDisplay)
};
