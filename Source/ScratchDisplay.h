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

        // --- proportions measured from the Technics reference photo (fractions of the plate) ---
        // platter centre ~ (0.47, 0.57), the vinyl fills most of the plate; tone-arm pivot top-left
        // ~ (0.27, 0.17), head-shell resting on the record ~ (0.60, 0.47).
        centre = P (0.47f, 0.575f);
        const float R = juce::jmin (sw * 0.40f, sh * 0.42f);
        radius = R;
        const float ang = grabbed ? handAngle : dspAngle;

        // platter rim + outer vinyl edge
        g.setColour (ph.withAlpha (0.9f));
        g.drawEllipse (centre.x - R, centre.y - R, R * 2.0f, R * 2.0f, 1.6f);
        g.setColour (ph.withAlpha (0.35f));
        g.drawEllipse (centre.x - R * 0.97f, centre.y - R * 0.97f, R * 1.94f, R * 1.94f, 0.8f);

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
                      centre.x + std::cos (a) * R * 0.97f, centre.y + std::sin (a) * R * 0.97f, 1.1f); }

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

        // ---- TONE ARM: pivot top-left, counterweight up-left, S-curved tube to the head-shell ----
        const juce::Point<float> pivot  = P (0.27f, 0.17f);
        const juce::Point<float> weight = P (0.11f, 0.11f);     // counterweight tip (behind pivot)
        const juce::Point<float> head   = P (0.60f, 0.47f);     // head-shell / cartridge on the record
        // pivot bearing housing
        g.setColour (ph.withAlpha (0.55f));
        g.drawEllipse (pivot.x - sw * 0.085f, pivot.y - sw * 0.085f, sw * 0.17f, sw * 0.17f, 1.2f);
        g.setColour (ph.withAlpha (0.9f));
        g.drawEllipse (pivot.x - sw * 0.035f, pivot.y - sw * 0.035f, sw * 0.07f, sw * 0.07f, 1.1f);
        // counterweight arm + weight behind the pivot
        g.drawLine (pivot.x, pivot.y, weight.x, weight.y, 2.4f);
        g.fillEllipse (weight.x - sw * 0.035f, weight.y - sw * 0.03f, sw * 0.07f, sw * 0.06f);
        // the S-curved arm tube (cubic Bezier, matching the reference curve)
        juce::Path arm;
        arm.startNewSubPath (pivot);
        arm.cubicTo (P (0.30f, 0.37f), P (0.54f, 0.31f), head);
        g.setColour (ph.withAlpha (0.95f));
        g.strokePath (arm, juce::PathStrokeType (2.3f));
        // head-shell at the end, cartridge pointing down-left onto the groove
        {
            juce::Graphics::ScopedSaveState ss (g);
            const float ha = std::atan2 (head.y - P (0.54f, 0.31f).y, head.x - P (0.54f, 0.31f).x);
            g.addTransform (juce::AffineTransform::rotation (ha, head.x, head.y));
            g.setColour (ph.withAlpha (0.95f));
            g.drawRect (juce::Rectangle<float> (head.x - sw * 0.02f, head.y - sw * 0.03f, sw * 0.09f, sw * 0.06f), 1.3f);
            g.drawLine (head.x - sw * 0.02f, head.y + sw * 0.03f, head.x - sw * 0.05f, head.y + sw * 0.06f, 1.3f);  // stylus
        }
        g.setColour (grabbed ? juce::Colours::white : ph.withAlpha (0.9f));
        g.fillEllipse (head.x - 2.0f, head.y - 2.0f, 4.0f, 4.0f);

        // --- deck details: pitch fader (top-right) + start/stop (bottom-right) ---
        { auto fr = juce::Rectangle<float> (P (0.60f, 0.07f), P (0.96f, 0.10f));   // pitch fader slot
          g.setColour (ph.withAlpha (0.5f)); g.drawRoundedRectangle (fr, 2.0f, 1.0f);
          const float kx = fr.getX() + fr.getWidth() * 0.6f;
          g.setColour (ph.withAlpha (0.9f)); g.fillRect (juce::Rectangle<float> (kx - 4.0f, fr.getY() - 2.0f, 8.0f, fr.getHeight() + 4.0f)); }
        { auto sb = juce::Rectangle<float> (P (0.86f, 0.82f), P (0.97f, 0.93f));   // start/stop button
          g.setColour (ph.withAlpha (0.8f)); g.drawRoundedRectangle (sb, 2.0f, 1.1f); }

        // "SCRATCH" tag
        g.setColour (ph.withAlpha (0.5f));
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        g.drawText ("SCRATCH", shell.getX() + 6.0f, shell.getBottom() - 14.0f, 70.0f, 11.0f, juce::Justification::left);
    }

private:
    float angleAt (juce::Point<float> p) const { return std::atan2 (p.y - centre.y, p.x - centre.x); }

    void onFrame()
    {
        if (! grabbed && anglePhaseSource) dspAngle = anglePhaseSource();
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
