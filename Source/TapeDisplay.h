#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DigilordLookAndFeel.h"

//==============================================================================
// OLED line-drawing of the DIGILORD open-reel tape: a screwed shell, two spoked
// reel flanges with their window cut-outs and toothed hubs, the wound tape pack,
// and the tape threaded through guide rollers and a capstan.  Reels spin on a
// timer (faster when the transport runs) and a timecode counts up.
//==============================================================================
class TapeDisplay : public juce::Component,
                    private juce::Timer
{
public:
    TapeDisplay()            { startTimerHz (30); }
    ~TapeDisplay() override  { stopTimer(); }

    void setRunning (bool shouldRun) { running = shouldRun; }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();

        // OLED bezel + screen
        g.setColour (juce::Colour (0xff101113));
        g.fillRoundedRectangle (b, 6.0f);
        g.setColour (dl::phos.withAlpha (0.35f));
        g.drawRoundedRectangle (b.reduced (1.2f), 6.0f, 1.2f);
        auto scr = b.reduced (5.0f);
        g.setColour (dl::oledBg);
        g.fillRoundedRectangle (scr, 4.0f);

        const juce::Colour ph = dl::phos;

        // tape-deck shell with corner screws
        auto shell = scr.reduced (scr.getWidth() * 0.035f, scr.getHeight() * 0.07f);
        g.setColour (ph.withAlpha (0.55f));
        g.drawRoundedRectangle (shell, 7.0f, 1.3f);
        for (auto corner : { shell.getTopLeft(), shell.getTopRight(),
                             shell.getBottomLeft(), shell.getBottomRight() })
        {
            juce::Point<float> c = corner + (shell.getCentre() - corner) * 0.10f;
            g.setColour (ph.withAlpha (0.7f));
            g.drawEllipse (c.x - 3.0f, c.y - 3.0f, 6.0f, 6.0f, 1.0f);
            g.drawLine (c.x - 2.0f, c.y, c.x + 2.0f, c.y, 0.9f);   // screw slot
        }

        // reels (sized from the reference so they do NOT touch in the middle)
        const float rR = juce::jmin (shell.getHeight() * 0.30f, shell.getWidth() * 0.185f);
        const float cy = shell.getCentreY() - shell.getHeight() * 0.04f;
        const float lx = shell.getX() + shell.getWidth() * 0.275f;
        const float rx = shell.getRight() - shell.getWidth() * 0.275f;
        drawReel (g, lx, cy, rR, phase,         ph);
        drawReel (g, rx, cy, rR, phase * 1.3f,  ph);

        // tape path (straight under tension): outside-left of the left reel,
        // straight down to the left wheel, up and over the head inserted in the
        // centre, down to the right wheel, under it, up to outside-right of reel.
        const float capx = shell.getCentreX();
        const float wy  = cy + rR * 1.02f;                  // guide-wheel level (below reels)
        const float hy  = cy + rR * 0.12f;                  // head top (in the centre gap)
        const float ax  = lx - rR * 0.92f;                  // outside left of left reel
        const float zx  = rx + rR * 0.92f;                  // outside right of right reel
        g.setColour (ph.withAlpha (0.85f));
        juce::Path tape;
        tape.startNewSubPath (ax, cy);
        tape.lineTo (ax, wy);                               // straight down to left wheel
        tape.lineTo (capx, hy);                             // up and over the head
        tape.lineTo (zx, wy);                               // down to the right wheel
        tape.lineTo (zx, cy);                               // up outside-right of right reel
        g.strokePath (tape, juce::PathStrokeType (1.4f));
        // guide wheels
        for (float gx : { ax, zx })
        {
            g.drawEllipse (gx - 4.5f, wy - 4.5f, 9.0f, 9.0f, 1.2f);
            g.fillEllipse (gx - 1.3f, wy - 1.3f, 2.6f, 2.6f);
        }
        // cassette head-slot: an opening in the bottom-centre of the shell
        const float slotW = 40.0f;
        juce::Rectangle<float> slot (capx - slotW * 0.5f, shell.getBottom() - 10.0f, slotW, 14.0f);
        g.setColour (dl::oledBg);
        g.fillRect (slot);                                   // break the shell outline
        g.setColour (ph.withAlpha (0.55f));
        g.drawLine (slot.getX(), shell.getBottom(), slot.getX(), slot.getBottom(), 1.1f);
        g.drawLine (slot.getRight(), shell.getBottom(), slot.getRight(), slot.getBottom(), 1.1f);

        // larger tape head, inserted up through the slot; tape passes over its top
        g.setColour (ph.withAlpha (0.9f));
        juce::Rectangle<float> head (capx - 15.0f, hy, 30.0f, (shell.getBottom() + 2.0f) - hy);
        g.drawRoundedRectangle (head, 2.0f, 1.4f);
        g.drawLine (capx - 15.0f, hy + 10.0f, capx + 15.0f, hy + 10.0f, 0.9f);   // head face line
        g.drawLine (capx, hy + 3.0f, capx, hy + 20.0f, 0.9f);                     // head gap
    }

