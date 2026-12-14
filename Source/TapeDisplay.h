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
    // the reels now follow the ACTUAL accumulated tape angle from the DSP (set via this
    // source), so their motion matches the audio exactly: stop-slur, reverse, varispeed and
    // the forward/back stutter jog all come through for free.
    std::function<float()> reelPhaseSource;
    void setReelSpeed (float) {}                    // kept for compatibility (angle drives the reels now)
    void kick() {}                                  // stutter hitch now comes through reelPhaseSource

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

        // ===== COMPACT CASSETTE (see-through shell: the reels show all the way around) =====
        auto shell = scr.reduced (scr.getWidth() * 0.025f, scr.getHeight() * 0.04f);
        const float x0 = shell.getX(), y0 = shell.getY(), W = shell.getWidth(), Hh = shell.getHeight();
        auto px = [&] (float fx) { return x0 + fx * W; };
        auto py = [&] (float fy) { return y0 + fy * Hh; };

        // shell: a soft outer edge + a bold inner outline, with the top label-strip line
        g.setColour (ph.withAlpha (0.4f));
        g.drawRoundedRectangle (shell, 13.0f, 1.3f);
        auto inner = shell.reduced (W * 0.025f, Hh * 0.045f);
        g.setColour (ph.withAlpha (0.8f));
        g.drawRoundedRectangle (inner, 9.0f, 1.6f);
        g.drawLine (inner.getX(), py (0.135f), inner.getRight(), py (0.135f), 1.4f);   // top label strip

        // SIDECHAIN meter — pump light in the top label strip
        {
            auto mr = juce::Rectangle<float> (px (0.26f), py (0.055f), W * 0.48f, 4.5f);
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

        // two LARGE reels, drawn as full circles (see-through shell) and nearly touching
        const float rR  = juce::jmin (W * 0.30f, Hh * 0.335f);
        const float cxm = inner.getCentreX();
        const float cy  = py (0.50f);
        const float lx  = cxm - rR * 0.95f;
        const float rx  = cxm + rR * 0.95f;

        // bottom chamber behind the reels: ledge + angled walls, exposed tape dipping centre
        g.setColour (ph.withAlpha (0.75f));
        g.drawLine (px (0.17f), py (0.70f), px (0.83f), py (0.70f), 1.5f);   // ledge under the reels
        g.drawLine (px (0.17f), py (0.70f), px (0.09f), py (0.92f), 1.5f);   // left wall
        g.drawLine (px (0.83f), py (0.70f), px (0.91f), py (0.92f), 1.5f);   // right wall
        {
            juce::Path tp;
            tp.startNewSubPath (px (0.09f), py (0.92f));
            tp.lineTo (px (0.40f), py (0.92f));
            tp.quadraticTo (px (0.50f), py (0.965f), px (0.60f), py (0.92f));   // exposed tape dip
            tp.lineTo (px (0.91f), py (0.92f));
            g.strokePath (tp, juce::PathStrokeType (1.5f));
        }

        drawReel (g, lx, cy, rR, phase,  ph);
        drawReel (g, rx, cy, rR, phaseR, ph);

        // capstan/pinch holes (small row) + drive-spindle holes (larger, bottom corners)
        g.setColour (ph.withAlpha (0.8f));
        const float sh = juce::jmax (2.0f, W * 0.011f);
        for (float fx : { 0.38f, 0.46f, 0.54f, 0.62f })
            g.drawEllipse (px (fx) - sh, py (0.805f) - sh, sh * 2.0f, sh * 2.0f, 1.1f);
        const float bh = juce::jmax (4.0f, W * 0.027f);
        for (float fx : { 0.13f, 0.87f })
        {
            g.drawEllipse (px (fx) - bh, py (0.845f) - bh, bh * 2.0f, bh * 2.0f, 1.4f);
            g.drawEllipse (px (fx) - bh * 0.42f, py (0.845f) - bh * 0.42f, bh * 0.84f, bh * 0.84f, 1.0f);
        }
    }

private:
    // compact-cassette reel: full flange rim, 3 curved spoke windows, a toothed
    // drive hub (cog) and the centre hole.  Spins with 'ang' (unchanged motion).
    void drawReel (juce::Graphics& g, float cx, float cy, float r, float ang,
                   juce::Colour col)
    {
        const float twoPi = juce::MathConstants<float>::twoPi;

        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f, 1.7f);                 // flange rim (full circle)

        // 3 curved window cut-outs, 120 deg apart, rotating with the reel
        const float ro = r * 0.82f, ri = r * 0.42f, span = 0.95f;
        g.setColour (col.withAlpha (0.92f));
        for (int k = 0; k < 3; ++k)
        {
            const float a0 = ang + (float) k * twoPi / 3.0f - span * 0.5f;
            const float a1 = a0 + span;
            juce::Path w;
            w.addCentredArc (cx, cy, ro, ro, 0.0f, a0, a1, true);
            w.addCentredArc (cx, cy, ri, ri, 0.0f, a1, a0, false);
            w.closeSubPath();
            g.strokePath (w, juce::PathStrokeType (1.4f));
        }

        // toothed drive hub (cog) + centre hole
        drawGear (g, cx, cy, r * 0.30f, r * 0.21f, 9, ang, col);
        const float hole = r * 0.11f;
        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - hole, cy - hole, hole * 2.0f, hole * 2.0f, 1.2f);
    }

    // a gear/cog outline: a polygon alternating tooth-tip (rOut) and valley (rIn)
    void drawGear (juce::Graphics& g, float cx, float cy, float rOut, float rIn,
                   int teeth, float ang, juce::Colour col)
    {
        const float twoPi = juce::MathConstants<float>::twoPi;
        const int steps = teeth * 2;
        juce::Path gear;
        for (int i = 0; i <= steps; ++i)
        {
            const float a  = ang + (float) i / (float) steps * twoPi;
            const float rr = (i % 2 == 0) ? rOut : rIn;
            const juce::Point<float> p { cx + std::cos (a) * rr, cy + std::sin (a) * rr };
            if (i == 0) gear.startNewSubPath (p); else gear.lineTo (p);
        }
        gear.closeSubPath();
        g.setColour (col.withAlpha (0.92f));
        g.strokePath (gear, juce::PathStrokeType (1.3f));
    }

    void onFrame()
    {
        // the reels simply display the DSP's accumulated tape angle, sampled at the display
        // refresh. No integration here - the angle already encodes the real motion, so the
        // reels can never drift out of step with what's heard.
        if (reelPhaseSource)
        {
            const float a = reelPhaseSource();
            phase  = a;
            phaseR = a;        // both reels share the tape angle (move together through stutter/stop)
        }
        repaint();
    }

    juce::VBlankAttachment vblank;   // display-synced repaint clock
    float phase { 0.0f };
    float phaseR { 0.0f };     // right-reel angle
    bool  running { false };
    float scLevel { 0.0f };    // sidechain meter (0..1), drawn on the OLED above the reels
    float dragStartY { 0.0f }; // cassette varispeed drag anchor
    bool  fxActive { false };  // purple tint when any tape effect is engaged

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeDisplay)
};
