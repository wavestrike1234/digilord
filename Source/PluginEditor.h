#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#if DL_USE_OPENGL
 #include <juce_opengl/juce_opengl.h>
#endif
#include "PluginProcessor.h"
#include "DigilordLookAndFeel.h"
#include "DigilordParams.h"
#include "TapeDisplay.h"
#include "ScratchDisplay.h"
#include "LedSelector.h"
#include "SampleSlots.h"
#include "SamplerPad.h"
#include "ArpPatternLeds.h"
#include "LedToggle.h"
#include <vector>
#include <set>
#include <memory>
#include <map>
#include <functional>

//==============================================================================
// RollPlayhead: a transparent overlay that draws ONLY the piano-roll playhead,
// on top of the roll grid, animated by the display vblank (juce::VBlankAttachment)
// rather than the editor's paint() + Timer. It passes all mouse events through to
// the grid beneath, and repaints only the moving column, so the playhead stays a
// solid continuous bar and moves smoothly without redrawing the whole editor.
//==============================================================================
class RollPlayhead : public juce::Component
{
public:
    // x = cursor column's LEFT edge (continuous, design coords); on=false => hidden
    struct Info { juce::Rectangle<int> notes; float x = 0.0f; float sw = 0.0f; bool on = false; };

    RollPlayhead()
    {
        setInterceptsMouseClicks (false, false);   // clicks fall through to the grid
        vblank = juce::VBlankAttachment (this, [this] { tick(); });
    }

    std::function<Info()> query;   // the editor supplies the current note area + continuous cursor x

    void paint (juce::Graphics& g) override
    {
        if (! query) return;
        const auto in = query();
        if (! in.on || in.notes.isEmpty() || in.sw <= 0.0f) return;
        // a translucent column highlight, exactly like the drum grid's playhead (no bright
        // centre line / "laser beam"); positioned at the CONTINUOUS x so it glides smoothly
        auto col = juce::Rectangle<float> (in.x, (float) in.notes.getY(), in.sw, (float) in.notes.getHeight());
        g.setColour (dl::orange.withAlpha (0.22f));
        g.fillRect (col.getIntersection (in.notes.toFloat()));
    }

    void tick()
    {
        if (! query) return;
        const auto in = query();
        // repaint the band spanning the old and new column positions (plus a little margin),
        // so the sliding highlight is erased behind it and redrawn ahead of it each frame
        const float x0 = on ? lastX : in.x, x1 = in.on ? in.x : lastX;
        const bool changed = (in.on != on) || (std::abs (in.x - lastX) > 0.25f) || (in.notes != lastNotes);
        if (changed && (in.on || on))
        {
            const int lo = (int) std::floor (juce::jmin (x0, x1)) - 2;
            const int hi = (int) std::ceil  (juce::jmax (x0, x1) + in.sw) + 2;
            auto nb = in.notes.isEmpty() ? lastNotes : in.notes;
            repaint (lo, nb.getY(), hi - lo, nb.getHeight());
        }
        on = in.on; lastX = in.x; lastNotes = in.notes;
    }

private:
    juce::VBlankAttachment vblank;
    juce::Rectangle<int> lastNotes;
    float lastX = 0.0f;
    bool  on = false;
};

