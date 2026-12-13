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

        // platter (record): sits slightly LEFT of plate centre (the right strip carries the pitch fader,
        // RESET, logo). Traced from the photo: centre ~ (0.436, 0.547), radius ~0.375 of the plate width.
        centre = B (0.436f, 0.547f);
        const float R = bw * 0.375f;
        radius = R;
        const float ang = grabbed ? handAngle : dspAngle;
        g.setColour (ph.withAlpha (0.9f));  g.drawEllipse (centre.x - R, centre.y - R, R * 2.0f, R * 2.0f, 1.6f);
        g.setColour (ph.withAlpha (0.35f)); g.drawEllipse (centre.x - R * 0.955f, centre.y - R * 0.955f, R * 1.91f, R * 1.91f, 0.8f);
        // strobe dot ring around the rim
        g.setColour (ph.withAlpha (0.55f));
        for (int k = 0; k < 52; ++k)
        { const float a = (float) k / 52.0f * juce::MathConstants<float>::twoPi;
          g.fillEllipse (centre.x + std::cos (a) * R - 1.0f, centre.y + std::sin (a) * R - 1.0f, 2.0f, 2.0f); }
        // grooves (the black vinyl - fill most of the platter so the stylus clearly rides the grooves)
        g.setColour (ph.withAlpha (0.16f));
        for (int k = 1; k <= 7; ++k) { const float rr = R * (0.34f + 0.085f * (float) k); g.drawEllipse (centre.x - rr, centre.y - rr, rr * 2.0f, rr * 2.0f, 0.6f); }
        // strobe mark + label (spin with the platter)
        g.setColour (ph.withAlpha (0.85f));
        for (int k = 0; k < 2; ++k) { const float a = ang + (float) k * juce::MathConstants<float>::pi;
          g.drawLine (centre.x + std::cos (a) * R * 0.40f, centre.y + std::sin (a) * R * 0.40f,
                      centre.x + std::cos (a) * R * 0.92f, centre.y + std::sin (a) * R * 0.92f, 1.1f); }
        const float lr = R * 0.30f;
        g.setColour (ph.withAlpha (0.9f)); g.drawEllipse (centre.x - lr, centre.y - lr, lr * 2.0f, lr * 2.0f, 1.2f);
        { juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (ang, centre.x, centre.y));
          g.setColour (ph.withAlpha (0.85f)); g.setFont (juce::Font (juce::FontOptions().withHeight (lr * 0.6f)).boldened());
          g.drawText ("DJ", juce::Rectangle<float> (centre.x - lr, centre.y - lr * 0.7f, lr * 2.0f, lr * 1.4f), juce::Justification::centred, false); }
        g.fillEllipse (centre.x - 2.0f, centre.y - 2.0f, 4.0f, 4.0f);

        // ---- TONE ARM: pivot TOP-LEFT, S-tube arcing over the record to the head-shell. The stylus
        //      rests on the OUTER GROOVES in the upper-right (0.88 R from centre), NOT on the label. ----
        const juce::Point<float> G = B (0.29f, 0.17f);                               // gimbal / bearing pivot
        const juce::Point<float> H { centre.x + R * 0.78f, centre.y - R * 0.42f };   // stylus, on the grooves
        g.setColour (ph.withAlpha (0.55f)); g.drawEllipse (G.x - bw * 0.05f, G.y - bw * 0.05f, bw * 0.10f, bw * 0.10f, 1.2f);
        g.setColour (ph.withAlpha (0.9f));  g.drawEllipse (G.x - bw * 0.02f, G.y - bw * 0.02f, bw * 0.04f, bw * 0.04f, 1.0f);
        // counterweight cylinder up-left behind the pivot
        { auto W = B (0.12f, 0.075f);
          g.setColour (ph.withAlpha (0.8f)); g.drawLine (G.x, G.y, W.x, W.y, 2.0f);
          g.drawEllipse (W.x - bw * 0.045f, W.y - bw * 0.03f, bw * 0.09f, bw * 0.06f, 1.3f); }
        // anti-skate numbered dial near the top
        { auto as = B (0.30f, 0.065f); const float ar = bw * 0.028f;
          g.setColour (ph.withAlpha (0.55f)); g.drawEllipse (as.x - ar, as.y - ar, ar * 2.0f, ar * 2.0f, 1.0f); }
        // S-shaped arm tube arcing over the record
        { juce::Path arm; arm.startNewSubPath (G); arm.cubicTo (B (0.47f, 0.21f), B (0.66f, 0.28f), H);
          g.setColour (ph.withAlpha (0.95f)); g.strokePath (arm, juce::PathStrokeType (2.2f)); }
        // head-shell at H, cartridge aligned to the groove radius (pointing at the spindle)
        { const float ha = std::atan2 (centre.y - H.y, centre.x - H.x);
          juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (ha, H.x, H.y));
          g.setColour (ph.withAlpha (0.95f));
          g.drawRect (juce::Rectangle<float> (H.x - bw * 0.005f, H.y - bw * 0.028f, bw * 0.085f, bw * 0.056f), 1.3f); }
        g.setColour (grabbed ? juce::Colours::white : ph.withAlpha (0.95f));
        g.fillEllipse (H.x - 2.5f, H.y - 2.5f, 5.0f, 5.0f);                           // the stylus point, ON the grooves

        // ---- switchgear, traced from the photo ----
        // 45 RPM adapter (lower-left)
        { auto a = B (0.11f, 0.89f); const float ar = bw * 0.045f;
          g.setColour (ph.withAlpha (0.7f)); g.drawEllipse (a.x - ar, a.y - ar, ar * 2.0f, ar * 2.0f, 1.2f);
          g.setColour (ph.withAlpha (0.45f)); g.drawEllipse (a.x - ar * 0.35f, a.y - ar * 0.35f, ar * 0.7f, ar * 0.7f, 0.9f); }
        // X2 pitch button (top strip, left of the fader)
        { g.setColour (ph.withAlpha (0.55f)); g.drawRoundedRectangle (juce::Rectangle<float> (B (0.46f, 0.035f), B (0.52f, 0.075f)), 1.5f, 0.9f); }
        // PITCH fader (top-right, vertical) + scale (to its right) + handle
        { auto fr = juce::Rectangle<float> (B (0.675f, 0.05f), B (0.715f, 0.21f));
          g.setColour (ph.withAlpha (0.5f)); g.drawRoundedRectangle (fr, 2.0f, 1.0f);
          for (int k = 0; k <= 8; ++k) { float ty = fr.getY() + (float) k / 8.0f * fr.getHeight(); float len = (k == 4) ? 5.0f : 3.0f;
            g.setColour (ph.withAlpha (k == 4 ? 0.8f : 0.4f)); g.drawLine (fr.getRight() + 2.0f, ty, fr.getRight() + 2.0f + len, ty, 0.7f); }
          float ky = fr.getY() + fr.getHeight() * 0.5f;
          g.setColour (ph.withAlpha (0.95f)); g.fillRect (juce::Rectangle<float> (fr.getX() - 3.0f, ky - 5.0f, fr.getWidth() + 6.0f, 10.0f));
          g.setColour (juce::Colour (0xff101113)); g.drawLine (fr.getX() - 2.0f, ky, fr.getRight() + 2.0f, ky, 1.0f); }
        // RESET button (right, below the fader)
        { auto r = B (0.82f, 0.145f); const float rr = bw * 0.024f;
          g.setColour (ph.withAlpha (0.65f)); g.drawEllipse (r.x - rr, r.y - rr, rr * 2.0f, rr * 2.0f, 1.1f); }
        // 33 / 45 / 78 speed buttons (far right, above START/STOP)
        { g.setColour (ph.withAlpha (0.6f));
          for (int k = 0; k < 3; ++k) g.drawRoundedRectangle (juce::Rectangle<float> (B (0.90f, 0.78f + 0.05f * k), B (0.985f, 0.815f + 0.05f * k)), 1.3f, 0.8f); }
        // POWER / speed rotary (bottom) + red strobe LED
        { auto pw = B (0.80f, 0.90f); const float pr = bw * 0.03f;
          g.setColour (ph.withAlpha (0.65f)); g.drawEllipse (pw.x - pr, pw.y - pr, pr * 2.0f, pr * 2.0f, 1.2f);
          g.drawLine (pw.x, pw.y - pr * 0.4f, pw.x, pw.y - pr, 1.0f);
          auto led = B (0.75f, 0.855f);
          g.setColour (dl::orange); g.fillEllipse (led.x - 2.5f, led.y - 2.5f, 5.0f, 5.0f);
          g.setColour (dl::orange.withAlpha (0.35f)); g.drawEllipse (led.x - 4.5f, led.y - 4.5f, 9.0f, 9.0f, 1.0f); }
        // START / STOP (bottom-right, large square)
        { auto sb = juce::Rectangle<float> (B (0.87f, 0.86f), B (0.99f, 0.96f));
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
