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

        // deck shell
        auto shell = scr.reduced (scr.getWidth() * 0.035f, scr.getHeight() * 0.06f);
        g.setColour (ph.withAlpha (0.55f));
        g.drawRoundedRectangle (shell, 7.0f, 1.3f);

        // platter/record: centred a touch left so the tone-arm has room on the right
        const float R  = juce::jmin (shell.getHeight() * 0.44f, shell.getWidth() * 0.40f);
        centre = { shell.getCentreX() - shell.getWidth() * 0.06f, shell.getCentreY() + shell.getHeight() * 0.02f };
        radius = R;
        const float ang = grabbed ? handAngle : dspAngle;

        // platter rim + outer edge
        g.setColour (ph.withAlpha (0.9f));
        g.drawEllipse (centre.x - R, centre.y - R, R * 2.0f, R * 2.0f, 1.6f);
        g.setColour (ph.withAlpha (0.35f));
        g.drawEllipse (centre.x - R * 0.98f, centre.y - R * 0.98f, R * 1.96f, R * 1.96f, 0.8f);

        // grooves (concentric rings) - a couple drawn as a light spiral feel
        g.setColour (ph.withAlpha (0.22f));
        for (int k = 1; k <= 7; ++k)
        { const float rr = R * (0.40f + 0.075f * (float) k);
          g.drawEllipse (centre.x - rr, centre.y - rr, rr * 2.0f, rr * 2.0f, 0.7f); }

        // a radial strobe mark so the rotation is visible (rotates with the platter)
        g.setColour (ph.withAlpha (0.9f));
        for (int k = 0; k < 2; ++k)
        { const float a = ang + (float) k * juce::MathConstants<float>::pi;
          g.drawLine (centre.x + std::cos (a) * R * 0.40f, centre.y + std::sin (a) * R * 0.40f,
                      centre.x + std::cos (a) * R * 0.98f, centre.y + std::sin (a) * R * 0.98f, 1.1f); }

        // centre label + spindle (label spins with the record)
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
        g.fillEllipse (centre.x - 2.0f, centre.y - 2.0f, 4.0f, 4.0f);   // spindle

        // ---- TONE ARM at the TOP: pivot top-right, head-shell + needle on the record ----
        const juce::Point<float> pivot { shell.getRight() - shell.getWidth() * 0.10f, shell.getY() + shell.getHeight() * 0.14f };
        // needle rests on the upper-right groove area of the record
        const juce::Point<float> needle { centre.x + R * 0.52f, centre.y - R * 0.60f };
        g.setColour (ph.withAlpha (0.55f));
        g.drawEllipse (pivot.x - 9.0f, pivot.y - 9.0f, 18.0f, 18.0f, 1.2f);   // pivot bearing
        g.setColour (ph.withAlpha (0.9f));
        g.drawEllipse (pivot.x - 4.0f, pivot.y - 4.0f, 8.0f, 8.0f, 1.1f);
        // arm tube (pivot -> elbow -> head)
        const juce::Point<float> elbow { pivot.x - (pivot.x - needle.x) * 0.45f, pivot.y + (needle.y - pivot.y) * 0.35f };
        juce::Path arm;
        arm.startNewSubPath (pivot);
        arm.lineTo (elbow);
        arm.lineTo (needle);
        g.strokePath (arm, juce::PathStrokeType (2.2f));
        // counterweight stub behind the pivot
        g.drawLine (pivot.x, pivot.y, pivot.x + 12.0f, pivot.y - 7.0f, 2.2f);
        g.fillEllipse (pivot.x + 10.0f, pivot.y - 10.0f, 7.0f, 7.0f);
        // head-shell at the needle end
        {
            juce::Graphics::ScopedSaveState ss (g);
            const float ha = std::atan2 (needle.y - elbow.y, needle.x - elbow.x);
            g.addTransform (juce::AffineTransform::rotation (ha, needle.x, needle.y));
            g.setColour (ph.withAlpha (0.95f));
            g.drawRect (juce::Rectangle<float> (needle.x - 9.0f, needle.y - 5.0f, 12.0f, 10.0f), 1.3f);
            g.drawLine (needle.x - 9.0f, needle.y + 5.0f, needle.x - 12.0f, needle.y + 9.0f, 1.3f);   // stylus
        }
        g.setColour (grabbed ? juce::Colours::white : ph.withAlpha (0.9f));
        g.fillEllipse (needle.x - 2.0f, needle.y - 2.0f, 4.0f, 4.0f);   // stylus tip contact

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