//==============================================================================
// Data-driven editor. Every Max-device control (DigilordParams.h) gets a widget.
// The PIANO ROLL voice selector chooses the active synth; the left VOICE panel
// swaps to show only that synth's controls. Drums, mixer, FX and the global
// strip are always visible.
//==============================================================================
class DigilordAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     public  juce::FileDragAndDropTarget,
                                     private juce::Timer,
                                     private juce::ChangeListener
{
public:
    explicit DigilordAudioProcessorEditor (DigilordAudioProcessor&);

    // SMP page accepts a dragged audio file onto the waveform/grid area
    bool isInterestedInFileDrag (const juce::StringArray& fs) override;
    void filesDropped (const juce::StringArray& fs, int x, int y) override;
    ~DigilordAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp   (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    juce::Rectangle<int> gridHandleRect() const;     // draggable step-length handle (grid upper-right)
    juce::Rectangle<int> rollNotesRect() const;      // piano-roll note area (right of the keyboard keys)
    juce::Rectangle<int> rollHandleRect() const;     // piano-roll length handle
    int rollPageOffset() const;                      // 0 or 32 for PAGE 1 / 2
    int viewedVoiceLen() const;                      // active voice STEPS length (1..64)
    void setViewedVoiceLen (juce::Point<int> p);     // set active voice STEPS from a handle x
    bool draggingLen = false;
    bool paintingGrid = false;    // drag-to-paint drum triggers
    int  paintValue = 0;
    bool smpBrushing = false;     // drag-to-paint the selected slice on the SMP grid
    int  smpBrushRow = 0;         // which slice row the brush paints into
    int  smpBrushVal = 0;         // value being painted across the stroke
    bool genOnceDownPrev = false; // momentary GENERATE "1" edge latch
    bool draggingRollLen = false; // piano-roll length handle drag
    bool paintingRoll = false;    // drag-to-paint piano-roll notes
    int  rollPaintPitch = -1;     // pitch (or -1) being painted across the roll
    int  rollDragOnset = -1;      // step index of the note being length-dragged (-1 = none)
    int  rollAccentCand = -1;     // BASS onset clicked; accent on click-release unless a drag lengthens it
    // ---- piano-roll edit tool (PENCIL draw vs ARROW select) + selection ----
    // small toggle that draws a pencil icon (ON = pencil/draw mode, OFF = arrow/select mode)
    struct PencilButton : juce::Button
    {
        PencilButton() : juce::Button ("pencil") {}
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            if (dl::skin == dl::Classic)
            {
                const bool on = getToggleState() || down;
                auto r = getLocalBounds().toFloat().reduced (0.5f);
                g.setColour (on ? juce::Colours::black : juce::Colours::white); g.fillRect (r);
                g.setColour (juce::Colours::black); g.drawRect (r, 1.0f);
                // outline pencil: body + tapered tip (lower-left) + eraser ferrule (upper-right)
                const float cx = r.getCentreX(), cy = r.getCentreY();
                const float m  = juce::jmin (r.getWidth(), r.getHeight());
                const float len = m * 0.42f, hw = m * 0.145f, tipLen = m * 0.22f;
                const float s = 0.70710678f;
                auto P = [&] (float along, float across) {
                    return juce::Point<float> (cx + s * along + s * across, cy - s * along + s * across); };  // axis up-right
                const float lw = juce::jmax (1.6f, m * 0.085f);
                g.setColour (on ? juce::Colours::white : juce::Colours::black);
                auto A = P (len, hw),  B = P (len, -hw);                      // eraser-end corners
                auto E = P (-len + tipLen, hw), F = P (-len + tipLen, -hw);   // collar corners
                auto TIP = P (-len, 0.0f);
                juce::Path pencil;
                pencil.startNewSubPath (A); pencil.lineTo (B); pencil.lineTo (F);
                pencil.lineTo (TIP); pencil.lineTo (E); pencil.closeSubPath();
                g.strokePath (pencil, juce::PathStrokeType (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.drawLine ({ E, F }, lw);                                    // wood/graphite collar
                g.drawLine ({ P (len - m * 0.17f, hw), P (len - m * 0.17f, -hw) }, lw);   // eraser ferrule band
                return;
            }
            // pre-rendered keycap filmstrip (yellow pencil glyph)
            if (auto img = DigilordLookAndFeel::stripFor ("pencil"); img.isValid())
            {
                const int fw = img.getWidth(), fh = img.getHeight() / 6;
                const bool lit = getToggleState() || down;
                const int frame = (lit ? 2 : 1) + 3 * (down ? 1 : 0);
                auto db = getLocalBounds().toFloat();
                const float fa = (float) fw / (float) fh;
                float tw = db.getWidth(), th = tw / fa;
                if (th > db.getHeight()) { th = db.getHeight(); tw = th * fa; }
                const float tx = db.getX() + (db.getWidth() - tw) * 0.5f;
                const float ty = db.getY() + (db.getHeight() - th) * 0.5f;
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (img, tx, ty, tw, th, 0, frame * fh, fw, fh, false);
                return;
            }
            // black backlit (matches the LookAndFeel backlit style): white pencil, dim idle / bright on
            auto r = getLocalBounds().toFloat().reduced (1.5f);
            const float rad = juce::jmin (12.0f, r.getHeight() * 0.26f);
            const bool on = getToggleState() || down;
            const juce::Colour hue (0xffeef1f5);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillRoundedRectangle (r.translated (0.0f, 1.2f), rad);
            g.setColour (juce::Colour (0xff0a0b0d));                              // flat matte black face
            g.fillRoundedRectangle (r, rad);
            if (on)
            {
                g.setColour (hue.withAlpha (0.35f)); g.drawRoundedRectangle (r.expanded (0.8f), rad + 0.8f, 1.4f);
                g.setColour (hue); g.drawRoundedRectangle (r, rad, 1.5f);
            }
            else { g.setColour (juce::Colour (0xff2b2d33)); g.drawRoundedRectangle (r, rad, 1.0f); }
            auto b = r.reduced (r.getWidth() * 0.24f, r.getHeight() * 0.24f);
            const juce::Colour ink = hue.withAlpha (on ? 1.0f : 0.34f);
            juce::Point<float> lo (b.getX(), b.getBottom()), hi (b.getRight(), b.getY());
            const float along = 0.78f;
            juce::Point<float> neck (lo.x + (hi.x - lo.x) * along, lo.y + (hi.y - lo.y) * along);
            g.setColour (ink);
            g.drawLine ({ lo, neck }, juce::jmax (2.0f, b.getWidth() * 0.26f));
            juce::Path tip; tip.addTriangle (neck.x - b.getWidth() * 0.12f, neck.y + b.getHeight() * 0.12f,
                                             neck.x + b.getWidth() * 0.12f, neck.y - b.getHeight() * 0.12f, hi.x, hi.y);
            g.fillPath (tip);
            if (over) { g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRoundedRectangle (r, rad); }
        }
    };
    PencilButton pencilBtn;       // to the right of INST SEL: toggles pencil(draw)/arrow(select)
    bool rollPencil = true;       // true = pencil (draw notes), false = arrow (marquee select)
    std::set<int> rollSel;        // selected note onset indices on the current voice (drawn purple)
    bool rollMarquee = false;     // currently dragging a selection box
    juce::Point<int> rollMarqA, rollMarqB;   // marquee corners (design coords)
    void moveSelectedNotes (int dStep, int dPitch);   // arrow-key nudge
    void deleteSelectedNotes();
    // ---- SMP / BREAK slicer page ----
    // SMP (break slicer) page shows whenever the SMP lane is selected - including while a CUSTOM kit
    // is loaded. Only the custom-kit drop-in EDIT screen (and the sample manager) take precedence.
    bool onSmpPage() const { return activeDrum == 8 && ! sampleMode && ! (customKit && customKitEdit); }
    // piano-roll M/S target the currently-viewed voice's instrument mute/solo
    juce::String rollVoiceMute() const
    { static const char* ids[5] = { "chords_mute","bass_mute","melody_mute","melody_2_mute","sample_mute" };
      return ids[juce::jlimit (0, 4, activeVoice)]; }
    juce::String rollVoiceSolo() const
    { static const char* ids[5] = { "chords_solo","bass_solo","melody_solo","melody_2_solo","sample_solo" };
      return ids[juce::jlimit (0, 4, activeVoice)]; }
    // viewed voice -> its mixer channel index (chords 10, bass 8, melody 11, mel2 12, sample 13)
    int  voiceMixIdx() const { static const int m[5] = { 10, 8, 11, 12, 13 }; return m[juce::jlimit (0, 4, activeVoice)]; }
    int  ctlIndex (const juce::String& id) const;       // ctl index for a param id, -1 if none
    void setChanMute (int ch, bool on, bool dry);      // mute a mixer channel: dry=true keeps the FX sends (purple)
    void refreshMuteColours();                         // red (full) vs purple (dry) on every M button
    bool drumsDryIntent { false };                     // next drums-group mute should be a DRY (purple) mute
    bool rollDryIntent  { false };                     // next piano-roll (synth voice) mute should be a DRY (purple) mute
    std::unique_ptr<juce::ParameterAttachment> drumsMuteCascade;
    juce::Rectangle<int> smpPadsArea() const;        // the 16 audition pads strip
    juce::Rectangle<int> smpMainArea() const;        // waveform area (EDIT mode)
    juce::Rectangle<int> smpGridArea() const;        // full-height step grid (GRID mode, no pads)
    juce::Rectangle<int> smpPadRect (int i) const;   // pad i (0..15), 2 rows x 8
    int smpPadAt (juce::Point<int> p) const;         // audition pad under p, or -1
    int smpStepAt (juce::Point<int> p) const;        // step cell under p (GRID mode), or -1
    void drawSmpPage (juce::Graphics& g);            // paints the SMP page in rGrid
    std::unique_ptr<juce::FileChooser> smpChooser;   // click-to-load the SMP sample

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void loadCustomKit();

#if DL_USE_OPENGL
    juce::OpenGLContext openGLContext;   // GPU-accelerated 2D rendering (fixes Retina UI lag)
#endif
    RollPlayhead rollPlayhead;           // vblank-animated piano-roll cursor overlay

    // fixed design size; the whole UI scales to the window via an affine transform
    static constexpr int kDesignW = 1600, kDesignH = 1236;
    juce::ComponentBoundsConstrainer sizeConstrainer;
    std::unique_ptr<juce::ResizableCornerComponent> resizer;

    struct Ctl
    {
        int  def = -1;            // index into dlp::PARAMS
        bool isButton = false;
        bool showLabel = true;
        juce::Slider slider;
        juce::TextButton button;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sa;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> ba;
    };

    void buildControls();
    void updateVisibility();
    // place a knob with its label hugging it (label + knob + value box centred as one group)
    void placeKnob (Ctl& c, juce::Rectangle<int> cell, int maxSz = 36, int boxW = 48,
                    const char* label = nullptr, int forcedLabH = -1);

    // layout helpers
    void panelBox (juce::Graphics&, juce::Rectangle<int>, const juce::String&, int tabW = 0, int leftOpen = 0);
    void layoutGroup (const std::vector<int>& idx, juce::Rectangle<int> area, int cols);
    std::vector<int> group (const char* section, const char* grp = nullptr) const;
    juce::Rectangle<int> cellRect (int row, int col) const;
    std::atomic<int>* rowData (int row) const;
    std::atomic<int>* editRowData (int row) const;   // click target: custom-kit layer when engaged, else drum grid
    // paint() draws in DESIGN space (scaled by getWidth()/kDesignW), but repaint() takes
    // LOCAL pixel coords. Repainting a design-space rect marks the wrong region dirty, so
    // only a sliver of a grid/cursor actually redraws. This converts design -> pixels first.
    void repaintDesign (juce::Rectangle<int> designRect);

    DigilordAudioProcessor& proc;
    DigilordLookAndFeel lnf;
    juce::TextButton skinBtn;                   // top-bar skin selector (MODERN / CLASSIC)
    float capScale = 1.0f;                      // temporary knob-caption size multiplier (set around a panel's layout)

    juce::OwnedArray<Ctl> ctls;                 // parallel to dlp::PARAMS

    juce::Slider xfader;
    juce::TextButton breakdownClearBtn { "CLEAR" };   // BREAKDOWN: wipe the 4 saved scenes (under XFADE)
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xfadeAttach;
    std::unique_ptr<juce::ParameterAttachment> xfadeMorphAttach;   // XFADE crossfader -> morph between scenes

    juce::OwnedArray<juce::TextButton> voiceSel;   // CHORDS / BASS / MELODY / MEL 2 (legacy, hidden)
    juce::Slider voiceKnob;                         // rotary encoder: selects the active piano-roll voice
    juce::Label  voiceKnobCap;                       // "VOICE" caption over the encoder
    juce::OwnedArray<juce::TextButton> drumSel;     // KICK / RIM / ... / COWB
    juce::TextButton runButton { "RUN" };
    juce::TextButton snareRollBtn { "ROLL" };       // momentary (hold): 32nd-triplet galloping snare roll
    juce::TextButton mutesOffBtn { "MUTES OFF" };   // momentary: clears every mixer MUTE (flashes red)
    juce::TextButton solosOffBtn { "SOLOS OFF" };   // momentary: clears every mixer SOLO (flashes blue)
    juce::TextButton revOffBtn { "REV OFF" };       // momentary: zeroes every mixer REVERB send
    juce::TextButton delOffBtn { "DLY OFF" };       // momentary: zeroes every mixer DELAY send
    // clipping container for the TAPE / SCRATCH slot: its children are clipped to its bounds, so the
    // sliding tape & scratch content never spills onto the MIXER (left) or SIDECHAIN/BREAKDOWN (right).
    struct PaintProxy : juce::Component { std::function<void(juce::Graphics&)> onPaint;
        void paint (juce::Graphics& g) override { if (onPaint) onPaint (g); } };
    PaintProxy tapeSlot;
    TapeDisplay tapeDisplay;
    ScratchDisplay scratchDisplay;
    juce::TextButton scratchAutoGateBtn    { "AUTO GATE" };    // latching: crossfader gate-database chop
    juce::TextButton scratchAutoScratchBtn { "AUTO SCRATCH" }; // latching: record LFO scratch
    juce::TextButton scratchSmplrBtn       { "SMPLR" };        // latching: deck plays the SAMPLE instrument's buffer
    juce::TextButton scratchCueBtn[4]      { juce::TextButton ("1"), juce::TextButton ("2"), juce::TextButton ("3"), juce::TextButton ("4") };   // hot cues
    juce::Rectangle<int> rScrXfRow;                       // crossfader strip (A..B labels + ticks drawn in paint)
    juce::TextButton scratchToggle { "DJ" };             // slides TAPE out / SCRATCH in
    // crossfader look: a track with a prominent DJ-style handle cap
    struct XfaderLNF : juce::LookAndFeel_V4
    {
        void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                               float, float, juce::Slider::SliderStyle, juce::Slider&) override
        {
            if (dl::skin == dl::Classic)
            {
                const float cyC = (float) y + h * 0.5f;
                juce::Rectangle<int> tr (x, (int) (cyC - 3.0f), w, 6);           // sunken white track
                g.setColour (juce::Colours::white); g.fillRect (tr);
                DigilordLookAndFeel::classicBevel (g, tr, true);
                const float cxC = (float) x + w * 0.5f;                          // centre cut line
                g.setColour (juce::Colours::black); g.fillRect (cxC - 1.0f, (float) y + 1.0f, 2.0f, (float) h - 2.0f);
                const float hwC = 16.0f, hhC = (float) h - 2.0f;
                const float hxC = juce::jlimit ((float) x, (float) x + w - hwC, pos - hwC * 0.5f);
                juce::Rectangle<int> capC ((int) hxC, y + 1, (int) hwC, (int) hhC);   // raised grey handle
                g.setColour (dl::cream); g.fillRect (capC);
                DigilordLookAndFeel::classicBevel (g, capC, false);
                g.setColour (juce::Colours::black);
                g.drawLine (capC.getCentreX(), capC.getY() + 3.0f, capC.getCentreX(), capC.getBottom() - 3.0f, 1.4f);
                return;
            }
            const float cy = (float) y + h * 0.5f;
            g.setColour (juce::Colour (0xff2a2d33));
            g.fillRoundedRectangle ((float) x, cy - 2.5f, (float) w, 5.0f, 2.5f);
            g.setColour (juce::Colour (0x40ffffff));
            g.drawRoundedRectangle ((float) x + 0.5f, cy - 2.5f, (float) w - 1.0f, 5.0f, 2.5f, 0.8f);
            // the CENTRE..B (right) half is the silent zone: shade it, and draw the centre divider
            const float cx = (float) x + w * 0.5f;
            g.setColour (juce::Colour (0x33000000));
            g.fillRoundedRectangle (cx, cy - 2.5f, (float) x + w - cx, 5.0f, 2.5f);
            g.setColour (juce::Colour (0xffe03a3a));
            g.fillRect (cx - 1.0f, (float) y + 1.0f, 2.0f, (float) h - 2.0f);   // centre cut line
            const float hw = 16.0f, hh = (float) h - 2.0f;
            const float hx = juce::jlimit ((float) x, (float) x + w - hw, pos - hw * 0.5f);
            juce::Rectangle<float> cap (hx, (float) y + 1.0f, hw, hh);
            g.setColour (juce::Colour (0xffb266ff));  g.fillRoundedRectangle (cap, 3.0f);
            g.setColour (juce::Colour (0xff101113));  g.drawRoundedRectangle (cap, 3.0f, 1.0f);
            g.drawLine (cap.getCentreX(), cap.getY() + 3.0f, cap.getCentreX(), cap.getBottom() - 3.0f, 1.4f);
        }
    };
    XfaderLNF xfaderLnf;
    juce::Slider scratchXfader;                          // horizontal crossfader (cut / open)
    juce::Slider scratchLfoDiv;                          // AUTO record-LFO rate (clock divisions)
    juce::Slider scratchRecenter;                        // RECENTER: move the read head to a better spot in the buffer
    juce::Slider scratchLfoDepth;                        // DEPTH: how far the LFO rocks the platter / pitch
    std::unique_ptr<LedSelector> scratchSyncSel;         // SYNC / HZ LED selector for the LFO rate
    std::unique_ptr<LedSelector> scratchRandSel;         // RANDOM: single LED, lit when on
    std::unique_ptr<LedSelector> scratchLinkSel;         // LINK: DEPTH<->LFO pitch relationship on/off
    juce::TextButton scratchBBtn { "B" };                // B/MIX: blend record (A) vs rest-of-mix (B), AUTO scratch only
    std::unique_ptr<juce::ParameterAttachment> scratchSyncAttach;   // re-labels the rate knob on mode flip
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> scratchLfoDivAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> scratchRecenterAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> scratchLfoDepthAttach;
    juce::Slider scratchLfoShape;                        // SHAPE: triangle -> shark fin LFO
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> scratchLfoShapeAttach;
    bool  showScratch { false };
    float scratchSlide { 0.0f };                         // 0 = tape shown, 1 = scratch shown (animated)
    juce::OwnedArray<juce::TextButton> tapeBtns;   // rate (1 BAR..1/16) + transport
    std::unique_ptr<LedSelector> euclidSel;        // NORMAL / EUC multi-press switch
    std::unique_ptr<juce::ParameterAttachment> euclidDispAttach;   // re-label density encoders on NORMAL/EUC flip
    juce::OwnedArray<juce::TextButton> kitBtns;    // KIT DS / 9 / 8 / 7 / CUSTOM above the grid
    std::unique_ptr<juce::TextButton> kitEditBtn;  // CUSTOM-kit EDIT: show the sample drop-in screen vs the grid
    std::unique_ptr<juce::ParameterAttachment> kitAttach;
    SampleSlots sampleSlots { juce::StringArray { "BD", "SD", "MT", "RS",
                                                  "HC", "CH", "OH", "CB" } };
    bool customKit { false };
    bool customKitEdit { false };   // CUSTOM kit: true = sample drop-in screen, false = drum grid
    juce::TextButton sampleBtn { "SAMPLE" };        // swaps the drum area to the sample manager
    bool sampleMode { false };
    std::unique_ptr<ArpPatternLeds> arpLeds;        // 8 clickable pattern LEDs
    juce::ComboBox arpPatternBox;                   // ARP pattern dropdown
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> arpPatternAttach;
    SamplerPad rollSampler;                          // SAMPLE instrument drop zone
    std::unique_ptr<LedSelector> pageSel;            // PAGE 1 / 2 LED selector
    std::unique_ptr<LedSelector> pageFollowSel;      // PAGE FOLLOW: square button + LED (lit = view follows playhead)
    std::unique_ptr<LedSelector> delaySyncSel;       // delay T(ime) / S(ync) selector
    juce::Slider* tapeTimeSlider = nullptr;          // TIME encoder (shows ms or sync division)
    std::unique_ptr<juce::ParameterAttachment> tapeSyncAttach;   // refresh TIME text when S/T flips
    std::vector<std::unique_ptr<juce::ParameterAttachment>> bounceSyncAttaches;   // per-drum BOUNCE TIME re-label on SYNC flip
    std::unique_ptr<LedSelector> mel2EngineSel;    // MELODY 2: TB / SH engine select (one button, two LEDs)
    std::unique_ptr<juce::ParameterAttachment> mel2EngineAttach;   // relayout when the engine flips
    std::unique_ptr<juce::ParameterAttachment> drumsSoloLink;    // drum group solo -> mixer drum solos
    std::vector<std::unique_ptr<juce::ParameterAttachment>> grpSoloLinks;   // synth group solos -> their mixer channel solo
    juce::TextButton shiftL, shiftR;                 // SHIFT sequence left / right arrows
    juce::TextButton smpMuteBtn { "M" }, smpSoloBtn { "S" };   // SMP-page M/S (mirror the mixer SMP channel)
    juce::TextButton rollMuteBtn { "M" }, rollSoloBtn { "S" }; // PIANO-ROLL M/S (mute/solo the viewed voice)
    void setAllSynthMute (bool on, bool dry);          // mute/dry-mute every synth voice at once
    void setAllSynthSolo (bool on);                    // solo every synth voice at once (drums fall silent)
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> smpMuteAttach, smpSoloAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> smplrAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> scratchXfadeAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> scratchAutoAttach, scratchBAttach;
    bool scratchGrabGesture = false, scratchJogGesture = false;   // turntable -> scratch_grab/scratch_jog param gestures
    std::unique_ptr<juce::ParameterAttachment> rollViewAttach;   // SAMPLE GRID/EDIT flip -> repaint the roll
    juce::Slider rollLenKnob;                        // LENGTH encoder for the selected voice (1..64)
    juce::Label  rollLenCap;                         // "LENGTH" caption
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> rollLenAttach;
    void bindRollLenKnob();                          // (re)attach the LENGTH knob to the active voice
    std::unique_ptr<LedSelector> genModeSel;         // GENERATE: NORMAL / ACID selector
    std::unique_ptr<LedSelector> genDensSel;         // GENERATE: DENS OFF / ON selector (2 LEDs)
    juce::Rectangle<int> rDensCap;                   // "DENS" caption drawn above the DENS selector
    juce::TextButton genOnce { "1" }, genLoopInf;    // GENERATE: play-once / loop (1 / infinity)
    std::unique_ptr<juce::ParameterAttachment> genLoopAttach;
    std::unique_ptr<LedSelector> revTypeSel;         // FX REVERB: SPRING / PLATE selector
    juce::TextButton timeStraight { "STRAIGHT" }, timeTriplet { "TRIPLET" }, timeHalf { "HALF" };
    std::unique_ptr<juce::ParameterAttachment> timeModeAttach;   // TIME: 3 radio buttons
    juce::Rectangle<int> rReverbHd, rDelayHd, rGateHd;  // FX section headings (drawn in paint)
    std::vector<juce::Rectangle<int>> barLedRects;      // TRANSPOSE per-bar red LEDs (drawn in paint)
    juce::Rectangle<int> rSourceMixer;                  // MELODY VCO "SOURCE MIXER" sub-heading (left-aligned)

    // per-voice switch selectors (keyed by param id, e.g. CHORDS Juno-60 switches)
    std::map<juce::String, std::unique_ptr<LedSelector>> synthSel;
    std::map<juce::String, std::unique_ptr<LedToggle>> synthToggle;         // single on/off LEDs
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> synthCaps;  // small captions (paint)
    juce::ComboBox chordsPresetBox;                  // CHORDS PRESET dropdown
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> chordsPresetAttach;
    // TAL-style file presets: a clickable name that pops the Save/Load/browse menu.
    // Index 0..4 = synth voices (chords/bass/melody/mel2/sample), 5 = DRUMS, 6 = PIANO ROLL.
    static constexpr int kDrumPreset  = 5;
    static constexpr int kRollPreset  = 6;
    static constexpr int kStatePreset = 7;   // whole-device save state (.digistate)
    juce::TextButton presetNameBtn[8];
    juce::String     presetCurName[8] = { "Init", "Init", "Init", "Init", "Init", "Init", "Init", "Init" };
    // Per-(part, engine type) preset-name memory, so the tab name follows the selected synth and
    // remembers each synth's last patch when you cycle back (parts 0-3 x POLY/MONO/TRANSISTOR).
    juce::String     presetNamePerSynth[4][3] = {
        { "Init", "Init", "Init" }, { "Init", "Init", "Init" },
        { "Init", "Init", "Init" }, { "Init", "Init", "Init" } };
    void refreshSynthPresetName (int v);   // show the current (part,type) patch name on the tab
    std::unique_ptr<juce::FileChooser> presetChooser;
    juce::File voicePresetsDir (int v);
    void showPresetMenu (int v);
    void showSongBlockMenu (int block);              // SONG MODE: assign a saved pattern (by name) to a block
    void applyPresetFile (int v, const juce::File& f);
    void savePresetDialog (int v);
    void loadPresetDialog (int v);
    juce::ComboBox bassPresetBox;                    // BASS PRESET dropdown
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> bassPresetAttach;
    juce::ComboBox melodyPresetBox;                  // MELODY PRESET dropdown
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> melodyPresetAttach;
    juce::ComboBox drumsPatternBox;                  // DRUMS PATTERN dropdown
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> drumsPatternAttach;
    juce::ComboBox breakPatternBox;                  // BREAK page PATTERN dropdown
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> breakPatternAttach;
    juce::ComboBox scTargetBox;                      // SIDECHAIN target dropdown
    juce::ComboBox synthTypeBox;                     // PER-PART SYNTH selector (POLY/MONO/TRANSISTOR) on the raised tab
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> scTargetAttach;
    juce::Rectangle<int> rBreakName;                 // "BREAK" sample-name display (paint)
    void updateKitButtons();

    // piano-roll header: draggable number-box outlines + small captions (drawn in paint)
    std::vector<juce::Rectangle<int>> dragBoxRects;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> rollCaps;

    // active voice: index into kVoices; active drum: index into kDrums
    int activeVoice = 2;   // default MELODY
    int activeDrum  = 0;   // KICK

    // section rects (filled in resized)
    juce::Rectangle<int> rVoice, rRoll, rRollGrid, rGenerate, rDrums, rDrumCtl, rGrid,
                         rMixer, rFX, rGlobal, rXfade, rTempo, rTape, rTapeCap, rDJ, rScMeter, rXfadeCap;
    juce::Rectangle<int> rTranspose;   // TRANSPOSE panel, repainted so the running LEDs animate
    juce::Rectangle<int> rKeyScale;    // KEY/SCALE readout box, top-right of the piano roll (Max-style)
    juce::Rectangle<int> rChordMode;   // CHORD MODE readout (FREE/AUTO/DB), drawn larger than a knob box
    juce::Rectangle<int> rSongPatTop;  // SONG MODE pattern/state box in the top bar (painted behind the value)
    juce::Rectangle<int> rSongStateCap; // "STATE" caption above the whole-device state name button
    juce::Rectangle<int> rTransposeCap; // "TRANSPOSE" sub-caption inside the ARP box
    juce::Rectangle<int> rDjEq;         // DJ EQ box (former TRANSPOSE box) - OLED curve + meters painted here
    juce::Rectangle<int> rDjEqScreen;   // the OLED display sub-rect within the DJ EQ box
    int lastKeyScaleShown = -99999;    // repaint the readout only when the detected key/scale changes
    int lastChordMode = -1;            // repaint the CHORD MODE readout only on change
    int lastDetKey = -999, lastDetScale = -999;   // move KEY/SCALE to the melody only when detection CHANGES
    int lastSampleEdit = -1;           // repaint the SAMPLE EDIT waveform markers only on change
    int lastSmpDiv = -1;               // repaint the SMP grid/pads when DIV (slice count) changes
    int lastChordsLfoSync = -1, lastDelaySync = -1;   // refresh rate readouts when SYNC toggles
    int lastTransposeIdx = -1;
    float scMeterLevel = 0.0f;   // live sidechain gain-reduction for the cassette-top meter

    static constexpr int kDrumLanes = 9; // KICK..COWB + SAMPLE selector row (geometry only)
    static constexpr int kDrumRows  = 8; // sequencer rows with cells (the 8 drums; SMP has no row)
    static constexpr int kRollLanes = 20, kRollBase = 40;  // piano roll: ~1.7 octaves, scrollable (true pitch)
    static constexpr int kSteps = 32;                      // 2 measures across the grid
    int  rollViewBase[5] = { 40, 28, 40, 40, 40 };         // per-voice low note of the roll view (keyboard-drag scroll)
    bool draggingRollPitch = false;                        // dragging the keyboard strip to scroll pitch
    bool rollKeyDragArmed = false;                         // keyboard-strip press: drag out exports the voice as MIDI
    juce::Point<int> rollKeyDragStart;
    int  smpRowScroll = 0;                                 // SMP grid: first visible slice row (scroll with the wheel when DIV > 8)
    bool auditioningKey = false;                           // holding a piano key to audition the active voice
    int  rollNoteAtY (int y) const;                        // note under a Y position in the keyboard strip/notes
    int  rollPitchBase0 = 40; float rollPitchDragY0 = 0.0f;
    int lastStep = -1;
    bool lastRollRunning = false;   // running->stopped edge, to clear the roll playhead
    int  genLoopLastStep = 0;       // GENERATE-loop wrap detector (regenerate each loop cycle)
    bool lastSongView = false;      // song-view toggle edge
    int  lastSongRun = -1;          // song run/loop mode edge (keep PLAY/LOOP fully redrawn)
    int lastTapeKick = 0;   // tracks stutter-loop restarts to hitch the cassette reels
    float lastSmpPos   = -2.0f;   // last SMP waveform cursor position (for smooth repaint)
    float lastTempo    = -1.0f;   // last tempo shown in the panel readout
    int   lastHostSync = -1;      // last host-sync state shown
    int  lastAutoPage  = -1;      // last PAGE the auto-follow set (to detect a manual click)
    long pageHoldUnit  = -2;      // measure during which a manual PAGE pick holds off auto-follow

    // ---- SONG MODE: 16-block arrangement grid drawn in place of the roll ----
    bool songView() const;                           // SONG MODE engaged (proc.uiSongView)
    void drawSongGrid (juce::Graphics& g);           // paint the 16 blocks + play/loop buttons
    juce::Rectangle<int> songCellRect (int i) const; // block i (0..15), 8 cols x 2 rows
    juce::Rectangle<int> songRunBtnRect() const;     // play-to-end button (right strip)
    juce::Rectangle<int> songLoopBtnRect() const;    // loop button (right strip)
    static constexpr int kSongCols = 8, kSongRows = 2, kSongStripW = 86;
    int   songDragCell  = -1;     // block being drag-edited, or -1
    int   songDragField = 0;      // 0 pattern, 1 bars, 2 times
    int   sampleDragHandle = -1;  // SAMPLE EDIT waveform drag: 0 start, 1 end, 2 loop-start, 3 loop-end
    float songDragY0    = 0.0f;
    int   songDragV0    = 0;
    int   lastSongPtr   = -2;     // last highlighted playing block (timer repaint)
    juce::TextButton* songModeBtn = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DigilordAudioProcessorEditor)
};
