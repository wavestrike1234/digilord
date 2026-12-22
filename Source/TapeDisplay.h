#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DigilordLookAndFeel.h"
#include <cmath>

//==============================================================================
// OLED line-drawing of the DIGILORD compact cassette: a screwed see-through
// shell, two large reels with rounded-corner window cut-outs and nub-spline
// drive hubs, and the tape threaded off the OUTER edge of each reel down to the
// outer side of a guide roller, across the head with a slight upward bow.
// Geometry ported 1:1 from the approved reference drawing (v6).  The reels spin
// on the DSP tape angle; the tape, guides, head and screws are static.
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

        // bezel + screen
        g.setColour (juce::Colour (0xff101113));
        g.fillRoundedRectangle (b, 6.0f);
        g.setColour ((lcdMode ? lcdOn : dl::phos).withAlpha (0.35f));
        g.drawRoundedRectangle (b.reduced (1.2f), 6.0f, 1.2f);
        auto scr = b.reduced (5.0f);
        g.setColour (lcdMode ? juce::Colour (0xff0a0f16) : dl::oledBg);   // blue-black LCD glass
        g.fillRoundedRectangle (scr, 4.0f);

        const juce::Colour ph = fxActive ? juce::Colour (0xffb266ff) : dl::phos;   // purple when an effect is active

        if (! lcdMode) { drawContents (g, scr, ph); return; }

        // ---- CHEAP LCD LOOK: render the (unchanged) cassette art onto a fine dot grid, threshold to a
        //      2-colour blue palette, and blit it back as pixels. The drawing/geometry is identical -
        //      only the "screen look" wraps around it. Source is supersampled so the dots carry real
        //      detail even when the grid is finer than the on-screen pixels (Retina / big windows). ----
        const float scrW = scr.getWidth(), scrH = scr.getHeight();
        const int lw = juce::jmax (16, lcdDotsW);                          // horizontal dots
        const int lh = juce::jmax (8, juce::roundToInt (lw * scrH / scrW));
        const int hiW = juce::jlimit ((int) scrW, 640, lw * 2);           // supersampled render width
        const int hiH = juce::jmax (8, juce::roundToInt (hiW * scrH / scrW));

        juce::Image hi (juce::Image::ARGB, hiW, hiH, true);
        { juce::Graphics ig (hi);
          ig.addTransform (juce::AffineTransform::translation (-scr.getX(), -scr.getY())
                               .scaled (hiW / scrW, hiH / scrH));
          drawContents (ig, scr, juce::Colours::white); }                 // white = pure coverage/alpha

        const juce::Colour onCol = fxActive ? juce::Colour (0xffcaa6ff) : lcdOn;
        juce::Image lo (juce::Image::ARGB, lw, lh, true);
        {
            juce::Image::BitmapData hb (hi, juce::Image::BitmapData::readOnly);
            std::vector<juce::uint8> cell ((size_t) lw * lh, 0);
            for (int y = 0; y < hiH; ++y)                                  // MAX-pool each dot cell so thin
                for (int x = 0; x < hiW; ++x)                              // lines survive the downsample
                {
                    const juce::uint8 a = hb.getPixelColour (x, y).getAlpha();
                    if (! a) continue;
                    auto& c = cell[(size_t) (y * lh / hiH) * lw + (x * lw / hiW)];
                    if (a > c) c = a;
                }
            juce::Image::BitmapData lb (lo, juce::Image::BitmapData::writeOnly);
            for (int ly = 0; ly < lh; ++ly)
                for (int lx = 0; lx < lw; ++lx)
                    lb.setPixelColour (lx, ly, cell[(size_t) ly * lw + lx] >= lcdThresh
                                               ? onCol : juce::Colours::transparentBlack);
        }
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        g.drawImage (lo, scr, juce::RectanglePlacement::stretchToFit);
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);

        // a whisper of a cell grid, and only when the dots are chunky enough to warrant it (a heavy grid
        // is what makes a fine display read as a string of christmas lights)
        const float dotPx = scrW / lw;
        if (dotPx >= 3.0f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.10f));
            for (int i = 1; i < lw; ++i) { const float x = scr.getX() + i * scrW / lw; g.drawLine (x, scr.getY(), x, scr.getBottom(), 0.5f); }
            for (int i = 1; i < lh; ++i) { const float y = scr.getY() + i * scrH / lh; g.drawLine (scr.getX(), y, scr.getRight(), y, 0.5f); }
        }
    }

    // the cassette line-art, drawn into any Graphics at any screen rect (shared by the OLED and LCD paths)
    void drawContents (juce::Graphics& g, juce::Rectangle<float> scr, juce::Colour ph)
    {
        const float twoPi  = juce::MathConstants<float>::twoPi;
        const float halfPi = juce::MathConstants<float>::halfPi;
        const float phase = this->phase, phaseR = this->phaseR;

        // ===== COMPACT CASSETTE (fractions relative to the shell, aspect ~1.72) =====
        auto shell = scr.reduced (scr.getWidth() * 0.02f, scr.getHeight() * 0.03f);
        const float x0 = shell.getX(), y0 = shell.getY(), W = shell.getWidth(), Hh = shell.getHeight();
        auto px = [&] (float fx) { return x0 + fx * W; };
        auto py = [&] (float fy) { return y0 + fy * Hh; };

        // shell: soft outer edge + bold inner outline + top label-strip line
        g.setColour (ph.withAlpha (0.4f));
        g.drawRoundedRectangle (shell, 13.0f, 1.3f);
        auto inner = shell.reduced (W * 0.022f, Hh * 0.04f);
        g.setColour (ph.withAlpha (0.8f));
        g.drawRoundedRectangle (inner, 9.0f, 1.6f);
        g.drawLine (inner.getX(), py (0.14f), inner.getRight(), py (0.14f), 1.4f);   // top label strip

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

        // ----- geometry (ported from the approved v6 drawing) -----
        const float R   = juce::jmin (0.195f * W, 0.336f * Hh);          // reel radius
        const float cxL = px (0.277f), cxR = px (0.723f), cy = py (0.42f);
        const float rg  = 0.036f * W;                                    // guide roller radius
        const juce::Point<float> gL { px (0.085f), py (0.86f) };
        const juce::Point<float> gR { px (0.915f), py (0.86f) };

        // bottom molded cover (trapezoid)
        g.setColour (ph.withAlpha (0.6f));
        {
            juce::Path cov;
            cov.startNewSubPath (px (0.13f), py (0.70f));
            cov.lineTo (px (0.87f), py (0.70f));
            cov.lineTo (px (0.95f), py (0.95f));
            cov.lineTo (px (0.05f), py (0.95f));
            cov.closeSubPath();
            g.strokePath (cov, juce::PathStrokeType (1.2f));
        }

        // ----- tape: slopes off the OUTER side of each reel down to the OUTER side of
        //       each guide (external tangent), hugs the guide, runs across with an
        //       upward bow over the head. Drawn BEFORE the reels so it tucks behind. -----
        const float tg = rg + 0.005f * W;                               // tape rides just outside the guide
        juce::Point<float> prL, pgL, prR, pgR;
        extTan ({ cxL, cy }, R, gL, tg,  1.0f, prL, pgL);               // reel-left  -> guide-left
        extTan ({ cxR, cy }, R, gR, tg, -1.0f, prR, pgR);              // reel-right -> guide-right
        const juce::Point<float> bL { gL.x, gL.y + tg }, bR { gR.x, gR.y + tg };   // guide bottoms
        float aPgL = std::atan2 (pgL.y - gL.y, pgL.x - gL.x);          // where the slope meets the left guide
        float aPgR = std::atan2 (pgR.y - gR.y, pgR.x - gR.x);
        while (aPgL < halfPi) aPgL += twoPi;                           // left arc runs down to the bottom
        while (aPgR > halfPi) aPgR -= twoPi;                           // right arc runs up from the bottom
        {
            juce::Path tape;
            tape.startNewSubPath (prL);
            tape.lineTo (pgL);
            arcTo (tape, gL, tg, aPgL, halfPi);                        // hug left guide: left -> bottom
            tape.quadraticTo (px (0.5f), bL.y - 0.06f * Hh, bR.x, bR.y);   // across: slight UPWARD bow over head
            arcTo (tape, gR, tg, halfPi, aPgR);                        // hug right guide: bottom -> right
            tape.lineTo (prR);
            g.setColour (ph.withAlpha (0.95f));
            g.strokePath (tape, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // reels (spin on the DSP angle)
        drawReel (g, cxL, cy, R, phase,  ph);
        drawReel (g, cxR, cy, R, phaseR, ph);

        // guide rollers (small, with hub)
        g.setColour (ph.withAlpha (0.85f));
        for (auto gp : { gL, gR })
        {
            g.drawEllipse (gp.x - rg, gp.y - rg, rg * 2.0f, rg * 2.0f, 1.4f);
            const float gh = rg * 0.33f;
            g.drawEllipse (gp.x - gh, gp.y - gh, gh * 2.0f, gh * 2.0f, 1.0f);
        }

        // head opening (centre notch) — the tape rides on top of it
        g.setColour (ph.withAlpha (0.85f));
        g.drawRoundedRectangle (px (0.45f), py (0.905f), 0.10f * W, py (0.95f) - py (0.905f), 2.5f, 1.4f);

        // capstan holes: two rows, two holes each (inner pair higher, outer pair lower)
        const float ch = 0.016f * W;
        for (auto fp : { juce::Point<float> { 0.36f, 0.82f }, { 0.64f, 0.82f },
                         { 0.25f, 0.87f }, { 0.75f, 0.87f } })
            g.drawEllipse (px (fp.x) - ch, py (fp.y) - ch, ch * 2.0f, ch * 2.0f, 1.1f);

        // case screws: four corners + centre-bottom
        const float sr = 0.014f * W, si = 0.005f * W;
        for (auto fp : { juce::Point<float> { 0.04f, 0.09f }, { 0.96f, 0.09f },
                         { 0.04f, 0.91f }, { 0.96f, 0.91f }, { 0.50f, 0.74f } })
        {
            g.drawEllipse (px (fp.x) - sr, py (fp.y) - sr, sr * 2.0f, sr * 2.0f, 1.3f);
            g.drawEllipse (px (fp.x) - si, py (fp.y) - si, si * 2.0f, si * 2.0f, 0.9f);
        }
    }

private:
    // append an arc (centre c, radius r, a0->a1) to a path that already has a current point
    static void arcTo (juce::Path& p, juce::Point<float> c, float r, float a0, float a1)
    {
        const int N = juce::jmax (2, (int) (std::abs (a1 - a0) / 0.12f) + 1);
        for (int i = 0; i <= N; ++i)
        {
            const float a = a0 + (a1 - a0) * (float) i / (float) N;
            p.lineTo (c.x + r * std::cos (a), c.y + r * std::sin (a));
        }
    }

    // external tangent between two circles; fills the tangent points on each (p1 on c1, p2 on c2)
    static void extTan (juce::Point<float> c1, float r1, juce::Point<float> c2, float r2,
                        float side, juce::Point<float>& p1, juce::Point<float>& p2)
    {
        const float dx = c2.x - c1.x, dy = c2.y - c1.y, L = std::sqrt (dx * dx + dy * dy);
        const float dhx = dx / L, dhy = dy / L;
        const float th = std::acos (juce::jlimit (-1.0f, 1.0f, (r1 - r2) / L)) * side;
        const float ux = dhx * std::cos (th) - dhy * std::sin (th);
        const float uy = dhx * std::sin (th) + dhy * std::cos (th);
        p1 = { c1.x + r1 * ux, c1.y + r1 * uy };
        p2 = { c2.x + r2 * ux, c2.y + r2 * uy };
    }

    // one rounded-corner annular-sector window (outer ~0.88R, inner ~0.52R), centred on angle ac
    static void buildWindow (juce::Path& p, float cx, float cy, float r, float ac)
    {
        const float WO = 0.88f, WI = 0.52f, WH = 0.42f, WRC = r * 0.05f;   // corner radius
        const float ro = WO * r, ri = WI * r, a0 = ac - WH, a1 = ac + WH, dao = WRC / ro, dai = WRC / ri;
        auto P = [&] (float rr, float a) { return juce::Point<float> { cx + rr * std::cos (a), cy + rr * std::sin (a) }; };
        p.startNewSubPath (P (ro, a0 + dao));
        arcTo (p, { cx, cy }, ro, a0 + dao, a1 - dao);                 // outer arc
        p.quadraticTo (P (ro, a1), P (ro - WRC, a1));                  // outer -> side corner
        p.lineTo (P (ri + WRC, a1));                                   // radial side
        p.quadraticTo (P (ri, a1), P (ri, a1 - dai));                 // side -> inner corner
        arcTo (p, { cx, cy }, ri, a1 - dai, a0 + dai);                // inner arc (back)
        p.quadraticTo (P (ri, a0), P (ri + WRC, a0));                 // inner -> side corner
        p.lineTo (P (ro - WRC, a0));                                   // radial side
        p.quadraticTo (P (ro, a0), P (ro, a0 + dao));                // side -> outer corner
        p.closeSubPath();
    }

    // compact-cassette reel: flange rim, 3 rounded-corner windows and a nub-spline
    // drive hub.  Windows and hub rotate with 'ang'; the concentric rings are static.
    void drawReel (juce::Graphics& g, float cx, float cy, float r, float ang, juce::Colour col)
    {
        const float twoPi  = juce::MathConstants<float>::twoPi;
        const float halfPi = juce::MathConstants<float>::halfPi;

        g.setColour (col.withAlpha (0.95f));
        g.drawEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f, 1.7f);                      // flange rim
        g.setColour (col.withAlpha (0.55f));
        g.drawEllipse (cx - r * 0.92f, cy - r * 0.92f, r * 0.92f * 2.0f, r * 0.92f * 2.0f, 1.0f);

        // 3 rounded-corner windows, 120 deg apart, one pointing down at ang=0
        g.setColour (col.withAlpha (0.92f));
        for (int k = 0; k < 3; ++k)
        {
            juce::Path w;
            buildWindow (w, cx, cy, r, ang + halfPi + (float) k * twoPi / 3.0f);
            g.strokePath (w, juce::PathStrokeType (1.4f));
        }

        // hub: outer ring (static), nub spline (rotates), centre hole (static)
        g.setColour (col.withAlpha (0.9f));
        g.drawEllipse (cx - 0.30f * r, cy - 0.30f * r, 0.60f * r, 0.60f * r, 1.3f);
        juce::Path hub;
        for (int i = 0; i <= 240; ++i)
        {
            const float th = (float) i / 240.0f * twoPi;                               // local angle
            const float t  = 0.5f + 0.5f * std::tanh (2.6f * std::cos (6.0f * th));    // 6 smooth nubs (local frame)
            const float rr = (0.14f + 0.10f * t) * r;
            const float a  = ang + th;                                                 // spin the whole cog with the reel
            const juce::Point<float> p { cx + rr * std::cos (a), cy + rr * std::sin (a) };
            if (i == 0) hub.startNewSubPath (p); else hub.lineTo (p);
        }
        hub.closeSubPath();
        g.strokePath (hub, juce::PathStrokeType (1.3f));
        g.drawEllipse (cx - 0.07f * r, cy - 0.07f * r, 0.14f * r, 0.14f * r, 1.2f);    // centre hole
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

    // ---- cheap dot-matrix LCD look (wraps the unchanged cassette drawing) ----
    bool         lcdMode   { true };          // false = the old smooth OLED path
    int          lcdDotsW  { 256 };           // horizontal dot resolution (fine; Tonverk is 128 wide)
    juce::uint8  lcdThresh { 58 };            // alpha cutoff for a lit dot
    juce::Colour lcdOn     { 0xffc8e8ff };    // pale cyan lit pixel

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeDisplay)
};
