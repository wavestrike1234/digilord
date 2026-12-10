#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DigilordLookAndFeel.h"

//==============================================================================
// OLED line-drawing of the DIGILORD open-reel tape: a screwed shell, two spoked
// reel flanges with their window cut-outs and toothed hubs, the wound tape pack,
// and the tape threaded through guide rollers and a capstan.  Reels spin on a
// timer (faster when the transport runs) and a timecode counts up.
//==============================================================================
class TapeDisplay : public juce::Component
{
public:
    TapeDisplay()
    {
        // Display-synced animation (JUCE VBlankAttachment) instead of a 30Hz Timer, with
        // TIME-BASED motion: the reels advance by real elapsed seconds, so a dropped/late
        // frame under audio load doesn't make the spin jitter - it just takes a slightly
        // bigger, correctly-sized step. This is the JUCE-recommended way to animate.
        vblank = juce::VBlankAttachment (this, [this] { onFrame(); });
    }

    void setRunning (bool shouldRun) { running = shouldRun; }
    void setReelSpeed (float s) { reelSpeed = s; }   // tape speed: slows/stops/reverses the reels
    void kick() { phase += 0.9f; phaseR += 1.15f; repaint(); }   // visible reel hitch on each stutter loop

    // pull down on the cassette to slow the tape (varispeed); release to snap back to live
    std::function<void (float)> onDragSpeed;   // target speed (1 live .. 0 stop .. -1 reverse)
    std::function<void()>       onDragRelease;
    void mouseDown (const juce::MouseEvent& e) override { dragStartY = e.position.y; if (onDragSpeed) onDragSpeed (1.0f); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const float dy = e.position.y - dragStartY;                 // pull down = positive
        const float spd = juce::jlimit (-1.0f, 1.0f, 1.0f - dy / 90.0f);   // ~90px drag -> full stop
        if (onDragSpeed) onDragSpeed (spd);
    }
    void mouseUp (const juce::MouseEvent&) override { if (onDragRelease) onDragRelease(); }
    void setSidechain (float v) { if (std::abs (v - scLevel) > 0.008f) { scLevel = v; repaint(); } }
    void setEffectActive (bool a) { if (a != fxActive) { fxActive = a; repaint(); } }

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

        const juce::Colour ph = fxActive ? juce::Colour (0xffb266ff) : dl::phos;   // purple when an effect is active

        // tape-deck shell with corner screws
        auto shell = scr.reduced (scr.getWidth() * 0.035f, scr.getHeight() * 0.07f);
        g.setColour (ph.withAlpha (0.55f));
        g.drawRoundedRectangle (shell, 7.0f, 1.3f);

        // SIDECHAIN meter — OLED bar across the top of the shell, above the reels,
        // with a bright white light that pumps like the Max device
        {
            auto mr = juce::Rectangle<float> (shell.getX() + shell.getWidth() * 0.12f,
                                              shell.getY() + shell.getHeight() * 0.055f,
                                              shell.getWidth() * 0.76f, 5.0f);
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.fillRoundedRectangle (mr, 2.0f);                     // dim track
            const float lv = juce::jlimit (0.0f, 1.0f, scLevel);
            if (lv > 0.001f)
            {
                auto fill = mr.withWidth (mr.getWidth() * lv);
                g.setColour (juce::Colours::white.withAlpha (0.30f));
                g.fillRoundedRectangle (fill.expanded (1.0f, 1.5f), 2.5f);   // glow
                g.setColour (juce::Colours::white.withAlpha (0.92f));
                g.fillRoundedRectangle (fill, 2.0f);              // bright white light
            }
            g.setColour (ph.withAlpha (0.4f));
            g.drawRoundedRectangle (mr, 2.0f, 0.7f);
        }
        for (auto corner : { shell.getTopLeft(), shell.getTopRight(),
                             shell.getBottomLeft(), shell.getBottomRight() })
        {
            juce::Point<float> c = corner + (shell.getCentre() - corner) * 0.10f;
            g.setColour (ph.withAlpha (0.7f));
            g.drawEllipse (c.x - 3.0f, c.y - 3.0f, 6.0f, 6.0f, 1.0f);
            g.drawLine (c.x - 2.0f, c.y, c.x + 2.0f, c.y, 0.9f);   // screw slot
        }

