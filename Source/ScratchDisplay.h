#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DigilordLookAndFeel.h"
#include <cmath>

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
        dl::pixelCanvas (g, getLocalBounds().toFloat(), [this] (juce::Graphics& pixel)
        { paintClassicPixels (pixel); }, true);
    }

    void paintClassicPixels (juce::Graphics& g)
    {
        const auto b = getLocalBounds().toFloat();
        if (b.getWidth() < 16.0f || b.getHeight() < 16.0f)
            return;

        const juce::Colour bg (0xffc5c5c5), dim (0xff777777), mid (0xff303030),
                           bright (0xff101010), ink (0xff080808);
        const auto ph = (fxActive || grabbed) ? ink : bright;
        g.setColour (bg);
        g.fillRect (b);
        g.setColour (dim);
        g.drawRect (b.reduced (0.7f), 1.0f);

        // A 3:4 vector deck replaces the raster mask. The fit and map to the
        // spindle and record rim retain the original scratch grab zone.
        const auto area = b.reduced (8.0f);
        const float w = juce::jmin (area.getWidth(), area.getHeight() * 0.75f);
        const float h = w / 0.75f;
        const auto deck = juce::Rectangle<float> (w, h).withCentre (area.getCentre());
        auto at = [&] (float x, float y)
        {
            return juce::Point<float> { deck.getX() + w * x, deck.getY() + h * y };
        };
        auto box = [&] (float x, float y, float width, float height)
        {
            const auto p = at (x, y);
            return juce::Rectangle<float> (p.x, p.y, w * width, h * height);
        };
        auto ring = [&] (juce::Point<float> p, float r, float line)
        {
            g.drawEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f, juce::jmax (2.2f, line));
        };
        const float stroke = juce::jlimit (0.8f, 1.8f, w * 0.012f);
        const auto contour = juce::PathStrokeType (stroke, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded);
        g.setColour (ph);
        g.drawRect (deck, stroke);

        centre = at (0.501f, 0.583f);
        radius = w * 0.455f;
        const float labelR = radius * 0.33f;
        ring (centre, radius, stroke);
        ring (centre, labelR, stroke);
        ring (centre, radius * 0.04f, stroke * 0.7f);
        g.setColour (dim.withAlpha (0.76f));
        ring (centre, radius * 0.87f, stroke * 0.58f);
        ring (centre, radius * 0.75f, stroke * 0.58f);

        // The play/scratch stripe is the only rotating deck graphic, and
        // follows the same hand/DSP angle as the original display.
        const float th = (grabbed ? handAngle : dspAngle) - juce::MathConstants<float>::halfPi;
        const juce::Point<float> dir { std::cos (th), std::sin (th) };
        const auto begin = centre + dir * (labelR * 1.08f);
        const auto end = centre + dir * (radius * 0.92f);
        g.setColour (grabbed ? ink : bright);
        g.drawLine (juce::Line<float> (begin, end), stroke * 1.8f);

        // Pivot, double-rail S-shaped arm and a simple headshell.
        g.setColour (ph);
        ring (at (0.235f, 0.142f), w * 0.157f, stroke);
        juce::Path arm;
        arm.startNewSubPath (at (0.105f, 0.061f));
        arm.quadraticTo (at (0.155f, 0.085f), at (0.315f, 0.176f));
        arm.cubicTo (at (0.43f, 0.242f), at (0.651f, 0.181f), at (0.733f, 0.305f));
        arm.lineTo (at (0.783f, 0.377f));
        arm.lineTo (at (0.755f, 0.398f));
        arm.cubicTo (at (0.661f, 0.224f), at (0.611f, 0.262f), at (0.452f, 0.246f));
        arm.quadraticTo (at (0.346f, 0.239f), at (0.286f, 0.201f));
        arm.lineTo (at (0.075f, 0.102f));
        arm.closeSubPath();
        g.setColour (bg);
        g.fillPath (arm);
        g.setColour (ph);
        g.strokePath (arm, contour);
        juce::Path head;
        head.startNewSubPath (at (0.747f, 0.372f));
        head.lineTo (at (0.787f, 0.353f));
        head.lineTo (at (0.864f, 0.475f));
        head.lineTo (at (0.827f, 0.494f));
        head.closeSubPath();
        g.setColour (bg);
        g.fillPath (head);
        g.setColour (ph);
        g.strokePath (head, contour);
        for (const auto p : { at (0.798f, 0.407f), at (0.811f, 0.429f), at (0.824f, 0.450f) })
            ring (p, w * 0.009f, stroke * 0.68f);

        // Deck trim, speed slider and controls are outlines, not more buttons.
        g.setColour (mid);
        g.drawRect (box (0.51f, 0.041f, 0.43f, 0.051f), stroke * 0.75f);
        g.drawRect (box (0.70f, 0.041f, 0.04f, 0.051f), stroke * 0.75f);
        g.drawRect (box (0.88f, 0.875f, 0.081f, 0.089f), stroke * 0.75f);
        ring (at (0.111f, 0.932f), w * 0.044f, stroke);
        ring (at (0.111f, 0.932f), w * 0.012f, stroke * 0.72f);
        ring (at (0.822f, 0.93f), w * 0.03f, stroke * 0.8f);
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
