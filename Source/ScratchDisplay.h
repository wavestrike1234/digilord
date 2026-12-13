#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DigilordLookAndFeel.h"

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

        // deck shell (the Technics top plate)
        auto shell = scr.reduced (scr.getWidth() * 0.03f, scr.getHeight() * 0.05f);
        const float sw = shell.getWidth(), sh = shell.getHeight();
        // ---- deck TOP PLATE: PORTRAIT (battle orientation, from Patrick's photo), ~1.28x taller than
        //      wide, centred in the display. All controls are placed relative to this body (B()). ----
        float bw = sw, bh = sw * 1.28f;
        if (bh > sh) { bh = sh; bw = sh / 1.28f; }
        bw *= 0.96f; bh *= 0.99f;
        const float bx = shell.getX() + (sw - bw) * 0.5f, by = shell.getY() + (sh - bh) * 0.5f;
        auto B = [&] (float fx, float fy) { return juce::Point<float> (bx + fx * bw, by + fy * bh); };
        g.setColour (ph.withAlpha (0.5f));
        g.drawRoundedRectangle (bx, by, bw, bh, 6.0f, 1.3f);

        // platter (record), centred on the plate
        centre = B (0.50f, 0.55f);
        const float R = bw * 0.46f;
        radius = R;
        const float ang = grabbed ? handAngle : dspAngle;
        g.setColour (ph.withAlpha (0.9f));  g.drawEllipse (centre.x - R, centre.y - R, R * 2.0f, R * 2.0f, 1.6f);
        g.setColour (ph.withAlpha (0.35f)); g.drawEllipse (centre.x - R * 0.955f, centre.y - R * 0.955f, R * 1.91f, R * 1.91f, 0.8f);
        // strobe dot ring around the rim
        g.setColour (ph.withAlpha (0.55f));
        for (int k = 0; k < 48; ++k)
        { const float a = (float) k / 48.0f * juce::MathConstants<float>::twoPi;
          g.fillEllipse (centre.x + std::cos (a) * R - 1.0f, centre.y + std::sin (a) * R - 1.0f, 2.0f, 2.0f); }
        // grooves
        g.setColour (ph.withAlpha (0.18f));
        for (int k = 1; k <= 6; ++k) { const float rr = R * (0.42f + 0.08f * (float) k); g.drawEllipse (centre.x - rr, centre.y - rr, rr * 2.0f, rr * 2.0f, 0.7f); }
        // strobe mark + label (spin with the platter)
        g.setColour (ph.withAlpha (0.85f));
        for (int k = 0; k < 2; ++k) { const float a = ang + (float) k * juce::MathConstants<float>::pi;
          g.drawLine (centre.x + std::cos (a) * R * 0.42f, centre.y + std::sin (a) * R * 0.42f,
                      centre.x + std::cos (a) * R * 0.92f, centre.y + std::sin (a) * R * 0.92f, 1.1f); }
        const float lr = R * 0.33f;
        g.setColour (ph.withAlpha (0.9f)); g.drawEllipse (centre.x - lr, centre.y - lr, lr * 2.0f, lr * 2.0f, 1.2f);
        { juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (ang, centre.x, centre.y));
          g.setColour (ph.withAlpha (0.85f)); g.setFont (juce::Font (juce::FontOptions().withHeight (lr * 0.6f)).boldened());
          g.drawText ("DJ", juce::Rectangle<float> (centre.x - lr, centre.y - lr * 0.7f, lr * 2.0f, lr * 1.4f), juce::Justification::centred, false); }
        g.fillEllipse (centre.x - 2.0f, centre.y - 2.0f, 4.0f, 4.0f);

        // ---- TONE ARM: gimbal TOP-LEFT, S-shaped tube reaching the head-shell near the centre, stylus
        //      resting on the record (as in the photo) ----
        const juce::Point<float> G = B (0.27f, 0.21f);     // gimbal / bearing (top-left)
        const juce::Point<float> H = B (0.63f, 0.47f);     // head-shell on the record (centre, slightly right)
        g.setColour (ph.withAlpha (0.55f)); g.drawEllipse (G.x - bw * 0.055f, G.y - bw * 0.055f, bw * 0.11f, bw * 0.11f, 1.2f);
        g.setColour (ph.withAlpha (0.9f));  g.drawEllipse (G.x - bw * 0.022f, G.y - bw * 0.022f, bw * 0.044f, bw * 0.044f, 1.0f);
        // counterweight up-left behind the gimbal
        { auto W = B (0.15f, 0.13f);
          g.setColour (ph.withAlpha (0.8f)); g.drawLine (G.x, G.y, W.x, W.y, 2.0f);
          g.drawEllipse (W.x - bw * 0.04f, W.y - bw * 0.03f, bw * 0.08f, bw * 0.06f, 1.3f); }
        // anti-skate dial right of the gimbal
        { auto as = B (0.41f, 0.16f); const float ar = bw * 0.027f;
          g.setColour (ph.withAlpha (0.55f)); g.drawEllipse (as.x - ar, as.y - ar, ar * 2.0f, ar * 2.0f, 1.0f); }
        // the S-shaped arm tube
        { juce::Path arm; arm.startNewSubPath (G); arm.cubicTo (B (0.41f, 0.18f), B (0.57f, 0.52f), H);
          g.setColour (ph.withAlpha (0.95f)); g.strokePath (arm, juce::PathStrokeType (2.2f)); }
        // head-shell + stylus at H (cartridge angled down onto the groove)
        { juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (2.35f, H.x, H.y));
          g.setColour (ph.withAlpha (0.95f));
          g.drawRect (juce::Rectangle<float> (H.x - bw * 0.012f, H.y - bw * 0.028f, bw * 0.09f, bw * 0.055f), 1.3f); }
        g.setColour (grabbed ? juce::Colours::white : ph.withAlpha (0.9f));
        g.fillEllipse (H.x - 2.0f, H.y - 2.0f, 4.0f, 4.0f);

        // ---- switchgear, placed per the photo ----
        // 45 RPM adapter (lower-left)
        { auto a = B (0.17f, 0.85f); const float ar = bw * 0.038f;
          g.setColour (ph.withAlpha (0.7f)); g.drawEllipse (a.x - ar, a.y - ar, ar * 2.0f, ar * 2.0f, 1.2f);
          g.drawEllipse (a.x - ar * 0.4f, a.y - ar * 0.4f, ar * 0.8f, ar * 0.8f, 0.9f); }
        // pitch fader (TOP-RIGHT, vertical) + scale + handle
        { auto fr = juce::Rectangle<float> (B (0.80f, 0.10f), B (0.845f, 0.28f));
          g.setColour (ph.withAlpha (0.5f)); g.drawRoundedRectangle (fr, 2.0f, 1.0f);
          for (int k = 0; k <= 6; ++k) { float ty = fr.getY() + (float) k / 6.0f * fr.getHeight(); float len = (k == 3) ? 5.0f : 3.0f;
            g.setColour (ph.withAlpha (k == 3 ? 0.8f : 0.4f)); g.drawLine (fr.getX() - len - 2.0f, ty, fr.getX() - 2.0f, ty, 0.7f); }
          float ky = fr.getY() + fr.getHeight() * 0.5f;
          g.setColour (ph.withAlpha (0.95f)); g.fillRect (juce::Rectangle<float> (fr.getX() - 3.0f, ky - 5.0f, fr.getWidth() + 6.0f, 10.0f));
          g.setColour (juce::Colour (0xff101113)); g.drawLine (fr.getX() - 2.0f, ky, fr.getRight() + 2.0f, ky, 1.0f); }
        // X2 pitch button (top, left of the fader)
        { g.setColour (ph.withAlpha (0.55f)); g.drawRoundedRectangle (juce::Rectangle<float> (B (0.615f, 0.11f), B (0.675f, 0.15f)), 1.5f, 0.9f); }
        // RESET button (right, below the fader)
        { auto r = B (0.90f, 0.31f); const float rr = bw * 0.022f;
          g.setColour (ph.withAlpha (0.6f)); g.drawEllipse (r.x - rr, r.y - rr, rr * 2.0f, rr * 2.0f, 1.0f); }
        // 33 / 45 / 78 speed buttons (right side, lower)
        { g.setColour (ph.withAlpha (0.6f));
          for (int k = 0; k < 3; ++k) g.drawRoundedRectangle (juce::Rectangle<float> (B (0.86f, 0.70f + 0.055f * k), B (0.93f, 0.735f + 0.055f * k)), 1.3f, 0.8f); }
        // POWER / ON rotary (bottom) + red strobe LED
        { auto pw = B (0.63f, 0.90f); const float pr = bw * 0.03f;
          g.setColour (ph.withAlpha (0.65f)); g.drawEllipse (pw.x - pr, pw.y - pr, pr * 2.0f, pr * 2.0f, 1.2f);
          g.drawLine (pw.x, pw.y - pr * 0.4f, pw.x, pw.y - pr, 1.0f);
          auto led = B (0.72f, 0.86f);
          g.setColour (dl::orange); g.fillEllipse (led.x - 2.5f, led.y - 2.5f, 5.0f, 5.0f);
          g.setColour (dl::orange.withAlpha (0.35f)); g.drawEllipse (led.x - 4.5f, led.y - 4.5f, 9.0f, 9.0f, 1.0f); }
        // START / STOP (bottom-right, large square)
        { auto sb = juce::Rectangle<float> (B (0.77f, 0.85f), B (0.94f, 0.95f));
          g.setColour (ph.withAlpha (0.8f)); g.drawRoundedRectangle (sb, 2.5f, 1.2f);
          g.setColour (ph.withAlpha (0.4f)); g.drawEllipse (sb.getCentreX() - 5.0f, sb.getCentreY() - 5.0f, 10.0f, 10.0f, 1.0f); }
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