        // reels — measured from the TEAC photo: diameter ~0.42x shell width /
        // ~0.65x shell height, gap ~0.17x reel radius
        const float capx = shell.getCentreX();
        const float rR = juce::jmin (shell.getHeight() * 0.325f, shell.getWidth() * 0.21f);
        const float gap = rR * 0.17f;
        const float cy = shell.getCentreY() - shell.getHeight() * 0.03f;
        const float lx = capx - rR - gap * 0.5f;
        const float rx = capx + rR + gap * 0.5f;
        drawReel (g, lx, cy, rR, phase,  ph);
        drawReel (g, rx, cy, rR, phaseR, ph);

        // tape path: outside-left down, AROUND the left wheel, up over the head,
        // down AROUND the right wheel, up outside-right (tape wraps the wheels)
        const float wR  = juce::jmax (7.0f, rR * 0.17f);     // guide wheels
        const float wy  = juce::jmin (cy + rR * 1.35f, shell.getBottom() - wR * 1.8f - 3.0f);
        const float hy  = wy - rR * 0.16f;                   // head tip: small tape deflection
        const float lwc = lx - rR - 6.0f + wR;               // left wheel centre
        const float rwc = rx + rR + 6.0f - wR;               // right wheel centre
        const float pL  = rR * 0.60f, pR = rR * 0.74f;       // tape-stack radii (supply / take-up)

        // straight tape, tangent to the wound-tape stack on each reel
        auto tangent = [] (juce::Point<float> C, float r, juce::Point<float> P, bool left)
        {
            const float dx = P.x - C.x, dy = P.y - C.y, dist = std::sqrt (dx * dx + dy * dy);
            const float base = std::atan2 (dy, dx);
            const float off  = std::acos (juce::jlimit (-1.0f, 1.0f, r / dist));
            juce::Point<float> T1 { C.x + r * std::cos (base + off), C.y + r * std::sin (base + off) };
            juce::Point<float> T2 { C.x + r * std::cos (base - off), C.y + r * std::sin (base - off) };
            return left ? (T1.x < T2.x ? T1 : T2) : (T1.x > T2.x ? T1 : T2);
        };
        // where a ray first crosses a circle (the solid reel rim hides the rest)
        auto rimHit = [] (juce::Point<float> from, juce::Point<float> toward, juce::Point<float> C, float Rr)
        {
            float dx = toward.x - from.x, dy = toward.y - from.y;
            const float dl = std::sqrt (dx * dx + dy * dy); dx /= dl; dy /= dl;
            const float fx = from.x - C.x, fy = from.y - C.y;
            const float b = 2.0f * (fx * dx + fy * dy);
            const float c = fx * fx + fy * fy - Rr * Rr;
            float disc = b * b - 4.0f * c;
            if (disc < 0.0f) return toward;
            disc = std::sqrt (disc);
            float t = (-b - disc) * 0.5f;
            if (t < 0.0f) t = (-b + disc) * 0.5f;
            return juce::Point<float> { from.x + dx * t, from.y + dy * t };
        };
        const juce::Point<float> CL { lx, cy }, CR { rx, cy };
        const juce::Point<float> VbL { lwc, wy + wR + 2.0f }, VbR { rwc, wy + wR + 2.0f };
        // aim the straight tape at the tape stack, but terminate it at the solid rim
        const juce::Point<float> TL = rimHit (VbL, tangent (CL, pL, VbL, true),  CL, rR);
        const juce::Point<float> TR = rimHit (VbR, tangent (CR, pR, VbR, false), CR, rR);

        // straight-line tape; the only curve is the small bump over the head
        g.setColour (ph.withAlpha (0.85f));
        juce::Path tape;
        tape.startNewSubPath (TL);                             // into the left tape stack
        tape.lineTo (VbL);                                     // straight to the left wheel
        tape.lineTo (capx - 9.0f, hy);                         // straight to the head
        tape.quadraticTo (capx, hy - 3.0f, capx + 9.0f, hy);   // over the head (bump)
        tape.lineTo (VbR);                                     // straight to the right wheel
        tape.lineTo (TR);                                      // into the right tape stack
        g.strokePath (tape, juce::PathStrokeType (1.4f));

