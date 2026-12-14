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
        g.setColour (ph.withAlpha (0.6f));
        g.drawRect (bx, by, bw, bh, 1.6f);                 // SHARP rectangle plate (not rounded)

        // platter (record): BIG - nearly touches the left, top and bottom of the plate and reaches down
        // toward the 45 adapter in the lower-left (traced from the photo). centre ~ (0.44, 0.55), R ~0.43 W.
        centre = B (0.49f, 0.64f);               // measured from the sketch: centred, low on the plate
        const float R = bw * 0.44f;              // measured from the sketch (R ~0.43-0.44 W)
        radius = R;
        const float ang = grabbed ? handAngle : dspAngle;
        // CLEAN platter (matches the sketch): just the rim, the record edge, the label and the spindle -
        // no groove rings, no strobe dots, no text.
        g.setColour (ph.withAlpha (0.95f)); g.drawEllipse (centre.x - R, centre.y - R, R * 2.0f, R * 2.0f, 2.0f);                         // platter rim
        g.setColour (ph.withAlpha (0.45f)); g.drawEllipse (centre.x - R * 0.93f, centre.y - R * 0.93f, R * 1.86f, R * 1.86f, 1.0f);       // record edge
        const float lr = R * 0.33f;
        g.setColour (ph.withAlpha (0.95f)); g.drawEllipse (centre.x - lr, centre.y - lr, lr * 2.0f, lr * 2.0f, 1.6f);                     // label
        g.setColour (ph.withAlpha (0.5f));                                                                                               // one thin spin marker (shows movement)
        g.drawLine (centre.x, centre.y, centre.x + std::cos (ang) * lr, centre.y + std::sin (ang) * lr, 1.0f);
        g.setColour (ph.withAlpha (0.95f)); g.drawRect (centre.x - 3.5f, centre.y - 3.5f, 7.0f, 7.0f, 1.3f);                             // spindle square

        // ---- TONE ARM (traced from the sketch): pivot upper-left with a fat cylinder counterweight; a
        //      smooth CONSTANT-WIDTH tube sweeps down-right to a tilted head-shell; the cartridge + needle
        //      point in to the stylus resting on the groove. ----
        const juce::Point<float> G  = B (0.18f, 0.19f);    // gimbal / bearing pivot (upper-left)
        const juce::Point<float> H  = B (0.68f, 0.42f);    // head-shell collar (arm end) - from the sketch
        const juce::Point<float> Sp = B (0.745f, 0.50f);   // stylus tip, down-right on the groove

        // counterweight: fat cylinder up-left of the pivot, its axis aimed at the pivot
        { auto W = B (0.12f, 0.16f);
          const float wa = std::atan2 (G.y - W.y, G.x - W.x);
          juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (wa, W.x, W.y));
          const float cl = bw * 0.17f, cwd = bw * 0.085f;
          g.setColour (ph.withAlpha (0.9f));
          g.drawRoundedRectangle (juce::Rectangle<float> (W.x - cl * 0.5f, W.y - cwd * 0.5f, cl, cwd), cwd * 0.35f, 1.4f);
          g.drawLine (W.x + cl * 0.28f, W.y - cwd * 0.5f, W.x + cl * 0.28f, W.y + cwd * 0.5f, 1.0f); }   // end-cap ring
        // bearing housing at the pivot
        g.setColour (ph.withAlpha (0.6f));  g.drawEllipse (G.x - bw * 0.045f, G.y - bw * 0.045f, bw * 0.09f, bw * 0.09f, 1.3f);
        g.setColour (ph.withAlpha (0.95f)); g.drawEllipse (G.x - bw * 0.018f, G.y - bw * 0.018f, bw * 0.036f, bw * 0.036f, 1.0f);
        // anti-skate dial just up-right of the pivot
        { auto as = B (0.29f, 0.12f); const float ar = bw * 0.024f;
          g.setColour (ph.withAlpha (0.5f)); g.drawEllipse (as.x - ar, as.y - ar, ar * 2.0f, ar * 2.0f, 1.0f); }

        // the ARM: smooth curve pivot->head-shell, drawn as a CONSTANT-WIDTH TUBE (outline both edges)
        { juce::Path arm; arm.startNewSubPath (G); arm.cubicTo (B (0.33f, 0.26f), B (0.58f, 0.37f), H);
          juce::Path tube; juce::PathStrokeType (bw * 0.030f).createStrokedPath (tube, arm);
          g.setColour (ph.withAlpha (0.95f)); g.strokePath (tube, juce::PathStrokeType (1.2f)); }

        // HEAD-SHELL (from the sketch): a small square collar at the arm end, then a tilted cartridge
        // capsule carrying 3 contacts, a finger-lift prong, and the stylus at the far end.
        { const float ca = std::atan2 (Sp.y - H.y, Sp.x - H.x);        // cartridge axis (down-right, H -> Sp)
          const float seg = juce::Point<float> (Sp.x - H.x, Sp.y - H.y).getDistanceFromOrigin();
          juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (ca, H.x, H.y));   // local +x runs H -> Sp
          const float cs = bw * 0.055f, cw = bw * 0.050f;
          g.setColour (ph.withAlpha (0.95f));
          g.drawRect (juce::Rectangle<float> (H.x - cs * 0.5f, H.y - cs * 0.5f, cs, cs), 1.3f);                       // collar square
          g.drawRoundedRectangle (juce::Rectangle<float> (H.x + cs * 0.35f, H.y - cw * 0.5f, seg * 0.85f, cw), cw * 0.45f, 1.3f);  // cartridge capsule
          for (int k = 0; k < 3; ++k) { const float t = H.x + cs * 0.35f + seg * 0.85f * (0.30f + 0.22f * k), cr = cw * 0.22f;     // 3 contacts
            g.drawEllipse (t - cr, H.y - cr, cr * 2.0f, cr * 2.0f, 1.0f); }
          g.drawLine (H.x + cs * 0.1f, H.y - cs * 0.5f, H.x - cs * 0.3f, H.y - cs * 1.15f, 1.3f); }                   // finger-lift prong
        g.setColour (grabbed ? juce::Colours::white : ph.withAlpha (0.95f));
        g.fillEllipse (Sp.x - 2.5f, Sp.y - 2.5f, 5.0f, 5.0f);          // stylus on the groove

        // ---- switchgear, traced from the sketch ----
        // 45 RPM adapter (lower-left): circle with a small square centre
        { auto a = B (0.12f, 0.88f); const float ar = bw * 0.045f;
          g.setColour (ph.withAlpha (0.75f)); g.drawEllipse (a.x - ar, a.y - ar, ar * 2.0f, ar * 2.0f, 1.3f);
          g.drawRect (a.x - 3.0f, a.y - 3.0f, 6.0f, 6.0f, 1.1f); }
        // X2 button (top): a VERTICAL (tall) rounded rectangle, left of the fader
        { g.setColour (ph.withAlpha (0.7f)); g.drawRoundedRectangle (juce::Rectangle<float> (B (0.465f, 0.142f), B (0.491f, 0.186f)), 2.0f, 1.3f); }
        // PITCH fader (top): long HORIZONTAL housing; grip handle (three bars) sits toward the RIGHT end
        { auto fr = juce::Rectangle<float> (B (0.515f, 0.146f), B (0.750f, 0.186f));
          g.setColour (ph.withAlpha (0.7f)); g.drawRoundedRectangle (fr, 2.5f, 1.3f);
          const float tx = fr.getX() + fr.getWidth() * 0.62f;                                    // single scale tick
          g.setColour (ph.withAlpha (0.55f)); g.drawLine (tx, fr.getY() + 3.0f, tx, fr.getBottom() - 3.0f, 1.0f);
          const float hx = fr.getX() + fr.getWidth() * 0.78f;                                    // grip handle (3 bars)
          g.setColour (ph.withAlpha (0.9f));
          for (int k = -1; k <= 1; ++k) g.drawLine (hx + k * 4.0f, fr.getY() + 3.0f, hx + k * 4.0f, fr.getBottom() - 3.0f, 1.3f); }
        // RESET button (below the fader, right)
        { auto r = B (0.79f, 0.23f); const float rr = bw * 0.023f;
          g.setColour (ph.withAlpha (0.65f)); g.drawEllipse (r.x - rr, r.y - rr, rr * 2.0f, rr * 2.0f, 1.2f); }
        // small indicator on the mid-right edge (little circle over a rounded tab)
        { auto i1 = B (0.935f, 0.44f); const float ir = bw * 0.016f;
          g.setColour (ph.withAlpha (0.6f)); g.drawEllipse (i1.x - ir, i1.y - ir, ir * 2.0f, ir * 2.0f, 1.0f);
          g.drawRoundedRectangle (juce::Rectangle<float> (B (0.920f, 0.465f), B (0.950f, 0.495f)), 1.5f, 1.0f); }
        // ---- lower-right: 45 + 33 buttons at the far-right edge, round ON/OFF switch, START/STOP square ----
        { g.setColour (ph.withAlpha (0.7f));
          g.drawRoundedRectangle (juce::Rectangle<float> (B (0.915f, 0.800f), B (0.985f, 0.823f)), 1.3f, 1.0f);   // 45 (upper)
          g.drawRoundedRectangle (juce::Rectangle<float> (B (0.915f, 0.848f), B (0.985f, 0.871f)), 1.3f, 1.0f); }  // 33 (lower)
        { auto pw = B (0.78f, 0.95f); const float pr = bw * 0.030f;                                               // round ON/OFF switch (left of start/stop)
          g.setColour (ph.withAlpha (0.7f)); g.drawEllipse (pw.x - pr, pw.y - pr, pr * 2.0f, pr * 2.0f, 1.3f);
          g.drawLine (pw.x, pw.y - pr * 0.4f, pw.x, pw.y - pr, 1.1f); }
        { auto sb = juce::Rectangle<float> (B (0.845f, 0.888f), B (0.945f, 0.975f));                              // START/STOP square (corner)
          g.setColour (ph.withAlpha (0.8f)); g.drawRect (sb, 1.4f); }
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