private:
    // near-solid reel flange: rim, small slot windows near the rim, small centre
    // hub with spindle, a few balance holes (TEAC open-cassette style)
    void drawReel (juce::Graphics& g, float cx, float cy, float r, float ang,
                   juce::Colour col)
    {
        const float twoPi = juce::MathConstants<float>::twoPi;

        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f, 1.6f);                 // flange rim
        g.setColour (col.withAlpha (0.30f));
        g.drawEllipse (cx - r * 0.93f, cy - r * 0.93f, r * 1.86f, r * 1.86f, 0.8f); // inner rim line

        // 3 small curved slot windows near the rim
        const float ro = r * 0.78f, ri = r * 0.56f, span = 0.5f;
        g.setColour (col.withAlpha (0.9f));
        for (int k = 0; k < 3; ++k)
        {
            const float a0 = ang + (float) k * twoPi / 3.0f - span * 0.5f;
            const float a1 = a0 + span;
            juce::Path w;
            w.addCentredArc (cx, cy, ro, ro, 0.0f, a0, a1, true);
            w.addCentredArc (cx, cy, ri, ri, 0.0f, a1, a0, false);
            w.closeSubPath();
            g.strokePath (w, juce::PathStrokeType (1.1f));
        }

        // small balance holes between the slots
        for (int k = 0; k < 3; ++k)
        {
            const float a = ang + (float) k * twoPi / 3.0f + twoPi / 6.0f;
            g.drawEllipse (cx + std::cos (a) * r * 0.66f - 1.6f,
                           cy + std::sin (a) * r * 0.66f - 1.6f, 3.2f, 3.2f, 1.0f);
        }

        // small centre hub + spindle
        const float hr = r * 0.17f;
        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - hr, cy - hr, hr * 2.0f, hr * 2.0f, 1.3f);
        g.drawEllipse (cx - hr * 0.45f, cy - hr * 0.45f, hr * 0.9f, hr * 0.9f, 1.0f);
        for (int i = 0; i < 6; ++i)      // hub drive teeth
        {
            const float a = ang + (float) i / 6.0f * twoPi;
            g.drawLine (cx + std::cos (a) * hr, cy + std::sin (a) * hr,
                        cx + std::cos (a) * hr * 1.35f, cy + std::sin (a) * hr * 1.35f, 1.0f);
        }
    }

    void timerCallback() override
    {
        phase += running ? 0.26f : 0.10f;
        if (phase > juce::MathConstants<float>::twoPi) phase -= juce::MathConstants<float>::twoPi;
        if (running) ++frame;
        repaint();
    }

    float phase { 0.0f };
    int   frame { 317 };
    bool  running { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeDisplay)
};