        // guide wheels: mask the tape behind them, then outline (tape wraps around)
        for (float wx : { lwc, rwc })
        {
            g.setColour (dl::oledBg);
            g.fillEllipse (wx - wR, wy - wR, wR * 2.0f, wR * 2.0f);
            g.setColour (ph.withAlpha (0.9f));
            g.drawEllipse (wx - wR, wy - wR, wR * 2.0f, wR * 2.0f, 1.3f);
            g.drawEllipse (wx - wR * 0.4f, wy - wR * 0.4f, wR * 0.8f, wR * 0.8f, 1.0f);
        }
        // record/play head: small block under the tape's centre bump (symbolic)
        g.setColour (ph.withAlpha (0.9f));
        juce::Rectangle<float> head (capx - 8.0f, hy, 16.0f, 15.0f);
        g.drawRoundedRectangle (head, 2.0f, 1.3f);
        g.drawLine (capx, hy + 2.0f, capx, head.getBottom() - 3.0f, 0.8f);   // head gap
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

        // 3 large curved window cut-outs (measured from the photo: radial
        // 0.40-0.80 R, ~57 deg wide, 120 deg apart)
        const float ro = r * 0.80f, ri = r * 0.40f, span = 1.0f;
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

        // small balance holes near the rim, in the gaps between windows
        for (int k = 0; k < 3; ++k)
        {
            const float a = ang + (float) k * twoPi / 3.0f + twoPi / 6.0f;
            g.drawEllipse (cx + std::cos (a) * r * 0.88f - 1.5f,
                           cy + std::sin (a) * r * 0.88f - 1.5f, 3.0f, 3.0f, 0.9f);
        }

        // centre hole + hub ring + spindle
        const float hole = r * 0.26f;
        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - hole, cy - hole, hole * 2.0f, hole * 2.0f, 1.3f);
        const float hr = r * 0.15f;
        g.drawEllipse (cx - hr, cy - hr, hr * 2.0f, hr * 2.0f, 1.0f);
        for (int i = 0; i < 6; ++i)      // hub drive teeth
        {
            const float a = ang + (float) i / 6.0f * twoPi;
            g.drawLine (cx + std::cos (a) * hr * 0.7f, cy + std::sin (a) * hr * 0.7f,
                        cx + std::cos (a) * hr,        cy + std::sin (a) * hr, 1.0f);
        }
        g.fillEllipse (cx - 1.6f, cy - 1.6f, 3.2f, 3.2f);
    }

    void onFrame()
    {
        // real elapsed time since the last frame (seconds), clamped so a long stall
        // (e.g. the window was hidden) can't fling the reels round
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        if (lastFrameT <= 0.0) { lastFrameT = now; return; }
        float dt = (float) (now - lastFrameT);
        lastFrameT = now;
        dt = juce::jlimit (0.0f, 0.05f, dt);

        // angular rates in radians/second (matched to the old 30Hz feel: 0.085*30=2.55,
        // idle 0.03*30=0.9), now independent of the frame rate
        const float rate = running ? 2.55f * reelSpeed : 0.9f;
        phase  += rate * dt;
        phaseR += rate * 1.3f * dt;            // right reel winds slightly faster
        // wrap each independently in both directions so neither snaps
        while (phase  >  juce::MathConstants<float>::twoPi) phase  -= juce::MathConstants<float>::twoPi;
        while (phase  < 0.0f)                               phase  += juce::MathConstants<float>::twoPi;
        while (phaseR >  juce::MathConstants<float>::twoPi) phaseR -= juce::MathConstants<float>::twoPi;
        while (phaseR < 0.0f)                               phaseR += juce::MathConstants<float>::twoPi;
        repaint();
    }

    juce::VBlankAttachment vblank;   // display-synced animation clock
    double lastFrameT { 0.0 };       // last frame time (seconds) for time-based motion
    float phase { 0.0f };
    float phaseR { 0.0f };     // right-reel angle (own accumulator, wraps cleanly)
    float reelSpeed { 1.0f };  // tape speed (1 live, 0 stopped, -1 reverse)
    bool  running { false };
    float scLevel { 0.0f };    // sidechain meter (0..1), drawn on the OLED above the reels
    float dragStartY { 0.0f }; // cassette varispeed drag anchor
    bool  fxActive { false };  // purple tint when any tape effect is engaged

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeDisplay)
};
