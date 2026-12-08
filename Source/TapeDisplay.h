#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DigilordLookAndFeel.h"

//==============================================================================
// OLED reel-to-reel tape monitor: two spinning reels, a running timecode and
// the tape path threaded through guide rollers.  Animates on a timer.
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
        const float cy = scr.getCentreY() - scr.getHeight() * 0.04f;
        const float rR = juce::jmin (scr.getHeight() * 0.34f, scr.getWidth() * 0.20f);
        const float lx = scr.getX() + scr.getWidth() * 0.26f;
        const float rx = scr.getRight() - scr.getWidth() * 0.26f;

        // timecode counter (frames-based, MM:SS:FF)
        const int totalF = frame;
        const int ff = totalF % 30;
        const int ss = (totalF / 30) % 60;
        const int mm = (totalF / 1800) % 100;
        auto two = [] (int v) { return juce::String (v).paddedLeft ('0', 2); };
        g.setColour (ph);
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(),
                                                  juce::jmin (scr.getHeight() * 0.17f, 20.0f), juce::Font::bold)));
        g.drawText ("00:" + two (mm) + ":" + two (ss) + ":" + two (ff),
                    scr.withTrimmedBottom (scr.getHeight() * 0.68f),
                    juce::Justification::centred, false);

        // reels: supply (left) and take-up (right); take-up winds a touch faster
        drawReel (g, lx, cy, rR, phase,            ph, 0.58f);
        drawReel (g, rx, cy, rR, phase * 1.35f,    ph, 0.34f);

        // tape path: reel -> guide rollers along the bottom -> capstan -> reel
        const float py = scr.getBottom() - scr.getHeight() * 0.14f;
        const float g1x = juce::jmap (0.30f, scr.getX(), scr.getRight());
        const float g2x = juce::jmap (0.70f, scr.getX(), scr.getRight());
        const float capx = scr.getCentreX();
        g.setColour (ph.withAlpha (0.75f));
        juce::Path tape;
        tape.startNewSubPath (lx, cy + rR);
        tape.quadraticTo (lx, py, g1x, py);
        tape.lineTo (capx - 6.0f, py);
        tape.lineTo (capx + 6.0f, py);
        tape.lineTo (g2x, py);
        tape.quadraticTo (rx, py, rx, cy + rR);
        g.strokePath (tape, juce::PathStrokeType (1.4f));
        // guide rollers + capstan
        for (float gx : { g1x, g2x })
        {
            g.setColour (ph.withAlpha (0.85f));
            g.drawEllipse (gx - 4.0f, py - 4.0f, 8.0f, 8.0f, 1.2f);
            g.fillEllipse (gx - 1.3f, py - 1.3f, 2.6f, 2.6f);
        }
        g.setColour (ph);
        g.drawRect (capx - 4.0f, py - 4.0f, 8.0f, 8.0f, 1.4f);

        // frame/leader counter box, top-left
        g.setColour (ph.withAlpha (0.9f));
        juce::Rectangle<float> cbox (scr.getX() + 4.0f, scr.getY() + 4.0f, 18.0f, 18.0f);
        g.drawRect (cbox, 1.4f);
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.drawText (juce::String (1 + (frame / 90) % 8), cbox, juce::Justification::centred, false);
    }

private:
    void drawReel (juce::Graphics& g, float cx, float cy, float r, float ang,
                   juce::Colour col, float packR)
    {
        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f, 1.6f);              // flange
        g.setColour (col.withAlpha (0.45f));
        g.drawEllipse (cx - r * packR, cy - r * packR,                        // tape pack
                       r * packR * 2.0f, r * packR * 2.0f, 1.0f);
        const float hr = r * 0.26f;
        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - hr, cy - hr, hr * 2.0f, hr * 2.0f, 1.3f);         // hub
        g.fillEllipse (cx - 1.6f, cy - 1.6f, 3.2f, 3.2f);                      // centre
        for (int k = 0; k < 3; ++k)                                           // spokes
        {
            const float a = ang + (float) k * juce::MathConstants<float>::twoPi / 3.0f;
            g.drawLine (cx + std::cos (a) * hr,        cy + std::sin (a) * hr,
                        cx + std::cos (a) * r * 0.9f,  cy + std::sin (a) * r * 0.9f, 2.0f);
        }
    }

    void timerCallback() override
    {
        phase += running ? 0.26f : 0.10f;        // spin faster when transport runs
        if (phase > juce::MathConstants<float>::twoPi) phase -= juce::MathConstants<float>::twoPi;
        if (running) ++frame;
        repaint();
    }

    float phase { 0.0f };
    int   frame { 317 };     // seed so the counter reads mid-roll like the ref
    bool  running { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeDisplay)
};
