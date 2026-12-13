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
        auto P = [&] (float fx, float fy) { return juce::Point<float> (shell.getX() + fx * sw, shell.getY() + fy * sh); };
        g.setColour (ph.withAlpha (0.55f));
        g.drawRoundedRectangle (shell, 7.0f, 1.3f);

        // --- BATTLE orientation (Technics turned 90 deg left): the platter is big and nearly touches
        // the top, left and bottom of the plate; the tone arm is swung UP across the top, out of the
        // scratching zone; pitch fader + transport are crammed into the right strip. ---
        const float R = sh * 0.44f;                       // platter almost touches top & bottom
        centre = { shell.getX() + sw * 0.015f + R, shell.getY() + sh * 0.5f };   // ...and the left edge
        radius = R;
        const float ang = grabbed ? handAngle : dspAngle;

        // platter rim + outer vinyl edge
        g.setColour (ph.withAlpha (0.9f));
        g.drawEllipse (centre.x - R, centre.y - R, R * 2.0f, R * 2.0f, 1.6f);
        g.setColour (ph.withAlpha (0.35f));
        g.drawEllipse (centre.x - R * 0.97f, centre.y - R * 0.97f, R * 1.94f, R * 1.94f, 0.8f);

        // strobe dot ring around the rim (rotates with the platter) - Technics signature
        g.setColour (ph.withAlpha (0.6f));
        for (int k = 0; k < 44; ++k)
        { const float a = ang * 0.0f + (float) k / 44.0f * juce::MathConstants<float>::twoPi;
          const float dr = R * 1.0f;
          g.fillEllipse (centre.x + std::cos (a) * dr - 1.0f, centre.y + std::sin (a) * dr - 1.0f, 2.0f, 2.0f); }

        // grooves
        g.setColour (ph.withAlpha (0.20f));
        for (int k = 1; k <= 7; ++k)
        { const float rr = R * (0.40f + 0.075f * (float) k);
          g.drawEllipse (centre.x - rr, centre.y - rr, rr * 2.0f, rr * 2.0f, 0.7f); }

        // strobe mark (rotates with the platter)
        g.setColour (ph.withAlpha (0.9f));
        for (int k = 0; k < 2; ++k)
        { const float a = ang + (float) k * juce::MathConstants<float>::pi;
          g.drawLine (centre.x + std::cos (a) * R * 0.40f, centre.y + std::sin (a) * R * 0.40f,
                      centre.x + std::cos (a) * R * 0.95f, centre.y + std::sin (a) * R * 0.95f, 1.1f); }

        // centre label + spindle (label spins)
        const float lr = R * 0.34f;
        g.setColour (ph.withAlpha (0.9f));
        g.drawEllipse (centre.x - lr, centre.y - lr, lr * 2.0f, lr * 2.0f, 1.3f);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.addTransform (juce::AffineTransform::rotation (ang, centre.x, centre.y));
            g.setColour (ph.withAlpha (0.85f));
            g.setFont (juce::Font (juce::FontOptions().withHeight (lr * 0.6f)).boldened());
            g.drawText ("DJ", juce::Rectangle<float> (centre.x - lr, centre.y - lr * 0.7f, lr * 2.0f, lr * 1.4f),
                        juce::Justification::centred, false);
        }
        g.fillEllipse (centre.x - 2.0f, centre.y - 2.0f, 4.0f, 4.0f);

        // ---- TONE ARM (battle): gimbal top-RIGHT, arm swung UP across the top to the head-shell near
        //      the top of the platter, so the lower platter is clear for scratching. Rectangular
        //      counterweight; the arm's middle third is a straight segment. ----
        auto lp = [] (juce::Point<float> a, juce::Point<float> b, float t)
                  { return juce::Point<float> (a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); };
        const juce::Point<float> G = P (0.885f, 0.14f);                      // gimbal (top-right)
        const float hAng = -1.42f;                                          // head-shell near the platter top
        const juce::Point<float> H { centre.x + std::cos (hAng) * R * 0.80f,
                                     centre.y + std::sin (hAng) * R * 0.80f };
        juce::Point<float> d { H.x - G.x, H.y - G.y };
        const float dL = juce::jmax (1.0f, std::sqrt (d.x * d.x + d.y * d.y));
        const juce::Point<float> perp { -d.y / dL, d.x / dL };
        const float off = R * 0.10f;
        juce::Point<float> A = lp (G, H, 0.34f); A.x += perp.x * off; A.y += perp.y * off;   // end of 1st third
        juce::Point<float> B = lp (G, H, 0.66f); B.x += perp.x * off; B.y += perp.y * off;   // end of straight middle
        // gimbal bearing housing
        g.setColour (ph.withAlpha (0.55f)); g.drawEllipse (G.x - sw * 0.072f, G.y - sw * 0.072f, sw * 0.144f, sw * 0.144f, 1.2f);
        g.setColour (ph.withAlpha (0.9f));  g.drawEllipse (G.x - sw * 0.028f, G.y - sw * 0.028f, sw * 0.056f, sw * 0.056f, 1.0f);
        // RECTANGULAR counterweight behind the gimbal, aligned with the arm
        { juce::Point<float> bd { G.x - A.x, G.y - A.y }; const float bl = juce::jmax (1.0f, std::sqrt (bd.x * bd.x + bd.y * bd.y));
          bd.x /= bl; bd.y /= bl;
          const juce::Point<float> W { G.x + bd.x * sw * 0.075f, G.y + bd.y * sw * 0.075f };
          const float wl = sw * 0.13f, ww = sw * 0.06f;
          juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (std::atan2 (bd.y, bd.x), W.x, W.y));
          g.setColour (ph.withAlpha (0.9f));
          g.drawRect (juce::Rectangle<float> (W.x - wl * 0.5f, W.y - ww * 0.5f, wl, ww), 1.4f);
          for (int k = -1; k <= 1; ++k) g.drawLine (W.x + k * wl * 0.22f, W.y - ww * 0.5f + 1.0f, W.x + k * wl * 0.22f, W.y + ww * 0.5f - 1.0f, 0.7f); }
        // arm: 1st third (G->A) + straight middle (A->B) + last third (B->H)
        { juce::Path arm; arm.startNewSubPath (G); arm.lineTo (A); arm.lineTo (B); arm.lineTo (H);
          g.setColour (ph.withAlpha (0.95f)); g.strokePath (arm, juce::PathStrokeType (2.3f)); }
        // head-shell at H
        { juce::Graphics::ScopedSaveState ss (g);
          g.addTransform (juce::AffineTransform::rotation (std::atan2 (H.y - B.y, H.x - B.x), H.x, H.y));
          g.setColour (ph.withAlpha (0.95f));
          g.drawRect (juce::Rectangle<float> (H.x - sw * 0.01f, H.y - sw * 0.025f, sw * 0.075f, sw * 0.05f), 1.3f); }
        g.setColour (grabbed ? juce::Colours::white : ph.withAlpha (0.9f));
        g.fillEllipse (H.x - 2.0f, H.y - 2.0f, 4.0f, 4.0f);

        // --- deck controls crammed into the right strip / bottom-right (battle) ---
        { auto fr = juce::Rectangle<float> (P (0.925f, 0.40f), P (0.975f, 0.70f));  // pitch fader (far right, vertical)
          g.setColour (ph.withAlpha (0.5f)); g.drawRoundedRectangle (fr, 2.0f, 1.0f);
          for (int k = 0; k <= 8; ++k)
          { const float ty = fr.getY() + (float) k / 8.0f * fr.getHeight(); const float len = (k == 4) ? 5.0f : 3.0f;
            g.setColour (ph.withAlpha (k == 4 ? 0.8f : 0.4f)); g.drawLine (fr.getX() - len - 2.0f, ty, fr.getX() - 2.0f, ty, 0.8f); }
          const float ky = fr.getY() + fr.getHeight() * 0.42f;
          g.setColour (ph.withAlpha (0.95f)); g.fillRect (juce::Rectangle<float> (fr.getX() - 3.0f, ky - 6.0f, fr.getWidth() + 6.0f, 12.0f));
          g.setColour (juce::Colour (0xff101113)); g.drawLine (fr.getX() - 2.0f, ky, fr.getRight() + 2.0f, ky, 1.0f); }
        { auto sb = juce::Rectangle<float> (P (0.855f, 0.85f), P (0.985f, 0.95f));  // START/STOP (bottom-right)
          g.setColour (ph.withAlpha (0.8f)); g.drawRoundedRectangle (sb, 2.0f, 1.1f);
          g.setColour (ph.withAlpha (0.9f)); g.fillEllipse (sb.getCentreX() - 3.0f, sb.getCentreY() - 3.0f, 6.0f, 6.0f); }
        { auto pw = P (0.90f, 0.78f); const float pr = sw * 0.028f;                 // POWER rotary + red strobe LED
          g.setColour (ph.withAlpha (0.65f)); g.drawEllipse (pw.x - pr, pw.y - pr, pr * 2.0f, pr * 2.0f, 1.2f);
          g.drawLine (pw.x, pw.y - pr * 0.4f, pw.x, pw.y - pr, 1.1f);
          auto led = P (0.975f, 0.78f);
          g.setColour (dl::orange); g.fillEllipse (led.x - 2.5f, led.y - 2.5f, 5.0f, 5.0f);
          g.setColour (dl::orange.withAlpha (0.35f)); g.drawEllipse (led.x - 4.5f, led.y - 4.5f, 9.0f, 9.0f, 1.0f); }
        { g.setColour (ph.withAlpha (0.6f));                                        // 33 / 45 speed buttons
          g.drawRoundedRectangle (juce::Rectangle<float> (P (0.845f, 0.74f), P (0.905f, 0.78f)), 1.5f, 0.9f);
          g.drawRoundedRectangle (juce::Rectangle<float> (P (0.845f, 0.79f), P (0.905f, 0.83f)), 1.5f, 0.9f); }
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
