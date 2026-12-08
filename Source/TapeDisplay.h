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

        // reels
        const float cy = shell.getCentreY() + shell.getHeight() * 0.02f;
        const float rR = juce::jmin (shell.getHeight() * 0.33f, shell.getWidth() * 0.21f);
        const float lx = shell.getX() + shell.getWidth() * 0.27f;
        const float rx = shell.getRight() - shell.getWidth() * 0.27f;
        drawReel (g, lx, cy, rR, phase,         ph, 0.58f);
        drawReel (g, rx, cy, rR, phase * 1.3f,  ph, 0.40f);

        // tape threaded: reel -> guide roller -> capstan -> guide roller -> reel
        const float py = shell.getBottom() - shell.getHeight() * 0.10f;
        const float g1x = juce::jmap (0.40f, shell.getX(), shell.getRight());
        const float g2x = juce::jmap (0.60f, shell.getX(), shell.getRight());
        const float capx = shell.getCentreX();
        g.setColour (ph.withAlpha (0.8f));
        juce::Path tape;
        tape.startNewSubPath (lx - rR * 0.7f, cy + rR * 0.72f);
        tape.quadraticTo (lx - rR, py, g1x, py);
        tape.lineTo (capx - 7.0f, py);
        tape.lineTo (capx + 7.0f, py);
        tape.lineTo (g2x, py);
        tape.quadraticTo (rx + rR, py, rx + rR * 0.7f, cy + rR * 0.72f);
        g.strokePath (tape, juce::PathStrokeType (1.3f));
        for (float gx : { g1x, g2x })      // guide rollers
        {
            g.drawEllipse (gx - 4.0f, py - 4.0f, 8.0f, 8.0f, 1.1f);
            g.fillEllipse (gx - 1.2f, py - 1.2f, 2.4f, 2.4f);
        }
        g.drawRect (capx - 4.0f, py - 7.0f, 8.0f, 14.0f, 1.3f);   // capstan/head
    }

private:
    // open-reel flange: rim, 3 window cut-outs with spokes, wound tape pack, toothed hub
    void drawReel (juce::Graphics& g, float cx, float cy, float r, float ang,
                   juce::Colour col, float packR)
    {
        const float twoPi = juce::MathConstants<float>::twoPi;

        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f, 1.6f);                 // flange rim
        g.setColour (col.withAlpha (0.35f));
        g.drawEllipse (cx - r * 0.9f, cy - r * 0.9f, r * 1.8f, r * 1.8f, 0.8f);   // inner rim line

        // wound tape pack
        g.setColour (col.withAlpha (0.55f));
        g.drawEllipse (cx - r * packR, cy - r * packR, r * packR * 2.0f, r * packR * 2.0f, 1.1f);

        // 3 window cut-outs (spokes are the gaps between them)
        const float ro = r * 0.82f, ri = r * 0.5f, span = 1.5f;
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

        // toothed hub + spindle
        const float hr = r * 0.22f;
        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - hr, cy - hr, hr * 2.0f, hr * 2.0f, 1.2f);
        for (int i = 0; i < 8; ++i)
        {
            const float a = ang + (float) i / 8.0f * twoPi;
            g.drawLine (cx + std::cos (a) * hr * 0.8f, cy + std::sin (a) * hr * 0.8f,
                        cx + std::cos (a) * hr * 1.25f, cy + std::sin (a) * hr * 1.25f, 1.0f);
        }
        g.fillEllipse (cx - 1.6f, cy - 1.6f, 3.2f, 3.2f);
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
