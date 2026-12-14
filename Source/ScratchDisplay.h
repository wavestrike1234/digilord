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
        grabbed = true;
        handAngle = 0.0f;                          // every grab starts the stripe dead-centre (no carry-over)
        lastAngle = angleAt (e.position);
        lastT = juce::Time::getMillisecondCounterHiRes();
        if (onScratch) onScratch (0.0f);          // touch: stop the platter under the hand
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const float a  = angleAt (e.position);
        float da = a - lastAngle;
        while (da >  juce::MathConstants<float>::pi) da -= juce::MathConstants<float>::twoPi;
        while (da < -juce::MathConstants<float>::pi) da += juce::MathConstants<float>::twoPi;
        const double now = juce::Time::getMillisecondCounterHiRes();
        const double dt  = juce::jmax (1.0, now - lastT) / 1000.0;   // seconds
        // normal 33⅓ rpm platter = ~3.49 rad/s; express scrub as a multiple of that
        const float scrub = juce::jlimit (-8.0f, 8.0f, (float) (da / dt) / 3.49f);
        handAngle += da;
        lastAngle = a; lastT = now;
        if (onScratch) onScratch (scrub);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { grabbed = false; if (onScratchEnd) onScratchEnd(); }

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

        const juce::Colour ph = (fxActive || grabbed) ? juce::Colour (0xffb266ff) : dl::phos;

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
            const float s  = juce::jmin (area.getWidth() / iw, area.getHeight() / ih);
            const float dw = iw * s, dh = ih * s;
            const float dx = area.getCentreX() - dw * 0.5f, dy = area.getCentreY() - dh * 0.5f;
            g.setColour (ph);     // dl::phos normally, purple when fxActive/grabbed - tints the whole drawing
            g.drawImageTransformed (deckMask, juce::AffineTransform::scale (s).translated (dx, dy), true);

            // platter centre/radius taken from the drawing (image fractions) for scratch hit-testing,
            // plus a thin spin marker on the label so movement is visible on the static artwork.
            centre = { dx + dw * 0.501f, dy + dh * 0.583f };   // exact spindle/label centre (measured)
            radius = dw * 0.455f;
            const float ang = grabbed ? handAngle : dspAngle;
            const float lr  = radius * 0.33f;
            // orientation STRIPE across the top of the record (from just outside the label to near the
            // rim). It rotates with the platter, so it shows spin/scratch movement - nothing in the centre.
            const float th = ang - juce::MathConstants<float>::halfPi;      // points straight up at rest
            const float r0 = lr * 1.08f, r1 = radius * 0.92f;
            g.setColour (ph.withAlpha (grabbed ? 0.98f : 0.85f));
            g.drawLine (centre.x + std::cos (th) * r0, centre.y + std::sin (th) * r0,
                        centre.x + std::cos (th) * r1, centre.y + std::sin (th) * r1, 5.0f);
        }
    }

private:
    float angleAt (juce::Point<float> p) const { return std::atan2 (p.y - centre.y, p.x - centre.x); }

    void onFrame()
    {
        if (! grabbed && anglePhaseSource) dspAngle = anglePhaseSource();
        // if the hand is on the record but not moving, the platter is HELD STILL -> report speed 0
        // (mouseDrag only fires on movement, so without this the last speed would keep playing)
        if (grabbed && onScratch && juce::Time::getMillisecondCounterHiRes() - lastT > 35.0)
            onScratch (0.0f);
        repaint();
    }

    juce::VBlankAttachment vblank;
    juce::Point<float> centre { 0, 0 };
    float radius { 1.0f };
    float dspAngle { 0.0f };      // platter angle from the DSP (free spin / auto scratch)
    float handAngle { 0.0f };     // platter angle while hand-scratching
    float lastAngle { 0.0f };
    double lastT { 0.0 };
    bool  grabbed { false };
    bool  fxActive { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScratchDisplay)
};
