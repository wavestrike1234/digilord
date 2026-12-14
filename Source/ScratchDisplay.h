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

        // platter (record): BIG - nearly touches the left, top and bottom of the plate and reaches down
        // toward the 45 adapter in the lower-left (traced from the photo). centre ~ (0.44, 0.55), R ~0.43 W.
        centre = B (0.50f, 0.63f);               // measured: horizontally centred, LOW (nearly touches bottom)
        const float R = bw * 0.47f;              // measured: platter dia ~0.94 deck width (real SL-1210 spec)
        radius = R;
        const float ang = grabbed ? handAngle : dspAngle;
        g.setColour (ph.withAlpha (0.9f));  g.drawEllipse (centre.x - R, centre.y - R, R * 2.0f, R * 2.0f, 1.6f);
        g.setColour (ph.withAlpha (0.35f)); g.drawEllipse (centre.x - R * 0.955f, centre.y - R * 0.955f, R * 1.91f, R * 1.91f, 0.8f);
        // strobe dot ring around the rim
        g.setColour (ph.withAlpha (0.55f));
        for (int k = 0; k < 56; ++k)
        { const float a = (float) k / 56.0f * juce::MathConstants<float>::twoPi;
          g.fillEllipse (centre.x + std::cos (a) * R - 1.0f, centre.y + std::sin (a) * R - 1.0f, 2.0f, 2.0f); }
        // grooves
        g.setColour (ph.withAlpha (0.16f));
        for (int k = 1; k <= 7; ++k) { const float rr = R * (0.42f + 0.072f * (float) k); g.drawEllipse (centre.x - rr, centre.y - rr, rr * 2.0f, rr * 2.0f, 0.6f); }
        // spinning strobe mark
        g.setColour (ph.withAlpha (0.8f));
        for (int k = 0; k < 2; ++k) { const float a = ang + (float) k * juce::MathConstants<float>::pi;
          g.drawLine (centre.x + std::cos (a) * R * 0.44f, centre.y + std::sin (a) * R * 0.44f,
                      centre.x + std::cos (a) * R * 0.92f, centre.y + std::sin (a) * R * 0.92f, 1.1f); }
        // centre LABEL - big (~0.36 R, like a real 12" label) + spindle
        const float lr = R * 0.33f;
        g.setColour (ph.withAlpha (0.9f)); g.drawEllipse (centre.x - lr, centre.y - lr, lr * 2.0f, lr * 2.0f, 1.2f);
        { juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (ang, centre.x, centre.y));
          g.setColour (ph.withAlpha (0.85f)); g.setFont (juce::Font (juce::FontOptions().withHeight (lr * 0.55f)).boldened());
          g.drawText ("DJ", juce::Rectangle<float> (centre.x - lr, centre.y - lr * 0.7f, lr * 2.0f, lr * 1.4f), juce::Justification::centred, false); }
        g.fillEllipse (centre.x - 2.0f, centre.y - 2.0f, 4.0f, 4.0f);

        // ---- TONE ARM: pivot TOP-LEFT with a CYLINDER counterweight; S-tube to the head-shell near the
        //      rim (upper-right). The cartridge + needle point INWARD along the groove radius to the stylus. ----
        const juce::Point<float> G = B (0.22f, 0.13f);                  // gimbal / bearing pivot (upper-left)
        const float sa = -0.75f;                                        // head-shell bearing: upper-right of the record
        const juce::Point<float> H { centre.x + std::cos (sa) * R * 0.62f, centre.y + std::sin (sa) * R * 0.62f };  // arm end / head-shell
        const juce::Point<float> Sp { centre.x + std::cos (sa) * R * 0.42f, centre.y + std::sin (sa) * R * 0.42f }; // stylus tip, on a groove
        g.setColour (ph.withAlpha (0.55f)); g.drawEllipse (G.x - bw * 0.05f, G.y - bw * 0.05f, bw * 0.10f, bw * 0.10f, 1.2f);
        g.setColour (ph.withAlpha (0.9f));  g.drawEllipse (G.x - bw * 0.02f, G.y - bw * 0.02f, bw * 0.04f, bw * 0.04f, 1.0f);
        // CYLINDER counterweight on the back stub, up-left of the pivot
        { auto W = B (0.11f, 0.05f);
          const float wa = std::atan2 (W.y - G.y, W.x - G.x);
          g.setColour (ph.withAlpha (0.8f)); g.drawLine (G.x, G.y, W.x, W.y, 1.6f);
          juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (wa, W.x, W.y));
          const float cl = bw * 0.15f, cwd = bw * 0.072f;
          g.drawRoundedRectangle (juce::Rectangle<float> (W.x - cl * 0.5f, W.y - cwd * 0.5f, cl, cwd), cwd * 0.4f, 1.3f);
          for (int k = -1; k <= 1; ++k) g.drawLine (W.x + k * cl * 0.26f, W.y - cwd * 0.4f, W.x + k * cl * 0.26f, W.y + cwd * 0.4f, 0.6f); }
        // anti-skate dial near the top
        { auto as = B (0.26f, 0.05f); const float ar = bw * 0.026f;
          g.setColour (ph.withAlpha (0.5f)); g.drawEllipse (as.x - ar, as.y - ar, ar * 2.0f, ar * 2.0f, 1.0f); }
        // arm tube: leaves the pivot to the RIGHT, then sweeps DOWN-RIGHT to the head-shell (S-curve)
        { juce::Path arm; arm.startNewSubPath (G); arm.cubicTo (B (0.40f, 0.12f), B (0.66f, 0.36f), H);
          g.setColour (ph.withAlpha (0.95f)); g.strokePath (arm, juce::PathStrokeType (2.2f)); }
        // head-shell block at H; cantilever/needle runs INWARD to the stylus Sp on the groove
        { const float ca = std::atan2 (Sp.y - H.y, Sp.x - H.x);
          g.setColour (ph.withAlpha (0.9f)); g.drawLine (H.x, H.y, Sp.x, Sp.y, 1.3f);        // cantilever + needle, pointing in
          juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (ca, H.x, H.y));
          const float len = bw * 0.075f, wd = bw * 0.062f;
          g.setColour (ph.withAlpha (0.95f));
          g.drawRect (juce::Rectangle<float> (H.x - len * 0.35f, H.y - wd * 0.5f, len, wd), 1.3f); } // the head-shell body
        g.setColour (grabbed ? juce::Colours::white : ph.withAlpha (0.95f));
        g.fillEllipse (Sp.x - 2.5f, Sp.y - 2.5f, 5.0f, 5.0f);           // stylus point, ON the groove

        // ---- switchgear, traced from the photo ----
        // 45 RPM adapter (lower-left)
        { auto a = B (0.11f, 0.89f); const float ar = bw * 0.045f;
          g.setColour (ph.withAlpha (0.7f)); g.drawEllipse (a.x - ar, a.y - ar, ar * 2.0f, ar * 2.0f, 1.2f);
          g.setColour (ph.withAlpha (0.45f)); g.drawEllipse (a.x - ar * 0.35f, a.y - ar * 0.35f, ar * 0.7f, ar * 0.7f, 0.9f); }
        // X2 button (top strip, left of the fader)
        { g.setColour (ph.withAlpha (0.55f)); g.drawRoundedRectangle (juce::Rectangle<float> (B (0.44f, 0.085f), B (0.49f, 0.115f)), 1.5f, 0.9f); }
        // PITCH fader - HORIZONTAL - across the top, with the scale below and a vertical handle
        { auto fr = juce::Rectangle<float> (B (0.52f, 0.088f), B (0.78f, 0.112f));
          g.setColour (ph.withAlpha (0.5f)); g.drawRoundedRectangle (fr, 2.0f, 1.0f);
          for (int k = 0; k <= 8; ++k) { float tx = fr.getX() + (float) k / 8.0f * fr.getWidth(); float len = (k == 4) ? 5.0f : 3.0f;
            g.setColour (ph.withAlpha (k == 4 ? 0.8f : 0.4f)); g.drawLine (tx, fr.getBottom() + 2.0f, tx, fr.getBottom() + 2.0f + len, 0.7f); }
          float kx = fr.getCentreX();
          g.setColour (ph.withAlpha (0.95f)); g.fillRect (juce::Rectangle<float> (kx - 5.0f, fr.getY() - 3.0f, 10.0f, fr.getHeight() + 6.0f));
          g.setColour (juce::Colour (0xff101113)); g.drawLine (kx, fr.getY() - 2.0f, kx, fr.getBottom() + 2.0f, 1.0f); }
        // RESET button (right, below the fader)
        { auto r = B (0.84f, 0.17f); const float rr = bw * 0.024f;
          g.setColour (ph.withAlpha (0.6f)); g.drawEllipse (r.x - rr, r.y - rr, rr * 2.0f, rr * 2.0f, 1.0f); }
        // ---- lower-right: 45 + 33 small buttons at the FAR-RIGHT EDGE (45 above 33), round ON/OFF
        //      switch, and the START/STOP rectangle in the corner (only these) ----
        { g.setColour (ph.withAlpha (0.6f));
          g.drawRoundedRectangle (juce::Rectangle<float> (B (0.925f, 0.780f), B (0.985f, 0.805f)), 1.2f, 0.8f);   // 45 (upper)
          g.drawRoundedRectangle (juce::Rectangle<float> (B (0.925f, 0.845f), B (0.985f, 0.870f)), 1.2f, 0.8f); }  // 33 (lower)
        { auto pw = B (0.82f, 0.92f); const float pr = bw * 0.032f;                                               // round ON/OFF switch
          g.setColour (ph.withAlpha (0.65f)); g.drawEllipse (pw.x - pr, pw.y - pr, pr * 2.0f, pr * 2.0f, 1.2f);
          g.drawLine (pw.x, pw.y - pr * 0.4f, pw.x, pw.y - pr, 1.0f); }
        { auto sb = juce::Rectangle<float> (B (0.895f, 0.875f), B (0.995f, 0.965f));                              // START/STOP rectangle (corner)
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
