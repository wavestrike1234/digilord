#include "PluginEditor.h"
#include <cstdlib>

// Build stamp shown in the header so you can confirm which build is loaded.
// Bump this every time we ship a change.
#define DL_BUILD "v10.256 LANTERN"

namespace {
    const juce::Colour vectorBase   (0xff05040b);
    const juce::Colour vectorStroke (0xff6b9cbd);
    const juce::Colour vectorFocus  (0xff8be9cb);
    const juce::Colour vectorGuide  (0xff34405f);
    const juce::Colour vectorText   (0xffe6f3d8);

    // Filled factory core, hollow custom core. Overlap places one of each
    // within the same cell so the two layers read even in a monochrome theme.
    void paintVectorTrigger (juce::Graphics& g, juce::Rectangle<float> r, bool beat,
                             bool hit, bool sample, juce::Colour fire, juce::Colour customLight, float glow)
    {
        const auto light = r.withSizeKeepingCentre (juce::jmax (2.0f, r.getWidth() * 0.74f),
                                                     juce::jmax (2.0f, r.getHeight() * 0.67f));
        auto factory = [&] (juce::Rectangle<float> b)
        {
            g.setColour (fire.withAlpha (0.18f + 0.40f * glow));
            g.fillRect (b);
            g.setColour (fire.interpolatedWith (dl::ink, glow * 0.33f));
            g.drawRect (b, 0.85f);
            g.drawHorizontalLine (juce::roundToInt (b.getCentreY()), b.getX() + 1.0f, b.getRight() - 1.0f);
        };
        auto custom = [&] (juce::Rectangle<float> b)
        {
            g.setColour (customLight);
            g.drawRect (b, 0.9f);
            if (b.getWidth() > 3.0f)
                g.drawLine (b.getCentreX(), b.getY() + 1.0f, b.getCentreX(), b.getBottom() - 1.0f, 0.75f);
        };
        if (hit && sample)
        {
            auto right = light;
            auto left = right.removeFromLeft (right.getWidth() * 0.5f);
            factory (left.withTrimmedRight (0.55f));
            custom (right.withTrimmedLeft (0.55f));
        }
        else if (hit) factory (light);
        else if (sample) custom (light);
        else
        {
            g.setColour (vectorGuide.withAlpha (beat ? 0.9f : 0.58f));
            g.fillRect (r.withSizeKeepingCentre (beat ? 2.0f : 1.5f, 1.0f));
        }
    }

    // Thin double-corner flourish on the outer frame; avoid crossing labels or data.
    void frameCorners (juce::Graphics& g, juce::Rectangle<float> r, float n)
    {
        juce::Path path;
        for (float x : { r.getX(), r.getRight() })
            for (float y : { r.getY(), r.getBottom() })
            {
                const auto sx = x == r.getX() ? n : -n;
                const auto sy = y == r.getY() ? n : -n;
                path.startNewSubPath (x + sx, y);
                path.lineTo (x, y);
                path.lineTo (x, y + sy);
            }
        g.strokePath (path, juce::PathStrokeType (1.4f));
    }

    // piano-roll selector order (matches the Max device): CHORDS / BASS / MELODY / MEL 2
    const char* kVoiceSection[5] = { "Chords", "Bass", "Melody", "Melody 2", "Sample" };
    const char* kVoiceLabel  [5] = { "CHORDS", "BASS", "MELODY", "MEL 2", "SAMPLE" };
    constexpr int kNumVoices = 5;
    constexpr int kSampleVoice = 4;
    // Roland TR-1000 order: lanes remapped to the matching voice params.
    const char* kDrumSection [8] = { "Kick","Snare","MidTom","Rim","Clap","C.Hat","O.Hat","Cowbell" };
    const char* kDrumLabel   [8] = { "BD",  "SD",   "MT",    "RS", "HC",  "CH",   "OH",   "CB" };
    // Subtle violet variations distinguish drum lanes without leaving the palette.
    const juce::uint32 kDrumHue [9] = { 0xfff5ae8a, 0xffdd88bb, 0xffa38ae6, 0xffeeb2b3,
                                        0xff96bbf0, 0xff6dd4dd, 0xff6dd4dd, 0xffb48eea, 0xffe6f3d8 };
    constexpr juce::uint32 kBacklitWhite = 0xffe6f3d8;

    // Tag a button to render in the black backlit style (see DigilordLookAndFeel): dim when idle,
    // bright outline in `hue` when selected/pressed.
    inline void makeBacklit (juce::Button& b, juce::uint32 hue = kBacklitWhite)
    { b.getProperties().set ("backlit", true); b.getProperties().set ("hue", (int) hue); }

    bool isVoice (const juce::String& s)
    { for (auto* v : kVoiceSection) if (s == v) return true; return false; }
    bool isDrum (const juce::String& s)
    { for (auto* d : kDrumSection) if (s == d) return true; return false; }

    // value number-box under an encoder (matches the Max live.dial readouts)
    void styleValueBox (juce::Slider& s, int boxW, int boxH)
    {
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, boxW, boxH);
        // the parameter attachment formats with many decimals; show a clean value
        s.textFromValueFunction = [] (double v)
        {
            if (std::abs (v - std::round (v)) < 1.0e-4) return juce::String ((int) std::round (v));
            return juce::String (v, 2);
        };
        s.setColour (juce::Slider::textBoxTextColourId,       dl::ink);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::black.withAlpha (0.35f));
        s.setColour (juce::Slider::textBoxOutlineColourId,    dl::phos.withAlpha (0.4f));
        s.setMouseCursor (juce::MouseCursor::NormalCursor);
        s.updateText();
    }

    // panels painted behind the controls (filled during resized)
    struct PanelRect { juce::Rectangle<int> r; juce::String title; };
    std::vector<PanelRect> gPanels;
}

//==============================================================================
DigilordAudioProcessorEditor::DigilordAudioProcessorEditor (DigilordAudioProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    buildControls();

    // momentary action buttons (generate while held / clear now)
    auto wireAction = [this] (const char* id, std::function<void()> fn)
    {
        for (auto* c : ctls)
            if (juce::String (dlp::PARAMS[c->def].id) == id && c->isButton)
            {
                c->button.setClickingTogglesState (false);
                c->ba.reset();                       // detach from the param; it's a trigger
                c->button.onClick = [fn] { fn(); };
                return;
            }
    };
    wireAction ("drums_generate",   [this] { proc.pushDrumUndo(); proc.generatePattern(); repaintDesign (rDrums); });
    wireAction ("drums_clear_grid", [this] { proc.pushDrumUndo(); proc.clearGrid();       repaintDesign (rDrums); });
    wireAction ("drums_preset_store", [this] { proc.saveDrumPattern (drumsPatternBox.getSelectedId()); });
    wireAction ("drums_clear_edits",  [this] { proc.undoDrumGrid(); repaintDesign (rDrums); });   // UNDO
    wireAction ("drums_redo",         [this] { proc.redoDrumGrid(); repaintDesign (rDrums); });   // REDO

    // STORE lights up while the mouse is held down (momentary feedback)
    for (auto* c : ctls)
        if (juce::String (dlp::PARAMS[c->def].id) == "drums_preset_store" && c->isButton)
        {
            auto* b = &c->button;
            b->setColour (juce::TextButton::buttonOnColourId, dl::orange);
            b->onStateChange = [b] { b->setToggleState (b->isDown(), juce::dontSendNotification); };
        }

    // piano-roll CLEAR / COPY / PASTE (ports Max rollclear / rollclip / rollpaste)
    wireAction ("roll_clear", [this] { proc.clearRollVoice (activeVoice); repaint(); });   // full repaint: no stale cells under UI scaling
    wireAction ("roll_copy",  [this] { proc.copyRollVoice  (activeVoice); });
    wireAction ("roll_paste", [this] { proc.pasteRollVoice (activeVoice); repaint(); });

    // SONG MODE: SAVE snapshots the whole device into the PATTERN slot; the SONG MODE
    // button swaps the roll grid for the 16-block arrangement grid.
    wireAction ("song_save", [this] {
        const int slot = (int) std::round (proc.apvts.getRawParameterValue ("song_pattern")->load());
        proc.saveSongPattern (slot); repaintDesign (rRoll); });
    wireAction ("song_mode", [this] {
        const int v = proc.uiSongView.load() ? 0 : 1;
        proc.uiSongView.store (v);
        if (v == 0) proc.uiSongRun.store (0);            // leaving the view stops the arrangement
        updateVisibility(); resized(); repaint(); });    // hide/show controls over the song grid
    // keep the SONG MODE button lit while the arrangement view is showing
    for (auto* c : ctls)
    {
        if (c->isButton)   // every param toggle (bounce / sync / rev / gate / euclid / record / arp / mixer M·S …) -> black backlit
        {
            const juce::String id (dlp::PARAMS[c->def].id);
            juce::uint32 hue = kBacklitWhite;
            if      (id == "record")                 hue = 0xfff392b0;   // REC bright violet
            else if (id.endsWith ("_solo"))          hue = 0xff96bbf0;   // SOLO mid violet
            else if (id.endsWith ("_mute"))          hue = 0xffdd88bb;   // MUTE orchid
            makeBacklit (c->button, hue);
        }
        if (juce::String (dlp::PARAMS[c->def].id) == "song_mode" && c->isButton)
        { auto* b = &c->button; b->setColour (juce::TextButton::buttonOnColourId, dl::orange); songModeBtn = b; }
    }

    // DRUMS PATTERN dropdown (replaces the knob, upper-right of the drum section)
    for (int i = 1; i <= 16; ++i) drumsPatternBox.addItem ("PATTERN " + juce::String (i), i);
    drumsPatternBox.setColour (juce::ComboBox::backgroundColourId, juce::Colours::black.withAlpha (0.45f));
    drumsPatternBox.setColour (juce::ComboBox::textColourId,    dl::ink);
    drumsPatternBox.setColour (juce::ComboBox::outlineColourId, dl::phos.withAlpha (0.5f));
    drumsPatternBox.setColour (juce::ComboBox::arrowColourId,   dl::phos);
    addAndMakeVisible (drumsPatternBox);
    drumsPatternAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        proc.apvts, "drums_preset", drumsPatternBox);
    drumsPatternBox.onChange = [this] { proc.pushDrumUndo(); proc.loadDrumPattern (drumsPatternBox.getSelectedId()); repaintDesign (rDrums); };

    // BREAK page PATTERN dropdown + momentary actions
    for (int i = 1; i <= 16; ++i) breakPatternBox.addItem ("PATTERN " + juce::String (i), i);
    breakPatternBox.setColour (juce::ComboBox::backgroundColourId, juce::Colours::black.withAlpha (0.45f));
    breakPatternBox.setColour (juce::ComboBox::textColourId,    dl::ink);
    breakPatternBox.setColour (juce::ComboBox::outlineColourId, dl::phos.withAlpha (0.5f));
    breakPatternBox.setColour (juce::ComboBox::arrowColourId,   dl::phos);
    addChildComponent (breakPatternBox);
    breakPatternAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        proc.apvts, "break_preset", breakPatternBox);
    wireAction ("break_generate",     [this] { proc.generateSmpGrid(); repaintDesign (rDrums); });   // SMP grid only
    wireAction ("break_clear_grid",   [this] { for (int r = 0; r < DigilordAudioProcessor::kSmpSlices; ++r) for (int s = 0; s < kSteps; ++s) proc.smpCell[r][s].store (0); repaintDesign (rDrums); });   // SMP grid only
    wireAction ("break_reset",        [this] { for (int s = 0; s < kSteps; ++s) proc.drumGrid[8][s].store (0); repaintDesign (rDrums); });
    wireAction ("break_clear_sample", [this] { proc.setBreakSample (""); repaintDesign (rDrums); });
    // BREAKDOWN: SLOT picks one of 4 scene slots, SAVE snapshots the whole device into it,
    // and the XFADE crossfader morphs every parameter across the saved scenes.
    wireAction ("xfade_save", [this] {
        proc.saveDevicePreset ((int) std::round (proc.apvts.getRawParameterValue ("xfade_slot")->load())); });
    if (auto* xf = proc.apvts.getParameter ("xfade"))           // crossfader -> morph between scenes
        xfadeMorphAttach = std::make_unique<juce::ParameterAttachment> (*xf,
            [this] (float v) { proc.morphBreakdown (v); });

    // SIDECHAIN target dropdown (named targets)
    { int id = 1; for (auto* t : { "MIX","DRUMS","BASS","CHORDS","MELODY","MEL 2","SAMPLE","SYNTHS" }) scTargetBox.addItem (t, id++); }
    scTargetBox.setColour (juce::ComboBox::backgroundColourId, juce::Colours::black.withAlpha (0.45f));
    scTargetBox.setColour (juce::ComboBox::textColourId,    dl::ink);
    scTargetBox.setColour (juce::ComboBox::outlineColourId, dl::phos.withAlpha (0.5f));
    scTargetBox.setColour (juce::ComboBox::arrowColourId,   dl::phos);
    addAndMakeVisible (scTargetBox);
    scTargetAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        proc.apvts, "sidechain_target", scTargetBox);
    if (auto* e = std::getenv ("DL_VOICE")) activeVoice = juce::jlimit (0, 4, atoi (e));  // render harness helper
    if (auto* e = std::getenv ("DL_DRUM"))  activeDrum  = juce::jlimit (0, 8, atoi (e));  // render harness helper
    proc.uiActiveVoice.store (activeVoice);

    // crossfader (now a knob — all-knob 909 layout); reads 1-4 (the four scene memories)
    xfader.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    xfader.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 13);
    xfader.textFromValueFunction = [] (double v) { return juce::String (1 + juce::jlimit (0, 3, (int) std::round (v * 3.0))); };
    xfader.updateText();
    addAndMakeVisible (xfader);
    xfadeAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, "xfade", xfader);

    // voice selector (in the piano-roll header)
    for (int i = 0; i < kNumVoices; ++i)
    {
        auto* b = new juce::TextButton (kVoiceLabel[i]);
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonColourId, dl::blue);
        b->onClick = [this, i] { activeVoice = i; proc.uiActiveVoice.store (i); bindRollLenKnob(); updateVisibility(); resized(); repaint(); };
        addChildComponent (b);               // legacy buttons kept for colour logic, no longer shown
        voiceSel.add (b);
    }
    // VOICE encoder: one rotary that selects the active piano-roll voice (replaces the button row).
    voiceKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    voiceKnob.setRange (0.0, (double) (kNumVoices - 1), 1.0);
    voiceKnob.setValue ((double) activeVoice, juce::dontSendNotification);
    styleValueBox (voiceKnob, 64, 13);
    voiceKnob.textFromValueFunction = [] (double v) {
        return juce::String (kVoiceLabel[juce::jlimit (0, kNumVoices - 1, (int) std::round (v))]); };
    voiceKnob.updateText();
    voiceKnob.onValueChange = [this] {
        const int i = juce::jlimit (0, kNumVoices - 1, (int) std::round (voiceKnob.getValue()));
        if (i == activeVoice) return;
        activeVoice = i; proc.uiActiveVoice.store (i); bindRollLenKnob(); updateVisibility(); resized(); repaint(); };
    addAndMakeVisible (voiceKnob);
    voiceKnobCap.setText ("INST SEL", juce::dontSendNotification);
    voiceKnobCap.setJustificationType (juce::Justification::centred);
    voiceKnobCap.setColour (juce::Label::textColourId, dl::ink);
    voiceKnobCap.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (voiceKnobCap);
    // PENCIL / ARROW tool toggle (to the right of INST SEL). Pressed = pencil (draw notes);
    // released = arrow (marquee-select, keyboard edit). The icon is drawn in the button's paint.
    pencilBtn.setClickingTogglesState (true);
    pencilBtn.setToggleState (rollPencil, juce::dontSendNotification);
    pencilBtn.onClick = [this] { rollPencil = pencilBtn.getToggleState(); if (! rollPencil) grabKeyboardFocus(); repaintDesign (rRollGrid); };
    pencilBtn.setWantsKeyboardFocus (false);
    makeBacklit (pencilBtn);
    addAndMakeVisible (pencilBtn);
    setWantsKeyboardFocus (true);   // so the roll can take Delete / arrow-key edits in ARROW mode
    // drum selector (8 drums + a SAMPLE row)
    for (int i = 0; i < 9; ++i)
    {
        auto* b = new juce::TextButton (i < 8 ? kDrumLabel[i] : "SMP");
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { activeDrum = i; proc.uiActiveDrum.store (i); updateVisibility(); resized(); repaint(); };
        makeBacklit (*b, kDrumHue[i]);
        addAndMakeVisible (b);
        drumSel.add (b);
    }

    runButton.setButtonText (juce::String());         // PLAY = the old RUN transport (now a play symbol)
    runButton.setClickingTogglesState (true);
    runButton.setColour (juce::TextButton::buttonColourId, dl::blue);
    runButton.setColour (juce::TextButton::buttonOnColourId, dl::green);
    runButton.onClick = [this] { proc.uiRun.store (runButton.getToggleState()); startWellRain (runButton.getToggleState()); };
    makeBacklit (runButton, 0xff90e7bf);              // PLAY bright violet
    runButton.getProperties().set ("xport", 0);       // play triangle symbol
    addAndMakeVisible (runButton);

    // MIXER global clears: momentary buttons that turn ALL mutes / ALL solos off and
    // flash (red for mutes, blue for solos), matching the mixer M/S button look.
    {
        static const char* mixAll[14] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell",
                                          "break","bass","chords","melody","melody_2","sample" };
        auto wireClear = [this] (juce::TextButton& b, const char* suffix, juce::Colour flash)
        {
            b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff142130));
            b.setColour (juce::TextButton::textColourOffId, dl::ink);
            addAndMakeVisible (b);
            juce::Component::SafePointer<juce::TextButton> sb (&b);
            const juce::String suf (suffix);
            b.onClick = [this, sb, suf, flash]()
            {
                for (auto* base : mixAll)
                    if (auto* p = proc.apvts.getParameter (juce::String ("mixer_") + base + "_" + suf))
                        p->setValueNotifyingHost (0.0f);
                if (sb) { sb->setColour (juce::TextButton::buttonColourId, flash); sb->repaint(); }
                juce::Timer::callAfterDelay (200, [sb]()
                    { if (sb) { sb->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff142130)); sb->repaint(); } });
            };
        };
        wireClear (mutesOffBtn, "mute", dl::red);
        wireClear (solosOffBtn, "solo", juce::Colour (0xff91a2f0));
        makeBacklit (mutesOffBtn, 0xffdd88bb);        // MUTES OFF orchid
        makeBacklit (solosOffBtn, 0xff96bbf0);        // SOLOS OFF mid violet
    }
    // clipping slot that holds both the tape and scratch content (so sliding never spills onto neighbours)
    tapeSlot.setInterceptsMouseClicks (false, true);
    addAndMakeVisible (tapeSlot);
    // the slot paints the tape & scratch decor in slot-local coords, behind its children, so it all
    // clips and slides with the panel
    tapeSlot.onPaint = [this] (juce::Graphics& g)
    {
        // TAPE: VARISPEED / TAPE STOP caption + down-arrow
        if (scratchSlide < 0.999f && ! rTapeCap.isEmpty())
        {
            g.setColour (dl::ink);
            g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).boldened());
            auto cap = rTapeCap;
            auto textRow = cap.removeFromTop (12);
            g.drawText ("VARISPEED / TAPE STOP", textRow, juce::Justification::centred, false);
            const float ax = (float) cap.getCentreX(), ay = (float) cap.getY(), ab = (float) cap.getBottom() - 1.0f;
            g.drawLine (ax, ay, ax, ab, 1.4f);
            g.drawLine (ax - 3.0f, ab - 4.0f, ax, ab, 1.4f);
            g.drawLine (ax + 3.0f, ab - 4.0f, ax, ab, 1.4f);
        }
        // SCRATCH: caption + A..B crossfader markings (the AUTO GATE / AUTO SCRATCH buttons draw themselves)
        if (scratchSlide > 0.001f && ! scratchAutoGateBtn.getBounds().isEmpty())
        {
            auto mb = scratchAutoGateBtn.getBounds();
            g.setColour (dl::ink);
            g.setFont (juce::Font (juce::FontOptions().withHeight (13.0f)).boldened());
            g.drawText ("SCRATCH", mb.getX(), mb.getY() - 18, 140, 16, juce::Justification::centredLeft, false);
            if (! rScrXfRow.isEmpty())
            {
                g.setColour (dl::ink);
                g.setFont (juce::Font (juce::FontOptions().withHeight (12.0f)).boldened());
                g.drawText ("A", rScrXfRow.getX() - 1, rScrXfRow.getY(), 18, rScrXfRow.getHeight(), juce::Justification::centred, false);
                // "MIX" caption sits above the B button (the B button itself is drawn by the component)
                g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
                auto bb = scratchBBtn.getBounds();
                if (! bb.isEmpty()) g.drawText ("MIX", bb.getX() - 6, bb.getY() - 10, bb.getWidth() + 12, 10, juce::Justification::centred, false);
            }
            // LFO / LINK / DEPTH / RECENTER captions (row order)
            g.setColour (dl::ink);
            g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
            auto lb = scratchLfoDiv.getBounds();
            if (! lb.isEmpty()) g.drawText ("LFO", lb.getX() - 6, lb.getY() - 10, lb.getWidth() + 12, 10, juce::Justification::centred, false);
            if (scratchLinkSel) { auto kb = scratchLinkSel->getBounds();
                if (! kb.isEmpty()) g.drawText ("LINK", kb.getX() - 8, kb.getY() - 12, kb.getWidth() + 16, 10, juce::Justification::centred, false); }
            auto db = scratchLfoDepth.getBounds();
            if (! db.isEmpty()) g.drawText ("DEPTH", db.getX() - 10, db.getY() - 10, db.getWidth() + 20, 10, juce::Justification::centred, false);
            auto rb = scratchRecenter.getBounds();
            if (! rb.isEmpty()) g.drawText ("RECENTER", rb.getX() - 14, rb.getY() - 10, rb.getWidth() + 28, 10, juce::Justification::centred, false);
            auto hb = scratchLfoShape.getBounds();
            if (! hb.isEmpty()) g.drawText ("SHAPE", hb.getX() - 10, hb.getY() - 10, hb.getWidth() + 20, 10, juce::Justification::centred, false);
        }
    };
    tapeSlot.addAndMakeVisible (tapeDisplay);
    tapeDisplay.onDragSpeed   = [this] (float s) { proc.uiTapeDragging.store (true); proc.uiTapeDragSpeed.store (s); };
    tapeDisplay.onDragRelease = [this] { proc.uiTapeDragging.store (false); };

    // ---- DJ SCRATCH deck (slides in over the TAPE slot) ----
    tapeSlot.addChildComponent (scratchDisplay);
    scratchDisplay.anglePhaseSource = [this] { return proc.uiScratchAngle.load(); };
    scratchDisplay.onScratch    = [this] (float pos) { proc.uiScratchGrabbed.store (true);  proc.uiScratchPos.store (pos); };
    scratchDisplay.onScratchEnd = [this] { proc.uiScratchGrabbed.store (false); proc.uiScratchPos.store (0.0f); };
    // AUTO = momentary: HOLD it to run the automatic scratch while the main mix is muted (only the
    // scratch buffer is heard); release to return to the live mix. MANUAL has no button - grab the
    // record with the mouse to scratch the buffer for as long as you hold (see scratchDisplay.onScratch).
    // AUTO GATE (top) + AUTO SCRATCH (bottom): latching toggles - click on, click off, independent
    scratchAutoGateBtn.setClickingTogglesState (true);
    scratchAutoGateBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8be9cb));
    scratchAutoGateBtn.setTooltip ("AUTO GATE: the crossfader chops the audio on the gate pattern.");
    scratchAutoGateBtn.onClick = [this] { proc.uiScratchAutoGate.store (scratchAutoGateBtn.getToggleState()); };
    tapeSlot.addChildComponent (scratchAutoGateBtn);
    scratchAutoScratchBtn.setClickingTogglesState (true);
    scratchAutoScratchBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8be9cb));
    scratchAutoScratchBtn.setTooltip ("AUTO SCRATCH: the record rocks back and forth on the LFO.");
    scratchAutoScratchBtn.onClick = [this] { proc.uiScratchAutoScratch.store (scratchAutoScratchBtn.getToggleState()); };
    tapeSlot.addChildComponent (scratchAutoScratchBtn);
    scratchToggle.setClickingTogglesState (true);
    scratchToggle.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8be9cb));
    scratchToggle.setTooltip ("Slide between the TAPE delay and the DJ SCRATCH deck");
    scratchToggle.onClick = [this]
    {
        showScratch = scratchToggle.getToggleState();
        if (showScratch)   // deck popping back out -> reset the crossfader to the default (left / open)
        { scratchXfader.setValue (0.0, juce::dontSendNotification); proc.uiScratchXfade.store (1.0f); }
    };
    addChildComponent (scratchToggle);
    scratchToggle.setVisible (proc.kDjEnabled);   // DJ deck shelved: hide the button (panel can't slide in)
    // horizontal crossfader: cuts the audio while hand-scratching; follows the technique when one runs
    scratchXfader.setSliderStyle (juce::Slider::LinearHorizontal);
    scratchXfader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    scratchXfader.setRange (0.0, 1.0, 0.0);
    scratchXfader.setValue (0.0, juce::dontSendNotification);     // start at A (left) = open / sound
    scratchXfader.setLookAndFeel (&xfaderLnf);
    // A (left) = open/sound, B (right) = cut/silence -> openness = 1 - sliderValue, with a smooth fade
    // center-divider law: A (left) .. CENTRE fades 100% -> 0%; CENTRE .. B (right) stays silent
    scratchXfader.onValueChange = [this]
    {
        proc.uiScratchXfade.store (juce::jmax (0.0f, 1.0f - 2.0f * (float) scratchXfader.getValue()));
        proc.uiScratchXfadePos.store ((float) scratchXfader.getValue());   // raw A..B for B-mix blend
    };
    tapeSlot.addChildComponent (scratchXfader);
    // B / MIX switch: lights when on, blends the record (A) against the rest of the mix (B). AUTO scratch only.
    scratchBBtn.setClickingTogglesState (true);
    scratchBBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8be9cb));
    scratchBBtn.onClick = [this] { proc.uiScratchBMix.store (scratchBBtn.getToggleState() ? 1.0f : 0.0f); };
    tapeSlot.addChildComponent (scratchBBtn);

    // AUTO record-LFO: rate encoder (clock divisions) + RECENTER encoder + RANDOM button
    scratchLfoDiv.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    scratchLfoDiv.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 40, 12);
    scratchLfoDiv.setColour (juce::Slider::textBoxTextColourId, dl::ink);
    scratchLfoDiv.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    scratchLfoDivAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "scratch_lfo_div", scratchLfoDiv);
    // one knob, two readouts: musical divisions (incl. triplets) when SYNC is on, free Hz when off
    scratchLfoDiv.textFromValueFunction = [this] (double v) -> juce::String
    {
        const bool sync = proc.apvts.getRawParameterValue ("scratch_lfo_sync")->load() > 0.5f;
        if (sync)
        {
            static const char* d[9] = { "1/1","1/2","1/4","1/4T","1/8","1/8T","1/16","1/16T","1/32" };
            return d[juce::jlimit (0, 8, (int) std::round (v * 8.0))];
        }
        const double hz = 0.1 * std::pow (500.0, v);
        return juce::String (hz, hz < 1.0 ? 2 : 1) + " Hz";
    };
    scratchLfoDiv.updateText();
    tapeSlot.addChildComponent (scratchLfoDiv);

    scratchRecenter.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    scratchRecenter.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 40, 12);
    scratchRecenter.setColour (juce::Slider::textBoxTextColourId, dl::ink);
    scratchRecenter.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    scratchRecenterAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "scratch_recenter", scratchRecenter);
    scratchRecenter.textFromValueFunction = [] (double v) { return juce::String (juce::jlimit (0, 10, (int) std::round (v * 10.0))); };  // after the attachment
    scratchRecenter.updateText();
    tapeSlot.addChildComponent (scratchRecenter);
    // SHAPE encoder (under DEPTH): morphs the LFO from triangle (0) to shark fin (100)
    scratchLfoShape.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    scratchLfoShape.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 40, 12);
    scratchLfoShape.setColour (juce::Slider::textBoxTextColourId, dl::ink);
    scratchLfoShape.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    scratchLfoShapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "scratch_lfo_shape", scratchLfoShape);
    scratchLfoShape.textFromValueFunction = [] (double v) { return juce::String (juce::jlimit (0, 100, (int) std::round (v * 100.0))); };
    scratchLfoShape.updateText();
    tapeSlot.addChildComponent (scratchLfoShape);

    scratchLfoDepth.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    scratchLfoDepth.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 40, 12);
    scratchLfoDepth.setColour (juce::Slider::textBoxTextColourId, dl::ink);
    scratchLfoDepth.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    scratchLfoDepthAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "scratch_lfo_depth", scratchLfoDepth);
    scratchLfoDepth.textFromValueFunction = [] (double v) { return juce::String (juce::jlimit (0, 10, (int) std::round (v * 10.0))); };  // after the attachment
    scratchLfoDepth.updateText();
    tapeSlot.addChildComponent (scratchLfoDepth);

    // SYNC / HZ LED selector beside the LFO rate encoder (S = tempo-locked divisions, HZ = free rate)
    if (auto* sp = proc.apvts.getParameter ("scratch_lfo_sync"))
    {
        scratchSyncSel = std::make_unique<LedSelector> (*sp, juce::StringArray { "HZ", "SYNC" });
        tapeSlot.addChildComponent (*scratchSyncSel);
        scratchSyncAttach = std::make_unique<juce::ParameterAttachment> (*sp,
            [this] (float) { scratchLfoDiv.updateText(); }, nullptr);   // re-label the rate knob when the mode flips
    }
    // RANDOM LED switch: a single LED that lights when on
    if (auto* rp = proc.apvts.getParameter ("scratch_lfo_random"))
    {
        scratchRandSel = std::make_unique<LedSelector> (*rp, juce::StringArray { "", "RND" });
        scratchRandSel->setHideFirst (true);   // no LED for OFF; one RND LED lit when on
        tapeSlot.addChildComponent (*scratchRandSel);
    }
    // LINK LED switch: lit = DEPTH slows the LFO to hold pitch; off = DEPTH and LFO independent
    if (auto* lp = proc.apvts.getParameter ("scratch_lfo_link"))
    {
        scratchLinkSel = std::make_unique<LedSelector> (*lp, juce::StringArray { "", "" });
        scratchLinkSel->setHideFirst (true);   // single LED (caption "LINK" painted above it)
        tapeSlot.addChildComponent (*scratchLinkSel);
    }

    // SAMPLE button (where ON used to be): toggles the sample-managing view
    sampleBtn.setClickingTogglesState (true);
    sampleBtn.setColour (juce::TextButton::buttonOnColourId, dl::orange);
    sampleBtn.onClick = [this] { sampleMode = sampleBtn.getToggleState();
                                 sampleSlots.setVisible ((customKit && customKitEdit) || sampleMode); resized(); repaint(); };
    addChildComponent (sampleBtn);                   // hidden: SAMPLE row is the SMP lane button now

    // PAGE 1 / 2 LED selector
    if (auto* pp = proc.apvts.getParameter ("roll_page"))
    {
        pageSel = std::make_unique<LedSelector> (*pp, juce::StringArray { "1", "2" });
        addAndMakeVisible (*pageSel);
    }
    // PAGE FOLLOW: small square button + LED. On = the roll view auto-follows the playhead
    // across pages (as before). Off = the view stays on the selected page while both pages
    // still play - handy for entering a long sequence a page at a time.
    if (auto* pf = proc.apvts.getParameter ("roll_page_follow"))
    {
        pageFollowSel = std::make_unique<LedSelector> (*pf, juce::StringArray { "OFF", "" });
        pageFollowSel->setHideFirst (true);          // single square button + one LED (like TB MODE)
        addAndMakeVisible (*pageFollowSel);
    }
    // DELAY T(ime) / S(ync) selector (0 = T, 1 = S)
    // SYNC button removed — the tape delay TIME always reads musical divisions
    // TIME encoder reads out musical divisions
    for (auto* c : ctls)
        if (juce::String (dlp::PARAMS[c->def].id) == "fx_tape_time")
        {
            tapeTimeSlider = &c->slider;
            c->slider.textFromValueFunction = [this] (double v) -> juce::String
            {
                const bool sync = proc.apvts.getRawParameterValue ("fx_tape_sync")->load() > 0.5f;
                if (sync)   // dMult { 0.25, 0.5, 0.75, 1, 1.5, 2 } beats -> note values (. = dotted)
                {
                    static const char* div[6] = { "1/16", "1/8", "1/8.", "1/4", "1/4.", "1/2" };
                    return div[juce::jlimit (0, 5, (int) std::round (v))];
                }
                return juce::String ((int) std::round ((0.05 + v / 5.0 * 0.75) * 1000.0)) + " ms";
            };
            c->slider.updateText();
        }
    if (auto* sp = proc.apvts.getParameter ("fx_tape_sync"))
    {
        tapeSyncAttach = std::make_unique<juce::ParameterAttachment> (*sp,
            [this] (float) { if (tapeTimeSlider) tapeTimeSlider->updateText(); }, nullptr);
        // SYNC switch (LED) beside the delay TIME encoder: S = tempo-synced divisions, T = free ms
        delaySyncSel = std::make_unique<LedSelector> (*sp, juce::StringArray { "T", "S" });
        addAndMakeVisible (*delaySyncSel);
    }

    // MELODY 2 engine select: one button, two LEDs (SH like Melody / TB like Bass)
    if (auto* ep = proc.apvts.getParameter ("melody_2_engine"))
    {
        mel2EngineSel = std::make_unique<LedSelector> (*ep, juce::StringArray { "SH", "TB" });
        addAndMakeVisible (*mel2EngineSel);
        // Swap the panel when the engine flips. A click relays synchronously via onChange (the bare
        // ParameterAttachment callback is async and does not reliably relayout); the attachment still
        // covers host-automation / preset-driven changes.
        mel2EngineSel->onChange = [this] (int) { updateVisibility(); resized(); repaint(); };
        mel2EngineAttach = std::make_unique<juce::ParameterAttachment> (*ep,
            [this] (float) { updateVisibility(); resized(); repaint(); }, nullptr);
    }


    // BOUNCE TIME encoders (per drum + the SMP break): re-label the TIME readout when
    // that voice's BOUNCE SYNC flips. The text function itself is (re)installed per layout
    // in the per-control setup, since styleValueBox resets it on each drum-panel relayout.
    for (auto* c : ctls)
    {
        const juce::String bt = dlp::PARAMS[c->def].id;
        if (! bt.endsWith ("_bounce_time")) continue;
        juce::Slider* sl = &c->slider;
        if (auto* sp = proc.apvts.getParameter (bt.dropLastCharacters (4) + "sync"))
            bounceSyncAttaches.push_back (std::make_unique<juce::ParameterAttachment> (*sp,
                [sl] (float) { sl->updateText(); }, nullptr));
    }

    // SMP/BREAK DIVISIONS and RND PITCH: whole numbers, shown without decimals
    for (auto* c : ctls)
    {
        const juce::String cid = dlp::PARAMS[c->def].id;
        if (cid == "break_divisions" || cid == "break_random_pitch")
        {
            c->slider.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v)); };
            c->slider.updateText();
        }
        else if (cid == "transpose_speed")   // SPEED reads clock divisions
        {
            c->slider.textFromValueFunction = [] (double v) {
                static const char* d[5] = { "1/8", "1/4", "1/2", "1 BAR", "2 BAR" };
                return juce::String (d[juce::jlimit (0, 4, (int) std::round (v))]); };
            c->slider.updateText();
        }
    }

    // DRUM GROUP SOLO -> lights (and soloes) every drum channel on the mixer
    if (auto* sp = proc.apvts.getParameter ("drums_solo"))
        drumsSoloLink = std::make_unique<juce::ParameterAttachment> (*sp,
            [this] (float v)
            {
                const bool on = v > 0.5f;
                static const char* ms[8] = { "mixer_kick_solo","mixer_snare_solo","mixer_midtom_solo","mixer_rim_solo",
                                             "mixer_clap_solo","mixer_chat_solo","mixer_ohat_solo","mixer_cowbell_solo" };
                for (auto* id : ms) if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (on ? 1.0f : 0.0f);
            }, nullptr);

    // FX GATE: PATTERN dial reads out clock divisions (Max gsub {4,2,4,4,4,3,6,6,6}),
    // and the ON button is momentary — the gate runs only while the button is held.
    for (auto* c : ctls)
    {
        const juce::String id = dlp::PARAMS[c->def].id;
        if (id == "fx_gate_pattern")
        {
            c->slider.textFromValueFunction = [] (double v) -> juce::String
            {   // square-wave RATE, slowest -> fastest (straight + dotted + triplet)
                static const char* lab[14] = { "1/1","1/2.","1/2","1/4.","1/2T","1/4","1/8.","1/4T",
                                               "1/8","1/16.","1/8T","1/16","1/16T","1/32" };
                return lab[juce::jlimit (0, 13, (int) std::round (v))];
            };
            c->slider.updateText();
        }
        else if (id == "fx_gate_target")
        {
            c->slider.textFromValueFunction = [] (double v) -> juce::String
            {   // Max enum: 0 = Mix (all), 1 = Music (bass+synths), 2 = Synths only
                static const char* lab[3] = { "MIX", "MUSIC", "SYNTHS" };
                return lab[juce::jlimit (0, 2, (int) std::round (v))];
            };
            c->slider.updateText();
        }
        else if (id == "master_key")
        {
            c->slider.textFromValueFunction = [] (double v) -> juce::String {
                static const char* note[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
                return note[juce::jlimit (0, 11, (int) std::round (v))];
            };
            c->slider.updateText();
        }
        else if (id == "master_scale")
        {
            c->slider.textFromValueFunction = [] (double v) -> juce::String {
                static const char* sc[5] = { "PENTA","PHRYG","DORIAN","MAJOR","MINOR" };   // matches kDlScales order
                return sc[juce::jlimit (0, 4, (int) std::round (v))];
            };
            c->slider.updateText();
        }
        else if (id == "fx_gate_mute" && c->isButton)
        {
            auto* b = &c->button;
            c->ba.reset();                               // detach: we drive the param by hand
            b->setClickingTogglesState (false);
            b->setColour (juce::TextButton::buttonOnColourId, dl::orange);
            b->onStateChange = [this, b]
            {
                const bool down = b->isDown();
                b->setToggleState (down, juce::dontSendNotification);
                if (auto* p = proc.apvts.getParameter ("fx_gate_mute"))
                    p->setValueNotifyingHost (down ? 1.0f : 0.0f);
            };
        }
    }

    // SHIFT: nudge the whole sequence one step left / right (momentary)
    shiftL.setButtonText (juce::String::charToString ((juce::juce_wchar) 0x25C0));   // left triangle
    shiftR.setButtonText (juce::String::charToString ((juce::juce_wchar) 0x25B6));   // right triangle
    auto shiftRoll = [this] (int dir)
    {
        const int av = juce::jlimit (0, 4, activeVoice);
        const int L = viewedVoiceLen();
        std::vector<int> seq ((size_t) L), len ((size_t) L), acc ((size_t) L);
        for (int s = 0; s < L; ++s) { seq[(size_t) s] = proc.voiceSeq[av][s].load(); len[(size_t) s] = proc.voiceLen[av][s].load(); acc[(size_t) s] = proc.voiceAcc[av][s].load(); }
        for (int s = 0; s < L; ++s)
        {
            const int src = ((s - dir) % L + L) % L;              // rotate pitch, length AND accent together (stay aligned)
            proc.voiceSeq[av][s].store (seq[(size_t) src]);
            proc.voiceLen[av][s].store (juce::jmax (1, len[(size_t) src]));
            proc.voiceAcc[av][s].store (acc[(size_t) src]);
        }
        repaint();
    };
    shiftL.onClick = [shiftRoll] { shiftRoll (-1); };
    shiftR.onClick = [shiftRoll] { shiftRoll (1); };
    addAndMakeVisible (shiftL);
    addAndMakeVisible (shiftR);

    // SMP-page MUTE / SOLO: control the mixer's SMP (break) channel, so a change here
    // shows on the mixer and vice-versa. Shown only on the SMP page (see resized()).
    smpMuteBtn.setClickingTogglesState (true); smpMuteBtn.setColour (juce::TextButton::buttonOnColourId, dl::orange); makeBacklit (smpMuteBtn, 0xffdd88bb); addChildComponent (smpMuteBtn);
    smpSoloBtn.setClickingTogglesState (true); smpSoloBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff97a9eb)); makeBacklit (smpSoloBtn, 0xff96bbf0); addChildComponent (smpSoloBtn);  // SOLO = mid violet
    smpMuteAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "mixer_break_mute", smpMuteBtn);
    smpSoloAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "mixer_break_solo", smpSoloBtn);
    if (auto* vp = proc.apvts.getParameter ("roll_sample_view"))   // flip GRID/EDIT -> repaint the roll
        rollViewAttach = std::make_unique<juce::ParameterAttachment> (*vp, [this] (float) { repaint(); });

    // LENGTH encoder for the currently-selected voice (1..64), like the drum POLYMETER
    rollLenKnob.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    rollLenKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 14);
    rollLenKnob.setNumDecimalPlacesToDisplay (0);
    rollLenKnob.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v)); };
    rollLenKnob.valueFromTextFunction = [] (const juce::String& t) { return (double) t.getIntValue(); };
    rollLenKnob.setColour (juce::Slider::textBoxTextColourId, dl::ink);
    rollLenKnob.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::black.withAlpha (0.35f));
    rollLenKnob.setColour (juce::Slider::textBoxOutlineColourId, dl::phos.withAlpha (0.4f));
    addAndMakeVisible (rollLenKnob);
    rollLenCap.setText ("LENGTH", juce::dontSendNotification);
    rollLenCap.setJustificationType (juce::Justification::centred);
    rollLenCap.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)));
    rollLenCap.setColour (juce::Label::textColourId, dl::ink);
    addAndMakeVisible (rollLenCap);
    bindRollLenKnob();

    // GENERATE: NORMAL / ACID selector (button + 2 LEDs)
    if (auto* pa = proc.apvts.getParameter ("generate_acid"))
    {
        genModeSel = std::make_unique<LedSelector> (*pa, juce::StringArray { "NORMAL", "ACID" });
        addAndMakeVisible (*genModeSel);
    }
    // GENERATE: DENSITY on/off selector (button + 2 LEDs: OFF / ON). OFF plays the MIDI's exact
    // note positions; ON lets the DENSITY knob thin the line.
    if (auto* pd = proc.apvts.getParameter ("generate_dens_on"))
    {
        genDensSel = std::make_unique<LedSelector> (*pd, juce::StringArray { "OFF", "ON" });
        addAndMakeVisible (*genDensSel);
    }
    // GENERATE: play-once (1) / loop (infinity) buttons, driving generate_loop
    genLoopInf.setButtonText (juce::String::charToString ((juce::juce_wchar) 0x221E));  // infinity
    genLoopInf.getProperties().set ("bigGlyph", true);                                  // larger infinity symbol
    genOnce.setColour (juce::TextButton::buttonOnColourId, dl::orange);
    genLoopInf.setColour (juce::TextButton::buttonOnColourId, dl::orange);
    // GENERATE "1": momentary — lights only while the mouse is held, generates on the press
    genOnce.setClickingTogglesState (false);
    genOnce.onStateChange = [this]
    {
        const bool down = genOnce.isDown();
        genOnce.setToggleState (down, juce::dontSendNotification);     // orange light only while pressed
        if (down && ! genOnceDownPrev) { proc.generateNotes(); repaintDesign (rRollGrid); }
        genOnceDownPrev = down;
    };
    // infinity: loop-generate mode — a latching toggle. Stays lit after a click and keeps
    // generating a fresh pattern every loop cycle (handled in timerCallback) until clicked off.
    genLoopInf.setClickingTogglesState (true);
    if (auto* pl = proc.apvts.getParameter ("generate_loop"))
    {
        genLoopAttach = std::make_unique<juce::ParameterAttachment> (*pl,
            [this] (float v) { genLoopInf.setToggleState (v > 0.5f, juce::dontSendNotification); });
        genLoopAttach->sendInitialUpdate();
        genLoopInf.onClick = [this]
        {
            const bool on = genLoopInf.getToggleState();
            if (auto* p = proc.apvts.getParameter ("generate_loop"))
                p->setValueNotifyingHost (on ? 1.0f : 0.0f);
            if (on) { proc.generateNotes(); repaintDesign (rRollGrid); }   // generate once immediately on turn-on
            genLoopLastStep = proc.currentStep.load();               // arm the loop-wrap detector
        };
    }
    makeBacklit (genOnce);
    makeBacklit (genLoopInf);
    addAndMakeVisible (genOnce);
    addAndMakeVisible (genLoopInf);

    // FX REVERB: SPRING / PLATE type selector (button + 2 LEDs)
    if (auto* pt = proc.apvts.getParameter ("fx_reverb_type"))
    {
        revTypeSel = std::make_unique<LedSelector> (*pt, juce::StringArray { "SPRING", "PLATE" });
        addAndMakeVisible (*revTypeSel);
    }

    // TIME: STRAIGHT / TRIPLET / HALF as three square radio buttons (captions drawn above)
    for (auto* b : { &timeStraight, &timeTriplet, &timeHalf })
    { b->setButtonText (""); b->setColour (juce::TextButton::buttonOnColourId, dl::orange); makeBacklit (*b); addAndMakeVisible (*b); }
    timeStraight.getProperties().set ("noteglyph", 0);   // two 16th notes
    timeTriplet .getProperties().set ("noteglyph", 1);   // triplet (3 beamed notes + 3)
    timeHalf    .getProperties().set ("noteglyph", 2);   // half note
    if (auto* pt = proc.apvts.getParameter ("time_mode"))
    {
        timeModeAttach = std::make_unique<juce::ParameterAttachment> (*pt,
            [this] (float v) { const int i = (int) std::round (v);
                timeStraight.setToggleState (i == 0, juce::dontSendNotification);
                timeTriplet .setToggleState (i == 1, juce::dontSendNotification);
                timeHalf    .setToggleState (i == 2, juce::dontSendNotification); });
        timeModeAttach->sendInitialUpdate();
        auto setMode = [this] (float val) { if (auto* p = proc.apvts.getParameter ("time_mode"))
                                                p->setValueNotifyingHost (p->convertTo0to1 (val)); };
        timeStraight.onClick = [setMode] { setMode (0.0f); };
        timeTriplet .onClick = [setMode] { setMode (1.0f); };
        timeHalf    .onClick = [setMode] { setMode (2.0f); };
    }

    // CHORDS = Juno-60 switch selectors (shown only when the CHORDS voice is active)
    auto mkSel = [this] (const char* id, juce::StringArray opts, bool reversed = false) {
        if (auto* p = proc.apvts.getParameter (id)) {
            auto s = std::make_unique<LedSelector> (*p, std::move (opts));
            if (reversed) s->setReversed (true);
            addChildComponent (*s);
            synthSel[id] = std::move (s);
        } };
    mkSel ("break_loop_mode", { "LOOP", "SEQ" });     // BREAK page option selectors (button + LEDs)
    mkSel ("break_grid_mode", { "GRID", "EDIT" });
    mkSel ("break_pitch_algo", { "AK", "MDRN" });     // SMP pitch engine: Akai-grainy vs modern-clean
    mkSel ("roll_sample_view", { "GRID", "" });        // SAMPLE voice: EDIT = single button + LED (caption says EDIT)
    if (auto& s = synthSel["roll_sample_view"]) s->setHideFirst (true);   // EDIT lights when on
    mkSel ("chords_range",        { "16", "8", "4" }, true);   // low (16') at bottom, high (4') at top
    mkSel ("chords_pwm_mode",     { "L", "M", "E" });                // LFO / Manual / Envelope PWM source
    mkSel ("chords_env_polarity", { "+", "-" });
    mkSel ("chords_vca_mode",     { "ENV", "GATE" });
    mkSel ("chords_chorus",       { "OFF", "1", "2" });
    if (auto& s = synthSel["chords_chorus"]) s->setHideFirst (true);   // off = no LED lit
    mkSel ("chords_lfo_wave",     { "TRI", "SQR", "RND", "NOI" });   // SH-101 LFO waveshape
    mkSel ("chords_lfo_sync",     { "HZ", "SYNC" });                 // rate mode
    mkSel ("chords_lfo_trig",     { "FREE", "RET" });                // free-run / key retrigger


    // CHORDS PRESET dropdown (16 slots) + SAVE button
    for (int i = 1; i <= 16; ++i) chordsPresetBox.addItem ("PRESET " + juce::String (i), i);
    chordsPresetBox.setColour (juce::ComboBox::backgroundColourId, juce::Colours::black.withAlpha (0.45f));
    chordsPresetBox.setColour (juce::ComboBox::textColourId,       dl::ink);
    chordsPresetBox.setColour (juce::ComboBox::outlineColourId,    dl::phos.withAlpha (0.5f));
    chordsPresetBox.setColour (juce::ComboBox::arrowColourId,      dl::phos);
    addChildComponent (chordsPresetBox);
    chordsPresetAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        proc.apvts, "chords_preset", chordsPresetBox);

    // TAL-style preset NAME buttons: 5 voices + DRUMS + ROLL + whole-device STATE
    for (int v = 0; v < 8; ++v)
    {
        auto& b = presetNameBtn[v];
        b.setButtonText (presetCurName[v]);
        b.setColour (juce::TextButton::buttonColourId, dl::blue.withAlpha (0.30f));
        b.setColour (juce::TextButton::textColourOffId, dl::ink.brighter (0.4f));
        b.onClick = [this, v] { showPresetMenu (v); };
        makeBacklit (b);
        addChildComponent (b);
    }

    // BASS = TB-303 switch selectors + PRESET dropdown
    mkSel ("bass_wave",         { "SAW", "SQUARE" });
    for (const char* tid : { "bass_sustain", "bass_rr" }) {  // button + single ON LED (off = no light)
        mkSel (tid, { "OFF", "ON" });
        if (auto& s = synthSel[tid]) s->setHideFirst (true); }
    mkSel ("bass_mod", { "OFF", "" });                       // button + light only, no ON label
    if (auto& s = synthSel["bass_mod"]) s->setHideFirst (true);
    mkSel ("bass_osc", { "OFF", "" });                       // OSC2 enable: button + single LED, off = dark
    if (auto& s = synthSel["bass_osc"]) s->setHideFirst (true);
    mkSel ("bass_lfo1_sandh", { "SINE", "S&H" });            // FILTER-LFO shape
    mkSel ("bass_oct_jump",     { "OFF", "1", "2" });   // 1 / 2 LEDs; off = no light
    if (auto& s = synthSel["bass_oct_jump"]) s->setHideFirst (true);
    for (int i = 1; i <= 16; ++i) bassPresetBox.addItem ("PRESET " + juce::String (i), i);
    bassPresetBox.setColour (juce::ComboBox::backgroundColourId, juce::Colours::black.withAlpha (0.45f));
    bassPresetBox.setColour (juce::ComboBox::textColourId,       dl::ink);
    bassPresetBox.setColour (juce::ComboBox::outlineColourId,    dl::phos.withAlpha (0.5f));
    bassPresetBox.setColour (juce::ComboBox::arrowColourId,      dl::phos);
    addChildComponent (bassPresetBox);
    bassPresetAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        proc.apvts, "bass_preset", bassPresetBox);

    // MELODY = Juno-106 switch selectors + PRESET dropdown
    mkSel ("melody_range",    { "16", "8", "4", "2" }, true);   // low (16') at bottom, high (2') at top
    mkSel ("melody_lfo_wave", { "TRI", "SQR", "S&H", "NOI" });   // Max order: tri / square / sample&hold / noise
    mkSel ("melody_lfo_sync", { "HZ", "SYNC" });
    mkSel ("melody_lfo_clock",{ "FREE", "RET" });   // LFO trigger
    mkSel ("melody_tb_mode",  { "OFF", "" });        // TB MODE: single LED on/off
    if (auto& s = synthSel["melody_tb_mode"]) s->setHideFirst (true);
    mkSel ("melody_pwmsrc",   { "MAN", "LFO", "ENV" });   // Max: 0 manual, 1 LFO, 2 envelope
    mkSel ("melody_suboct",   { "-1", "-2", "2P" });   // -1oct sq / -2oct sq / -2oct 25% pulse
    mkSel ("melody_env_trig", { "GATE + TRIG", "GATE", "LFO" });
    mkSel ("melody_vca",      { "ENV", "GATE" });
    mkSel ("melody_transpose",{ "-12", "0", "+12" }, true);   // +12 at top, 0 middle, -12 at bottom
    mkSel ("melody_oct_jump", { "OFF", "1", "2" });
    if (auto& s = synthSel["melody_oct_jump"]) s->setHideFirst (true);

    // MELODY 2 selectors - mirror BASS (TB engine) and MELODY (SH engine) so the panels reuse
    mkSel ("melody_2_tb_wave", { "SAW", "SQUARE" });
    for (const char* tid : { "melody_2_tb_sustain", "melody_2_tb_rr" }) { mkSel (tid, { "OFF", "ON" }); if (auto& s = synthSel[tid]) s->setHideFirst (true); }
    mkSel ("melody_2_tb_mod", { "OFF", "" });        if (auto& s = synthSel["melody_2_tb_mod"]) s->setHideFirst (true);
    mkSel ("melody_2_tb_osc", { "OFF", "" });        if (auto& s = synthSel["melody_2_tb_osc"]) s->setHideFirst (true);
    mkSel ("melody_2_tb_lfo1_sandh", { "SINE", "S&H" });
    mkSel ("melody_2_tb_oct_jump", { "OFF", "1", "2" });   if (auto& s = synthSel["melody_2_tb_oct_jump"]) s->setHideFirst (true);
    mkSel ("melody_2_range",    { "16", "8", "4", "2" }, true);
    mkSel ("melody_2_lfo_wave", { "TRI", "SQR", "S&H", "NOI" });
    mkSel ("melody_2_lfo_sync", { "HZ", "SYNC" });
    mkSel ("melody_2_lfo_clock",{ "FREE", "RET" });
    mkSel ("melody_2_tb_mode",  { "OFF", "" });        if (auto& s = synthSel["melody_2_tb_mode"]) s->setHideFirst (true);
    mkSel ("melody_2_pwmsrc",   { "MAN", "LFO", "ENV" });
    mkSel ("melody_2_suboct",   { "-1", "-2", "2P" });
    mkSel ("melody_2_env_trig", { "GATE + TRIG", "GATE", "LFO" });
    mkSel ("melody_2_vca",      { "ENV", "GATE" });
    mkSel ("melody_2_transpose",{ "-12", "0", "+12" }, true);   // +12 at top, 0 middle, -12 at bottom (matches Melody)
    mkSel ("melody_2_oct_jump", { "OFF", "1", "2" });   if (auto& s = synthSel["melody_2_oct_jump"]) s->setHideFirst (true);
    for (int i = 1; i <= 16; ++i) melodyPresetBox.addItem ("PRESET " + juce::String (i), i);
    melodyPresetBox.setColour (juce::ComboBox::backgroundColourId, juce::Colours::black.withAlpha (0.45f));
    melodyPresetBox.setColour (juce::ComboBox::textColourId,       dl::ink);
    melodyPresetBox.setColour (juce::ComboBox::outlineColourId,    dl::phos.withAlpha (0.5f));
    melodyPresetBox.setColour (juce::ComboBox::arrowColourId,      dl::phos);
    addChildComponent (melodyPresetBox);
    melodyPresetAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        proc.apvts, "melody_preset", melodyPresetBox);

    // SAMPLE voice: sample player dressed as a (poly SH-101-style) synth voice
    mkSel ("sample_porta",    { "OFF", "" });        // PORTA: single LED on/off
    if (auto& s = synthSel["sample_porta"])    s->setHideFirst (true);
    mkSel ("sample_keytrack", { "OFF", "" });        // KEY TRK: single LED on/off
    if (auto& s = synthSel["sample_keytrack"]) s->setHideFirst (true);
    mkSel ("sample_poly",     { "POLY", "MONO" });   // POLY / MONO (no caption)
    mkSel ("sample_lfo_wave", { "TRI", "SAW", "SQR", "RND" });
    mkSel ("sample_lfo_sync", { "HZ", "SYNC" });
    mkSel ("sample_lfo_trig", { "FREE", "RET" });
    mkSel ("sample_loop",     { "OFF", "" });         // LOOP: single LED on/off
    if (auto& s = synthSel["sample_loop"])     s->setHideFirst (true);
    mkSel ("sample_reverse",  { "OFF", "" });         // REV: single LED on/off
    if (auto& s = synthSel["sample_reverse"])  s->setHideFirst (true);
    mkSel ("sample_env_trig", { "GATE + TRIG", "GATE", "LFO" });

    // SAMPLE instrument drop zone (piano roll)
    addChildComponent (rollSampler);
    rollSampler.onAssign = [this] (const juce::String& p) { proc.setRollSample (p); };
    rollSampler.setPath (proc.getRollSample());

    // ARP pattern dropdown
    arpPatternBox.addItemList ({ "UP", "DOWN", "UP/DN", "RANDOM", "CHORD" }, 1);
    arpPatternBox.setColour (juce::ComboBox::backgroundColourId, juce::Colours::black.withAlpha (0.45f));
    arpPatternBox.setColour (juce::ComboBox::textColourId,       dl::ink);
    arpPatternBox.setColour (juce::ComboBox::outlineColourId,    dl::phos.withAlpha (0.5f));
    arpPatternBox.setColour (juce::ComboBox::arrowColourId,      dl::phos);
    addAndMakeVisible (arpPatternBox);
    arpPatternAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "chords_arp_pattern", arpPatternBox);

    // ARP custom pattern: 8 clickable step LEDs (arp_step_1..8)
    {
        std::array<juce::RangedAudioParameter*, 8> sp { };
        for (int i = 0; i < 8; ++i)
            sp[i] = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter ("arp_step_" + juce::String (i + 1)));
        arpLeds = std::make_unique<ArpPatternLeds> (sp);
        addAndMakeVisible (*arpLeds);
    }

    // NORMAL / EUC multi-press LED switch (Virus-style)
    if (auto* ep = proc.apvts.getParameter ("drums_euclid"))
    {
        euclidSel = std::make_unique<LedSelector> (*ep, juce::StringArray { "NORMAL", "EUC" });
        addAndMakeVisible (*euclidSel);
        // re-label the density encoders (0-10 density <-> 1-16 Euclidean onsets) when NORMAL/EUC flips
        euclidDispAttach = std::make_unique<juce::ParameterAttachment> (*ep,
            [this] (float) { for (auto* c : ctls)
                                 if (juce::String (dlp::PARAMS[c->def].id).endsWith ("_density")) c->slider.updateText();
                             repaint(); });
    }

    // KIT DS / 9 / 8 / 7 / CUSTOM selector buttons above the drum grid
    addChildComponent (sampleSlots);                 // shown only in CUSTOM mode
    sampleSlots.onAssign = [this] (int slot, const juce::String& path) { proc.setCustomKitSample (slot, path); };
    loadCustomKit();                                 // restore any saved paths
    proc.addChangeListener (this);                   // refresh on host state restore
    if (auto* kp = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter ("drum_kit")))
    {
        static const char* kn[5] = { "KIT DS", "KIT 9", "KIT 8", "KIT 7", "CUSTOM" };
        for (int i = 0; i < 5; ++i)
        {
            auto* b = new juce::TextButton (kn[i]);
            if (i < 4) b->onClick = [this, kp, i] { customKit = false; customKitEdit = false; proc.uiCustomKit.store (false); kp->setValueNotifyingHost ((float) i / 3.0f); updateKitButtons(); resized(); repaint(); };
            else       b->onClick = [this]        { customKit = true;  customKitEdit = false; proc.uiCustomKit.store (true);  updateKitButtons(); resized(); repaint(); };   // show the grid with the purple custom layer; EDIT opens the drop-in screen
            makeBacklit (*b);
            addAndMakeVisible (b);
            kitBtns.add (b);
        }
        kitAttach = std::make_unique<juce::ParameterAttachment> (*kp, [this] (float) { updateKitButtons(); });
        kitAttach->sendInitialUpdate();
    }
    // CUSTOM-kit EDIT toggle (right of CUSTOM): LED on -> sample drop-in screen, off -> grid
    kitEditBtn = std::make_unique<juce::TextButton> ("EDIT");
    kitEditBtn->setClickingTogglesState (true);
    kitEditBtn->setColour (juce::TextButton::buttonOnColourId, dl::orange);   // lit LED when editing
    kitEditBtn->onClick = [this] { customKitEdit = kitEditBtn->getToggleState(); updateKitButtons(); resized(); repaint(); };
    makeBacklit (*kitEditBtn);
    addChildComponent (kitEditBtn.get());

    // TAPE varispeed/tape-stop buttons (visual parity with the Max; wired later)
    {
        // 0-4 stutter subdivisions, 5 PLAY, 6 STOP, 7 REV (SYNC removed)
        static const char* tb[8] = { "1 BAR", "1/2", "1/4", "1/8", "1/16",
                                     "PLAY", "STOP", "REV" };
        for (int i = 0; i < 8; ++i)
        {
            auto* b = new juce::TextButton (tb[i]);
            // 0-4 stutter + 7 REV are momentary (active while held); 5 PLAY / 6 STOP latch
            b->setClickingTogglesState (i == 5 || i == 6);
            // normal (unlit) background is the usual blue; the LIT colour goes on buttonOnColourId
            b->setColour (juce::TextButton::buttonColourId, dl::blue);
            b->setColour (juce::TextButton::buttonOnColourId,
                          i == 5 ? dl::green                       // PLAY lit = green
                        : i == 6 ? juce::Colour (0xffd585b1)       // STOP muted violet
                                 : dl::orange);                    // other transport active
            makeBacklit (*b, i == 5 ? 0xff90e7bf : i == 6 ? 0xfff392b0 : kBacklitWhite);   // PLAY / STOP distinct violet tones
            if (i >= 5) { b->getProperties().set ("xport", i == 5 ? 0 : i == 6 ? 1 : 3);  // PLAY / STOP / REV symbols
                          b->setButtonText (juce::String()); }
            tapeSlot.addAndMakeVisible (b);
            tapeBtns.add (b);
        }
        // 1 BAR / 1/2 / 1/4 / 1/8 / 1/16 = stutter subdivisions — hold to stutter, lights while held
        for (int i = 0; i < 5; ++i)
            tapeBtns[i]->onStateChange = [this, i]
            {
                const bool down = tapeBtns[i]->isDown();
                tapeBtns[i]->setToggleState (down, juce::dontSendNotification);   // light while held
                if (down || proc.uiTapeStutter.load() == i + 1) proc.uiTapeStutter.store (down ? (i + 1) : 0);
            };
        tapeBtns[5]->setToggleState (true, juce::dontSendNotification);   // PLAY lit by default
        tapeBtns[5]->onClick = [this] { proc.uiTapeStopped.store (false); proc.uiTapeRev.store (false); proc.uiTapeStutter.store (0);
                                        tapeBtns[6]->setToggleState (false, juce::dontSendNotification); startWellRain (true); };
        // STOP = latch: click engages the motor brake and stays lit; click again (or PLAY) releases
        tapeBtns[6]->onClick = [this] { proc.uiTapeStopped.store (tapeBtns[6]->getToggleState()); startWellRain (! tapeBtns[6]->getToggleState()); };
        // REV = momentary: engaged + lit only while the mouse is held down
        tapeBtns[7]->onStateChange = [this]
        {
            const bool down = tapeBtns[7]->isDown();
            tapeBtns[7]->setToggleState (down, juce::dontSendNotification);
            proc.uiTapeRev.store (down);
        };
    }

    // resizable: lock the aspect ratio and scale the whole UI to the window.
    // Start at 75% so it fits on smaller screens.
    setResizable (true, false);
    sizeConstrainer.setFixedAspectRatio ((double) kDesignW / (double) kDesignH);
    sizeConstrainer.setSizeLimits (kDesignW / 2, kDesignH / 2, kDesignW * 2, kDesignH * 2);
    setConstrainer (&sizeConstrainer);
    resizer = std::make_unique<juce::ResizableCornerComponent> (this, &sizeConstrainer);
    addAndMakeVisible (*resizer);

    // piano-roll playhead overlay: supply the current note area + cursor column, mirroring
    // the roll grid paint. The overlay draws/animates the cursor itself via its own vblank.
    // The piano-roll playhead is now drawn directly in paint() (see drawRoll block),
    // repainting the whole roll grid each frame - this avoids the partial-band repaint
    // corruption the overlay caused (notes flickering in/out behind the moving cursor).
    // The overlay stays as an inert, hidden child so its vblank object has a valid parent.
    addChildComponent (rollPlayhead);

    // the cassette reels read the DSP's accumulated tape angle, so they mirror the audio
    tapeDisplay.reelPhaseSource = [this] { return proc.uiReelPhase.load(); };

    setOpaque (true);   // editor fills its bounds -> JUCE skips compositing anything beneath it
    setSize ((int) (kDesignW * 0.75), (int) (kDesignH * 0.75));
    updateVisibility();
    wellRain.initialise (proc.uiRun.load(), proc.running.load(), proc.uiTapeStopped.load(), proc.uiSongRun.load());
    startTimerHz (30);

#if DL_USE_OPENGL
    // Offload the whole editor's 2D vector/gradient rendering to the GPU. The
    // software (CoreGraphics) renderer bogs down repainting this large UI on
    // Retina/HiDPI, starving the message thread so controls lag seconds behind
    // the audio. A GL context makes repaints cheap and keeps the UI responsive.
    //
    // Continuous repainting re-composites the cached component textures every
    // vblank. With setComponentPaintingEnabled(true) each component's paint() is
    // still only re-run when it's actually repainted (dirty), so this costs a
    // cheap GPU composite per frame - NOT a full re-paint. We need it because with
    // it OFF, partial repaint() of a sub-region (a placed note, the moving roll
    // cursor, the song PLAY button) is not reliably flushed to the GL surface,
    // which left notes invisible and the playhead smeared/frozen.
    openGLContext.setContinuousRepainting (true);
    openGLContext.attachTo (*this);
#endif
}

DigilordAudioProcessorEditor::~DigilordAudioProcessorEditor()
{
#if DL_USE_OPENGL
    openGLContext.detach();
#endif
    proc.removeChangeListener (this); setLookAndFeel (nullptr);
}

//==============================================================================
void DigilordAudioProcessorEditor::buildControls()
{
    for (int i = 0; i < dlp::NUM_PARAMS; ++i)
    {
        const auto& d = dlp::PARAMS[i];
        auto* c = new Ctl();
        c->def = i;
        c->isButton = (d.kind == dlp::Button);

        if (c->isButton)
        {
            c->button.setButtonText (d.label);
            c->button.setClickingTogglesState (true);
            c->button.setColour (juce::TextButton::buttonColourId, dl::blue);
            const bool isSolo = juce::String (d.id).contains ("solo");
            c->button.setColour (juce::TextButton::buttonOnColourId, isSolo ? juce::Colour (0xff97a9eb) : dl::orange);  // SOLO = mid violet
            addAndMakeVisible (c->button);
            c->ba = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
                proc.apvts, d.id, c->button);
        }
        else
        {
            c->slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
            c->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            c->slider.setMouseCursor (juce::MouseCursor::NormalCursor);   // keep the pointer an arrow, not an up/down drag cursor
            addAndMakeVisible (c->slider);
            c->label.setText (d.label, juce::dontSendNotification);
            c->label.setJustificationType (juce::Justification::centred);
            c->label.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)));
            c->label.setColour (juce::Label::textColourId, dl::ink);
            addAndMakeVisible (c->label);
            c->sa = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                proc.apvts, d.id, c->slider);
        }
        ctls.add (c);
    }
}

void DigilordAudioProcessorEditor::placeKnob (Ctl& c, juce::Rectangle<int> cell,
                                              int maxSz, int boxW, const char* label, int forcedLabH)
{
    const int boxH = 13;
    const juce::String ltxt = label ? juce::String (label) : c.label.getText();
    // forcedLabH lets a whole row share one caption height so the encoders line up
    const int labH = forcedLabH > 0 ? forcedLabH : (ltxt.containsChar ('\n') ? 20 : 11);
    const int availH = cell.getHeight() - boxH - labH;
    const int sz = juce::jmax (12, juce::jmin (juce::jmin (cell.getWidth(), availH), maxSz));
    c.showLabel = true;
    // caption pinned to the top of the cell (so a row's labels all align), body hugging below
    c.label.setBounds (cell.getX(), cell.getY(), cell.getWidth(), labH);
    c.label.setJustificationType (juce::Justification::centred);
    if (label) c.label.setText (label, juce::dontSendNotification);
    styleValueBox (c.slider, juce::jmin (cell.getWidth() - 4, boxW), boxH);
    // POLYMETER / length knobs read as whole step counts and snap to integers
    // (break_gate_length is a 0..1 duty and fx_gate_length is the 0-10 gate WIDTH -
    //  neither is a step count, so both keep their own 0-10 range/readout below)
    if (juce::String (dlp::PARAMS[c.def].id).endsWith ("_length")
        && juce::String (dlp::PARAMS[c.def].id) != "break_gate_length"
        && juce::String (dlp::PARAMS[c.def].id) != "fx_gate_length")
    {
        c.slider.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v)); };
        c.slider.setRange (1.0, (double) kSteps, 1.0);
        c.slider.updateText();
    }
    // TRANSPOSE SPEED reads clock divisions (styleValueBox above resets the text fn each layout,
    // so it must be re-installed here, not only in the constructor)
    if (juce::String (dlp::PARAMS[c.def].id) == "transpose_speed")
    {
        c.slider.textFromValueFunction = [] (double v) {
            static const char* d[5] = { "1/8", "1/4", "1/2", "1 BAR", "2 BAR" };
            return juce::String (d[juce::jlimit (0, 4, (int) std::round (v))]); };
        c.slider.updateText();
    }
    // HP-filter LFO rate reads in Hz (0..30)
    if (juce::String (dlp::PARAMS[c.def].id) == "bass_hp_lfo"
        || juce::String (dlp::PARAMS[c.def].id) == "melody_2_tb_hp_lfo")
    {
        c.slider.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " Hz"; };   // decimal Hz (0.1 .. 10.0)
        c.slider.updateText();
    }
    // DJ FILTER + RES: SMOOTH 0..10 (continuous sweep, like a synth filter), read to one decimal
    if (juce::String (dlp::PARAMS[c.def].id) == "dj_filter"
        || juce::String (dlp::PARAMS[c.def].id) == "dj_filter_reso")
    {
        c.slider.textFromValueFunction = [] (double v) { return juce::String (v, 1); };
        c.slider.updateText();
    }
    // DJ SOURCE reads DRUMS / SYNTHS / MIX (the encoder itself selects the source)
    if (juce::String (dlp::PARAMS[c.def].id) == "dj_source")
    {
        c.slider.setRange (0.0, 2.0, 1.0);
        c.slider.textFromValueFunction = [] (double v) -> juce::String
        { static const char* s[3] = { "DRUMS", "SYNTHS", "MIX" }; return s[juce::jlimit (0, 2, (int) std::round (v))]; };
        c.slider.updateText();
    }
    // GENERATE NOTES is a whole number of scale steps (1..12) - snap + integer readout
    if (juce::String (dlp::PARAMS[c.def].id) == "generate_notes")
    {
        c.slider.setRange (1.0, 12.0, 1.0);
        c.slider.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v)); };
        c.slider.updateText();
    }
    // GENERATE DENSITY reads as a whole number 0..10 (snaps in tenths of the 0..1 value)
    if (juce::String (dlp::PARAMS[c.def].id) == "generate_dens")
    {
        c.slider.setRange (0.0, 1.0, 0.1);
        c.slider.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v * 10.0)); };
        c.slider.updateText();
    }
    // SIDECHAIN HOLD + RELEASE + DEPTH read as whole numbers 0..10
    if (juce::String (dlp::PARAMS[c.def].id) == "sidechain_hold"
        || juce::String (dlp::PARAMS[c.def].id) == "sidechain_release"
        || juce::String (dlp::PARAMS[c.def].id) == "sidechain_depth")
    {
        c.slider.setRange (0.0, 10.0, 1.0);
        c.slider.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v)); };
        c.slider.updateText();
    }
    // MASTER KEY reads the 12 note names; SCALE reads the 5 scale names
    if (juce::String (dlp::PARAMS[c.def].id) == "master_key")
    {
        c.slider.textFromValueFunction = [] (double v) -> juce::String
        { static const char* n[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
          return n[juce::jlimit (0, 11, (int) std::round (v))]; };
        c.slider.updateText();
    }
    if (juce::String (dlp::PARAMS[c.def].id) == "master_scale")
    {
        c.slider.textFromValueFunction = [] (double v) -> juce::String
        { static const char* s[5] = { "PENTA","PHRYG","DORIAN","MAJOR","MINOR" };   // matches kDlScales
          return s[juce::jlimit (0, 4, (int) std::round (v))]; };
        c.slider.updateText();
    }
    // SMP GATE: RATE reads musical note divisions; LEN reads duty as a percentage
    if (juce::String (dlp::PARAMS[c.def].id) == "break_gate_rate")
    {
        c.slider.textFromValueFunction = [] (double v) -> juce::String
        { static const char* d[9] = { "1/2","1/4","1/4T","1/8","1/8T","1/16","1/16T","1/32","1/32T" };
          return d[juce::jlimit (0, 8, (int) std::round (v))]; };
        c.slider.updateText();
    }
    if (juce::String (dlp::PARAMS[c.def].id) == "break_gate_length")
    {
        c.slider.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v * 100.0)) + "%"; };
        c.slider.updateText();
    }
    // BOUNCE TIME: clock divisions when this voice's BOUNCE SYNC is on, else a free-time %
    if (juce::String (dlp::PARAMS[c.def].id).endsWith ("_bounce_time"))
    {
        const juce::String syncId = juce::String (dlp::PARAMS[c.def].id).dropLastCharacters (4) + "sync";
        c.slider.textFromValueFunction = [this, syncId] (double v) -> juce::String
        {
            if (auto* sp = proc.apvts.getRawParameterValue (syncId))
                if (sp->load() > 0.5f)
                {
                    static const char* d[9] = { "1/1","1/2","1/4","1/4T","1/8","1/8T","1/16","1/16T","1/32" };
                    return d[juce::jlimit (0, 8, (int) std::round (v * 8.0))];
                }
            return juce::String ((int) std::round (v * 100.0)) + "%";
        };
        c.slider.updateText();
    }
    // MELODY / MELODY 2 (SH-101) amount encoders read on a 1-10 integer scale (no decimals)
    {
        const juce::String pid (dlp::PARAMS[c.def].id);
        if (pid.startsWith ("melody_"))
        {
            juce::String suf = pid.fromFirstOccurrenceOf ("melody_", false, false);
            if (suf.startsWith ("2_")) suf = suf.substring (2);
            static const char* oneTen[] = { "pw","pwm","pls","saw","sub","noi","cutoff","reso",
                                            "env","keyf","a","d","s","r","glide","vib","vcf_mod" };
            bool match = false;
            for (auto* s : oneTen) if (suf == s) { match = true; break; }
            if (match)
            {
                const float lo = dlp::PARAMS[c.def].mn, hi = dlp::PARAMS[c.def].mx;
                c.slider.textFromValueFunction = [lo, hi] (double v)
                { return juce::String (juce::jlimit (0, 10, (int) std::round (10.0 * (v - lo) / (hi - lo)))); };
                c.slider.updateText();
            }
        }
    }
    // Device-wide: synth/FX amount encoders read on a 0-10 integer scale (no decimals).
    // Covers bass / sample / chords / reverb / delay / gate 0..1 knobs. EVERY encoders are
    // 1..8, pan is -1..1 etc. so they fall outside the 0..1 test and keep their own display.
    {
        const juce::String pid (dlp::PARAMS[c.def].id);
        const float lo = dlp::PARAMS[c.def].mn, hi = dlp::PARAMS[c.def].mx;
        const bool prefixed = pid.startsWith ("bass_") || pid.startsWith ("sample_")
                           || pid.startsWith ("chords_") || pid.startsWith ("fx_reverb_")
                           || pid.startsWith ("fx_tape_") || pid.startsWith ("fx_gate_");
        // ids with their own readout / meaningful units - never remap these
        const bool skip = pid == "chords_lfo_rate" || pid == "chords_volume"
                       || pid == "break_gate_length" || pid == "fx_tape_time"
                       || pid == "fx_gate_pattern"  || pid == "fx_gate_target";
        if (prefixed && ! skip && lo == 0.0f && hi == 1.0f)
        {
            c.slider.textFromValueFunction = [] (double v)
            { return juce::String (juce::jlimit (0, 10, (int) std::round (v * 10.0))); };
            c.slider.updateText();
        }
        // odd-range "amount" knobs the user wants on 0-10 too (scaled from their real range)
        else if (pid == "chords_hpf" || pid == "fx_reverb_decay"
              || pid == "fx_tape_feedback" || pid == "fx_gate_length" || pid == "fx_gate_depth")
        {
            c.slider.textFromValueFunction = [lo, hi] (double v)
            { return juce::String (juce::jlimit (0, 10, (int) std::round (10.0 * (v - lo) / (hi - lo)))); };
            c.slider.updateText();
        }
    }
    // FX GATE PATTERN reads as a clock division
    if (juce::String (dlp::PARAMS[c.def].id) == "fx_gate_pattern")
    {
        c.slider.textFromValueFunction = [] (double v) -> juce::String
        { static const char* d[14] = { "1/1","1/2.","1/2","1/4.","1/2T","1/4","1/8.","1/4T",
                                        "1/8","1/16.","1/8T","1/16","1/16T","1/32" };
          return d[juce::jlimit (0, 13, (int) std::round (v))]; };
        c.slider.updateText();
    }
    // CHORDS LFO RATE: clock division when SYNC is on, otherwise integer Hz
    if (juce::String (dlp::PARAMS[c.def].id) == "chords_lfo_rate")
    {
        c.slider.textFromValueFunction = [this] (double v) -> juce::String
        {
            if (proc.getParam ("chords_lfo_sync") > 0.5f)
            { static const char* d[6] = { "1/16","1/8","1/8.","1/4","1/2","1 bar" };
              return d[juce::jlimit (0, 5, (int) std::round (v * 5.0))]; }
            const int hz = juce::jlimit (0, 30, (int) std::round (0.1 * std::pow (300.0, v)));   // ~0..30 Hz
            return juce::String (hz) + " Hz";
        };
        c.slider.updateText();
    }
    // BREAKDOWN: SAVE SELECT (xfade_slot) and XFADE (xfade) read 1-4 (the 4 scene memories)
    if (juce::String (dlp::PARAMS[c.def].id) == "xfade_slot")
    { c.slider.textFromValueFunction = [] (double v) { return juce::String (juce::jlimit (1, 4, (int) std::round (v) + 1)); }; c.slider.updateText(); }
    if (juce::String (dlp::PARAMS[c.def].id) == "xfade")
    { c.slider.textFromValueFunction = [] (double v) { return juce::String (1 + juce::jlimit (0, 3, (int) std::round (v * 3.0))); }; c.slider.updateText(); }
    // ARP RATE reads as a clock division
    if (juce::String (dlp::PARAMS[c.def].id) == "arp_rate")
    {
        c.slider.textFromValueFunction = [] (double v) -> juce::String
        { static const char* d[6] = { "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16" };   // slow (left) -> fast (right)
          return d[juce::jlimit (0, 5, (int) std::round (v))]; };
        c.slider.updateText();
    }
    // CHORD MODE reads FREE / AUTO / DB
    if (juce::String (dlp::PARAMS[c.def].id) == "chords_auto_chord")
    {
        c.slider.textFromValueFunction = [] (double v) -> juce::String
        { static const char* m[3] = { "FREE", "AUTO", "DB" };
          return m[juce::jlimit (0, 2, (int) std::round (v))]; };
        c.slider.updateText();
    }
    // FX GATE TARGET reads MIX / MUSIC / SYNTHS (matches the Max enum)
    if (juce::String (dlp::PARAMS[c.def].id) == "fx_gate_target")
    {
        c.slider.textFromValueFunction = [] (double v) -> juce::String
        { static const char* t[3] = { "MIX", "MUSIC", "SYNTHS" };
          return t[juce::jlimit (0, 2, (int) std::round (v))]; };
        c.slider.updateText();
    }
    // DRUM DENSITY: in EUC mode the encoder reads the Euclidean onset count (1-16 per measure);
    // in NORMAL mode it reads the 0-10 density.
    if (juce::String (dlp::PARAMS[c.def].id).endsWith ("_density"))
    {
        c.slider.textFromValueFunction = [this] (double v) -> juce::String
        {
            if (proc.getParam ("drums_euclid") > 0.5f)
                return juce::String (DigilordAudioProcessor::euclidOnsets ((float) v * 0.1f));
            return juce::String (juce::jlimit (0, 10, (int) std::round (v)));
        };
        c.slider.updateText();
    }
    // Juno ENV encoders (ATTACK/DECAY/SUSTAIN/RELEASE) + VCF ENV read on a 0-10 scale
    {
        const juce::String pid (dlp::PARAMS[c.def].id);
        if (pid == "chords_attack" || pid == "chords_decay" || pid == "chords_sustain"
            || pid == "chords_release" || pid == "chords_vcf_env")
        {
            c.slider.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v * 10.0)); };
            c.slider.updateText();
        }
    }
    // SMP DIV (1-16 sample slices) and RND PITCH read as whole numbers, no decimals
    if (juce::String (dlp::PARAMS[c.def].id) == "break_divisions"
        || juce::String (dlp::PARAMS[c.def].id) == "break_random_pitch")
    {
        c.slider.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v)); };
        c.slider.updateText();
    }
    // DELAY TIME reads musical divisions when SYNC is on (incl. dotted), else ms
    if (juce::String (dlp::PARAMS[c.def].id) == "fx_tape_time")
    {
        c.slider.textFromValueFunction = [this] (double v) -> juce::String
        {
            const bool sync = proc.apvts.getRawParameterValue ("fx_tape_sync")->load() > 0.5f;
            if (sync) { static const char* div[6] = { "1/16", "1/8", "1/8.", "1/4", "1/4.", "1/2" };
                        return div[juce::jlimit (0, 5, (int) std::round (v))]; }
            return juce::String ((int) std::round ((0.05 + v / 5.0 * 0.75) * 1000.0)) + " ms";
        };
        c.slider.updateText();
    }
    const int bodyH = sz + boxH;
    c.slider.setBounds (juce::Rectangle<int> (0, 0, sz + 10, bodyH)
                            .withCentre ({ cell.getCentreX(), cell.getY() + labH + 1 + bodyH / 2 }));
}

std::vector<int> DigilordAudioProcessorEditor::group (const char* section, const char* grp) const
{
    std::vector<int> out;
    for (int i = 0; i < ctls.size(); ++i)
    {
        const auto& d = dlp::PARAMS[ctls[i]->def];
        if (juce::String (d.section) != section) continue;
        if (grp && juce::String (d.group) != grp) continue;
        if (juce::String (d.id).endsWith ("_steps")) continue;   // LENGTH boxes live in the piano-roll header
        out.push_back (i);
    }
    return out;
}

void DigilordAudioProcessorEditor::updateVisibility()
{
    const juce::String av = kVoiceSection[activeVoice];
    const juce::String ad = kDrumSection[juce::jlimit (0, 7, activeDrum)];
    for (auto* c : ctls)
    {
        const juce::String s = dlp::PARAMS[c->def].section;
        const juce::String cid = dlp::PARAMS[c->def].id;
        bool vis = true;
        if (s == "Tape" && scratchSlide >= 0.999f) vis = false;   // hidden when the SCRATCH deck is in
        else if (isVoice (s)) vis = (s == av);
        else if (isDrum (s)) vis = (activeDrum < 8 && s == ad);   // no per-drum controls on the SAMPLE page
        else if (s == "Drums") vis = (activeDrum < 8);            // group drum controls hide on the SMP page
        else if (s == "Drum")  vis = (activeDrum < 8);            // DRUM DRIVE/ACCENT etc. hide on the SMP page too
        // Break (SMP slicer) controls ONLY exist on the SMP page. They must hide on every drum
        // lane - otherwise, since they're only repositioned on the SMP page, they linger at their
        // stale SMP spot on a drum page (e.g. the BOUNCE/SYN/REV buttons showing under TIME).
        // The per-drum bounce is a separate per-lane param group (Kick/Snare/...), not "Break".
        if (s == "Break")
            vis = (activeDrum == 8);
        if (s == "Scratch") vis = false;                         // -> dedicated scratch-deck controls (LFO/RND/RECENTER)
        if (cid == "break_preset") vis = false;                  // -> BREAK PATTERN dropdown
        if (cid == "sidechain_target") vis = false;              // -> TARGET dropdown
        if (cid == "break_loop_mode" || cid == "break_grid_mode" || cid == "break_pitch_algo") vis = false;  // -> LED selectors
        if (cid == "drums_euclid") vis = false;            // represented by the LED switch instead
        if (cid == "drum_kit")     vis = false;            // represented by the KIT buttons instead
        if (cid == "drum_edit")    vis = false;            // removed — had no function
        if (cid.endsWith ("_on"))  vis = false;            // per-drum ON removed from the drum area
        if (cid == "generate_dens_on") vis = false;        // -> DENS OFF/ON LED selector
        if (cid.startsWith ("arp_step") || cid.startsWith ("arp_repeat")) vis = false;  // -> ArpPatternLeds
        if (cid == "chords_arp" || cid == "chords_auto_chord") vis = true;   // ARP ON + AUTO CHORD buttons
        if (cid == "chords_arp_pattern") vis = false;              // -> ARP pattern dropdown
        if (cid == "roll_view") vis = false;                       // VIEW hidden in the Max piano roll
        if (cid == "roll_page") vis = false;                       // -> PAGE LED selector
        if (cid.endsWith ("_steps")) vis = true;                   // LENGTH boxes always shown (all 4 voices)
        if (cid == "generate_acid")    vis = false;                // -> NORMAL/ACID LED selector
        if (cid == "generate_loop")    vis = false;                // -> 1 / infinity buttons
        if (cid == "generate_arrange") vis = false;                // not surfaced in the Max generate panel
        if (cid == "fx_reverb_type")   vis = false;                // -> SPRING/PLATE LED selector
        if (cid == "time_mode")        vis = false;                // -> STRAIGHT/TRIPLET/HALF selector
        // CHORDS Juno switches are drawn as LED selectors; octave/porta-on dropped
        if (cid == "chords_range" || cid == "chords_pwm_mode" || cid == "chords_env_polarity"
            || cid == "chords_vca_mode" || cid == "chords_chorus") vis = false;
        if (cid == "chords_porta_on" || cid == "chords_octave" || cid == "chords_pano") vis = false;
        if (cid == "chords_volume") vis = false;                   // VCA LEVEL is the voice volume
        if (cid == "chords_preset") vis = false;                   // -> PRESET dropdown
        if (cid == "drums_preset")  vis = false;                   // -> PATTERN dropdown
        if (cid == "drums_preset_store") vis = false;              // -> file pattern name button
        if (cid == "chords_lfo_wave" || cid == "chords_lfo_sync" || cid == "chords_lfo_trig")
            vis = false;                                           // -> SH-101 LFO selectors
        // BASS (TB-303) switches rendered as selectors / dropdown
        if (cid == "bass_wave" || cid == "bass_osc" || cid == "bass_sustain" || cid == "bass_rr"
            || cid == "bass_oct_jump" || cid == "bass_lfo1_sandh" || cid == "bass_mod"
            || cid == "bass_preset") vis = false;
        // MELODY (Juno-106) switches rendered as selectors / dropdown
        if (cid == "melody_range" || cid == "melody_lfo_wave" || cid == "melody_lfo_sync"
            || cid == "melody_lfo_clock" || cid == "melody_tb_mode" || cid == "melody_pwmsrc"
            || cid == "melody_suboct" || cid == "melody_env_trig" || cid == "melody_vca"
            || cid == "melody_transpose" || cid == "melody_oct_jump" || cid == "melody_preset") vis = false;
        // SAMPLE voice switches rendered as LED selectors
        if (cid == "sample_porta" || cid == "sample_keytrack" || cid == "sample_lfo_wave"
            || cid == "sample_lfo_sync" || cid == "sample_lfo_trig" || cid == "sample_loop"
            || cid == "sample_reverse" || cid == "sample_env_trig"
            || cid == "sample_poly") vis = false;
        // MEL2 / SAMPLE slot presets replaced by the TAL-style preset NAME button
        if (cid == "melody_2_preset" || cid == "melody_2_preset_store"
            || cid == "sample_preset" || cid == "sample_preset_store") vis = false;
        // per-synth SAVE buttons removed: saving lives in the preset-name dropdown now
        if (cid == "chords_preset_store" || cid == "bass_preset_store"
            || cid == "melody_preset_store") vis = false;
        // MELODY 2 shares voice 3 between two engines (SH = melody_2_*, TB = melody_2_tb_*).
        // Show only the loaded engine's knobs/buttons so the other engine's controls don't linger
        // at their stale positions when swapping. (LENGTH box is common to both, leave it alone.)
        // MUTE / SOLO / ENGINE / VOICE belong to the voice, not to either engine, so they stay
        // visible in both engines (both layouts place them under the SH-side ids).
        if (activeVoice == 3 && cid.startsWith ("melody_2_") && ! cid.endsWith ("_steps")
            && cid != "melody_2_mute" && cid != "melody_2_solo"
            && cid != "melody_2_engine" && cid != "melody_2_voice")
        {
            const bool tbEng = proc.apvts.getRawParameterValue ("melody_2_engine")->load() > 0.5f;
            vis = vis && (cid.startsWith ("melody_2_tb_") ? tbEng : ! tbEng);
        }
        c->slider.setVisible (vis && ! c->isButton);
        c->label .setVisible (vis && ! c->isButton && c->showLabel);
        c->button.setVisible (vis && c->isButton);
    }
    if (euclidSel) euclidSel->setVisible (activeDrum < 8);   // NORMAL/EUC belongs to the drum pages, not SMP
    const bool m2tbEng = proc.apvts.getRawParameterValue ("melody_2_engine")->load() > 0.5f;   // Melody 2 TB engine
    for (auto& kv : synthSel)
        if (kv.second)
        {
            const bool m2    = kv.first.startsWith ("melody_2_");
            const bool m2tb  = kv.first.startsWith ("melody_2_tb_");
            kv.second->setVisible ((activeVoice == 0 && kv.first.startsWith ("chords_"))
                                || (activeVoice == 1 && kv.first.startsWith ("bass_"))
                                || (activeVoice == 2 && kv.first.startsWith ("melody_") && ! m2)
                                || (activeVoice == 3 && (m2tb ? m2tbEng : (m2 && ! m2tbEng)))   // only the active engine's
                                || (activeVoice == kSampleVoice && kv.first.startsWith ("sample_"))
                                || (activeVoice == kSampleVoice && kv.first == "roll_sample_view")
                                || (activeDrum == 8 && kv.first.startsWith ("break_")));
        }
    for (auto& kv : synthToggle)
        if (kv.second) kv.second->setVisible ((activeVoice == 0 && kv.first.startsWith ("chords_"))
                                           || (activeVoice == 1 && kv.first.startsWith ("bass_")));
    chordsPresetBox.setVisible (false);   // replaced by the TAL-style preset NAME button
    bassPresetBox.setVisible   (false);
    melodyPresetBox.setVisible (false);
    for (int v = 0; v < 5; ++v) presetNameBtn[v].setVisible (activeVoice == v);
    presetNameBtn[kRollPreset].setVisible (true);   // ROLL pattern name: always shown in the roll column
    presetNameBtn[kStatePreset].setVisible (true);  // whole-device STATE name: always in the top bar
    if (auto* c = [this]() -> Ctl* { for (auto* x : ctls) if (juce::String (dlp::PARAMS[x->def].id) == "song_save") return x; return nullptr; }())
        c->button.setVisible (false);               // old momentary SAVE superseded by the state button
    // presetNameBtn[kDrumPreset] visibility is handled in resized() (drum page vs SMP page)
    for (int i = 0; i < voiceSel.size(); ++i)
        voiceSel[i]->setColour (juce::TextButton::buttonColourId,
                                i == activeVoice ? dl::orange : dl::blue);
    for (int i = 0; i < drumSel.size(); ++i)
        drumSel[i]->setColour (juce::TextButton::buttonColourId,
                               i == activeDrum ? dl::orange : dl::blue);
}

void DigilordAudioProcessorEditor::updateKitButtons()
{
    int kv = 0;
    if (auto* p = proc.apvts.getRawParameterValue ("drum_kit")) kv = juce::jlimit (0, 3, (int) std::round (p->load()));
    for (int i = 0; i < kitBtns.size(); ++i)
    {
        const bool on = customKit ? (i == 4) : (i == kv);
        kitBtns[i]->setColour (juce::TextButton::buttonColourId, on ? dl::orange : dl::blue);
    }
}

void DigilordAudioProcessorEditor::loadCustomKit()
{
    for (int i = 0; i < DigilordAudioProcessor::kCustomKitSlots; ++i)
        sampleSlots.setSlotPath (i, proc.getCustomKitSample (i));
}

void DigilordAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    loadCustomKit();                 // host restored project state
    rollSampler.setPath (proc.getRollSample());
    // a drum-pattern load (or host state restore) may change the chosen KIT: mirror the CUSTOM
    // flag back into the editor so the KIT buttons and grid/EDIT view follow it.
    const bool ck = proc.uiCustomKit.load();
    if (ck != customKit) { customKit = ck; if (! ck) customKitEdit = false; updateKitButtons(); resized(); repaint(); }
    else updateKitButtons();
}

//==============================================================================
void DigilordAudioProcessorEditor::layoutGroup (const std::vector<int>& idx,
                                                juce::Rectangle<int> area, int cols)
{
    if (idx.empty()) return;
    cols = juce::jmax (1, cols);
    const int rows = ((int) idx.size() + cols - 1) / cols;
    const int cw = area.getWidth() / cols;
    const int rh = area.getHeight() / juce::jmax (1, rows);
    // a row's caption height = the tallest caption in that row, so every encoder on the
    // row lines up even when one label wraps to two lines (e.g. TIME / STRETCH)
    std::vector<int> rowLabH ((size_t) rows, 11);
    for (int n = 0; n < (int) idx.size(); ++n)
        if (! ctls[idx[n]]->isButton && ctls[idx[n]]->label.getText().containsChar ('\n'))
            rowLabH[(size_t) (n / cols)] = 20;
    for (int n = 0; n < (int) idx.size(); ++n)
    {
        const int r = n / cols, col = n % cols;
        juce::Rectangle<int> cell (area.getX() + col * cw, area.getY() + r * rh, cw, rh);
        auto* c = ctls[idx[n]];
        if (c->isButton)
        {
            auto b = cell.reduced (3);
            c->button.setBounds (b.withSizeKeepingCentre (juce::jmin (b.getWidth(), 76),
                                                          juce::jmin (b.getHeight(), 20)));
        }
        else
        {
            placeKnob (*c, cell, 36, 48, nullptr, rowLabH[(size_t) r]);   // label hugs the encoder; row-aligned
        }
    }
}

void DigilordAudioProcessorEditor::resized()
{
    gPanels.clear();
    const int top = 66;

    // ---- SONG MODE controls in the top bar, right of the DIGILORD logo/version ----
    {
        auto findCtl = [this] (const char* id) -> Ctl* {
            for (auto* c : ctls) if (juce::String (dlp::PARAMS[c->def].id) == id) return c; return nullptr; };
        const int sy = 20;                       // vertically centred in the 6..60 header band
        int sx = 630;                            // just past the logo + version readout
        if (auto* sm = findCtl ("song_mode"))
        { if (sm->isButton) { sm->button.setButtonText ("SONG MODE"); sm->button.setBounds (sx, sy, 112, 26); } }
        sx += 122;
        rSongPatTop = { sx, sy, 70, 26 };         // PATTERN / named-state box (painted) + draggable value
        if (auto* sp = findCtl ("song_pattern"))
        { sp->showLabel = false;
          sp->slider.setSliderStyle (juce::Slider::LinearBarVertical);
          sp->slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 22);
          sp->slider.setColour (juce::Slider::backgroundColourId, juce::Colours::transparentBlack);
          sp->slider.setColour (juce::Slider::thumbColourId,      juce::Colours::transparentBlack);
          sp->slider.setColour (juce::Slider::trackColourId,      juce::Colours::transparentBlack);
          sp->slider.setColour (juce::Slider::textBoxTextColourId,       dl::ink);
          sp->slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
          sp->slider.setColour (juce::Slider::textBoxOutlineColourId,    juce::Colours::transparentBlack);
          sp->slider.setBounds (rSongPatTop); }
        sx += 80;
        // whole-device STATE name button (TAL-style: Save/Load/Show Folder + browse .digistate)
        rSongStateCap = { sx, sy - 11, 150, 10 };
        presetNameBtn[kStatePreset].setBounds (sx, sy, 150, 26);
        // the old momentary SAVE is superseded by the state button; park it off-screen + hidden
        if (auto* ss = findCtl ("song_save")) { if (ss->isButton) ss->button.setBounds (-100, -100, 10, 10); }
    }

    auto layBox = [this] (const juce::String& title, juce::Rectangle<int> r,
                          const std::vector<int>& idx, int cols)
    {
        gPanels.push_back ({ r, title });
        auto body = r.reduced (7); body.removeFromTop (16);
        layoutGroup (idx, body, cols);
    };
    auto grp = [this] (const char* sec, std::initializer_list<const char*> extra = {})
    {
        std::vector<int> v = group (sec);
        for (auto* e : extra) for (int i : group (e)) v.push_back (i);
        return v;
    };
    // lay voice sub-groups horizontally across a band (width proportional to count)
    auto layVoiceBand = [this] (juce::Rectangle<int> band,
                                std::vector<std::pair<const char*, const char*>> groups)
    {
        std::vector<std::vector<int>> gs; int total = 0;
        for (auto& gp : groups) { gs.push_back (group (kVoiceSection[activeVoice], gp.first)); total += (int) gs.back().size(); }
        if (total < 1) total = 1;
        int x = band.getX();
        for (size_t k = 0; k < groups.size(); ++k)
        {
            if (gs[k].empty()) continue;
            int w = juce::jmax (72, band.getWidth() * (int) gs[k].size() / total);
            if (x + w > band.getRight()) w = band.getRight() - x;
            juce::Rectangle<int> sub (x, band.getY(), w, band.getHeight());
            if (juce::String (groups[k].second).isNotEmpty()) gPanels.push_back ({ sub.reduced (1), groups[k].second });
            auto body = sub.reduced (4); body.removeFromTop (12);
            const int cnt = (int) gs[k].size();
            const int cols = (cnt <= 3) ? cnt : (cnt + 1) / 2;   // wrap into ~2 rows of knobs
            layoutGroup (gs[k], body, cols);
            x += w;
        }
    };

    // CHORDS voice laid out as a Juno-60: LFO / DCO / HPF / VCF / VCA / ENV / CHORUS
    // sub-panels, with switch params shown as Virus-style LED selectors.
    auto layChordsJuno = [this] (juce::Rectangle<int> band)
    {
        synthCaps.clear();
        auto cid = [this] (const char* id) -> int {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) return i;
            return -1; };
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const char* id, juce::Rectangle<int> cell, const char* lov) {
            int ip = -1; for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { ip = i; break; }
            if (ip < 0) return; placeKnob (*ctls[ip], cell, 36, 48, lov); };
        auto putSel = [this] (const char* id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? 11 : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;    // centre the button+LED block in the cell
            // caption centred over the full cell (content is centred too), so it sits over the control without clipping
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            auto body = juce::Rectangle<int> (bx, cell.getY() + labH + 1, cwid,
                                              juce::jmin (cell.getHeight() - labH - 1, selH));
            it->second->setBounds (body); };
        auto twoRows = [] (juce::Rectangle<int> bd, int& topH) {
            topH = bd.getHeight() / 2; };
        auto putBtnLocal = [this] (const char* id, juce::Rectangle<int> r, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r); } return; } };

        // widths tuned to fill the ~1046px band
        // HEADER: MUTE / SOLO / PRESET dropdown + SAVE / VOICES
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          putBtnLocal ("chords_mute", rowM.removeFromLeft (rowM.getWidth() / 2).reduced (2, 1), "MUTE");
          putBtnLocal ("chords_solo", rowM.reduced (2, 1), "SOLO");
          bd.removeFromTop (4);
          bd.removeFromTop (11);   // (preset dropdown already shows the name)
          { auto pr = bd.removeFromTop (22).reduced (2, 0); chordsPresetBox.setBounds (pr); presetNameBtn[0].setBounds (pr); }
          bd.removeFromTop (4);
          knob ("chords_voices_ui", bd.removeFromTop (juce::jmin (bd.getHeight(), 60)), "VOICES"); }
        // PORTAMENTO: amount (turning it up turns it on) + glide time
        { auto bd = panel ("PORTA", 88);
          knob ("chords_portamento", bd.removeFromTop (bd.getHeight() / 2), "PORTA");
          knob ("chords_porta_time", bd, "TIME"); }
        // LFO (SH-101): RATE / DELAY knobs + WAVE (4-LED) / SYNC (HZ·SYNC) / TRIG (FREE·RET) selectors
        { auto bd = panel ("LFO", 166);
          auto left = bd.removeFromLeft (56);
          { int h = left.getHeight() / 2;
            knob ("chords_lfo_rate",  left.removeFromTop (h), "RATE");
            knob ("chords_lfo_delay", left, "DELAY"); }
          auto top2 = bd.removeFromTop (bd.getHeight() / 2);
          putSel ("chords_lfo_wave", top2, "WAVE");
          putSel ("chords_lfo_sync", bd.removeFromTop (bd.getHeight() / 2), "SYNC");
          putSel ("chords_lfo_trig", bd, "TRIG"); }
        // DCO: RANGE sel, DCO LFO, PWM, PWM MODE / PULSE, SAW, SUB, NOISE
        // row1 gives the LED selectors (RANGE / PWM MOD) wider columns so their labels fit
        { auto bd = panel ("DCO", 208); int h; twoRows (bd, h);
          auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int selW = 50, kW = (r1.getWidth() - 2 * selW) / 2;
          putSel ("chords_range",    { r1.getX(),                 r1.getY(), selW, r1.getHeight() }, "RANGE");
          knob   ("chords_dco_lfo",  { r1.getX() + selW,          r1.getY(), kW,   r1.getHeight() }, "LFO");
          knob   ("chords_pwm",      { r1.getX() + selW + kW,     r1.getY(), kW,   r1.getHeight() }, "PWM");
          putSel ("chords_pwm_mode", { r1.getRight() - selW,      r1.getY(), selW, r1.getHeight() }, "PWM MOD");
          const int cw = r2.getWidth() / 4;
          knob   ("chords_pulse",    { r2.getX(),          r2.getY(), cw, r2.getHeight() }, "PULSE");
          knob   ("chords_saw",      { r2.getX() + cw,     r2.getY(), cw, r2.getHeight() }, "SAW");
          knob   ("chords_sub",      { r2.getX() + 2 * cw, r2.getY(), cw, r2.getHeight() }, "SUB");
          knob   ("chords_noise",    { r2.getX() + 3 * cw, r2.getY(), cw, r2.getHeight() }, "NOISE"); }
        // HPF: smooth cutoff + resonance
        { auto bd = panel ("HPF", 92); int h; twoRows (bd, h);
          knob ("chords_hpf",     bd.removeFromTop (h), "FREQ");
          knob ("chords_hpf_res", bd, "RES"); }
        // VCF: FREQ / RES / KYBD + ENV / LFO / ENV POL
        { auto bd = panel ("VCF", 172); int h; twoRows (bd, h);
          auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          knob   ("chords_vcf_freq",     { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "FREQ");
          knob   ("chords_vcf_res",      { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "RES");
          knob   ("chords_vcf_kybd",     { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "KYBD");
          knob   ("chords_vcf_env",      { r2.getX(),          r2.getY(), cw, r2.getHeight() }, "ENV");
          putSel ("chords_env_polarity", { r2.getX() + cw,     r2.getY(), cw, r2.getHeight() }, "POL");
          knob   ("chords_vcf_lfo",      { r2.getX() + 2 * cw, r2.getY(), cw, r2.getHeight() }, "LFO"); }
        // VCA: MODE selector + LEVEL (VCA level is the voice volume; no separate VOLUME)
        { auto bd = panel ("VCA", 92);
          putSel ("chords_vca_mode", bd.removeFromTop (bd.getHeight() / 2), "MODE");
          knob   ("chords_vca_level", bd, "LEVEL"); }
        // ENV: A D S R
        { auto bd = panel ("ENV", 122);
          const int cw = bd.getWidth() / 4;
          knob ("chords_attack",  { bd.getX(),          bd.getY(), cw, bd.getHeight() }, "A");
          knob ("chords_decay",   { bd.getX() + cw,     bd.getY(), cw, bd.getHeight() }, "D");
          knob ("chords_sustain", { bd.getX() + 2 * cw, bd.getY(), cw, bd.getHeight() }, "S");
          knob ("chords_release", { bd.getX() + 3 * cw, bd.getY(), cw, bd.getHeight() }, "R"); }
        // CHORUS
        { auto bd = panel ("CHORUS", 56);
          putSel ("chords_chorus", bd.withSizeKeepingCentre (bd.getWidth(), juce::jmin (bd.getHeight(), 60)), ""); }
        juce::ignoreUnused (cid);
    };

    // BASS laid out as a TB-303: HEADER / OSC / VCF / HPF / ENV / PATTERN / MOD / AMP
    auto layBassTB303 = [this] (juce::Rectangle<int> band)
    {
        synthCaps.clear();
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const char* id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 48, lov); return; } };
        auto putSel = [this] (const char* id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? 11 : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;    // centre the button+LED block in the cell
            // caption centred over the full cell (content is centred too), so it sits over the control without clipping
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            auto body = juce::Rectangle<int> (bx, cell.getY() + labH + 1, cwid,
                                              juce::jmin (cell.getHeight() - labH - 1, selH));
            it->second->setBounds (body); };
        auto putBtnLocal = [this] (const char* id, juce::Rectangle<int> r, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };

        // HEADER: MUTE / SOLO / PRESET dropdown + SAVE
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          putBtnLocal ("bass_mute", rowM.removeFromLeft (rowM.getWidth() / 2).reduced (2, 1), "MUTE");
          putBtnLocal ("bass_solo", rowM.reduced (2, 1), "SOLO");
          bd.removeFromTop (6);
          bd.removeFromTop (11);   // (preset dropdown already shows the name)
          { auto pr = bd.removeFromTop (22).reduced (2, 0); bassPresetBox.setBounds (pr); presetNameBtn[1].setBounds (pr); } }
        // OSC: WAVE (SAW/SQUARE) + OSC2 PITCH + OCT JUMP/SUSTAIN/RR pattern controls
        { auto bd = panel ("OSC", 330);
          // left column: WAVE (upper left); OSC2 on/off + OSC2 PITCH (lower left)
          auto leftCol = bd.removeFromLeft (112);
          { int lh = half (leftCol);
            putSel ("bass_wave", leftCol.removeFromTop (lh), "WAVE");
            auto sw = leftCol.removeFromLeft (46);          // OSC2 on/off button + LED (left)
            putSel ("bass_osc", sw, "OSC 2");
            knob   ("bass_osc2_pitch", leftCol, "PITCH"); } // encoder moved right, just enough room
          // right area: OCT JUMP + EVERY + PAN on top; SUSTAIN + EVERY + RR below
          int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          putSel ("bass_oct_jump",       { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "OCT JUMP");
          knob   ("bass_oct_jump_every", { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "EVERY");
          knob   ("bass_pano",           { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "PAN");
          putSel ("bass_sustain",        { r2.getX(),          r2.getY(), cw, r2.getHeight() }, "SUSTAIN");
          knob   ("bass_sustain_every",  { r2.getX() + cw,     r2.getY(), cw, r2.getHeight() }, "EVERY");
          putSel ("bass_rr",             { r2.getX() + 2 * cw, r2.getY(), cw, r2.getHeight() }, "RR"); }
        // VCF: aligned 3-col grid — CUTOFF + MOD on top; RESO / ENV MOD / DRIVE below
        { auto bd = panel ("VCF", 170); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          knob   ("bass_cutoff", { r1.getX(),      r1.getY(), cw, r1.getHeight() }, "CUTOFF");
          putSel ("bass_mod",    { r1.getX() + cw, r1.getY(), cw, r1.getHeight() }, "MOD");
          knob   ("bass_reso",    { r2.getX(),           r2.getY(), cw, r2.getHeight() }, "RESO");
          knob   ("bass_env_mod", { r2.getX() + cw,      r2.getY(), cw, r2.getHeight() }, "ENV MOD");
          knob   ("bass_drive",   { r2.getX() + 2 * cw,  r2.getY(), cw, r2.getHeight() }, "DRIVE"); }
        // HPF: HPF / HP RES / HP LFO / HP DEPTH (2x2)
        { auto bd = panel ("HPF", 170); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 2;
          knob ("bass_hpf",      { r1.getX(),      r1.getY(), cw, r1.getHeight() }, "FREQ");
          knob ("bass_hp_res",   { r1.getX() + cw, r1.getY(), cw, r1.getHeight() }, "RES");
          knob ("bass_hp_lfo",   { r2.getX(),      r2.getY(), cw, r2.getHeight() }, "LFO");
          knob ("bass_hp_depth", { r2.getX() + cw, r2.getY(), cw, r2.getHeight() }, "DEPTH"); }
        // ENV: DECAY / ACCENT / SLIDE stacked in a column
        { auto bd = panel ("ENV", 90); const int rh = bd.getHeight() / 3;
          knob ("bass_decay",  { bd.getX(), bd.getY(),            bd.getWidth(), rh }, "DECAY");
          knob ("bass_accent", { bd.getX(), bd.getY() + rh,       bd.getWidth(), rh }, "ACCENT");
          knob ("bass_slide",  { bd.getX(), bd.getY() + 2 * rh,   bd.getWidth(), rh }, "SLIDE"); }
        // MOD: FILTER on top (RATE / AMT / SINE·S&H), RESONANCE at the bottom (RATE / AMT)
        { auto bd = panel ("MOD", 150);
          auto topH = bd.removeFromTop (bd.getHeight() / 2); auto botH = bd;
          { synthCaps.push_back ({ topH.removeFromTop (13), "FILTER" });
            const int cw = topH.getWidth() / 3;
            knob   ("bass_lfo1_rate",  { topH.getX(),          topH.getY(), cw, topH.getHeight() }, "RATE");
            knob   ("bass_lfo1_amt",   { topH.getX() + cw,     topH.getY(), cw, topH.getHeight() }, "AMT");
            putSel ("bass_lfo1_sandh", { topH.getX() + 2 * cw, topH.getY(), cw, topH.getHeight() }, ""); }
          { synthCaps.push_back ({ botH.removeFromTop (13), "RESONANCE" });
            const int cw = botH.getWidth() / 3;
            knob ("bass_lfo2_rate", { botH.getX(),      botH.getY(), cw, botH.getHeight() }, "RATE");
            knob ("bass_lfo2_amt",  { botH.getX() + cw, botH.getY(), cw, botH.getHeight() }, "AMT"); } }
        // AMP: VOL + OVERDRIVE (guitar-pedal overdrive)
        { auto bd = panel ("AMP", 86); const int rh = bd.getHeight() / 2;
          knob ("bass_volume",    { bd.getX(), bd.getY(),      bd.getWidth(), rh }, "VOL");
          knob ("bass_overdrive", { bd.getX(), bd.getY() + rh, bd.getWidth(), rh }, "OD"); }
    };

    // MELODY laid out as a Juno-106: HEADER / LFO / DCO / VCF / ENV / VCA (first pass)
    auto layMelody = [this] (juce::Rectangle<int> band)
    {
        synthCaps.clear();
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const char* id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 46, lov); return; } };
        auto putSel = [this] (const char* id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? 11 : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            it->second->setBounds ({ bx, cell.getY() + labH + 1, cwid, juce::jmin (cell.getHeight() - labH - 1, selH) }); };
        auto putBtnLocal = [this] (const char* id, juce::Rectangle<int> r, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };

        // HEADER
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          putBtnLocal ("melody_mute", rowM.removeFromLeft (rowM.getWidth() / 2).reduced (2, 1), "MUTE");
          putBtnLocal ("melody_solo", rowM.reduced (2, 1), "SOLO");
          bd.removeFromTop (6);
          bd.removeFromTop (11);   // (preset dropdown already shows the name)
          { auto pr = bd.removeFromTop (22).reduced (2, 0); melodyPresetBox.setBounds (pr); presetNameBtn[2].setBounds (pr); } }
        // TUNE: PORTA/TRANSP, OCT JUMP/EVERY and TB MODE stacked (oscillator OCTAVE now lives in VCO)
        { auto bd = panel ("TUNE", 112);
          const int rh = bd.getHeight() / 3;
          auto top = bd.removeFromTop (rh); auto mid = bd.removeFromTop (rh); auto bot = bd;
          { const int tw = 57;                               // TRANSP needs room for "+12"/"-12"
            const int pw = top.getWidth() - tw;
            knob   ("melody_glide",     { top.getX(),      top.getY(), pw, top.getHeight() }, "PORTA");
            putSel ("melody_transpose", { top.getX() + pw, top.getY(), tw, top.getHeight() }, "TRANSP"); }
          { const int cw = mid.getWidth() / 2;
            putSel ("melody_oct_jump",       { mid.getX(),      mid.getY(), cw, mid.getHeight() }, "OCT JUMP");
            knob   ("melody_oct_jump_every", { mid.getX() + cw, mid.getY(), cw, mid.getHeight() }, "EVERY"); }
          putSel ("melody_tb_mode", bot, "TB MODE"); }
        // LFO: WAVE / RATE  +  SYNC / TRIGGER (no VIB)
        { auto bd = panel ("LFO", 160); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 2;
          auto c = [&] (juce::Rectangle<int> row, int k) { return juce::Rectangle<int> (row.getX() + k * cw, row.getY(), cw, row.getHeight()); };
          putSel ("melody_lfo_wave",  c (r1, 0), "WAVE");
          knob   ("melody_rate",      c (r1, 1), "RATE");
          putSel ("melody_lfo_sync",  c (r2, 0), "SYNC");
          putSel ("melody_lfo_clock", c (r2, 1), "TRIGGER"); }
        // VCO (SH-101): MOD / OCT / PW / PWM / SOURCE  +  SOURCE MIXER row (octave selector to the right of MOD)
        { auto bd = panel ("VCO", 318);
          auto r1 = bd.removeFromTop (bd.getHeight() * 46 / 100);
          rSourceMixer = bd.removeFromTop (12);          // "SOURCE MIXER" sub-heading (paint, left-aligned)
          auto r2 = bd;
          { const int cw = r1.getWidth() / 5;
            knob   ("melody_vib",    { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "MOD");
            putSel ("melody_range",  { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "OCT");
            knob   ("melody_pw",     { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "PW");
            knob   ("melody_pwm",    { r1.getX() + 3 * cw, r1.getY(), cw, r1.getHeight() }, "PWM");
            putSel ("melody_pwmsrc", { r1.getX() + 4 * cw, r1.getY(), cw, r1.getHeight() }, "SOURCE"); }
          { const int cw = r2.getWidth() / 5;
            auto c = [&] (int k) { return juce::Rectangle<int> (r2.getX() + k * cw, r2.getY(), cw, r2.getHeight()); };
            knob   ("melody_pls",    c (0), "PLS");
            knob   ("melody_saw",    c (1), "SAW");
            knob   ("melody_sub",    c (2), "SUB");
            putSel ("melody_suboct", c (3), "SUB OCT");
            knob   ("melody_noi",    c (4), "NOISE"); } }
        // VCF: CUTOFF / RESO / ENV  +  KEYF / VCF MOD
        { auto bd = panel ("VCF", 150); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          auto c = [&] (juce::Rectangle<int> row, int k) { return juce::Rectangle<int> (row.getX() + k * cw, row.getY(), cw, row.getHeight()); };
          knob   ("melody_cutoff",  c (r1, 0), "CUTOFF");
          knob   ("melody_reso",    c (r1, 1), "RESO");
          knob   ("melody_env",     c (r1, 2), "ENV");
          knob   ("melody_keyf",    c (r2, 0), "KEYF");
          knob   ("melody_vcf_mod", c (r2, 1), "VCF MOD"); }
        // ENV: A D S R  +  TRIGGER (GATE / AUTO / OFF)
        { auto bd = panel ("ENV", 156); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 4;
          knob ("melody_a", { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "A");
          knob ("melody_d", { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "D");
          knob ("melody_s", { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "S");
          knob ("melody_r", { r1.getX() + 3 * cw, r1.getY(), cw, r1.getHeight() }, "R");
          putSel ("melody_env_trig", r2, "TRIGGER"); }
        // VCA: VCA mode + LEVEL
        { auto bd = panel ("VCA", 100);
          putSel ("melody_vca",   bd.removeFromTop (half (bd)), "VCA");
          knob   ("melody_level", bd, "LEVEL"); }
    };

    // SAMPLE voice: sample player treated as a poly SH-101-style synth voice
    //   HEADER / TUNE / LFO / SAMPLE(SRC) / VCF / ENV / VCA
    auto layMel2TB = [this] (juce::Rectangle<int> band)
    {
        synthCaps.clear();
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const char* id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 48, lov); return; } };
        auto putSel = [this] (const char* id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? 11 : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;    // centre the button+LED block in the cell
            // caption centred over the full cell (content is centred too), so it sits over the control without clipping
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            auto body = juce::Rectangle<int> (bx, cell.getY() + labH + 1, cwid,
                                              juce::jmin (cell.getHeight() - labH - 1, selH));
            it->second->setBounds (body); };
        auto putBtnLocal = [this] (const char* id, juce::Rectangle<int> r, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };

        // HEADER: MUTE / SOLO / PRESET dropdown + SAVE
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          putBtnLocal ("melody_2_mute", rowM.removeFromLeft (rowM.getWidth() / 2).reduced (2, 1), "MUTE");
          putBtnLocal ("melody_2_solo", rowM.reduced (2, 1), "SOLO");
          bd.removeFromTop (6);
          bd.removeFromTop (11);   // (preset dropdown already shows the name)
          { auto pr = bd.removeFromTop (22).reduced (2, 0); presetNameBtn[3].setBounds (pr); } }
        // OSC: WAVE (SAW/SQUARE) + OSC2 PITCH + OCT JUMP/SUSTAIN/RR pattern controls
        { auto bd = panel ("OSC", 330);
          // left column: WAVE (upper left); OSC2 on/off + OSC2 PITCH (lower left)
          auto leftCol = bd.removeFromLeft (112);
          { int lh = half (leftCol);
            putSel ("melody_2_tb_wave", leftCol.removeFromTop (lh), "WAVE");
            auto sw = leftCol.removeFromLeft (46);          // OSC2 on/off button + LED (left)
            putSel ("melody_2_tb_osc", sw, "OSC 2");
            knob   ("melody_2_tb_osc2_pitch", leftCol, "PITCH"); } // encoder moved right, just enough room
          // right area: OCT JUMP + EVERY + PAN on top; SUSTAIN + EVERY + RR below
          int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          putSel ("melody_2_tb_oct_jump",       { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "OCT JUMP");
          knob   ("melody_2_tb_oct_jump_every", { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "EVERY");
          knob   ("melody_2_tb_pano",           { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "PAN");
          putSel ("melody_2_tb_sustain",        { r2.getX(),          r2.getY(), cw, r2.getHeight() }, "SUSTAIN");
          knob   ("melody_2_tb_sustain_every",  { r2.getX() + cw,     r2.getY(), cw, r2.getHeight() }, "EVERY");
          putSel ("melody_2_tb_rr",             { r2.getX() + 2 * cw, r2.getY(), cw, r2.getHeight() }, "RR"); }
        // VCF: aligned 3-col grid — CUTOFF + MOD on top; RESO / ENV MOD / DRIVE below
        { auto bd = panel ("VCF", 170); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          knob   ("melody_2_tb_cutoff", { r1.getX(),      r1.getY(), cw, r1.getHeight() }, "CUTOFF");
          putSel ("melody_2_tb_mod",    { r1.getX() + cw, r1.getY(), cw, r1.getHeight() }, "MOD");
          knob   ("melody_2_tb_reso",    { r2.getX(),           r2.getY(), cw, r2.getHeight() }, "RESO");
          knob   ("melody_2_tb_env_mod", { r2.getX() + cw,      r2.getY(), cw, r2.getHeight() }, "ENV MOD");
          knob   ("melody_2_tb_drive",   { r2.getX() + 2 * cw,  r2.getY(), cw, r2.getHeight() }, "DRIVE"); }
        // HPF: HPF / HP RES / HP LFO / HP DEPTH (2x2)
        { auto bd = panel ("HPF", 170); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 2;
          knob ("melody_2_tb_hpf",      { r1.getX(),      r1.getY(), cw, r1.getHeight() }, "FREQ");
          knob ("melody_2_tb_hp_res",   { r1.getX() + cw, r1.getY(), cw, r1.getHeight() }, "RES");
          knob ("melody_2_tb_hp_lfo",   { r2.getX(),      r2.getY(), cw, r2.getHeight() }, "LFO");
          knob ("melody_2_tb_hp_depth", { r2.getX() + cw, r2.getY(), cw, r2.getHeight() }, "DEPTH"); }
        // ENV: DECAY / ACCENT / SLIDE stacked in a column
        { auto bd = panel ("ENV", 90); const int rh = bd.getHeight() / 3;
          knob ("melody_2_tb_decay",  { bd.getX(), bd.getY(),            bd.getWidth(), rh }, "DECAY");
          knob ("melody_2_tb_accent", { bd.getX(), bd.getY() + rh,       bd.getWidth(), rh }, "ACCENT");
          knob ("melody_2_tb_slide",  { bd.getX(), bd.getY() + 2 * rh,   bd.getWidth(), rh }, "SLIDE"); }
        // MOD: FILTER on top (RATE / AMT / SINE·S&H), RESONANCE at the bottom (RATE / AMT)
        { auto bd = panel ("MOD", 150);
          auto topH = bd.removeFromTop (bd.getHeight() / 2); auto botH = bd;
          { synthCaps.push_back ({ topH.removeFromTop (13), "FILTER" });
            const int cw = topH.getWidth() / 3;
            knob   ("melody_2_tb_lfo1_rate",  { topH.getX(),          topH.getY(), cw, topH.getHeight() }, "RATE");
            knob   ("melody_2_tb_lfo1_amt",   { topH.getX() + cw,     topH.getY(), cw, topH.getHeight() }, "AMT");
            putSel ("melody_2_tb_lfo1_sandh", { topH.getX() + 2 * cw, topH.getY(), cw, topH.getHeight() }, ""); }
          { synthCaps.push_back ({ botH.removeFromTop (13), "RESONANCE" });
            const int cw = botH.getWidth() / 3;
            knob ("melody_2_tb_lfo2_rate", { botH.getX(),      botH.getY(), cw, botH.getHeight() }, "RATE");
            knob ("melody_2_tb_lfo2_amt",  { botH.getX() + cw, botH.getY(), cw, botH.getHeight() }, "AMT"); } }
        // AMP: VOL + OVERDRIVE (guitar-pedal overdrive)
        { auto bd = panel ("AMP", 86); const int rh = bd.getHeight() / 2;
          knob ("melody_2_tb_volume",    { bd.getX(), bd.getY(),      bd.getWidth(), rh }, "VOL");
          knob ("melody_2_tb_overdrive", { bd.getX(), bd.getY() + rh, bd.getWidth(), rh }, "OD"); }
    };

    // MELODY laid out as a Juno-106: HEADER / LFO / DCO / VCF / ENV / VCA (first pass)
    auto layMel2SH = [this] (juce::Rectangle<int> band)
    {
        synthCaps.clear();
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const char* id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 46, lov); return; } };
        auto putSel = [this] (const char* id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? 11 : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            it->second->setBounds ({ bx, cell.getY() + labH + 1, cwid, juce::jmin (cell.getHeight() - labH - 1, selH) }); };
        auto putBtnLocal = [this] (const char* id, juce::Rectangle<int> r, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };

        // HEADER
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          putBtnLocal ("melody_2_mute", rowM.removeFromLeft (rowM.getWidth() / 2).reduced (2, 1), "MUTE");
          putBtnLocal ("melody_2_solo", rowM.reduced (2, 1), "SOLO");
          bd.removeFromTop (6);
          bd.removeFromTop (11);   // (preset dropdown already shows the name)
          { auto pr = bd.removeFromTop (22).reduced (2, 0); presetNameBtn[3].setBounds (pr); } }
        // TUNE: PORTA/TRANSP, OCT JUMP/EVERY and TB MODE stacked (oscillator OCTAVE now lives in VCO)
        { auto bd = panel ("TUNE", 112);
          const int rh = bd.getHeight() / 3;
          auto top = bd.removeFromTop (rh); auto mid = bd.removeFromTop (rh); auto bot = bd;
          { const int tw = 57;                               // TRANSP needs room for "+12"/"-12"
            const int pw = top.getWidth() - tw;
            knob   ("melody_2_glide",     { top.getX(),      top.getY(), pw, top.getHeight() }, "PORTA");
            putSel ("melody_2_transpose", { top.getX() + pw, top.getY(), tw, top.getHeight() }, "TRANSP"); }
          { const int cw = mid.getWidth() / 2;
            putSel ("melody_2_oct_jump",       { mid.getX(),      mid.getY(), cw, mid.getHeight() }, "OCT JUMP");
            knob   ("melody_2_oct_jump_every", { mid.getX() + cw, mid.getY(), cw, mid.getHeight() }, "EVERY"); }
          putSel ("melody_2_tb_mode", bot, "TB MODE"); }
        // LFO: WAVE / RATE  +  SYNC / TRIGGER (no VIB)
        { auto bd = panel ("LFO", 160); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 2;
          auto c = [&] (juce::Rectangle<int> row, int k) { return juce::Rectangle<int> (row.getX() + k * cw, row.getY(), cw, row.getHeight()); };
          putSel ("melody_2_lfo_wave",  c (r1, 0), "WAVE");
          knob   ("melody_2_rate",      c (r1, 1), "RATE");
          putSel ("melody_2_lfo_sync",  c (r2, 0), "SYNC");
          putSel ("melody_2_lfo_clock", c (r2, 1), "TRIGGER"); }
        // VCO (SH-101): MOD / OCT / PW / PWM / SOURCE  +  SOURCE MIXER row (octave selector to the right of MOD)
        { auto bd = panel ("VCO", 318);
          auto r1 = bd.removeFromTop (bd.getHeight() * 46 / 100);
          rSourceMixer = bd.removeFromTop (12);          // "SOURCE MIXER" sub-heading (paint, left-aligned)
          auto r2 = bd;
          { const int cw = r1.getWidth() / 5;
            knob   ("melody_2_vib",    { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "MOD");
            putSel ("melody_2_range",  { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "OCT");
            knob   ("melody_2_pw",     { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "PW");
            knob   ("melody_2_pwm",    { r1.getX() + 3 * cw, r1.getY(), cw, r1.getHeight() }, "PWM");
            putSel ("melody_2_pwmsrc", { r1.getX() + 4 * cw, r1.getY(), cw, r1.getHeight() }, "SOURCE"); }
          { const int cw = r2.getWidth() / 5;
            auto c = [&] (int k) { return juce::Rectangle<int> (r2.getX() + k * cw, r2.getY(), cw, r2.getHeight()); };
            knob   ("melody_2_pls",    c (0), "PLS");
            knob   ("melody_2_saw",    c (1), "SAW");
            knob   ("melody_2_sub",    c (2), "SUB");
            putSel ("melody_2_suboct", c (3), "SUB OCT");
            knob   ("melody_2_noi",    c (4), "NOISE"); } }
        // VCF: CUTOFF / RESO / ENV  +  KEYF / VCF MOD
        { auto bd = panel ("VCF", 150); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          auto c = [&] (juce::Rectangle<int> row, int k) { return juce::Rectangle<int> (row.getX() + k * cw, row.getY(), cw, row.getHeight()); };
          knob   ("melody_2_cutoff",  c (r1, 0), "CUTOFF");
          knob   ("melody_2_reso",    c (r1, 1), "RESO");
          knob   ("melody_2_env",     c (r1, 2), "ENV");
          knob   ("melody_2_keyf",    c (r2, 0), "KEYF");
          knob   ("melody_2_vcf_mod", c (r2, 1), "VCF MOD"); }
        // ENV: A D S R  +  TRIGGER (GATE / AUTO / OFF)
        { auto bd = panel ("ENV", 156); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 4;
          knob ("melody_2_a", { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "A");
          knob ("melody_2_d", { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "D");
          knob ("melody_2_s", { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "S");
          knob ("melody_2_r", { r1.getX() + 3 * cw, r1.getY(), cw, r1.getHeight() }, "R");
          putSel ("melody_2_env_trig", r2, "TRIGGER"); }
        // VCA: VCA mode + LEVEL
        { auto bd = panel ("VCA", 100);
          putSel ("melody_2_vca",   bd.removeFromTop (half (bd)), "VCA");
          knob   ("melody_2_level", bd, "LEVEL"); }
    };

    // SAMPLE voice: sample player treated as a poly SH-101-style synth voice
    //   HEADER / TUNE / LFO / SAMPLE(SRC) / VCF / ENV / VCA
    auto laySample = [this] (juce::Rectangle<int> band)
    {
        synthCaps.clear();
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const char* id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 46, lov); return; } };
        auto putSel = [this] (const char* id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? 11 : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            it->second->setBounds ({ bx, cell.getY() + labH + 1, cwid, juce::jmin (cell.getHeight() - labH - 1, selH) }); };
        auto putBtnLocal = [this] (const char* id, juce::Rectangle<int> r, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };

        // HEADER
        { auto bd = panel ("", 104);
          auto rowM = bd.removeFromTop (24);
          putBtnLocal ("sample_mute", rowM.removeFromLeft (rowM.getWidth() / 2).reduced (2, 1), "MUTE");
          putBtnLocal ("sample_solo", rowM.reduced (2, 1), "SOLO");
          // PRESET name button (click -> Save/Load/browse, saves the sample + all synth settings)
          bd.removeFromTop (6);
          synthCaps.push_back ({ { bd.getX(), bd.getY(), bd.getWidth(), 11 }, "PRESET" });
          presetNameBtn[kSampleVoice].setBounds (bd.getX() + 2, bd.getY() + 12, bd.getWidth() - 4, 22); }
        // TUNE: 2-column grid — PORTA/TIME, TUNE/FINE, KEY TRK / POLY-MONO
        { auto bd = panel ("TUNE", 140);
          const int rh = bd.getHeight() / 3;
          auto top = bd.removeFromTop (rh); auto mid = bd.removeFromTop (rh); auto bot = bd;
          const int cw = bd.getWidth() / 2;
          auto L = [&] (juce::Rectangle<int> row) { return juce::Rectangle<int> (row.getX(),      row.getY(), cw, row.getHeight()); };
          auto R = [&] (juce::Rectangle<int> row) { return juce::Rectangle<int> (row.getX() + cw, row.getY(), cw, row.getHeight()); };
          putSel ("sample_porta",      L (top), "PORTA");
          knob   ("sample_porta_time", R (top), "TIME");
          knob   ("sample_tune",       L (mid), "TUNE");
          knob   ("sample_fine",       R (mid), "FINE");
          putSel ("sample_keytrack",   L (bot), "KEY TRK");
          putSel ("sample_poly",       R (bot), ""); }      // POLY/MONO, no caption
        // LFO: WAVE / RATE / AMT  +  SYNC / TRIG
        { auto bd = panel ("LFO", 150); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          { const int cw = r1.getWidth() / 3;
            putSel ("sample_lfo_wave", { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "WAVE");
            knob   ("sample_lfo_rate", { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "RATE");
            knob   ("sample_lfo_amt",  { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "AMT"); }
          { const int cw = r2.getWidth() / 2;
            putSel ("sample_lfo_sync", { r2.getX(),      r2.getY(), cw, r2.getHeight() }, "SYNC");
            putSel ("sample_lfo_trig", { r2.getX() + cw, r2.getY(), cw, r2.getHeight() }, "TRIG"); } }
        // SAMPLE source: START/END/GAIN/EDIT (top) + LOOP/LOOP ST/LOOP END/REV (bottom)
        { auto bd = panel ("SAMPLE", 236); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 4;
          auto c = [&] (juce::Rectangle<int> row, int k) { return juce::Rectangle<int> (row.getX() + k * cw, row.getY(), cw, row.getHeight()); };
          knob   ("sample_start",     c (r1, 0), "START");
          knob   ("sample_end",       c (r1, 1), "END");
          knob   ("sample_gain",      c (r1, 2), "GAIN");
          putSel ("roll_sample_view", c (r1, 3), "EDIT");   // EDIT last: caption + button + LED
          putSel ("sample_loop",      c (r2, 0), "LOOP");
          knob   ("sample_loop_start",c (r2, 1), "LP ST");
          knob   ("sample_loop_end",  c (r2, 2), "LP END");
          putSel ("sample_reverse",   c (r2, 3), "REV"); }
        // VCF: row 1 CUTOFF / RESO / ENV ; row 2 KEYF / LFO (LFO -> filter, 0-10). MOD switch removed.
        { auto bd = panel ("VCF", 146); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          auto c = [&] (juce::Rectangle<int> row, int k) { return juce::Rectangle<int> (row.getX() + k * cw, row.getY(), cw, row.getHeight()); };
          knob   ("sample_cutoff",  c (r1, 0), "CUTOFF");
          knob   ("sample_reso",    c (r1, 1), "RESO");
          knob   ("sample_env_mod", c (r1, 2), "ENV");
          knob   ("sample_keyf",    c (r2, 0), "KEYF");
          knob   ("sample_lfo_vcf", c (r2, 1), "LFO"); }
        // ENV: A D S R  +  TRIGGER
        { auto bd = panel ("ENV", 172); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 4;
          knob ("sample_a", { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "A");
          knob ("sample_d", { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "D");
          knob ("sample_s", { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "S");
          knob ("sample_r", { r1.getX() + 3 * cw, r1.getY(), cw, r1.getHeight() }, "R");
          putSel ("sample_env_trig", r2, "TRIGGER"); }
        // VCA: VOL / OD / PAN
        { auto bd = panel ("VCA", 150);
          const int cw = bd.getWidth() / 3;
          knob ("sample_vol", { bd.getX(),          bd.getY(), cw, bd.getHeight() }, "VOL");
          knob ("sample_overdrive", { bd.getX() + cw,     bd.getY(), cw, bd.getHeight() }, "OD");
          knob ("sample_pan", { bd.getX() + 2 * cw, bd.getY(), cw, bd.getHeight() }, "PAN"); }
    };

    // TEMPO / MEAS VFD lives in the header (drawn in paint)
    rTempo = { 338, 6, 346, 54 };

    // ===== ROW 1: DRUMS | ARP | MASTER =====
    rDrums = { 40, top, 1144, 300 };     // widened; the extra width goes to the grid (ARP/MASTER narrowed)
    gPanels.push_back ({ rDrums, "DRUMS" });
    {
        auto byId = [this] (const char* id) -> int {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) return i;
            return -1; };
        auto drumP = [this] (const char* label) -> int {
            const juce::String sec = kDrumSection[juce::jlimit (0, 7, activeDrum)];
            for (int i = 0; i < ctls.size(); ++i) {
                auto& p = dlp::PARAMS[ctls[i]->def];
                if (sec == juce::String (p.section) && juce::String (p.label) == label) return i; }
            return -1; };
        auto placeCtl = [this] (int idx, juce::Rectangle<int> cell, const char* lov = nullptr) {
            if (idx < 0) return;
            auto& c = *ctls[idx];
            if (c.isButton) {
                if (lov) c.button.setButtonText (lov);
                c.button.setBounds (cell.reduced (4, 8).withSizeKeepingCentre (
                    juce::jmin (cell.getWidth() - 6, 72), juce::jmin (cell.getHeight() - 10, 22)));
            } else {
                placeKnob (c, cell, 40, 52, lov);
            } };
        auto slot = [] (juce::Rectangle<int> col, int i, int n) {
            const int h = col.getHeight() / n;
            return juce::Rectangle<int> (col.getX(), col.getY() + i * h, col.getWidth(), h); };

        auto inner = rDrums.reduced (8); inner.removeFromTop (16);

        // six control columns on the right
        auto colArea = inner.removeFromRight (552);
        const int cw = colArea.getWidth() / 6;
        juce::Rectangle<int> C[6];
        for (int i = 0; i < 6; ++i) C[i] = colArea.removeFromLeft (i < 5 ? cw : colArea.getWidth());

        const bool brk = (activeDrum == 8);     // SAMPLE row selected -> BREAK slicer page
        breakPatternBox.setVisible (brk);
        drumsPatternBox.setVisible (false);              // numbered PATTERN dropdown removed - named save replaces it
        presetNameBtn[kDrumPreset].setVisible (! brk);   // drum pattern name shows on the drum page only
        rBreakName = {};
        if (! brk)
        {
            // ---- normal per-drum controls ----
            // col 1: TUNE / DECAY / POLYMETER (active drum)
            placeCtl (drumP ("TUNE"),   slot (C[0], 0, 3));
            placeCtl (drumP ("DECAY"),  slot (C[0], 1, 3));
            placeCtl (drumP ("LENGTH"), slot (C[0], 2, 3), "POLYMETER");
            // col 2: DENSITY (top) + NORMAL-EUC switch paired right beneath it; ACCENT sits in the
            // bottom row, in line with POLYMETER (see below)
            { auto dcell = slot (C[1], 0, 3);
              placeCtl (drumP ("DENSITY"), dcell);
              if (euclidSel)
              {
                  // give it the FULL content height (2 rows: NORMAL/EUC) so the top row isn't clipped,
                  // and pull it UP snug under the DENSITY readout so the two read as a pair
                  const int ew = juce::jmin (dcell.getWidth(), euclidSel->contentWidth());
                  const int eh = euclidSel->contentHeight();
                  euclidSel->setBounds (juce::Rectangle<int> (ew, eh)
                      .withCentre ({ dcell.getCentreX(), dcell.getBottom() + 2 }));
              } }
            // col 3: DRIVE (top row, aligned with TUNE/DENSITY)
            placeCtl (byId ("drum_drive"),  slot (C[2], 0, 3));
            // col 4: BOUNCE / SYNC / REV (per active drum lane) squeezed into the top, TIME below
            { auto c4 = C[3];
              auto btns = c4.removeFromTop ((c4.getHeight() * 9) / 20);   // top 45% = 3 normal-height buttons
              const int bh = btns.getHeight() / 3;
              static const char* bch[8] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell" };
              const juce::String bp = bch[juce::jlimit (0, 7, activeDrum)];
              auto bid = [&] (const char* suf) { return byId ((bp + suf).toRawUTF8()); };
              // place directly (not via placeCtl, which caps button height at 22px) so BOUNCE/SYNC/REV
              // fill their cells and are properly tall
              auto placeTall = [this] (int idx, juce::Rectangle<int> cell, const char* lbl) {
                  if (idx < 0) return; auto& c = *ctls[idx];
                  c.button.setButtonText (lbl);
                  c.button.setBounds (cell.reduced (4, 2)
                                          .withSizeKeepingCentre (juce::jmin (cell.getWidth() - 6, 76),
                                                                  juce::jlimit (18, 22, cell.getHeight() - 4))); };   // cap height
              placeTall (bid ("_bounce"),      { btns.getX(), btns.getY(),          btns.getWidth(), bh }, "BOUNCE");
              placeTall (bid ("_bounce_sync"), { btns.getX(), btns.getY() + bh,     btns.getWidth(), bh }, "SYNC");
              placeTall (bid ("_bounce_rev"),  { btns.getX(), btns.getY() + 2 * bh, btns.getWidth(), bh }, "REV");
              placeCtl (bid ("_bounce_time"), c4, "TIME");               // bottom = TIME knob
              // ACCENT in col 2, bottom row - in line with POLYMETER (col 1, row 3)
              placeCtl (byId ("drum_accent"), slot (C[1], 2, 3)); }
            // col 5: RANDOM PITCH (active drum lane, so it drives the per-lane detune)
            placeCtl (drumP ("RANDOM PITCH"), slot (C[4], 0, 2), "R.PITCH");
            // col 6: named PATTERN save/load (TAL-style) / CLEAR GRID / UNDO|REDO / GENERATE
            // (numbered PATTERN dropdown removed) - evenly spaced, pulled toward the top
            { auto col = C[5].reduced (3, 0);
              const int bh = 24, rows = 4;
              const int pitch = (col.getHeight() * 86 / 100 - bh) / (rows - 1);
              const int y0 = col.getY() + 4, x = col.getX(), w = col.getWidth();
              auto rowRect = [&] (int i) { return juce::Rectangle<int> (x, y0 + i * pitch, w, bh); };
              auto setBtn  = [&] (const char* id, juce::Rectangle<int> r, const char* lbl)
                  { const int bi = byId (id); if (bi < 0) return; auto& c = *ctls[bi]; c.button.setButtonText (lbl); c.button.setBounds (r); };
              presetNameBtn[kDrumPreset].setBounds (rowRect (0));
              setBtn ("drums_clear_grid", rowRect (1), "CLEAR GRID");
              { auto ur = rowRect (2);
                setBtn ("drums_clear_edits", ur.withWidth (ur.getWidth() / 2 - 2),      "UNDO");
                setBtn ("drums_redo",        ur.withTrimmedLeft (ur.getWidth() / 2 + 2), "REDO"); }
              setBtn ("drums_generate", rowRect (3), "GENERATE"); }
        }
        else
        {
            // ---- BREAK slicer page (SAMPLE row) ----
            // col 1: LOOP / GRID selectors (button + LEDs), RND PITCH
            auto putBrkSel = [this] (const char* id, juce::Rectangle<int> cell) {
                auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
                const int w = juce::jmin (cell.getWidth() - 4, it->second->contentWidth());
                const int h = juce::jmin (cell.getHeight() - 4, it->second->contentHeight());
                it->second->setBounds ({ cell.getX() + 4, cell.getCentreY() - h / 2, w, h }); };
            putBrkSel ("break_loop_mode", slot (C[0], 0, 3));
            putBrkSel ("break_grid_mode", slot (C[0], 1, 3));
            placeCtl (byId ("break_random_pitch"), slot (C[0], 2, 3), "RND PITCH");
            // col 2: DIV / CLEAR SAMPLE / (PITCH + ALGO side by side)
            placeCtl (byId ("break_divisions"),    slot (C[1], 0, 3).translated (0, 10), "DIV");
            placeCtl (byId ("break_clear_sample"), slot (C[1], 1, 3), "CLR SMP");
            placeCtl (byId ("break_pitch"), slot (C[1], 2, 3), "PITCH");          // PITCH gets its own cell
            // col 3: RANDOM / REVERSE / ALGO (AK|MDRN) - own cell so the labels fit
            placeCtl (byId ("break_random"),  slot (C[2], 0, 3), "RANDOM");
            placeCtl (byId ("break_reverse"), slot (C[2], 1, 3), "REVERSE");
            putBrkSel ("break_pitch_algo", slot (C[2], 2, 3));   // ALGO (AK|MDRN) - own cell so labels fit
            // col 4: GATE effect — GATE / RATE / LEN kept together
            placeCtl (byId ("break_gate"),        slot (C[3], 0, 3), "GATE");
            placeCtl (byId ("break_gate_rate"),   slot (C[3], 1, 3), "RATE");
            placeCtl (byId ("break_gate_length"), slot (C[3], 2, 3), "LEN");
            // col 5: BOUNCE effect — BOUNCE / TIME / (SYN | REV) kept together
            placeCtl (byId ("break_bounce"),      slot (C[4], 0, 3), "BOUNCE");
            placeCtl (byId ("break_bounce_time"), slot (C[4], 1, 3), "TIME");
            { auto sr = slot (C[4], 2, 3);
              const int gap = 5;
              const int bh = juce::jmin (sr.getHeight() - 2, 24);              // real button height (not placeCtl's ~10px)
              const int bw = juce::jmax (30, (int) (sr.getWidth() * 0.40f));
              const int x0 = sr.getCentreX() - (bw * 2 + gap) / 2;             // centered under the TIME readout
              const int by = sr.getY() - 14;                                   // moved up, closer under the TIME readout
              auto placeSmpBtn = [this] (int idx, juce::Rectangle<int> b, const char* lbl) {
                  if (idx < 0) return; auto& c = *ctls[idx]; c.button.setButtonText (lbl); c.button.setBounds (b); };
              placeSmpBtn (byId ("break_bounce_sync"), { x0,            by, bw, bh }, "SYN");
              placeSmpBtn (byId ("break_bounce_rev"),  { x0 + bw + gap, by, bw, bh }, "REV"); }
            // col 6: PATTERN dropdown / STORE / CLEAR GRID / RESET / GENERATE
            { auto pr = slot (C[5], 0, 5).reduced (3, 0);
              breakPatternBox.setBounds (pr.withSizeKeepingCentre (pr.getWidth(), juce::jmin (pr.getHeight(), 24))); }
            placeCtl (byId ("break_preset_store"), slot (C[5], 1, 5), "SAVE");
            placeCtl (byId ("break_clear_grid"),   slot (C[5], 2, 5), "CLEAR GRID");
            placeCtl (byId ("break_reset"),        slot (C[5], 3, 5), "RESET");
            placeCtl (byId ("break_generate"),     slot (C[5], 4, 5), "GENERATE");
        }

        // top strip: just small M/S (upper-left, like the mixer). The SAMPLE row is
        // selected by the SMP lane button on the right, so no large SAMPLE button.
        auto topStrip = inner.removeFromTop (30);
        {
            const bool smp = onSmpPage();                 // SMP page -> its own M/S (the mixer SMP channel)
            auto ms = topStrip.removeFromLeft (56);
            auto mcell = ms.removeFromLeft (28);
            // the drum-group M/S hide on the SMP page; the SMP channel M/S take their place
            if (int i = byId ("drums_mute"); i >= 0) { ctls[i]->button.setButtonText ("M"); ctls[i]->button.setBounds (mcell.reduced (3, 5)); ctls[i]->button.setVisible (! smp); }
            if (int i = byId ("drums_solo"); i >= 0) { ctls[i]->button.setButtonText ("S"); ctls[i]->button.setBounds (ms.reduced (3, 5));    ctls[i]->button.setVisible (! smp); }
            smpMuteBtn.setBounds (mcell.reduced (3, 5)); smpMuteBtn.setVisible (smp);
            smpSoloBtn.setBounds (ms.reduced (3, 5));    smpSoloBtn.setVisible (smp);
        }

        // grid + selector buttons (left remainder)
        auto selCol = inner.removeFromRight (58);
        // KIT DS / 9 / 8 / 7 buttons directly above the grid display
        auto kitRow = inner.removeFromTop (24);
        // fixed width, just wider than the longest label ("CUSTOM" / "KIT DS"), all equal,
        // grouped at the left - not stretched across the whole row.
        const int kbw = 66, kgap = 6;
        for (int i = 0; i < kitBtns.size(); ++i)
            kitBtns[i]->setBounds (kitRow.getX() + i * (kbw + kgap), kitRow.getY() + 1, kbw, kitRow.getHeight() - 2);
        if (kitEditBtn)   // EDIT sits right after the CUSTOM button, shown only when the custom kit is active
        {
            const int ex = kitRow.getX() + kitBtns.size() * (kbw + kgap);
            kitEditBtn->setBounds (ex, kitRow.getY() + 1, 50, kitRow.getHeight() - 2);
            kitEditBtn->setVisible (customKit);
            kitEditBtn->setToggleState (customKitEdit, juce::dontSendNotification);
        }
        rGrid = inner.reduced (2);
        const int laneH = rGrid.getHeight() / kDrumLanes;
        for (int i = 0; i < drumSel.size(); ++i)
            drumSel[i]->setBounds (selCol.getX() + 2, rGrid.getY() + i * laneH + 1, 54, laneH - 2);
        sampleSlots.setBounds (rGrid);                 // sample slots occupy the grid area
        sampleSlots.setVisible ((customKit && customKitEdit) || sampleMode);
    }
    {   // ARP: ON button + pattern + rate knob, step buttons, repeat faders (period-correct)
        juce::Rectangle<int> rArp (1192, top, 180, 316);
        gPanels.push_back ({ rArp, "ARP" });
        auto inner = rArp.reduced (8); inner.removeFromTop (16);
        int rate = -1, onb = -1, pat = -1;
        for (int i = 0; i < ctls.size(); ++i)
        {
            auto id = juce::String (dlp::PARAMS[ctls[i]->def].id);
            if (id == "arp_rate") rate = i;
            else if (id == "chords_arp") onb = i;
            else if (id == "chords_arp_pattern") pat = i;
        }
        // ON/OFF button (lights when on) + RATE knob
        auto topR = inner.removeFromTop (60);
        if (onb >= 0) { ctls[onb]->button.setButtonText ("ON"); ctls[onb]->button.setBounds (topR.removeFromLeft (70).withSizeKeepingCentre (62, 34)); }
        if (rate >= 0) { placeKnob (*ctls[rate], topR.removeFromRight (84), 36, 48); }
        inner.removeFromTop (6);
        // PATTERN dropdown
        juce::ignoreUnused (pat);
        auto patR = inner.removeFromTop (44);
        patR.removeFromTop (13);   // "PATTERN" caption (drawn in paint)
        arpPatternBox.setBounds (patR.reduced (18, 2).withHeight (24));
        if (arpLeds) arpLeds->setVisible (false);   // CUSTOM pattern removed -> no step LEDs

        // TRANSPOSE lives in the lower half of the ARP box: SPEED on top, BAR 1/2 over 3/4
        inner.removeFromTop (8);
        auto tid = [this] (const char* id) -> int {
            for (int i = 0; i < ctls.size(); ++i) if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) return i; return -1; };
        rTransposeCap = inner.removeFromTop (12);           // "TRANSPOSE" caption (paint)
        rTranspose = inner;                                 // timer animates the bar LEDs within this rect
        auto speedRow = inner.removeFromTop (50);
        if (int s = tid ("transpose_speed"); s >= 0)
            placeKnob (*ctls[s], speedRow.withSizeKeepingCentre (72, speedRow.getHeight()), 34, 46, "SPEED");
        barLedRects.clear();
        const char* bars[4] = { "transpose_bar_1", "transpose_bar_2", "transpose_bar_3", "transpose_bar_4" };
        const char* blab[4] = { "1", "2", "3", "4" };
        const int cw = inner.getWidth() / 2, rh = inner.getHeight() / 2;
        for (int k = 0; k < 4; ++k)
        {
            juce::Rectangle<int> cell (inner.getX() + (k % 2) * cw, inner.getY() + (k / 2) * rh, cw, rh);
            auto led = cell.removeFromRight (12);
            barLedRects.push_back ({ led.getCentreX() - 3, led.getY() + 10, 6, 6 });
            if (int b = tid (bars[k]); b >= 0) placeKnob (*ctls[b], cell, 30, 42, blab[k]);
        }
    }
    {   // MASTER: 6 encoders, each with a value number-box indicator
        juce::Rectangle<int> rMaster (1380, top, 180, 316);
        gPanels.push_back ({ rMaster, "MASTER" });
        auto inner = rMaster.reduced (8); inner.removeFromTop (18);
        std::vector<int> mp = group ("Master");
        // The LOCK toggle is a button, not an encoder - pull it out of the knob grid
        // (leaving it in staggered the two columns). Knobs lay out in a clean 2x3 grid;
        // the LOCK button sits on its own strip at the bottom of the panel.
        std::vector<int> knobs; int lockIdx = -1;
        for (int id : mp) { if (ctls[id]->isButton) lockIdx = id; else knobs.push_back (id); }
        auto lockStrip = inner.removeFromBottom (26);
        const int cols = 2, rows = 3;   // 6 encoders -> 2 columns x 3 rows, perfectly aligned
        const int cw = inner.getWidth() / cols, rh = inner.getHeight() / rows;
        for (int n = 0; n < (int) knobs.size(); ++n)
        {
            juce::Rectangle<int> cell (inner.getX() + (n % cols) * cw, inner.getY() + (n / cols) * rh, cw, rh);
            placeKnob (*ctls[knobs[n]], cell, 44, 56);
        }
        if (lockIdx >= 0 && ctls[lockIdx]->isButton)
        {
            ctls[lockIdx]->button.setButtonText ("KEY LOCK");
            // width = just wider than the label (not the whole panel strip), centred
            juce::Font lf (juce::FontOptions (14.0f).withStyle ("Bold"));
            const int lw = lf.getStringWidth ("KEY LOCK") + 30;
            ctls[lockIdx]->button.setBounds (lockStrip.withSizeKeepingCentre (lw, lockStrip.getHeight()).reduced (0, 3));
        }
    }

    // ===== ROW 2: PIANO ROLL (with GENERATE sub-column) | FX =====
    rRoll = { 40, top + 308, 1066, 282 };   // taller: moved up into the space above, grows downward too
    gPanels.push_back ({ rRoll, "PIANO ROLL" });
    {   // layout mirrors the Max: left column (CLEAR/COPY/PASTE), a
        // PATTERN/SAVE/SONG MODE strip above the grid, grid filling the rest,
        // and a borderless GENERATE sub-column on the right (part of the roll)
        auto inner = rRoll.reduced (8); inner.removeFromTop (16);
        auto genCol = inner.removeFromRight (230);
        inner.removeFromRight (12);                 // gutter between grid and GENERATE
        rGenerate = genCol;
        // The old voice-button row + KEY/SCALE readout are gone: voice selection now lives on the
        // VOICE encoder at the top of the left column, and the grid reclaims this whole top strip
        // so the note rows run taller. The key/scale detected from the notes drives the MASTER
        // section (shown there), not a readout here.
        rKeyScale = {};
        for (int i = 0; i < kNumVoices; ++i) voiceSel[i]->setVisible (false);

        auto rid = [this] (const char* id) -> int {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) return i;
            return -1; };
        auto putBtn = [this] (int idx, juce::Rectangle<int> r, const char* lov) {
            if (idx < 0) return; auto& c = *ctls[idx];
            if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r.reduced (2)); } };
        auto putSel = [this] (int idx, juce::Rectangle<int> r, const char* lov) {
            if (idx < 0) return; auto& c = *ctls[idx];
            c.showLabel = true; c.label.setBounds (r.removeFromTop (11)); c.label.setText (lov, juce::dontSendNotification);
            const int sz = juce::jmin (juce::jmin (r.getWidth(), r.getHeight()), 34);
            c.slider.setBounds (juce::Rectangle<int> (0, 0, sz, sz).withCentre (r.getCentre())); };

        dragBoxRects.clear(); rollCaps.clear();

        // a draggable number box (LinearBar, no spinner): we paint the box/outline
        // ourselves and let the slider overlay just the value text
        auto styleDrag = [] (juce::Slider& s)
        {
            s.setSliderStyle (juce::Slider::LinearBarVertical);   // drag UP/DOWN to change (not left/right)
            s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 20);
            s.setColour (juce::Slider::backgroundColourId,        juce::Colours::transparentBlack);
            s.setColour (juce::Slider::thumbColourId,             juce::Colours::transparentBlack);
            s.setColour (juce::Slider::trackColourId,             juce::Colours::transparentBlack);
            s.setColour (juce::Slider::textBoxTextColourId,       dl::ink);
            s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
            s.setColour (juce::Slider::textBoxOutlineColourId,    juce::Colours::transparentBlack);
            s.textFromValueFunction = [] (double v) { return juce::String ((int) std::round (v)); };
            s.updateText();
        };
        auto dragBox = [this, &styleDrag] (int ip, juce::Rectangle<int> cell)
        {
            if (ip < 0) return;
            auto& c = *ctls[ip]; c.showLabel = false; styleDrag (c.slider);
            auto box = cell.withSizeKeepingCentre (juce::jmin (cell.getWidth(), 60), 22);
            c.slider.setBounds (box); dragBoxRects.push_back (box);
        };

        // ---- left control column (CLEAR/COPY/PASTE, PATTERN/SAVE, SONG MODE, SHIFT, PAGE, LENGTH);
        //      the sequence window fills the full height to the right
        auto leftCol = inner.removeFromLeft (168);
        inner.removeFromLeft (8);

        // VOICE encoder (under the PIANO ROLL title): one rotary selecting CHORDS / BASS / MELODY /
        // MEL 2 / SAMPLE. Replaces the old row of voice buttons above the grid.
        { auto row = leftCol.removeFromTop (62);
          voiceKnobCap.setBounds (row.getX(), row.getY(), row.getWidth(), 11);
          auto body = row.withTrimmedTop (12);                        // 50 tall
          // bigger INST SEL encoder on the left, PENCIL/arrow tool button to its right
          const int knobW = 104, pencW = 26, gp = 8;
          const int grpX = body.getX() + juce::jmax (0, (body.getWidth() - (knobW + gp + pencW)) / 2);
          voiceKnob.setBounds (grpX, body.getY(), knobW, body.getHeight());
          pencilBtn.setBounds (grpX + knobW + gp, body.getCentreY() - pencW / 2, pencW, pencW);
          voiceKnob.setValue ((double) activeVoice, juce::dontSendNotification);
          voiceKnob.updateText(); }
        leftCol.removeFromTop (5);

        // CLEAR / COPY / PASTE
        { auto crow = leftCol.removeFromTop (26);
          const int cbw = crow.getWidth() / 3;
          putBtn (rid ("roll_clear"), { crow.getX(),             crow.getY(), cbw, crow.getHeight() }, "CLEAR");
          putBtn (rid ("roll_copy"),  { crow.getX() + cbw,       crow.getY(), cbw, crow.getHeight() }, "COPY");
          putBtn (rid ("roll_paste"), { crow.getX() + 2 * cbw,   crow.getY(), cbw, crow.getHeight() }, "PASTE"); }
        leftCol.removeFromTop (5);

        // ROLL PATTERN name button (TAL-style: click -> Save/Load/browse the piano-roll notes).
        // Song-mode controls (SONG MODE / SAVE / pattern select) now live in the top bar.
        { auto row = leftCol.removeFromTop (34);
          const int bw = juce::jmin (row.getWidth(), 118);   // narrower - the full-column button was too wide
          rollCaps.push_back ({ { row.getX(), row.getY(), bw, 11 }, "ROLL PATTERN" });
          presetNameBtn[kRollPreset].setBounds (row.getX(), row.getY() + 12, bw, 22); }
        leftCol.removeFromTop (5);

        // SHIFT (arrows) + PAGE (1/2) — captions aligned on one row, controls below
        { auto row = leftCol.removeFromTop (42);
          auto sh = row.removeFromLeft (80);
          auto pg = row;
          rollCaps.push_back ({ { sh.getX(), sh.getY(), sh.getWidth(), 11 }, "SHIFT" });
          rollCaps.push_back ({ { pg.getX(), pg.getY(), pg.getWidth(), 11 }, "PAGE"  });
          const int aw = 25, ay = sh.getY() + 14;
          shiftL.setBounds (sh.getX() + 6,          ay, aw, 22);
          shiftR.setBounds (sh.getX() + 6 + aw + 4, ay, aw, 22);
          if (pageSel) pageSel->setBounds (pg.getX() + 2, ay, juce::jmin (pg.getWidth() - 4, 56), 24); }
        leftCol.removeFromTop (2);

        // Under SHIFT/PAGE: LENGTH encoder on the LEFT (under SHIFT), PAGE FOLLOW on the
        // RIGHT (under PAGE 1/2). LENGTH = selected voice's STEPS (1..64). PAGE FOLLOW = a
        // small square button + LED; on = view auto-follows the playhead, off = view holds
        // the selected page (both pages still play) for easier sequence entry.
        { auto row = leftCol.removeFromTop (52);
          auto le = row.removeFromLeft (80);                 // LENGTH column (under SHIFT)
          auto pf = row;                                      // PAGE FOLLOW column (under PAGE)
          rollLenCap.setBounds (le.getX(), le.getY(), le.getWidth(), 11);
          rollLenKnob.setBounds (juce::Rectangle<int> (0, 0, 40, 40)
                                   .withCentre ({ le.getCentreX(), le.getY() + 11 + 18 }));
          rollCaps.push_back ({ { pf.getX(), pf.getY(), pf.getWidth(), 11 }, "PAGE FOLLOW" });
          if (pageFollowSel)
          {
              const int w = juce::jmin (pf.getWidth() - 4, pageFollowSel->contentWidth());
              const int h = juce::jmin (pf.getHeight() - 16, pageFollowSel->contentHeight());
              pageFollowSel->setBounds (pf.getX() + 2, pf.getY() + 15, w, h);
          } }

        // SAMPLE instrument: drop zone strip at the top of the grid window. Hidden in SONG
        // MODE - otherwise it draws over the song blocks (the "black band" over the grid).
        const bool sampleVoice = (activeVoice == kSampleVoice);
        const bool showSampler = sampleVoice && ! songView();
        if (showSampler) rollSampler.setBounds (inner.removeFromTop (26).reduced (2, 1));
        rollSampler.setVisible (showSampler);

        rRollGrid = inner.reduced (2);

        // ---- GENERATE sub-column (no tab; "GENERATE" heading drawn in paint) ----
        auto gcol = genCol;
        gcol.removeFromTop (18);                        // room for the GENERATE heading
        auto encBox = [this] (int ip, juce::Rectangle<int> cell, const char* lov)
        {
            if (ip < 0) return; placeKnob (*ctls[ip], cell, 36, 48, lov);
        };

        // two columns: left = ACID / DENSITY / PLAY, right = 1·inf / NOTES / RECORD
        auto gL = gcol.removeFromLeft (gcol.getWidth() / 2);
        auto gR = gcol;
        auto squareIn = [] (juce::Rectangle<int> r) {        // fixed-size square, centred
            const int sq = juce::jmin (46, juce::jmin (r.getWidth() - 6, r.getHeight() - 6));
            return juce::Rectangle<int> (0, 0, sq, sq).withCentre (r.getCentre()); };
        // left column: 1 / infinity, DENSITY
        { auto ir = gL.removeFromTop (40).reduced (8, 8); const int bw2 = (ir.getWidth() - 6) / 2;
          genOnce.setBounds    (ir.getX(),             ir.getY(), bw2, ir.getHeight());
          genLoopInf.setBounds (ir.getX() + bw2 + 6,   ir.getY(), bw2, ir.getHeight()); }
        // right column row 1: NORMAL/ACID
        if (genModeSel) genModeSel->setBounds (gR.removeFromTop (40).reduced (6, 4));
        // row 2 spans the full width: DENS on/off selector | DENSITY knob | NOTES knob
        { auto rowL = gL.removeFromTop (70); gR.removeFromTop (70);
          juce::Rectangle<int> row (gL.getX(), rowL.getY(), gR.getRight() - gL.getX(), 70);
          auto densCell = row.removeFromLeft (74);                         // DENS 2-LED selector (caption above)
          rDensCap = { densCell.getX(), densCell.getY() + 6, densCell.getWidth(), 11 };
          if (genDensSel) genDensSel->setBounds (densCell.withTrimmedTop (16).reduced (6, 6));
          auto densKnob = row.removeFromLeft (row.getWidth() / 2);
          encBox (rid ("generate_dens"),  densKnob, "DENSITY");
          encBox (rid ("generate_notes"), row,      "NOTES"); }
        // CHORD MODE knob (same knob size as DENSITY/NOTES) centred across both columns, with a
        // FREE/AUTO/DB readout drawn in paint() below it (narrow, centred box)
        { auto acRow = gL.removeFromTop (56); gR.removeFromTop (56);
          juce::Rectangle<int> full (gL.getX(), acRow.getY(), gR.getRight() - gL.getX(), 56);
          const int cmi = rid ("chords_auto_chord");
          if (cmi >= 0)
          {
              auto& c = *ctls[cmi];
              c.showLabel = true;
              c.label.setBounds (full.getX(), full.getY(), full.getWidth(), 10);
              c.label.setJustificationType (juce::Justification::centred);
              c.label.setText ("CHORD MODE", juce::dontSendNotification);
              c.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
              const int sz = 34;
              c.slider.setBounds (juce::Rectangle<int> (0, 0, sz, sz).withCentre ({ full.getCentreX(), full.getY() + 10 + sz / 2 }));
              const int rw = 84;                       // narrow, centred readout (was full column width)
              rChordMode = { full.getCentreX() - rw / 2, full.getBottom() - 13, rw, 12 };
          } }
        // PLAY (left) / REC (right) below the CHORD MODE control - rectangular, to match the cassette transport
        runButton.setBounds (gL.removeFromTop (50).reduced (3, 2));         // rectangular PLAY (play symbol)
        { const int ri = rid ("record");
          if (ri >= 0) { auto& rc = ctls[ri]->button;
              rc.setButtonText (juce::String());
              rc.getProperties().set ("xport", 2);                         // REC circle symbol
              rc.getProperties().set ("hue", (int) 0xfff392b0);            // REC bright violet
              rc.setBounds (gR.removeFromTop (50).reduced (3, 2)); } }      // rectangular REC
    }
    // ===== FX: REVERB / DELAY / GATE (three stacked sections) =====
    rFX = { 1110, top + 308, 450, 282 };
    gPanels.push_back ({ rFX, "FX" });
    {
        auto fid = [this] (const char* id) -> int {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) return i;
            return -1; };
        auto mBtn = [this] (int idx, juce::Rectangle<int> r, const char* lov) {
            if (idx < 0) return; auto& c = *ctls[idx];
            if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r); } };
        auto fxEnc = [this] (int idx, juce::Rectangle<int> cell, const char* lov) {
            if (idx < 0) return; placeKnob (*ctls[idx], cell, 36, 48, lov); };
        auto encRow = [&] (juce::Rectangle<int> row, std::initializer_list<std::pair<const char*, const char*>> ids) {
            const int n = (int) ids.size(); if (n == 0) return;
            const int w = row.getWidth() / n; int i = 0;
            for (auto& it : ids) { fxEnc (fid (it.first), { row.getX() + i * w, row.getY(), w, row.getHeight() }, it.second); ++i; } };

        auto inner = rFX.reduced (8); inner.removeFromTop (16);
        const int secH = inner.getHeight() / 3;

        // ---- REVERB ---- (heading sits over the encoders)
        { auto sec = inner.removeFromTop (secH);
          auto left = sec.removeFromLeft (34);
          mBtn (fid ("fx_reverb_mute"), juce::Rectangle<int> (left.getX() + 2, left.getCentreY() - 12, 26, 24), "M");
          auto selc = sec.removeFromRight (92);
          if (revTypeSel) revTypeSel->setBounds (selc.reduced (6, 8));
          rReverbHd = sec.removeFromTop (14);
          encRow (sec.reduced (2, 2), { {"fx_reverb_size","SIZE"}, {"fx_reverb_decay","DECAY"},
                                        {"fx_reverb_tone","TONE"}, {"fx_reverb_level","LEVEL"} }); }

        // ---- DELAY ----
        { auto sec = inner.removeFromTop (secH);
          auto left = sec.removeFromLeft (34);
          mBtn (fid ("fx_tape_mute"), juce::Rectangle<int> (left.getX() + 2, left.getCentreY() - 23, 26, 20), "M");
          mBtn (fid ("fx_ping_pong"), juce::Rectangle<int> (left.getX() + 2, left.getCentreY() + 1,  26, 20), "PP");
          rDelayHd = sec.removeFromTop (14);
          auto body = sec.reduced (2, 2);
          const int cw = (body.getWidth() - 46) / 4;                 // 4 encoders + a 46px S/T switch strip
          encRow (body.removeFromLeft (cw), { {"fx_tape_time","TIME"} });
          { auto ss = body.removeFromLeft (46);                      // T/S switch (button + LEDs) right of the TIME dial
            if (delaySyncSel) delaySyncSel->setBounds (ss.withSizeKeepingCentre (44, 36)); }
          encRow (body, { {"fx_tape_feedback","F.BACK"}, {"fx_tape_age","AGE"}, {"fx_tape_level","LEVEL"} }); }

        // ---- GATE: ON activator + PATTERN / LENGTH / DEPTH / TARGET encoders ----
        // Uses the SAME 34px left column as REVERB/DELAY so the ON button lines up under the
        // M buttons and the encoder columns align with the rows above. Heading nudged down.
        { auto sec = inner;
          sec.removeFromTop (3);                       // move the GATE label/row down a little
          rGateHd = sec.removeFromTop (14);
          auto left = sec.removeFromLeft (34);         // match REVERB/DELAY -> ON aligns with M column
          mBtn (fid ("fx_gate_mute"),
                juce::Rectangle<int> (left.getX() + 2, left.getCentreY() - 12, 30, 24), "ON");
          encRow (sec.reduced (2, 2), { {"fx_gate_pattern","RATE"}, {"fx_gate_length","WIDTH"},
                                        {"fx_gate_depth","DEPTH"}, {"fx_gate_target","TARGET"} }); }
    }

    // ===== ROW 3: VOICE (one wide strip) | DJ FILTER | TRANSPOSE / TIME =====
    rVoice = { 40, top + 598, 1120, 250 };
    gPanels.push_back ({ rVoice, juce::String (kVoiceLabel[activeVoice]) + " SYNTH" });
    synthCaps.clear(); rSourceMixer = {};
    { auto b = rVoice.reduced (6); b.removeFromTop (16);
      if (activeVoice == 0)
          layChordsJuno (b);                  // CHORDS = Juno-60 arrangement
      else if (activeVoice == 1)
          layBassTB303 (b);                   // BASS = TB-303 arrangement
      else if (activeVoice == 2)
          layMelody (b);                      // MELODY = Juno-106 arrangement
      else if (activeVoice == kSampleVoice)
          laySample (b);                      // SAMPLE = sample player as a poly SH-101 voice
      else   // MELODY 2: reuse the BASS panel (TB engine) or the MELODY panel (SH engine)
      {
          if (proc.apvts.getRawParameterValue ("melody_2_engine")->load() > 0.5f) layMel2TB (b);
          else                                                                    layMel2SH (b);
      } }
    // MELODY 2: TB/SH engine selector, in the HEADER below the preset (visible only on this voice)
    if (mel2EngineSel)
    {
        const bool show = (activeVoice == 3);
        mel2EngineSel->setVisible (show);
        if (show) mel2EngineSel->setBounds (rVoice.getX() + 14, rVoice.getY() + 92, 92, 24);
    }
    // MEL2 PRESET name button: a clear bar in the header column, directly under the SH/TB engine
    // selector (click -> Save / Load / Save-as-Default menu, same as every other voice). It used to
    // sit faint in the title bar overlapping a panel label, which read as "no save preset".
    if (activeVoice == 3)
    {
        synthCaps.push_back ({ { rVoice.getX() + 14, rVoice.getY() + 120, 92, 11 }, "PRESET" });
        presetNameBtn[3].setBounds (rVoice.getX() + 14, rVoice.getY() + 132, 92, 22);
    }
    rDJ = { 1164, top + 598, 124, 250 };
    layBox ("DJ FILTER", rDJ, group ("DJ"), 1);   // FILTER / RES / SOURCE knobs (SOURCE auto-laid as the 3rd)
    {   // DJ EQ (former TRANSPOSE box): OLED curve + 10 live meters on top, LO/MID/HI knobs below
        rDjEq = { 1294, top + 598, 266, 150 };         // taller - more room for the display + knobs
        gPanels.push_back ({ rDjEq, "DJ EQ" });
        auto bd = rDjEq.reduced (8); bd.removeFromTop (16);
        rDjEqScreen = bd.removeFromTop (64);           // OLED display (curve + meters) painted in paint()
        bd.removeFromTop (3);
        auto eid = [this] (const char* id) -> int {
            for (int i = 0; i < ctls.size(); ++i) if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) return i; return -1; };
        const char* eq[3] = { "dj_eq_lo", "dj_eq_mid", "dj_eq_hi" };
        const char* el[3] = { "LO", "MID", "HI" };
        const int cw = bd.getWidth() / 3;
        for (int k = 0; k < 3; ++k)
        {
            juce::Rectangle<int> cell (bd.getX() + k * cw, bd.getY(), cw, bd.getHeight());
            if (int e = eid (eq[k]); e >= 0) placeKnob (*ctls[e], cell, 28, 38, el[k]);
        }
    }
    {   // TIME: three radio buttons (STRAIGHT / TRIPLET / HALF) - moved down under the taller DJ EQ
        juce::Rectangle<int> rTime { 1294, top + 756, 266, 92 };
        gPanels.push_back ({ rTime, "TIME" });
        auto bd = rTime.reduced (8); bd.removeFromTop (16);
        bd.removeFromTop (14);                              // caption row (drawn in paint)
        const int sq = 36, gap = 28;
        const int total = 3 * sq + 2 * gap;
        const int y = bd.getCentreY() - sq / 2;
        int x = bd.getCentreX() - total / 2;
        timeStraight.setBounds (x, y, sq, sq); x += sq + gap;
        timeTriplet .setBounds (x, y, sq, sq); x += sq + gap;
        timeHalf    .setBounds (x, y, sq, sq);
    }

    // ===== ROW 4: MIXER | TAPE | SIDECHAIN + BREAKDOWN =====
    rMixer = { 40, top + 856, 852, 290 };
    gPanels.push_back ({ rMixer, "MIXER" });
    {
        // channels in DRUM order, with MidTom (MT) now present
        static const char* chans[14] = { "Kick","Snare","MidTom","Rim","Clap","C.Hat","O.Hat","Cowbell",
                                          "Break","Bass","Chords","Melody","Melody 2","Sample" };
        auto inner = rMixer.reduced (8); inner.removeFromTop (16);
        inner.removeFromTop (17);                  // channel-name strip at the TOP (above M/S)
        // reserve a slim bar at the very bottom for the global MUTES OFF / SOLOS OFF buttons;
        // this tightens the knob stack above so the encoders move up
        auto bottomBar = inner.removeFromBottom (22);
        inner.removeFromBottom (3);
        inner.removeFromLeft (30);                 // row-label gutter (REV/DLY/PAN/VOL)
        const int n = 14, cw = inner.getWidth() / n;
        for (int ch = 0; ch < n; ++ch)
        {
            juce::Rectangle<int> col (inner.getX() + ch * cw, inner.getY(), cw, inner.getHeight());
            int mute = -1, solo = -1, rev = -1, dly = -1, pan = -1, vol = -1;
            juce::String pref = juce::String ("Mixer ") + chans[ch] + " ";
            for (int i = 0; i < ctls.size(); ++i)
            {
                const juce::String nm = dlp::PARAMS[ctls[i]->def].name;
                if (! nm.startsWith (pref)) continue;
                const juce::String a = nm.substring (pref.length());
                if (a == "Mute") mute = i; else if (a == "Solo") solo = i;
                else if (a == "Reverb") rev = i; else if (a == "Delay") dly = i;
                else if (a == "Pan") pan = i; else if (a == "Volume") vol = i;
            }
            auto c2 = col.reduced (2);
            // compact M / S push buttons, centred as a tight pair (frees column width)
            auto ms = c2.removeFromTop (22);
            const int bw = juce::jmin (20, (ms.getWidth() - 3) / 2);
            auto msc = ms.withSizeKeepingCentre (bw * 2 + 3, ms.getHeight());
            if (mute >= 0) { ctls[mute]->button.setButtonText ("M"); ctls[mute]->button.setBounds (msc.removeFromLeft (bw)); }
            msc.removeFromLeft (3);
            if (solo >= 0) { ctls[solo]->button.setButtonText ("S"); ctls[solo]->button.setBounds (msc.removeFromLeft (bw)); }
            c2.removeFromTop (4);
            // REV / DLY / PAN / VOL knobs — four equal cells down the strip
            const int mixKnob = 32;
            const int knobCellH = c2.getHeight() / 4;
            for (int k : { rev, dly, pan, vol })
                if (k >= 0)
                {
                    auto kr = c2.removeFromTop (knobCellH);
                    ctls[k]->showLabel = false;
                    ctls[k]->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);   // no number box
                    const int sz = juce::jmin (juce::jmin (kr.getWidth(), kr.getHeight()), mixKnob);
                    ctls[k]->slider.setBounds (juce::Rectangle<int> (0, 0, sz, sz).withCentre (kr.getCentre()));
                }
        }
        // global MUTES OFF / SOLOS OFF, centred at the bottom, M/S button height
        const int gbw = 78, gh = juce::jmin (20, bottomBar.getHeight());
        auto gb = bottomBar.withSizeKeepingCentre (gbw * 2 + 10, gh);
        mutesOffBtn.setBounds (gb.removeFromLeft (gbw));
        gb.removeFromLeft (10);
        solosOffBtn.setBounds (gb.removeFromLeft (gbw));
    }
    // TAPE laid out like the Max: reel OLED + rate buttons at left, tape-character
    // knobs and a transport stack at right, VARISPEED/TAPE STOP caption up top.
    rTape = { 896, top + 856, 500, 290 };
    gPanels.push_back ({ rTape, scratchSlide > 0.5f ? "VINYL" : "TAPE" });
    {
        // TAPE and SCRATCH content both live inside the tapeSlot clip container (bounds = rTape) and
        // slide horizontally in SLOT-LOCAL coords - so anything past the panel edge is clipped, never
        // spilling onto the MIXER (left) or SIDECHAIN/BREAKDOWN (right).
        tapeSlot.setBounds (rTape);
        const juce::Rectangle<int> slotR { 0, 0, rTape.getWidth(), rTape.getHeight() };
        const int slideW = rTape.getWidth() + 24;
        const int tapeDX  = -(int) (scratchSlide * slideW);                 // tape slides left
        const int scrDX   =  (int) ((1.0f - scratchSlide) * slideW);        // scratch slides in from right

        auto body = slotR.reduced (8).translated (tapeDX, 0); body.removeFromTop (18);
        rScMeter = {};                             // sidechain meter now drawn inside the cassette OLED
        auto rightCol = body.removeFromRight (176);
        body.removeFromRight (6);
        rTapeCap = body.removeFromTop (22);        // VARISPEED / TAPE STOP caption + arrow (paint)
        body.removeFromTop (2);
        // left: OLED reel display with a row of rate buttons beneath
        auto rateRow = body.removeFromBottom (30);
        tapeDisplay.setBounds (body.reduced (0, 2));
        const int rbw = rateRow.getWidth() / 5;
        for (int i = 0; i < 5; ++i)
            tapeBtns[i]->setBounds (juce::Rectangle<int> (rateRow.getX() + i * rbw, rateRow.getY(),
                                                          rbw, rateRow.getHeight()).reduced (2, 1));
        // right: 2x2 tape knobs over a transport button row (slot-local cell -> reparented ctls)
        auto xport = rightCol.removeFromBottom (30);
        rightCol.removeFromBottom (6);
        // reparent the Tape-group knobs into the clip slot (once) so they slide/clip with the panel
        for (int gi : group ("Tape"))
        {
            auto* c = ctls[gi];
            if (c->slider.getParentComponent() != &tapeSlot)
            {
                tapeSlot.addChildComponent (c->slider);
                tapeSlot.addChildComponent (c->label);
                if (c->isButton) tapeSlot.addChildComponent (c->button);
            }
        }
        layoutGroup (group ("Tape"), rightCol, 2);
        const int xbw = xport.getWidth() / 3;        // PLAY / STOP / REV (SYNC removed)
        for (int i = 0; i < 3; ++i)
            tapeBtns[5 + i]->setBounds (juce::Rectangle<int> (xport.getX() + i * xbw, xport.getY(),
                                                             xbw, xport.getHeight()).reduced (2, 1));

        // ---- SCRATCH content: turntable on the left; SCRATCH caption, MODE + LEDs, and the crossfader
        //      (A .. B, in the right third) stacked in the right column ----
        auto sbody = slotR.reduced (8).translated (scrDX, 0); sbody.removeFromTop (18);
        auto sRight = sbody.removeFromRight (206); sbody.removeFromRight (8);   // wider control column -> narrower deck
        sbody.removeFromTop (2);                                               // less top padding -> taller deck
        scratchDisplay.setBounds (sbody.reduced (0, 2));
        { auto col = sRight;
          col.removeFromTop (28);                            // SCRATCH caption painted here
          auto modeRow = col.removeFromTop (48);
          scratchAutoGateBtn.setBounds    (modeRow.removeFromTop (23).reduced (4, 1));
          modeRow.removeFromTop (2);
          scratchAutoScratchBtn.setBounds (modeRow.removeFromTop (23).reduced (4, 1));
          // crossfader in the right third: A .. B(MIX) with a handle (drawn by XfaderLNF); B is a lit switch
          col.removeFromTop (8);
          auto xf = col.removeFromTop (36);
          rScrXfRow = xf;
          auto fr = xf; fr.removeFromLeft (18); fr.removeFromRight (22);
          scratchXfader.setBounds (fr.reduced (2, 10));
          scratchBBtn.setBounds (xf.getRight() - 20, xf.getY() + 8, 19, xf.getHeight() - 14);
          // LFO ROW: rate encoder, LINK switch, DEPTH, RECENTER (captions painted)
          col.removeFromTop (8);
          auto knobRow = col.removeFromTop (56);
          scratchLfoDiv.setBounds (knobRow.removeFromLeft (52).reduced (5, 2));
          if (scratchLinkSel) scratchLinkSel->setBounds (knobRow.removeFromLeft (40).reduced (3, 12));
          auto depthCell = knobRow.removeFromLeft (56);
          scratchLfoDepth.setBounds (depthCell.reduced (5, 2));
          scratchRecenter.setBounds (knobRow.reduced (5, 2));
          // bottom: SYNC/HZ + RND stacked on the left (under LFO/LINK); SHAPE encoder under DEPTH
          col.removeFromTop (4);
          auto botRow = col.removeFromTop (56);
          scratchLfoShape.setBounds (juce::Rectangle<int> (depthCell.getX(), botRow.getY(), depthCell.getWidth(), botRow.getHeight()).reduced (5, 2));
          auto swCol = botRow.removeFromLeft (92);
          auto syncR = swCol.removeFromTop (30);
          if (scratchSyncSel) scratchSyncSel->setBounds (syncR.reduced (6, 1));
          if (scratchRandSel) scratchRandSel->setBounds (swCol.reduced (6, 2)); }

        // visibility follows the slide; the DJ toggle sits in the panel's top-right corner (always on)
        const bool tapeVis = scratchSlide < 0.999f, scrVis = scratchSlide > 0.001f;
        tapeDisplay.setVisible (tapeVis);
        for (int i = 0; i < 5; ++i) tapeBtns[i]->setVisible (tapeVis);
        for (int i = 5; i < 8; ++i) tapeBtns[i]->setVisible (tapeVis);
        for (int gi : group ("Tape"))        // tape knobs follow the tape side
        { auto* c = ctls[gi]; c->slider.setVisible (tapeVis); c->label.setVisible (tapeVis);
          if (c->isButton) c->button.setVisible (tapeVis); }
        scratchDisplay.setVisible (scrVis);
        scratchAutoGateBtn.setVisible (scrVis);
        scratchAutoScratchBtn.setVisible (scrVis);
        scratchXfader.setVisible (scrVis);
        scratchBBtn.setVisible (scrVis);
        scratchLfoDiv.setVisible (scrVis);
        scratchRecenter.setVisible (scrVis);
        scratchLfoDepth.setVisible (scrVis);
        scratchLfoShape.setVisible (scrVis);
        if (scratchSyncSel) scratchSyncSel->setVisible (scrVis);
        if (scratchRandSel) scratchRandSel->setVisible (scrVis);
        if (scratchLinkSel) scratchLinkSel->setVisible (scrVis);
        scratchToggle.setBounds (rTape.getRight() - 40, rTape.getY() + 4, 32, 18);
    }
    {   // SIDECHAIN: TARGET dropdown on top, HOLD / RELEASE / DEPTH knobs below
        juce::Rectangle<int> rSC { 1400, top + 856, 160, 140 };
        gPanels.push_back ({ rSC, "SIDECHAIN" });
        auto bd = rSC.reduced (8); bd.removeFromTop (16);
        auto trow = bd.removeFromTop (34);
        synthCaps.push_back ({ { trow.getX(), trow.getY(), trow.getWidth(), 11 }, "TARGET" });
        scTargetBox.setBounds (trow.withTrimmedTop (12).reduced (2, 0).withTrimmedBottom (2));
        auto findCtl = [this] (const char* id) -> Ctl* {
            for (auto* c : ctls) if (juce::String (dlp::PARAMS[c->def].id) == id) return c; return nullptr; };
        const int cw = bd.getWidth() / 3;   // HOLD | RELEASE | DEPTH
        if (Ctl* h = findCtl ("sidechain_hold"))    placeKnob (*h, { bd.getX(),          bd.getY(), cw, bd.getHeight() }, 28, 40, "HOLD");
        if (Ctl* r = findCtl ("sidechain_release")) placeKnob (*r, { bd.getX() + cw,     bd.getY(), cw, bd.getHeight() }, 28, 40, "RELEASE");
        if (Ctl* d = findCtl ("sidechain_depth"))   placeKnob (*d, { bd.getX() + 2 * cw, bd.getY(), cw, bd.getHeight() }, 28, 40, "DEPTH");
    }
    rXfade = { 1400, top + 1000, 160, 146 };
    gPanels.push_back ({ rXfade, "BREAKDOWN" });
    {
        auto inner = rXfade.reduced (8); inner.removeFromTop (16);
        auto findCtl = [this] (const char* id) -> Ctl* {
            for (auto* c : ctls) if (juce::String (dlp::PARAMS[c->def].id) == id) return c; return nullptr; };
        auto saveRow = inner.removeFromBottom (24);
        const int cw = inner.getWidth() / 2;
        auto leftCell  = inner.removeFromLeft (cw);
        auto rightCell = inner;
        const int labH = 11, boxH = 13;
        const int sz = juce::jmax (12, juce::jmin (juce::jmin (leftCell.getWidth(), leftCell.getHeight() - labH - boxH), 44));
        // left encoder: the crossfader (caption painted), right encoder: SLOT — same size, aligned
        rXfadeCap = { leftCell.getX(), leftCell.getY(), leftCell.getWidth(), labH };
        styleValueBox (xfader, juce::jmin (leftCell.getWidth() - 4, 46), boxH);
        xfader.textFromValueFunction = [] (double v) { return juce::String (1 + juce::jlimit (0, 3, (int) std::round (v * 3.0))); };
        xfader.updateText();   // XFADE reads 1-4 (the four scene memories), not 0.00-1.00
        const int bodyH = sz + boxH;
        xfader.setBounds (juce::Rectangle<int> (0, 0, sz + 10, bodyH)
                              .withCentre ({ leftCell.getCentreX(), leftCell.getY() + labH + 1 + bodyH / 2 }));
        if (Ctl* slot = findCtl ("xfade_slot")) placeKnob (*slot, rightCell, sz, 46, "SLOT");
        // SAVE directly under the SLOT encoder (moved up, closer to the encoders)
        if (Ctl* save = findCtl ("xfade_save"); save && save->isButton)
        {
            save->button.setButtonText ("SAVE");
            const int saveY = leftCell.getY() + labH + 1 + bodyH + 5;
            save->button.setBounds (rightCell.getX() + 3, saveY, rightCell.getWidth() - 6,
                                    juce::jmin (22, saveRow.getBottom() - saveY));
        }
        juce::ignoreUnused (saveRow);
    }

    updateVisibility();

    // scale the whole (design-coordinate) UI to the current window size
    const float s = (float) getWidth() / (float) kDesignW;
    const auto xform = juce::AffineTransform::scale (s);
    // SONG MODE: the 16-block grid is painted into rRollGrid and handled in mouseDown,
    // so hide any child control sitting over the grid - otherwise it eats the clicks
    // (even a transparent one) and the pattern numbers can't be grabbed.
    if (proc.uiSongView.load() && ! rRollGrid.isEmpty())
        for (auto* c : getChildren())
            if (c != resizer.get() && c != &rollPlayhead && c->isVisible() && rRollGrid.contains (c->getBounds().getCentre()))
                c->setVisible (false);

    for (auto* c : getChildren())
        if (c != resizer.get())
            c->setTransform (xform);

    // (roll playhead overlay retired - the cursor is painted in paint(); keep the inert
    //  child un-positioned and never brought to front so it can't intercept or composite.)
    if (resizer)
    {
        resizer->setTransform ({});
        resizer->setBounds (getWidth() - 16, getHeight() - 16, 16, 16);
        resizer->toFront (false);
    }
}

//==============================================================================
void DigilordAudioProcessorEditor::startWellRain (bool play)
{
    wellRain.trigger (play, juce::Time::getMillisecondCounterHiRes());
    repaint();
}

void DigilordAudioProcessorEditor::updateWellLights (juce::Point<int> mouse, bool inside, double nowMs)
{
    if (nowMs < 0.0) nowMs = juce::Time::getMillisecondCounterHiRes();
    const bool rainDirty = wellRain.update (proc.uiRun.load(), proc.running.load(),
                                           proc.uiTapeStopped.load(), proc.uiSongRun.load(), nowMs);
    const auto old = wellMain;
    const float oldDrum = wellDrums, oldSynth = wellSynth, oldMaster = wellMaster, oldBeat = wellBeat, oldLantern = wellLantern;
    const auto lastMouse = wellMouse;
    const auto follow = [] (float current, float target)
    {
        target = std::isfinite (target) ? juce::jlimit (0.0f, 1.0f, target) : 0.0f;
        // Compress peaks for quiet material; relax smoothly instead of strobing.
        target = std::sqrt (target);
        const float out = current + (target - current) * (target > current ? 0.68f : 0.23f);
        return out < 0.004f ? 0.0f : out;
    };
    wellDrums = follow (wellDrums, proc.uiLightDrums.load (std::memory_order_relaxed));
    wellSynth = follow (wellSynth, proc.uiLightSynth.load (std::memory_order_relaxed));
    wellMaster = follow (wellMaster, proc.uiLightMaster.load (std::memory_order_relaxed));
    wellBeat = proc.uiLightBeat.load (std::memory_order_relaxed);
    const float beatFrac = wellBeat - std::floor (wellBeat);
    wellPulse = proc.running.load() ? std::pow (1.0f - beatFrac, 2.0f) * (0.25f + 0.75f * wellMaster) : 0.0f;
    wellWarm = juce::Colour::fromHSV (0.92f + 0.14f * wellDrums > 1.0f ? 0.92f + 0.14f * wellDrums - 1.0f : 0.92f + 0.14f * wellDrums,
                                        0.70f, 0.85f + 0.15f * wellDrums, 1.0f);
    wellCool = juce::Colour::fromHSV (0.68f - 0.23f * wellSynth, 0.72f, 0.89f + 0.11f * wellSynth, 1.0f);
    const float sum = wellDrums + wellSynth + 0.001f;
    const float balance = (wellDrums + 0.0005f) / sum;
    wellMain = juce::Colour::fromHSV (0.43f + 0.40f * balance + 0.08f * wellPulse,
                                      0.64f + 0.22f * wellMaster, 0.87f + 0.13f * wellMaster, 1.0f);
    lnf.setWellLight (wellMain, wellMaster);
    tapeDisplay.setWellLight (wellCool.interpolatedWith (wellWarm, 0.28f * wellDrums));
    const float scale = (float) kDesignW / (float) juce::jmax (1, getWidth());
    if (inside) wellMouse = mouse.toFloat() * scale;
    wellLantern += ((inside ? 1.0f : 0.0f) - wellLantern) * 0.42f;
    if (wellLantern < 0.005f) wellLantern = 0.0f;
    if (wellLantern > 0.995f) wellLantern = 1.0f;
    if (rainDirty || old != wellMain || std::abs (wellDrums - oldDrum) > 0.005f
        || std::abs (wellSynth - oldSynth) > 0.005f || std::abs (wellMaster - oldMaster) > 0.005f
        || (proc.running.load() && oldBeat != wellBeat)
        || std::abs (wellLantern - oldLantern) > 0.001f || lastMouse != wellMouse)
        repaint();
}

juce::Colour DigilordAudioProcessorEditor::wellPanelColour (const juce::String& title, juce::Rectangle<int> r) const
{
    if (title == "DRUMS" || rDrums.contains (r.getCentre())) return wellWarm;
    if (title == "PIANO ROLL" || title == "ARP" || rVoice.contains (r.getCentre())) return wellCool;
    if (title == "TAPE" || title == "VINYL" || title == "FX") return wellCool.interpolatedWith (wellWarm, 0.46f);
    return wellMain;
}

void DigilordAudioProcessorEditor::panelBox (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title)
{
    if (r.isEmpty()) return;
    const auto rf = r.toFloat();
    const float x = rf.getX(), y = rf.getY(), right = rf.getRight(), bottom = rf.getBottom();
    const auto colour = wellPanelColour (title, r);
    const float energy = title == "DRUMS" ? wellDrums : (title == "PIANO ROLL" ? wellSynth : wellMaster);
    const float cut = 5.0f;
    // Pixel-stepped stone frame, retaining all existing control geometry.
    juce::Path p;
    p.startNewSubPath (x + cut, y); p.lineTo (right - cut, y);
    p.lineTo (right - cut, y + cut); p.lineTo (right, y + cut);
    p.lineTo (right, bottom - cut); p.lineTo (right - cut, bottom - cut);
    p.lineTo (right - cut, bottom); p.lineTo (x + cut, bottom);
    p.lineTo (x + cut, bottom - cut); p.lineTo (x, bottom - cut);
    p.lineTo (x, y + cut); p.lineTo (x + cut, y + cut); p.closeSubPath();
    const auto base = juce::Colour (0xff080918).interpolatedWith (colour, 0.034f + 0.040f * energy);
    g.setColour (base); g.fillPath (p);
    // A compact pool of coloured light, stronger on actual rhythmic peaks.
    const auto centre = juce::Point<float> (rf.getCentreX(), y + rf.getHeight() * 0.2f);
    juce::ColourGradient pool (colour.withAlpha (0.075f + 0.18f * energy), centre,
        juce::Colours::transparentBlack, centre.translated (juce::jmax (50.0f, rf.getWidth() * 0.52f), 0.0f), true);
    g.setGradientFill (pool); g.fillPath (p);
    g.setColour (colour.withAlpha (0.19f + 0.22f * energy));
    g.strokePath (p, juce::PathStrokeType (4.0f));
    g.setColour (colour.withAlpha (0.72f + 0.25f * energy));
    g.strokePath (p, juce::PathStrokeType (1.1f));

    // Hand-shaped little masonry clusters along the border, not over the controls.
    // Deterministic geometry; only their luminance changes with music.
    const int blocks = juce::jlimit (2, 20, r.getWidth() / 29);
    for (int i = 0; i < blocks; ++i)
    {
        const unsigned n = (unsigned) (r.getX() * 131 + r.getY() * 61 + i * 193);
        const float xx = x + 8.0f + (float) i * (rf.getWidth() - 16.0f) / (float) blocks;
        const float hh = (float) (3 + (n % 4) * 2);
        g.setColour (colour.withAlpha (0.16f + 0.12f * (float) (n % 3) + energy * 0.16f));
        g.fillRect (xx, bottom - hh - 1.0f, 3.0f, hh);
        g.fillRect (xx + 3.0f, bottom - 5.0f, 5.0f, 3.0f);
        if (n % 3 == 0)
        {
            g.fillRect (xx - 3.0f, bottom - 4.0f, 3.0f, 2.0f);
            g.fillRect (xx + 6.0f, bottom - 8.0f, 2.0f, 4.0f);
        }
        if (n % 5 == 0)
        {
            g.setColour (colour.withAlpha (0.68f + energy * 0.25f));
            g.fillRect (xx, bottom - hh - 1.0f, 3.0f, 2.0f);
            g.fillRect (xx + 10.0f, bottom - 5.0f, 2.0f, 2.0f);
        }
        if (n % 4 == 0)
        {
            g.setColour (colour.withAlpha (0.20f + 0.16f * energy));
            g.fillRect (xx + 7.0f, y + 1.0f, 3.0f, 4.0f + (float) (n % 3) * 2.0f);
            g.fillRect (xx + 10.0f, y + 1.0f, 3.0f, 3.0f);
        }
    }
    if (title.isNotEmpty())
    {
        const auto f = juce::Font (juce::FontOptions().withHeight (13.0f)).boldened();
        g.setFont (f);
        const float tw = juce::jmin (rf.getWidth() - 4.0f, (float) f.getStringWidth (title) + 25.0f);
        const auto tab = juce::Rectangle<float> (x + 4.0f, y - 13.0f, tw, 16.0f);
        g.setColour (juce::Colour (0xff080919)); g.fillRect (tab);
        g.setColour (colour.withAlpha (0.84f));
        g.drawHorizontalLine ((int) tab.getY(), tab.getX() + 1.0f, tab.getRight() - 4.0f);
        g.fillRect (tab.getX() + 2.0f, tab.getY() + 4.0f, 3.0f, 3.0f);
        g.fillRect (tab.getX() + 2.0f, tab.getY() + 9.0f, 3.0f, 3.0f);
        g.setColour (colour.interpolatedWith (dl::ink, 0.18f));
        g.drawText (title, tab.withTrimmedLeft (9.0f), juce::Justification::centredLeft, false);
    }
}

void DigilordAudioProcessorEditor::drawWellFauna (juce::Graphics& g)
{
    static const juce::Image rabbit = lantern::makeSprite (lantern::rabbit);
    static const juce::Image cat = lantern::makeSprite (lantern::cat);
    static const juce::Image giraffe = lantern::makeSprite (lantern::giraffe);
    static const juce::Image lizard = lantern::makeSprite (lantern::lizard);
    static const juce::Image owl = lantern::makeSprite (lantern::owl);
    auto statue = [&] (const juce::Image& sprite, juce::Rectangle<int> panel,
                        float x, float y, float height, float base)
    {
        if (panel.isEmpty()) return;
        const auto b = panel.toFloat();
        const auto centre = juce::Point<float> (b.getX() + b.getWidth() * x, b.getY() + b.getHeight() * y);
        const auto target = juce::Rectangle<float> (height * 36.0f / 44.0f, height).withCentre (centre);
        const float nearness = juce::jlimit (0.0f, 1.0f, 1.0f - centre.getDistanceFrom (wellMouse) / 220.0f) * wellLantern;
        const float alpha = juce::jlimit (0.0f, 0.91f, base + 0.14f * wellMaster + 0.40f * nearness);
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (panel.reduced (4));
        // The carved animals sit behind every label, control and note. Their
        // shades brighten when the lantern reaches them; eyes stay discernible.
        lantern::drawFauna (g, sprite, target, alpha);
    };
    // Place the guardians in existing chambers, not in the sequencer's cells.
    statue (rabbit,  rDrums, 0.69f, 0.60f, 144.0f, 0.51f);
    statue (lizard,  rDrums, 0.88f, 0.65f, 116.0f, 0.43f);
    statue (cat,     rFX,    0.61f, 0.53f, 132.0f, 0.41f);
    statue (owl,     rVoice, 0.054f,0.74f, 100.0f, 0.52f);
    statue (giraffe, rTape,  0.82f, 0.54f, 158.0f, 0.46f);
}

void DigilordAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.addTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kDesignW));  // scale to window
    const int woodW = 34;
    const float W = (float) kDesignW, H = (float) kDesignH;

    // A very dark chamber with little deterministic pixel crystals in the gutters.
    const juce::Rectangle<float> plate (0.0f, 0.0f, W, H);
    g.setColour (vectorBase);
    g.fillRect (plate);
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < 66; ++i)
        {
            const float yy = 12.0f + (float) i * (H - 24.0f) / 66.0f;
            const float xx = side == 0 ? 12.0f + (float) (i * 11 % 17) : W - 28.0f + (float) (i * 13 % 17);
            const auto c = i % 3 == 0 ? wellWarm : wellCool;
            g.setColour (c.withAlpha (0.25f + 0.32f * wellMaster + 0.11f * wellPulse));
            g.fillRect (xx, yy, 3.0f, (i % 4 == 0 ? 8.0f : 3.0f));
            if (i % 4 == 0) { g.fillRect (xx - 3.0f, yy + 3.0f, 3.0f, 2.0f); g.fillRect (xx + 3.0f, yy + 6.0f, 4.0f, 2.0f); }
            if (i % 9 == 0) { g.setColour (c.withAlpha (0.7f)); g.fillRect (xx + 3.0f, yy + 3.0f, 2.0f, 2.0f); }
        }
    g.setColour (vectorGuide);
    g.drawRect (plate.reduced (4.0f), 1.0f);
    g.setColour (vectorFocus);
    frameCorners (g, plate.reduced (8.0f), 19.0f);

    // ---- header: DIGILORD MUSIC PROGRAMMER on one line ----
    juce::Rectangle<int> logo (woodW + 10, 6, 560, 54);
    g.setColour (vectorGuide);
    g.drawRoundedRectangle (logo.toFloat(), 3.0f, 1.0f);
    const int bx = logo.getX() + 14;
    juce::Font big (juce::FontOptions().withHeight (28.0f)); big = big.boldened();
    g.setColour (wellMain.interpolatedWith (dl::ink, 0.28f));
    g.setFont (big);
    g.drawText ("DIGILORD", bx, logo.getY() + 6, 200, 42, juce::Justification::left);
    const int w1 = big.getStringWidth ("DIGILORD");
    juce::Font sub (juce::FontOptions().withHeight (13.0f)); sub = sub.boldened();
    g.setColour (vectorText);
    g.setFont (sub);
    g.drawText ("MUSIC PROGRAMMER", bx + w1 + 14, logo.getY() + 6, 260, 42, juce::Justification::left);
    // build stamp — confirm the loaded build
    g.setColour (dl::orange);
    g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).boldened());
    g.drawText (DL_BUILD, logo.getRight() - 150, logo.getY() + 34, 140, 14, juce::Justification::right);
    // live tempo readout — shows the host tempo the sequencer is locked to (SYNC when host-linked)
    {
        const bool sync = proc.uiHostSync.load() != 0;
        g.setColour (sync ? dl::green : dl::phos.withAlpha (0.7f));
        g.setFont (juce::Font (juce::FontOptions().withHeight (10.0f)).boldened());
        g.drawText (juce::String (proc.uiTempo.load(), 1) + (sync ? " BPM SYNC" : " BPM"),
                    logo.getRight() - 150, logo.getY() + 48, 140, 13, juce::Justification::right);
    }

    // SONG MODE pattern/state box outline + caption (controls themselves are child components)
    if (! rSongPatTop.isEmpty())
    {
        auto b = rSongPatTop.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillRoundedRectangle (b, 3.0f);
        g.setColour (dl::phos.withAlpha (0.5f));             g.drawRoundedRectangle (b, 3.0f, 1.0f);
        g.setColour (dl::phos.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        g.drawText ("PATTERN", rSongPatTop.getX(), rSongPatTop.getY() - 11, rSongPatTop.getWidth(), 10, juce::Justification::centred);
    }
    if (! rSongStateCap.isEmpty())
    {
        g.setColour (dl::phos.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        g.drawText ("SAVE STATE", rSongStateCap, juce::Justification::centred);
    }

    g.setColour (vectorText);
    g.setFont (juce::Font (juce::FontOptions().withHeight (14.0f)).boldened());
    g.drawText ("DIGIPHEX ELECTRONICS", kDesignW - woodW - 320, 12, 310, 17,
                juce::Justification::right);
    g.setColour (vectorText);
    g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)));
    g.drawText ("A Digital Effects Company", kDesignW - woodW - 320, 30, 310, 14,
                juce::Justification::right);

    for (auto& p : gPanels) panelBox (g, p.r, p.title);
    drawWellFauna (g);

    // SIDECHAIN meter across the top of the cassette: label + segmented pump meter
    // (sidechain meter now lives on the cassette OLED — see TapeDisplay)

    // BREAKDOWN: XFADE caption over the crossfader encoder
    if (! rXfadeCap.isEmpty())
    {
        g.setColour (dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)));
        g.drawText ("XFADE", rXfadeCap, juce::Justification::centred, false);
    }

    // TAPE: VARISPEED / TAPE STOP caption on top, a centred down-arrow below it
    // (pointing at the cassette) so the text and arrow no longer collide
    // (TAPE VARISPEED caption now painted by tapeSlot.onPaint, slot-local)

    // PIANO ROLL header: draggable number-box bodies + outlines
    for (auto& r : dragBoxRects)
    {
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.toFloat(), 2.0f);
        g.setColour (dl::phos.withAlpha (0.55f));
        g.drawRoundedRectangle (r.toFloat(), 2.0f, 1.0f);
    }
    // PIANO ROLL header captions (PATTERN / SHIFT / LENGTH ...)
    g.setColour (dl::inkDim);
    g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
    for (auto& cap : rollCaps)
        if (! cap.first.isEmpty())
            g.drawText (cap.second, cap.first, juce::Justification::centred, false);

    // GENERATE sub-column heading (no tab; it is part of the piano roll)
    if (! rGenerate.isEmpty())
    {
        g.setColour (vectorText);
        g.setFont (juce::Font (juce::FontOptions().withHeight (13.0f)).boldened());
        g.drawText ("GENERATE", rGenerate.getX(), rGenerate.getY(), rGenerate.getWidth(), 15,
                    juce::Justification::centred, false);
        if (! rDensCap.isEmpty())                        // "DENS" caption above the OFF/ON selector
        {
            g.setColour (dl::ink);                        // match the knob labels (getLabelFont: 11px, regular)
            g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)));
            g.drawText ("DENS", rDensCap, juce::Justification::centred, false);
        }
    }

    // voice switch-selector captions — same font as the knob labels
    if (! synthCaps.empty())
    {
        g.setColour (dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)));   // match knob-label size (getLabelFont)
        for (auto& cap : synthCaps)
            if (! cap.first.isEmpty()) g.drawText (cap.second, cap.first, juce::Justification::centred, false);
    }

    // TRANSPOSE: an outline marker beside each bar; fill marks the active bar
    const int tActive = proc.uiTransposeIdx.load();
    for (int li = 0; li < (int) barLedRects.size(); ++li)
    {
        auto& r = barLedRects[li];
        const bool on = (li == tActive && proc.running.load());
        g.setColour (on ? vectorFocus : vectorGuide);
        g.drawEllipse (r.toFloat(), on ? 1.25f : 0.75f);
        if (on) g.fillEllipse (r.toFloat().reduced (2.0f));
    }
    // TRANSPOSE sub-caption inside the ARP box
    if (! rTransposeCap.isEmpty())
    {
        g.setColour (dl::ink.withAlpha (0.7f));
        g.setFont (juce::Font (juce::FontOptions().withHeight (10.0f)).boldened());
        g.drawText ("TRANSPOSE", rTransposeCap, juce::Justification::centred);
    }
    // DJ EQ: OLED display with a horizontal EQ curve over 10 live vertical level meters
    if (! rDjEqScreen.isEmpty())
    {
        auto s = rDjEqScreen.toFloat();
        g.setColour (juce::Colour (0xff05091a)); g.fillRoundedRectangle (s, 3.0f);
        g.setColour (dl::phos.withAlpha (0.35f)); g.drawRoundedRectangle (s, 3.0f, 1.0f);
        auto in = rDjEqScreen.reduced (4);
        // 10 live vertical meters
        constexpr int NB = 10;
        const float bw = in.getWidth() / (float) NB;
        for (int b = 0; b < NB; ++b)
        {
            const float lv = juce::jlimit (0.0f, 1.0f, proc.djEqMeter[b].load());
            const float h  = lv * in.getHeight();
            if (h >= 1.0f && bw >= 3.0f)
            {
                auto level = juce::Rectangle<float> (in.getX() + b * bw + 1.0f, in.getBottom() - h, bw - 2.0f, h);
                g.setColour (vectorStroke.withAlpha (0.35f)); g.drawRect (level, 0.65f);
                g.setColour (vectorFocus); g.drawLine (level.getX(), level.getY(), level.getRight(), level.getY(), 0.85f);
            }
        }
        // 0 dB centre line
        g.setColour (dl::phos.withAlpha (0.18f));
        g.drawHorizontalLine (in.getCentreY(), (float) in.getX(), (float) in.getRight());
        // EQ curve: LO (left) -> MID (centre) -> HI (right)
        auto gy = [&] (float k) { return (float) in.getCentreY() - k * (in.getHeight() * 0.42f); };
        const float lo = proc.getParam ("dj_eq_lo"), mid = proc.getParam ("dj_eq_mid"), hi = proc.getParam ("dj_eq_hi");
        const float x0 = (float) in.getX(), x1 = (float) in.getCentreX(), x2 = (float) in.getRight();
        juce::Path p;
        p.startNewSubPath (x0, gy (lo));
        p.quadraticTo (x0 + (x1 - x0) * 0.5f, gy (lo), x1, gy (mid));
        p.quadraticTo (x1 + (x2 - x1) * 0.5f, gy (hi), x2, gy (hi));
        g.setColour (dl::orangeLit); g.strokePath (p, juce::PathStrokeType (2.0f));
    }

    // DJ SCRATCH: SCRATCH caption, MANUAL / AUTOMATIC LEDs, and the A..B crossfader markings
    // (TAPE caption + SCRATCH decor are painted by tapeSlot.onPaint so they clip & slide with the slot)

    // TIME: STRAIGHT / TRIPLET / HALF captions above the square buttons
    if (! timeStraight.getBounds().isEmpty())
    {
        g.setColour (dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)));
        auto cap = [&] (juce::Component& b, const char* t) {
            g.drawText (t, b.getX() - 14, b.getY() - 13, b.getWidth() + 28, 11, juce::Justification::centred, false); };
        cap (timeStraight, "STRAIGHT");
        cap (timeTriplet,  "TRIPLET");
        cap (timeHalf,     "HALF");
    }

    // DJ FILTER: LP / HP right beside the bipolar filter knob, aligned with its bottom
    if (! rDJ.isEmpty())
    {
        g.setColour (dl::inkDim);
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        const int kcx = rDJ.getCentreX(), kr = 22, ky = rDJ.getY() + 64;
        g.drawText ("LP", kcx - kr - 24, ky, 22, 12, juce::Justification::centredRight, false);
        g.drawText ("HP", kcx + kr + 2,  ky, 22, 12, juce::Justification::centredLeft,  false);
    }

    // MELODY VCO: SOURCE MIXER sub-heading, left-aligned to the VCO tab title
    if (! rSourceMixer.isEmpty())
    {
        g.setColour (dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)));
        g.drawText ("SOURCE MIXER", rSourceMixer.getX() + 7, rSourceMixer.getY(),
                    rSourceMixer.getWidth() - 7, rSourceMixer.getHeight(), juce::Justification::centredLeft, false);
    }

    // FX section headings (REVERB / DELAY / GATE)
    {
        g.setColour (vectorText);
        g.setFont (juce::Font (juce::FontOptions().withHeight (12.0f)).boldened());
        if (! rReverbHd.isEmpty()) g.drawText ("REVERB", rReverbHd, juce::Justification::centredLeft, false);
        if (! rDelayHd .isEmpty()) g.drawText ("DELAY",  rDelayHd,  juce::Justification::centredLeft, false);
        if (! rGateHd  .isEmpty()) g.drawText ("GATE",   rGateHd,   juce::Justification::centredLeft, false);
    }

    // (PAGE caption is now a rollCap, aligned with SHIFT)

    // ARP pattern + custom-pattern captions
    g.setColour (dl::inkDim);
    g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
    if (! arpPatternBox.getBounds().isEmpty())
        g.drawText ("PATTERN", arpPatternBox.getBounds().translated (0, -13).withHeight (12),
                    juce::Justification::centred, false);
    if (arpLeds != nullptr && arpLeds->isVisible() && ! arpLeds->getBounds().isEmpty())
        g.drawText ("CUSTOM PATTERN", arpLeds->getBounds().translated (0, -13).withHeight (12),
                    juce::Justification::centred, false);

    // KEY / SCALE readout box (top-right of the piano roll) — shows the key+scale detected
    // from the notes entered, which GENERATE and key-lock follow
    if (! rKeyScale.isEmpty())
    {
        auto kb = rKeyScale.toFloat();
        g.setColour (dl::panel.darker (0.3f)); g.fillRoundedRectangle (kb, 4.0f);
        g.setColour (dl::border);              g.drawRoundedRectangle (kb, 4.0f, 1.0f);
        static const char* kN[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
        static const char* kS[5]  = { "PENTA","PHRYG","DORIAN","MAJOR","MINOR" };
        // LOCK on: show the chosen MASTER key/scale (the lock target). LOCK off: show what was DETECTED.
        const bool locked = proc.apvts.getRawParameterValue ("master_lock")->load() > 0.5f;
        const int kk = locked ? juce::jlimit (0, 11, (int) std::round (proc.apvts.getRawParameterValue ("master_key")->load()))
                              : juce::jlimit (0, 11, proc.effectiveKey());
        const int ks = locked ? juce::jlimit (0, 4,  (int) std::round (proc.apvts.getRawParameterValue ("master_scale")->load()))
                              : juce::jlimit (0, 4,  proc.effectiveScale());
        const bool det = ! locked && proc.detectedKey.load() >= 0;
        g.setColour (vectorText.withAlpha (0.85f));   // white so the caption is readable
        g.setFont (juce::Font (juce::FontOptions().withHeight (8.0f)).boldened());
        g.drawText (locked ? "KEY / SCALE (LOCK)" : (det ? "KEY / SCALE (DET)" : "KEY / SCALE"), kb.removeFromTop (9.0f), juce::Justification::centred, false);
        g.setColour (vectorText);                     // white detected key + scale
        g.setFont (juce::Font (juce::FontOptions().withHeight (13.0f)).boldened());
        g.drawText (juce::String (kN[kk]) + "  " + kS[ks], kb, juce::Justification::centred, false);
    }

    // CHORD MODE readout (FREE / AUTO / DB), drawn large under the knob
    if (! rChordMode.isEmpty())
    {
        auto mb = rChordMode.toFloat();
        g.setColour (dl::panel.darker (0.3f)); g.fillRoundedRectangle (mb, 4.0f);
        g.setColour (dl::border);              g.drawRoundedRectangle (mb, 4.0f, 1.0f);
        static const char* cm[3] = { "FREE", "AUTO", "DB" };
        const int mv = juce::jlimit (0, 2, (int) std::round (proc.apvts.getRawParameterValue ("chords_auto_chord")->load()));
        g.setColour (dl::orangeLit);
        g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).boldened());
        g.drawText (cm[mv], mb, juce::Justification::centred, false);
    }

    // mixer row labels (gutter) + channel names
    if (! rMixer.isEmpty())
    {
        auto inner = rMixer.reduced (8); inner.removeFromTop (16);
        auto nameStrip = inner.removeFromTop (17);  // channel names at the TOP (above M/S)
        inner.removeFromBottom (25);              // mirror the reserved global-button bar
        const int gx = inner.getX();              // gutter sits in the 30px removed by the layout
        auto cols = inner; cols.removeFromLeft (30);
        // Mirror the column layout's vertical math so each gutter label lines up with its row.
        const int y0 = inner.getY();              // == channel column top (col.reduced(2) -> +2)
        const int knobTop = y0 + 2 + 22 + 4;      // after M/S row (22) + gap (4)
        const int knobH   = (inner.getHeight() - 4 - 22 - 4) / 4;   // four equal knob cells
        g.setColour (dl::inkDim);
        g.setFont (juce::Font (juce::FontOptions().withHeight (8.5f)).boldened());
        auto rowLbl = [&] (const char* t, int centreY)
        { g.drawText (t, gx, centreY - 7, 26, 14, juce::Justification::right); };
        rowLbl ("M S", y0 + 2 + 11);                              // M/S button row
        rowLbl ("REV", knobTop + knobH / 2);                      // REV knob row
        rowLbl ("DLY", knobTop + knobH + knobH / 2);              // DLY knob row
        rowLbl ("PAN", knobTop + 2 * knobH + knobH / 2);          // PAN knob row
        rowLbl ("VOL", knobTop + 3 * knobH + knobH / 2);          // VOL knob row
        // channel names at the top, DRUM order with MT (MidTom) added
        static const char* nm[14] = { "BD","SD","MT","RS","HC","CH","OH","CB","SMP","BASS","CHORDS","MEL","MEL2","SAMP" };
        const int cw = cols.getWidth() / 14;
        g.setColour (dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (10.5f)).boldened());
        for (int ch = 0; ch < 14; ++ch)
            g.drawText (nm[ch], cols.getX() + ch * cw, nameStrip.getY() + 1, cw, 15, juce::Justification::centred);
    }

    // SONG MODE replaces the roll grid with the 16-block arrangement grid
    const bool sampleEdit = (activeVoice == kSampleVoice)
                         && proc.apvts.getRawParameterValue ("roll_sample_view")->load() > 0.5f;
    if (! rRollGrid.isEmpty() && songView())
    {
        drawSongGrid (g);
    }
    // SAMPLE voice in EDIT view: show the loaded sample's waveform instead of the note grid
    else if (! rRollGrid.isEmpty() && sampleEdit)
    {
        auto wave = rRollGrid;
        g.setColour (dl::oledBg); g.fillRect (wave);
        const int n = proc.rollPeakCount.load();
        if (n > 0)
        {
            const float midY = (float) wave.getCentreY();
            const float half = (float) wave.getHeight() * 0.46f;
            g.setColour (dl::phos.withAlpha (0.2f));
            g.drawHorizontalLine ((int) midY, (float) wave.getX(), (float) wave.getRight());
            juce::Path upper, lower;
            for (int x = 0; x < wave.getWidth(); ++x)
            {
                const int pi = (int) ((double) x / wave.getWidth() * n);
                const float pk = proc.rollPeaks[juce::jlimit (0, n - 1, pi)].load();
                const float h = pk * half;
                const auto px = (float) (wave.getX() + x);
                if (x == 0) { upper.startNewSubPath (px, midY - h); lower.startNewSubPath (px, midY + h); }
                else        { upper.lineTo (px, midY - h); lower.lineTo (px, midY + h); }
            }
            g.setColour (dl::lineBright);
            g.strokePath (upper, juce::PathStrokeType (1.1f));
            g.strokePath (lower, juce::PathStrokeType (1.1f));
        }
        else
        {
            g.setColour (dl::phos.withAlpha (0.5f));
            g.setFont (juce::Font (13.0f));
            g.drawText ("drop a sample on the SAMPLE pad to see its waveform", wave, juce::Justification::centred);
        }
        if (n > 0)
        {
            auto px = [&] (const char* id) {
                return wave.getX() + (int) (juce::jlimit (0.0f, 1.0f, proc.getParam (id)) * wave.getWidth()); };
            const bool loopOn = proc.getParam ("sample_loop") > 0.5f;
            // LOOP region shading + handles (blue), only when LOOP is on
            if (loopOn)
            {
                int ls = px ("sample_loop_start"), le = px ("sample_loop_end");
                if (le < ls) std::swap (ls, le);
                g.setColour (dl::blue.withAlpha (0.18f)); g.fillRect (ls, wave.getY(), le - ls, wave.getHeight());
                g.setColour (dl::blueLit);
                g.fillRect (ls - 1, wave.getY(), 3, wave.getHeight());
                g.fillRect (le - 1, wave.getY(), 3, wave.getHeight());
                g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
                g.drawText ("LP",  ls + 2, wave.getY() + 2, 20, 11, juce::Justification::left);
                g.drawText ("LP",  le - 22, wave.getY() + 2, 20, 11, juce::Justification::right);
            }
            // START (green) + END (red) handles
            const int sx = px ("sample_start"), ex = px ("sample_end");
            g.setColour (dl::green);  g.fillRect (sx - 1, wave.getY(), 3, wave.getHeight());
            g.setColour (dl::orange); g.fillRect (ex - 1, wave.getY(), 3, wave.getHeight());
            g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
            g.setColour (dl::green);  g.drawText ("S", sx + 2, wave.getBottom() - 13, 14, 11, juce::Justification::left);
            g.setColour (dl::orange); g.drawText ("E", ex - 14, wave.getBottom() - 13, 12, 11, juce::Justification::right);
        }
        g.setColour (dl::phos.withAlpha (0.55f)); g.drawRect (wave, 1);
    }
    // piano-roll grid — OLED screen with a keyboard strip at the left edge
    else if (! rRollGrid.isEmpty())
    {
        const int   lanes = kRollLanes;                 // ~1.7 octaves of semitone lanes (scrollable)
        auto full   = rRollGrid;
        auto rKeys  = full.removeFromLeft (26);          // keyboard strip
        auto rNotes = full;                              // note area to the right of the keys
        const float lh = (float) rNotes.getHeight() / (float) lanes;
        const float sw = (float) rNotes.getWidth() / (float) kSteps;
        const int   av = juce::jlimit (0, 4, activeVoice);
        const int   off = rollPageOffset();             // 0 or 32 (PAGE 1 / 2)
        const int   vlen = viewedVoiceLen();            // this voice's length (1..64)

        // The roll and drum grid share one near-black vector display palette.
        g.setColour (juce::Colour (0xff12162a));
        g.fillRoundedRectangle (rRollGrid.expanded (1).toFloat(), 3.0f);
        g.setColour (juce::Colour (0xff05040b));
        g.fillRoundedRectangle (rRollGrid.toFloat(), 2.0f);
        juce::Graphics::ScopedSaveState rollClip (g);
        g.reduceClipRegion (rRollGrid);
        const int shadeBase = rollViewBase[av];
        for (int i = 0; i < lanes; ++i)
        {
            const int pitch = shadeBase + (lanes - 1 - i);
            const int pc = ((pitch % 12) + 12) % 12;
            const bool white = pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11;
            const float y = rNotes.getY() + (float) i * lh;
            if (white)
            {
                g.setColour (juce::Colour (0xff101424));
                g.fillRect (juce::Rectangle<float> ((float) rNotes.getX(), y, (float) rNotes.getWidth(), lh));
            }
            if (i > 0)
            {
                g.setColour (juce::Colour (pc == 0 ? 0xff3c6178 : 0xff152b39));
                g.drawHorizontalLine ((int) y, (float) rNotes.getX(), (float) rNotes.getRight());
            }
        }
        for (int step = 0; step <= kSteps; ++step)
        {
            g.setColour (juce::Colour (step % 16 == 0 ? 0xff51697e : (step % 4 == 0 ? 0xff2e435a : 0xff172633)));
            g.drawVerticalLine (rNotes.getX() + (int) ((float) step * sw),
                                (float) rNotes.getY(), (float) rNotes.getBottom());
        }
        // Balanced insets scale down with the semitone lane, preserving even the shortest notes.
        auto pixelNote = [] (juce::Rectangle<float> r)
        {
            return r.reduced (juce::jmin (1.5f, r.getWidth() * 0.13f),
                              juce::jmin (1.8f, r.getHeight() * 0.20f));
        };
        // (the PLAYHEAD cursor is drawn at the very end of this block, on top of everything)
        // notes for the viewed voice on the shown page. notes are bars spanning their
        // length; the CHORDS voice (av==0) also shows its baked triad tones faintly.
        const int vbase = rollViewBase[av];             // scrollable low note of the view
        auto noteLane = [vbase] (int n) { return (kRollLanes - 1) - (n - vbase); };   // true pitch, no folding
        for (int s = 0; s < kSteps; ++s)
        {
            const int n = proc.voiceSeq[av][off + s].load();
            if (n < 0) continue;
            const int len = juce::jmax (1, proc.voiceLen[av][off + s].load());
            // clip the bar to the grid's right edge so a long note never shoots off onto the panel
            const float w = juce::jmin ((float) len * sw, (float) rNotes.getRight() - (rNotes.getX() + (float) s * sw));

            if (av == 0)                                 // faint chord tones behind the root
                for (int ct : proc.chordTones (n))
                {
                    if (ct == n) continue;
                    const int cl = noteLane (ct);
                    if (cl < 0 || cl >= lanes) continue;        // off the visible range
                    auto cc = pixelNote ({ rNotes.getX() + (float) s * sw,
                                           rNotes.getY() + (float) cl * lh, w, lh });
                    g.setColour (vectorStroke.withAlpha (0.42f));
                    g.drawLine (cc.getX(), cc.getCentreY(), cc.getRight(), cc.getCentreY(), 0.8f);
                }

            const int lane = noteLane (n);
            if (lane < 0 || lane >= lanes) continue;            // off the visible range (scroll to see it)
            const auto cell = pixelNote ({ rNotes.getX() + (float) s * sw,
                                           rNotes.getY() + (float) lane * lh, w, lh });
            const bool accented = av == 1 && proc.voiceAcc[av][off + s].load() > 0;
            const bool selected = rollSel.count (off + s) > 0;
            // Standard note: thin lavender edge. Accent: bright inset stripe;
            // selection uses corner marks, independent of the accent.
            const auto noteColour = accented ? wellWarm.interpolatedWith (juce::Colour (0xffffdc9a), 0.43f) : wellCool;
            g.setColour (noteColour.withAlpha (accented ? 0.23f + 0.14f * wellSynth : 0.09f + 0.23f * wellSynth));
            g.fillRect (cell);
            g.setColour (noteColour.interpolatedWith (dl::ink, 0.11f));
            g.drawRect (cell, 0.85f);
            if (accented && cell.getWidth() > 3.0f)
                g.drawLine (cell.getX() + 1.4f, cell.getCentreY(),
                            cell.getRight() - 1.4f, cell.getCentreY(), 0.9f);
            if (selected)
            {
                g.setColour (vectorText);
                frameCorners (g, cell.expanded (1.0f), juce::jmin (3.0f, cell.getWidth() * 0.21f));
            }

            // CHORDS FREE mode: stacked chord notes, drawn solid like the primary
            if (av == 0)
                for (int k = 0; k < DigilordAudioProcessor::kChordPoly; ++k)
                {
                    const int e = proc.chordPoly[off + s][k].load();
                    if (e < 0) continue;
                    const int el = noteLane (e);
                    if (el < 0 || el >= lanes) continue;
                    auto ec = pixelNote ({ rNotes.getX() + (float) s * sw,
                                           rNotes.getY() + (float) el * lh, w, lh });
                    g.setColour (vectorStroke);
                    g.drawRect (ec, 0.85f);
                }
        }
        // dim steps beyond this voice's length on the shown page
        const int onPage = juce::jlimit (0, kSteps, vlen - off);
        if (onPage < kSteps)
        {
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRect (juce::Rectangle<float> (rNotes.getX() + (float) onPage * sw, (float) rNotes.getY(),
                                                (float) (kSteps - onPage) * sw, (float) rNotes.getHeight()));
        }
        { auto hr = rollHandleRect();
          g.setColour (vectorBase); g.fillRoundedRectangle (hr.toFloat(), 2.0f);
          g.setColour (vectorFocus); g.drawRoundedRectangle (hr.toFloat(), 2.0f, 1.0f);
          for (int k = -1; k <= 1; ++k) g.drawVerticalLine (hr.getCentreX() + k * 3, (float) hr.getY() + 2, (float) hr.getBottom() - 2); }

        // keyboard keys (one per lane; accidentals shaded darker). lane 0 = top = highest note
        static const bool blackKey[12] = { false,true,false,true,false,false,true,false,true,false,true,false };
        g.setColour (juce::Colour (0xff080e17)); g.fillRect (rKeys);
        for (int i = 0; i < lanes; ++i)
        {
            const int semi = ((vbase + (kRollLanes - 1 - i)) % 12 + 12) % 12;   // note of this lane
            auto kr = juce::Rectangle<float> ((float) rKeys.getX(), rNotes.getY() + (float) i * lh, (float) rKeys.getWidth(), lh);
            g.setColour (blackKey[semi] ? juce::Colour (0xff102039) : juce::Colour (0xff38576a));
            g.fillRect (kr.reduced (0.0f, 0.5f));
            g.setColour (juce::Colour (0xff587486));
            g.drawHorizontalLine ((int) kr.getY(), (float) rKeys.getX(), (float) rKeys.getRight());
            if (semi == 0)   // C key: readable note+octave label, e.g. C3 (MIDI 60 = C3 -> oct = midi/12 - 2)
            {
                const int midi = vbase + (kRollLanes - 1 - i);
                const int oct  = midi / 12 - 2;
                auto kb = kr.reduced (0.5f);                               // use nearly the whole key
                // big + bold: glyphs almost touch the key's top and bottom border (height-driven,
                // capped so "C3" still fits the key width)
                const float fh = juce::jmin (kb.getHeight() * 1.45f, kb.getWidth() * 0.72f);
                juce::Font f (juce::FontOptions().withHeight (fh)); f.setBold (true);
                g.setColour (vectorText);
                g.setFont (f);
                g.drawText ("C" + juce::String (oct), kb, juce::Justification::centred, false);
            }
        }
        g.setColour (juce::Colour (0xff406579));
        g.drawRoundedRectangle (rRollGrid.toFloat().reduced (0.5f), 2.0f, 0.75f);
        // PLAYHEAD cursor: a translucent column at the continuous play position, exactly like
        // the drum grid. Drawn here (not via an overlay) so every frame repaints the whole roll
        // grid - notes stay correct and the cursor can't leave partial-repaint smears behind it.
        if (proc.running.load() && vlen > 0)
        {
            float fpos = std::fmod (proc.uiSeqPhase.load(), (float) vlen);
            if (fpos < 0.0f) fpos += (float) vlen;
            if (fpos >= (float) off && fpos < (float) (off + kSteps))
            {
                const float cx = (float) rNotes.getX() + (fpos - (float) off) * sw;
                const auto column = juce::Rectangle<float> (cx, (float) rNotes.getY(), sw, (float) rNotes.getHeight())
                                        .getIntersection (rNotes.toFloat());
                g.setColour (wellMain.withAlpha (0.075f + 0.085f * wellMaster));
                g.fillRect (column);
                g.setColour (wellMain.withAlpha (0.82f));
                g.fillRect (column.withWidth (juce::jmin (1.0f, column.getWidth())));
            }
        }
        // ARROW-mode marquee selection box
        if (rollMarquee)
        {
            juce::Rectangle<int> box (juce::Point<int> (juce::jmin (rollMarqA.x, rollMarqB.x), juce::jmin (rollMarqA.y, rollMarqB.y)),
                                      juce::Point<int> (juce::jmax (rollMarqA.x, rollMarqB.x), juce::jmax (rollMarqA.y, rollMarqB.y)));
            box = box.getIntersection (rNotes);
            g.setColour (juce::Colour (0xfface6d2).withAlpha (0.18f)); g.fillRect (box);
            g.setColour (juce::Colour (0xfface6d2).withAlpha (0.90f)); g.drawRect (box, 1);
        }
    }

    // SMP / BREAK slicer page replaces the drum grid with the waveform/slice grid + pads
    if (onSmpPage()) drawSmpPage (g);

    // 8-lane drum grid (lanes vertically aligned with the KICK..SAMP buttons)
    const int cur = proc.currentStep.load();
    const bool run = proc.running.load();
    if (! rGrid.isEmpty() && ! (customKit && customKitEdit) && ! sampleMode && ! onSmpPage())   // sample manager replaces the grid
    {
        const float ch = (float) rGrid.getHeight() / (float) kDrumLanes;
        const float cw = (float) rGrid.getWidth() / (float) kSteps;
        // Only the active track and timing divisions carry a stronger guide.
        const auto oled = rGrid.expanded (3, 0);
        g.setColour (juce::Colour (0xff12162a));
        g.fillRoundedRectangle (oled.expanded (1).toFloat(), 3.0f);
        g.setColour (juce::Colour (0xff05040b));
        g.fillRoundedRectangle (oled.toFloat(), 2.0f);
        g.setColour (juce::Colour (0xff415679));
        g.drawRoundedRectangle (oled.toFloat().reduced (0.5f), 2.0f, 0.7f);
        juce::Graphics::ScopedSaveState clipState (g);
        g.reduceClipRegion (oled);
        if (activeDrum >= 0 && activeDrum < kDrumLanes)
        {
            const float y = rGrid.getY() + (float) activeDrum * ch;
            g.setColour (juce::Colour (0xff122a32));
            g.fillRect (juce::Rectangle<float> ((float) rGrid.getX(), y, (float) rGrid.getWidth(), ch));
            g.setColour (juce::Colour (0xff75c7be));
            g.fillRect (juce::Rectangle<float> ((float) rGrid.getX() - 2.0f, y + 1.0f, 1.0f, ch - 2.0f));
        }
        for (int lane = 1; lane < kDrumRows; ++lane)
        {
            g.setColour (juce::Colour (0xff253449));
            g.drawHorizontalLine (rGrid.getY() + (int) ((float) lane * ch),
                                  (float) rGrid.getX(), (float) rGrid.getRight());
        }
        // (master playhead column is drawn LAST, on top of the cells, so it reads as a complete
        //  full-height bar across every row - see below.)
        // ---- active-lane POLYMETER: shrink indicator + independent playhead ----
        if (activeDrum >= 0 && activeDrum < 8)
        {
            static const char* lenIds[8] = { "kick_length","snare_length","midtom_length","rim_length",
                                             "clap_length","chat_length","ohat_length","cowbell_length" };
            int activeLen = kSteps;
            if (auto* lp = proc.apvts.getRawParameterValue (lenIds[activeDrum]))
                activeLen = juce::jlimit (1, kSteps, (int) std::round (lp->load()));
            const float ly = rGrid.getY() + (float) activeDrum * ch;
            // steps past this lane's length are greyed out (track gets visibly shorter)
            if (activeLen < kSteps)
            {
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.fillRect (juce::Rectangle<float> (rGrid.getX() + (float) activeLen * cw, ly,
                                                    (float) (kSteps - activeLen) * cw, ch));
                g.setColour (dl::orange.withAlpha (0.85f));            // loop boundary marker
                g.drawVerticalLine ((int) (rGrid.getX() + (float) activeLen * cw), ly, ly + ch);
            }
            // this lane's own short playhead, cycling at its own length
            if (run)
            {
                const long sa = proc.seqAbsUi.load();
                const int lanePos = (int) (((sa % activeLen) + activeLen) % activeLen);
                g.setColour (dl::green.withAlpha (0.72f));
                g.fillRect (juce::Rectangle<float> (rGrid.getX() + (float) lanePos * cw + 1.0f,
                                                    ly + ch - 2.0f, juce::jmax (1.0f, cw - 2.0f), 1.0f));
            }
        }
        // Only the eight drum rows have triggers; the sample selector opens a separate grid.
        const bool customKitOn = proc.uiCustomKit.load();
        for (int lane = 0; lane < kDrumRows; ++lane)
        {
            auto* data = rowData (lane);
            for (int step = 0; step < kSteps; ++step)
                paintVectorTrigger (g, cellRect (lane, step).toFloat(), step % 4 == 0,
                               data[step].load() != 0,
                               customKitOn && proc.customGrid[lane][step].load() != 0,
                               wellWarm, juce::Colour (0xffb194ff).interpolatedWith (wellCool, 0.28f),
                               juce::jlimit (0.0f, 1.0f, wellDrums * 0.55f + (run && cur == step ? 0.45f : 0.0f)));
        }
        // bar separators every 4 steps
        for (int b = 0; b <= kSteps; b += 4)
        {
            g.setColour (juce::Colour (b % 16 == 0 ? 0xff51697e : 0xff39495d));
            g.drawVerticalLine (rGrid.getX() + (int) ((float) b * cw), (float) rGrid.getY(), (float) rGrid.getBottom());
        }
        // master playhead column: a translucent bar ON TOP of the cells so it is a COMPLETE
        // full-height column across every row (behind the cells it was hidden in rows whose
        // opaque cells covered it, so it looked like it stopped partway down the grid).
        if (run)
        {
            const float x = rGrid.getX() + (float) cur * cw;
            const auto column = juce::Rectangle<float> (x, (float) rGrid.getY(), cw, (float) rGrid.getHeight());
            g.setColour (wellMain.withAlpha (0.075f + 0.085f * wellMaster));
            g.fillRect (column);
            g.setColour (wellMain.withAlpha (0.82f));
            g.fillRect (column.withWidth (1.0f));
        }

        // steps beyond the global pattern length are dimmed; a handle sets the length
        const int patLen = juce::jlimit (1, kSteps, proc.uiDrumPatLen.load());
        if (patLen < kSteps)
        {
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRect (juce::Rectangle<float> (rGrid.getX() + (float) patLen * cw, (float) rGrid.getY(),
                                                (float) (kSteps - patLen) * cw, (float) rGrid.getHeight()));
        }
        auto hr = gridHandleRect();
        g.setColour (vectorBase);
        g.fillRoundedRectangle (hr.toFloat(), 2.0f);
        g.setColour (vectorFocus);
        g.drawRoundedRectangle (hr.toFloat(), 2.0f, 1.0f);
        for (int k = -1; k <= 1; ++k)
            g.drawVerticalLine (hr.getCentreX() + k * 3, (float) hr.getY() + 2, (float) hr.getBottom() - 2);

        // Per-lane loop-end marker uses a violet notch, not a filled trigger.
        {
            static const char* lenIds2[8] = { "kick_length","snare_length","midtom_length","rim_length",
                                              "clap_length","chat_length","ohat_length","cowbell_length" };
            const juce::Colour polyP (0xff8be9cb);          // cassette purple
            for (int lane = 0; lane < 8; ++lane)
            {
                int laneLen = kSteps;
                if (auto* lp = proc.apvts.getRawParameterValue (lenIds2[lane]))
                    laneLen = juce::jlimit (1, kSteps, (int) std::round (lp->load()));
                if (laneLen >= kSteps) continue;             // full length -> no polymeter marker
                auto cell = cellRect (lane, laneLen - 1).toFloat();   // the loop's last step
                const float x = cell.getRight() - 1.0f;
                g.setColour (polyP.withAlpha (0.82f));
                g.fillRect (juce::Rectangle<float> (x, cell.getY() - 1.0f, 1.0f,
                                                    cell.getHeight() + 2.0f));
            }
        }
    }
}

void DigilordAudioProcessorEditor::paintOverChildren (juce::Graphics& g)
{
    const float scale = (float) getWidth() / (float) kDesignW;
    g.addTransform (juce::AffineTransform::scale (scale));
    if (wellLantern > 0.0f)
    {
    const auto pos = wellMouse;
    // Leave text and hit targets readable outside the pool. No custom cursor and
    // no event-intercepting component; the normal cursor remains above the light.
    const float radius = 285.0f + 70.0f * wellMaster;
    juce::ColourGradient shadow (juce::Colours::transparentBlack, pos,
        juce::Colours::black.withAlpha (0.27f * wellLantern), pos.translated (radius, 0.0f), true);
    shadow.addColour (0.32, juce::Colours::transparentBlack);
    shadow.addColour (0.68, juce::Colours::black.withAlpha (0.12f * wellLantern));
    g.setGradientFill (shadow);
    g.fillRect (0.0f, 0.0f, (float) kDesignW, (float) kDesignH);
    const auto glowColour = juce::Colour (0xffffde86).interpolatedWith (wellMain, 0.10f + wellMaster * 0.14f);
    juce::ColourGradient light (glowColour.withAlpha ((0.24f + wellMaster * 0.06f) * wellLantern), pos,
        glowColour.withAlpha (0.0f), pos.translated (radius * 0.72f, 0.0f), true);
    light.addColour (0.40, glowColour.withAlpha (0.09f * wellLantern));
    g.setGradientFill (light);
    g.fillEllipse (juce::Rectangle<float> (radius * 1.44f, radius * 1.44f).withCentre (pos));

    // A few discrete drifting glints, quantised to the design pixel lattice.
    for (int i = 0; i < 9; ++i)
    {
        const float angle = (float) i * 2.39996f + wellBeat * 0.21f;
        const float rr = (35.0f + (float) ((i * 31) % 112)) * (0.92f + 0.13f * wellPulse);
        const float gx = std::round ((pos.x + std::cos (angle) * rr) / 3.0f) * 3.0f;
        const float gy = std::round ((pos.y + std::sin (angle) * rr) / 3.0f) * 3.0f;
        g.setColour (glowColour.withAlpha ((0.40f + wellPulse * 0.38f) * wellLantern));
        g.fillRect (gx, gy, 2.0f, 2.0f);
        if (i % 3 == 0) { g.fillRect (gx - 2.0f, gy + 0.5f, 6.0f, 1.0f); g.fillRect (gx + 0.5f, gy - 2.0f, 1.0f, 6.0f); }
    }
    }
    lantern::drawRain (g, wellRain, (float) kDesignW, (float) kDesignH);
    lantern::drawRaster (g, (float) kDesignW, (float) kDesignH);
}

//==============================================================================
juce::Rectangle<int> DigilordAudioProcessorEditor::cellRect (int lane, int step) const
{
    const float cw = (float) rGrid.getWidth() / (float) kSteps;
    const float ch = (float) rGrid.getHeight() / (float) kDrumLanes;
    const int x = rGrid.getX() + (int) ((float) step * cw);
    const int y = rGrid.getY() + (int) ((float) lane * ch);
    const int w = juce::jmax (4, (int) cw), h = juce::jmax (4, (int) ch);
    const int tw = juce::jmax (3, w - 3), th = juce::jmax (3, (int) ((float) h * 0.62f));
    return juce::Rectangle<int> (tw, th).withCentre ({ x + w / 2, y + h / 2 });
}

void DigilordAudioProcessorEditor::repaintDesign (juce::Rectangle<int> d)
{
    if (d.isEmpty()) return;
    const float s = (float) getWidth() / (float) kDesignW;   // same scale paint() applies
    juce::Rectangle<int> px ((int) std::floor ((float) d.getX()      * s),
                             (int) std::floor ((float) d.getY()      * s),
                             (int) std::ceil  ((float) d.getWidth()  * s) + 1,
                             (int) std::ceil  ((float) d.getHeight() * s) + 1);
    repaint (px.expanded (1));   // +1px margin for anti-aliased edges
}

std::atomic<int>* DigilordAudioProcessorEditor::rowData (int lane) const
{
    return proc.drumGrid[juce::jlimit (0, kDrumLanes - 1, lane)];
}

// Which grid a click edits: the CUSTOM-KIT (purple) layer when the custom kit is engaged and the
// grid is showing, otherwise the built-in drum grid.
std::atomic<int>* DigilordAudioProcessorEditor::editRowData (int lane) const
{
    if (proc.uiCustomKit.load() && ! customKitEdit && lane >= 0 && lane < 8)
        return proc.customGrid[lane];
    return rowData (lane);
}

bool DigilordAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& fs)
{
    if (! onSmpPage()) return false;
    for (auto& f : fs)
        if (f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif") || f.endsWithIgnoreCase (".aiff")
            || f.endsWithIgnoreCase (".mp3") || f.endsWithIgnoreCase (".flac") || f.endsWithIgnoreCase (".ogg"))
            return true;
    return false;
}

void DigilordAudioProcessorEditor::filesDropped (const juce::StringArray& fs, int x, int y)
{
    if (! onSmpPage() || fs.isEmpty()) return;
    const float inv = (float) kDesignW / (float) juce::jmax (1, getWidth());
    const juce::Point<int> p ((int) (x * inv), (int) (y * inv));
    if (smpPadsArea().contains (p) || smpMainArea().contains (p) || smpGridArea().contains (p))
    { proc.setBreakSample (fs[0]); repaintDesign (rDrums); }
}

//============================== SMP / BREAK slicer page ========================
juce::Rectangle<int> DigilordAudioProcessorEditor::smpPadsArea() const
{
    return rGrid.isEmpty() ? juce::Rectangle<int>() : rGrid.withHeight (rGrid.getHeight() * 2 / 5);
}
juce::Rectangle<int> DigilordAudioProcessorEditor::smpMainArea() const
{
    return rGrid.isEmpty() ? juce::Rectangle<int>() : rGrid.withTrimmedTop (rGrid.getHeight() * 2 / 5 + 4);
}
juce::Rectangle<int> DigilordAudioProcessorEditor::smpGridArea() const
{
    // GRID mode has no audition pads, so the step grid uses the full height (16px left gutter for labels)
    return rGrid.isEmpty() ? juce::Rectangle<int>() : rGrid.withTrimmedLeft (16).reduced (0, 2);
}
juce::Rectangle<int> DigilordAudioProcessorEditor::smpPadRect (int i) const
{
    auto a = smpPadsArea().reduced (2);
    const int div = juce::jlimit (1, DigilordAudioProcessor::kSmpSlices, (int) std::round (proc.apvts.getRawParameterValue ("break_divisions")->load()));
    if (a.isEmpty() || i < 0 || i >= div) return {};        // grid resizes with DIV
    const int cols = juce::jmin (div, 8);
    const int rows = (div + cols - 1) / cols;
    const int cw = a.getWidth() / cols, chh = a.getHeight() / rows;
    return { a.getX() + (i % cols) * cw, a.getY() + (i / cols) * chh, cw, chh };
}
int DigilordAudioProcessorEditor::smpPadAt (juce::Point<int> p) const
{
    for (int i = 0; i < DigilordAudioProcessor::kSmpSlices; ++i) if (smpPadRect (i).contains (p)) return i;
    return -1;
}
int DigilordAudioProcessorEditor::smpStepAt (juce::Point<int> p) const
{
    auto a = smpMainArea();
    if (! a.contains (p) || a.getWidth() <= 0) return -1;
    const int s = (int) ((float) (p.x - a.getX()) / (float) a.getWidth() * (float) kSteps);
    return (s >= 0 && s < kSteps) ? s : -1;
}
void DigilordAudioProcessorEditor::drawSmpPage (juce::Graphics& g)
{
    g.setColour (dl::oledBg); g.fillRect (rGrid.expanded (3, 0));
    const int  div      = juce::jlimit (1, DigilordAudioProcessor::kSmpSlices, (int) std::round (proc.apvts.getRawParameterValue ("break_divisions")->load()));
    const bool editMode = proc.apvts.getRawParameterValue ("break_grid_mode")->load() > 0.5f;   // 1 = EDIT
    const int  selSlice = proc.uiSmpSelSlice.load();
    const bool has      = proc.breakPeakCount.load() > 0;
    // Dim violet framing keeps active slice marks and waveforms readable.
    const juce::Colour smpGridLine (0xff47698a);

    // ---- audition pads: ALWAYS shown (EDIT and GRID); one per slice, count follows DIV ----
    g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).boldened());
    for (int i = 0; i < div; ++i)
    {
        auto pr = smpPadRect (i).reduced (2).toFloat();
        g.setColour (i == selSlice ? vectorFocus.withAlpha (0.12f) : vectorBase);
        g.fillRoundedRectangle (pr, 2.0f);
        g.setColour (i == selSlice ? vectorFocus : vectorStroke);
        g.drawRoundedRectangle (pr, 2.0f, i == selSlice ? 1.5f : 0.8f);
        g.setColour (vectorText);
        g.drawText (juce::String (i + 1), pr, juce::Justification::centred, false);
    }

    auto main = smpMainArea();
    g.setColour (smpGridLine); g.drawRect (main, 1);

    if (editMode)
    {
        // ---- EDIT: sample waveform + slice division lines ----
        if (! has)
        { g.setColour (dl::phos.withAlpha (0.6f)); g.setFont (juce::Font (juce::FontOptions().withHeight (12.0f)));
          g.drawText ("drop or click to load a sample", main, juce::Justification::centred, false); return; }
        const int n = proc.breakPeakCount.load();
        const float midY = (float) main.getCentreY(), halfH = (float) main.getHeight() * 0.45f;
        g.setColour (dl::lineDim);
        g.drawHorizontalLine ((int) midY, (float) main.getX(), (float) main.getRight());
        juce::Path upper, lower;
        for (int x = 0; x < main.getWidth(); ++x)
        {
            const int pi = juce::jlimit (0, n - 1, x * n / juce::jmax (1, main.getWidth()));
            const float pk = proc.breakPeaks[pi].load();
            const auto px = (float) (main.getX() + x);
            if (x == 0) { upper.startNewSubPath (px, midY - pk * halfH); lower.startNewSubPath (px, midY + pk * halfH); }
            else        { upper.lineTo (px, midY - pk * halfH); lower.lineTo (px, midY + pk * halfH); }
        }
        g.setColour (dl::lineBright);
        g.strokePath (upper, juce::PathStrokeType (1.1f));
        g.strokePath (lower, juce::PathStrokeType (1.1f));
        g.setColour (dl::orange.withAlpha (0.75f));
        for (int d = 1; d < div; ++d)
            g.drawVerticalLine (main.getX() + (int) ((float) d / div * main.getWidth()),
                                (float) main.getY(), (float) main.getBottom());
        const float pp = proc.uiSmpLoopPos.load();
        if (pp >= 0.0f)
        { const float cx = main.getX() + pp * main.getWidth();
          g.setColour (vectorText.withAlpha (0.9f)); g.drawVerticalLine ((int) cx, (float) main.getY(), (float) main.getBottom()); }
        return;
    }

    // ---- GRID: slice step-grid. ALWAYS 8 rows of fixed height, whatever DIV is (DIV only re-slices the
    //      sample / the audition pads). The grid fills the full area. Shown even with no sample. ----
    const int   gridRows = 8;
    const float cw = (float) main.getWidth() / (float) kSteps;
    const float rh = (float) main.getHeight() / (float) gridRows;
    const float gh = (float) main.getHeight();               // grid always fills the full area
    if (proc.running.load())
    { const int cur = proc.currentStep.load();
      g.setColour (dl::orange.withAlpha (0.20f));
      g.fillRect (juce::Rectangle<float> (main.getX() + cur * cw, (float) main.getY(), cw, gh)); }
    for (int s = 0; s <= kSteps; ++s)
    { g.setColour (smpGridLine.withAlpha ((s % 4 == 0) ? 0.95f : 0.45f));
      g.drawVerticalLine (main.getX() + (int) ((float) s * cw), (float) main.getY(), main.getY() + gh); }
    for (int r = 0; r <= gridRows; ++r)
    { g.setColour (smpGridLine.withAlpha (0.7f));
      g.drawHorizontalLine (main.getY() + (int) ((float) r * rh), (float) main.getX(), (float) main.getRight()); }
    g.setFont (juce::Font (juce::FontOptions().withHeight (8.0f)).boldened());
    for (int r = 0; r < gridRows; ++r)
    {
        const float ry = main.getY() + r * rh;
        g.setColour (dl::ink.withAlpha (0.5f));
        g.drawText (juce::String (r + 1), main.getX() - 16, (int) ry, 14, (int) rh, juce::Justification::centredRight, false);
        for (int s = 0; s < kSteps; ++s)
            if (proc.smpCell[r][s].load())
            { auto cell = juce::Rectangle<float> (main.getX() + s * cw, ry, cw, rh).reduced (1.5f);
              g.setColour (vectorFocus); g.drawRoundedRectangle (cell, 2.0f, 1.0f); }
    }
    if (! has)
    { g.setColour (dl::phos.withAlpha (0.35f)); g.setFont (juce::Font (juce::FontOptions().withHeight (10.0f)));
      g.drawText ("drop a sample to slice", juce::Rectangle<int> (main.getX(), (int) (main.getY() + gh) + 4, main.getWidth(), 14),
                  juce::Justification::centred, false); }
}

juce::Rectangle<int> DigilordAudioProcessorEditor::gridHandleRect() const
{
    if (rGrid.isEmpty()) return {};
    const float cw = (float) rGrid.getWidth() / (float) kSteps;
    const int patLen = juce::jlimit (1, kSteps, proc.uiDrumPatLen.load());
    const int bx = rGrid.getX() + (int) ((float) patLen * cw);
    return { bx - 7, rGrid.getY() - 1, 14, 12 };      // grab tab at the length boundary (upper area)
}

juce::Rectangle<int> DigilordAudioProcessorEditor::rollNotesRect() const
{
    return rRollGrid.isEmpty() ? juce::Rectangle<int>() : rRollGrid.withTrimmedLeft (26);
}

int DigilordAudioProcessorEditor::rollNoteAtY (int y) const
{
    auto rn = rollNotesRect();
    if (rn.isEmpty()) return -1;
    const float lh = (float) rn.getHeight() / (float) kRollLanes;
    const int lane = juce::jlimit (0, kRollLanes - 1, (int) ((y - rn.getY()) / lh));
    const int note = rollViewBase[juce::jlimit (0, 4, activeVoice)] + (kRollLanes - 1 - lane);
    return juce::jlimit (0, 127, note);
}

// ---- SONG MODE geometry + paint ----
bool DigilordAudioProcessorEditor::songView() const { return proc.uiSongView.load() != 0; }

juce::Rectangle<int> DigilordAudioProcessorEditor::songCellRect (int i) const
{
    if (rRollGrid.isEmpty() || i < 0 || i >= DigilordAudioProcessor::kSongBlocks) return {};
    auto area = rRollGrid.withTrimmedRight (kSongStripW).reduced (2);
    const int cw = area.getWidth() / kSongCols, ch = area.getHeight() / kSongRows;
    const int c = i % kSongCols, r = i / kSongCols;
    return { area.getX() + c * cw, area.getY() + r * ch, cw, ch };
}

juce::Rectangle<int> DigilordAudioProcessorEditor::songRunBtnRect() const
{
    if (rRollGrid.isEmpty()) return {};
    auto grid = rRollGrid; auto strip = grid.removeFromRight (kSongStripW).reduced (8);
    return strip.removeFromTop (strip.getHeight() / 2).reduced (2);
}
juce::Rectangle<int> DigilordAudioProcessorEditor::songLoopBtnRect() const
{
    if (rRollGrid.isEmpty()) return {};
    auto grid = rRollGrid; auto strip = grid.removeFromRight (kSongStripW).reduced (8);
    return strip.removeFromBottom (strip.getHeight() / 2).reduced (2);
}

void DigilordAudioProcessorEditor::drawSongGrid (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff05040b));
    g.fillRect (rRollGrid);
    const int playing = proc.uiSongPtr.load();
    const int mode    = proc.uiSongRun.load();
    for (int i = 0; i < DigilordAudioProcessor::kSongBlocks; ++i)
    {
        auto cell = songCellRect (i).reduced (3);
        if (cell.isEmpty()) continue;
        const int pat   = proc.songPat[i].load();
        const int bars  = proc.songBars[i].load();
        const int times = proc.songTimes[i].load();
        const bool filled = pat >= 1;
        const bool isPlay = (i == playing);
        g.setColour (isPlay ? vectorFocus.withAlpha (0.16f) : vectorBase);
        g.fillRoundedRectangle (cell.toFloat(), 3.0f);
        g.setColour (isPlay ? vectorFocus : vectorGuide.withAlpha (filled ? 1.0f : 0.65f));
        g.drawRoundedRectangle (cell.toFloat(), 3.0f, isPlay ? 2.0f : 1.0f);

        auto ink = isPlay ? vectorText : dl::ink;
        // block index, top-left
        g.setColour (ink.withAlpha (0.7f));
        g.setFont (juce::Font (11.0f));
        g.drawText (juce::String (i + 1), cell.getX() + 4, cell.getY() + 2, 24, 13, juce::Justification::left);
        // big pattern value (or dash) centred in the upper portion
        g.setColour (ink);
        g.setFont (juce::Font (30.0f, juce::Font::bold));
        g.drawText (filled ? juce::String (pat) : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")),
                    cell.withTrimmedBottom (cell.getHeight() * 2 / 5), juce::Justification::centred);
        // BARS / TIMES stacked along the bottom (number right-aligned), like the Max
        if (filled)
        {
            auto bot = cell.removeFromBottom (30).reduced (6, 2);
            auto r1 = bot.removeFromTop (bot.getHeight() / 2);
            g.setFont (juce::Font (10.0f));
            g.setColour (ink.withAlpha (0.65f));
            g.drawText ("BARS",  r1, juce::Justification::left);
            g.drawText ("TIMES", bot, juce::Justification::left);
            g.setColour (ink);
            g.drawText (juce::String (bars),  r1,  juce::Justification::right);
            g.drawText (juce::String (times), bot, juce::Justification::right);
        }
    }
    // play-to-end + loop buttons (right strip)
    auto drawBtn = [&] (juce::Rectangle<int> r, int myMode, const juce::String& glyph, const juce::String& cap, float glyphFont = 24.0f)
    {
        const bool on = (mode == myMode);
        g.setColour (on ? vectorFocus.withAlpha (0.16f) : vectorBase);
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (on ? vectorFocus : vectorStroke);
        g.drawRoundedRectangle (r.toFloat(), 4.0f, 1.0f);
        g.setColour (on ? vectorText : dl::ink);
        g.setFont (juce::Font (glyphFont, juce::Font::bold));
        g.drawText (glyph, r.withTrimmedBottom (14), juce::Justification::centred);
        g.setFont (juce::Font (9.0f));
        g.drawText (cap, r.removeFromBottom (13), juce::Justification::centred);
    };
    drawBtn (songRunBtnRect(),  1, juce::CharPointer_UTF8 ("\xe2\x96\xb6\xef\xbd\x9c"), "PLAY");         // ▶｜
    drawBtn (songLoopBtnRect(), 2, juce::CharPointer_UTF8 ("\xe2\x86\xbb"),             "LOOP", 36.0f);  // ↻ bigger to match ▶|
}

int DigilordAudioProcessorEditor::rollPageOffset() const   // 0 or 32 (PAGE 1 / 2)
{
    if (auto* p = proc.apvts.getRawParameterValue ("roll_page"))
        return juce::jlimit (0, 1, (int) std::round (p->load())) * DigilordAudioProcessor::kSteps;
    return 0;
}

int DigilordAudioProcessorEditor::viewedVoiceLen() const   // active voice's STEPS (1..64)
{
    static const char* stepsId[5] = { "chords_steps","bass_steps","melody_steps","melody_2_steps","sample_steps" };
    if (auto* p = proc.apvts.getRawParameterValue (stepsId[juce::jlimit (0, 4, activeVoice)]))
        return juce::jlimit (1, DigilordAudioProcessor::kRollSteps, (int) std::round (p->load()));
    return DigilordAudioProcessor::kRollSteps;
}

void DigilordAudioProcessorEditor::bindRollLenKnob()
{
    static const char* stepsId[5] = { "chords_steps","bass_steps","melody_steps","melody_2_steps","sample_steps" };
    rollLenAttach.reset();
    rollLenAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, stepsId[juce::jlimit (0, 4, activeVoice)], rollLenKnob);
    rollLenKnob.updateText();
}

void DigilordAudioProcessorEditor::setViewedVoiceLen (juce::Point<int> p)
{
    auto rn = rollNotesRect();
    if (rn.isEmpty()) return;
    const float sw = (float) rn.getWidth() / (float) DigilordAudioProcessor::kSteps;
    const int onPage = juce::jlimit (0, DigilordAudioProcessor::kSteps, (int) std::round ((p.x - rn.getX()) / sw));
    const int len = juce::jlimit (1, DigilordAudioProcessor::kRollSteps, rollPageOffset() + onPage);
    static const char* stepsId[5] = { "chords_steps","bass_steps","melody_steps","melody_2_steps","sample_steps" };
    if (auto* pr = proc.apvts.getParameter (stepsId[juce::jlimit (0, 4, activeVoice)]))
        pr->setValueNotifyingHost (pr->convertTo0to1 ((float) len));
}

juce::Rectangle<int> DigilordAudioProcessorEditor::rollHandleRect() const
{
    auto rn = rollNotesRect();
    if (rn.isEmpty()) return {};
    const float sw = (float) rn.getWidth() / (float) DigilordAudioProcessor::kSteps;
    const int off = rollPageOffset();
    const int onPage = juce::jlimit (0, DigilordAudioProcessor::kSteps, viewedVoiceLen() - off);  // 0..32 on this page
    const int bx = rn.getX() + (int) ((float) onPage * sw);
    return { bx - 7, rn.getY() - 1, 14, 12 };
}

void DigilordAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    // the UI is painted in design space and scaled to the window, so map the
    // click back into design coordinates before hit-testing the painted grid
    const float inv = (float) kDesignW / (float) juce::jmax (1, getWidth());
    const juce::Point<int> p ((int) (e.position.x * inv), (int) (e.position.y * inv));

    // SAMPLE voice EDIT view: grab the nearest waveform handle (START/END/LOOP) to drag it
    {
        const bool sampleEdit = (activeVoice == kSampleVoice)
                             && proc.getParam ("roll_sample_view") > 0.5f && ! songView();
        if (sampleEdit && ! rRollGrid.isEmpty() && rRollGrid.contains (p))
        {
            const bool loopOn = proc.getParam ("sample_loop") > 0.5f;
            auto hx = [this] (const char* id) {
                return rRollGrid.getX() + (int) (proc.getParam (id) * rRollGrid.getWidth()); };
            struct H { const char* id; int x; };
            std::vector<H> hs = { { "sample_start", hx ("sample_start") }, { "sample_end", hx ("sample_end") } };
            if (loopOn) { hs.push_back ({ "sample_loop_start", hx ("sample_loop_start") });
                          hs.push_back ({ "sample_loop_end",   hx ("sample_loop_end") }); }
            int best = 0, bestD = 1 << 30;
            for (int i = 0; i < (int) hs.size(); ++i) { int d = std::abs (hs[i].x - p.x); if (d < bestD) { bestD = d; best = i; } }
            static const std::map<juce::String,int> hid = { {"sample_start",0},{"sample_end",1},{"sample_loop_start",2},{"sample_loop_end",3} };
            sampleDragHandle = hid.at (hs[best].id);
            const float v = juce::jlimit (0.0f, 1.0f, (float) (p.x - rRollGrid.getX()) / (float) rRollGrid.getWidth());
            if (auto* pr = proc.apvts.getParameter (hs[best].id)) pr->setValueNotifyingHost (v);
            repaintDesign (rRollGrid);
            return;
        }
    }

    // SMP / BREAK slicer page: audition pads, slice grid, waveform, click-to-load.
    // Guard with rDrums so a click OUTSIDE the drums panel (piano roll, song grid) is NOT
    // swallowed here - otherwise, with the SMP row active, the roll and song mode get no clicks.
    if (onSmpPage() && rDrums.contains (p))
    {
        auto getP = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        const int  div      = juce::jlimit (1, DigilordAudioProcessor::kSmpSlices, (int) std::round (getP ("break_divisions")));
        const bool editMode = getP ("break_grid_mode") > 0.5f;
        // audition pads work in BOTH modes (one per slice)
        const int pad = smpPadAt (p);
        if (pad >= 0)
        { if (pad < div) { proc.uiSmpSelSlice.store (pad); proc.uiSmpAudition.store (pad); repaintDesign (rDrums); } return; }

        auto main = smpMainArea();
        if (editMode)
        {
            // EDIT: click the waveform to audition the slice there (or load if empty)
            if (main.contains (p))
            {
                if (proc.breakPeakCount.load() == 0)         // no sample -> click to load
                {
                    smpChooser = std::make_unique<juce::FileChooser> ("Choose a sample", juce::File(),
                                                                      "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg");
                    smpChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                        [this] (const juce::FileChooser& fc)
                        { auto f = fc.getResult(); if (f.existsAsFile()) { proc.setBreakSample (f.getFullPathName()); repaintDesign (rDrums); } });
                    return;
                }
                const int sl = juce::jlimit (0, div - 1, (int) ((float) (p.x - main.getX()) / juce::jmax (1, main.getWidth()) * div));
                proc.uiSmpSelSlice.store (sl); proc.uiSmpAudition.store (sl); repaintDesign (rDrums);
            }
            return;
        }
        // GRID: place the SELECTED slice (chosen on the audition pads) at the clicked step. The clicked
        // ROW is ignored - clicking anywhere in the grid drops the selected slice on that column.
        if (main.contains (p) && main.getWidth() > 0)
        {
            const int r = juce::jlimit (0, div - 1, proc.uiSmpSelSlice.load());   // the selected slice
            const int s = juce::jlimit (0, kSteps - 1, (int) ((float) (p.x - main.getX()) / main.getWidth() * kSteps));
            const int nv = proc.smpCell[r][s].load() ? 0 : 1;                     // toggle it on/off
            proc.smpCell[r][s].store (nv);
            smpBrushing = true; smpBrushRow = r; smpBrushVal = nv;                // drag paints the selected slice across steps
            repaintDesign (rDrums);
        }
        return;
    }

    // grid step-length handle — grabbable along the whole boundary column height, so
    // pulling it to shorten the grid never gets mistaken for painting a row of triggers
    auto gridHandleHit = [this] {
        auto h = gridHandleRect();
        return h.isEmpty() ? h : juce::Rectangle<int> (h.getX() - 2, rGrid.getY() - 2,
                                                        h.getWidth() + 4, rGrid.getHeight() + 4); };
    if (! (customKit && customKitEdit) && ! sampleMode && gridHandleHit().contains (p))
    {
        draggingLen = true;
        const float cw = (float) rGrid.getWidth() / (float) kSteps;
        proc.uiDrumPatLen.store (juce::jlimit (1, kSteps, (int) std::round ((p.x - rGrid.getX()) / cw)));
        repaintDesign (rDrums);
        return;
    }
    if (rGrid.contains (p) && rGrid.getWidth() > 0)
    {
        const int step = (int) ((float) (p.x - rGrid.getX()) / rGrid.getWidth() * (float) kSteps);
        const int lane = (int) ((float) (p.y - rGrid.getY()) / rGrid.getHeight() * kDrumLanes);
        if (step >= 0 && step < kSteps && lane >= 0 && lane < kDrumRows)
        {
            auto* d = editRowData (lane);
            proc.pushDrumUndo();                       // snapshot for UNDO before the edit (one per stroke)
            paintValue = d[step].load() ? 0 : 1;        // drag paints this value across cells
            paintingGrid = true;
            d[step].store (paintValue);
            repaintDesign (rDrums);
        }
        return;
    }
    // SONG MODE grid: click play/loop, or click a block then drag up/down to set
    // its pattern (top), bars (middle) or times (bottom). Intercepts the roll area.
    if (songView() && ! rRollGrid.isEmpty() && rRollGrid.contains (p))
    {
        auto toggleMode = [this] (int m) {
            const int mode = proc.uiSongRun.load() == m ? 0 : m;
            proc.uiSongRun.store (mode); startWellRain (mode != 0); repaintDesign (rRoll); };
        if (songRunBtnRect().contains (p))  { toggleMode (1); return; }
        if (songLoopBtnRect().contains (p)) { toggleMode (2); return; }
        for (int i = 0; i < DigilordAudioProcessor::kSongBlocks; ++i)
            if (songCellRect (i).contains (p))
            {
                const int pat = proc.songPat[i].load();
                const float fy = (float) (p.y - songCellRect (i).getY()) / (float) juce::jmax (1, songCellRect (i).getHeight());
                int field = (fy < 0.44f) ? 0 : (fy < 0.72f ? 1 : 2);
                if (pat < 1) field = 0;                       // empty block: only the pattern is editable
                songDragCell = i; songDragField = field; songDragY0 = (float) p.y;
                songDragV0 = (field == 0) ? pat : (field == 1 ? proc.songBars[i].load() : proc.songTimes[i].load());
                return;
            }
        return;
    }
    // piano-roll length handle — start a length drag (sets the viewed voice's STEPS)
    if (rollHandleRect().expanded (4).contains (p))
    {
        draggingRollLen = true;
        setViewedVoiceLen (p);
        repaintDesign (rRollGrid);
        return;
    }
    // piano-roll keyboard strip (left of the notes): click/hold a key to AUDITION the active voice's
    // sound (drag up/down to glide across keys). Pitch-view scrolling is on two-finger/wheel anywhere.
    if (! rRollGrid.isEmpty() && rRollGrid.withWidth (26).contains (p))
    {
        const int note = rollNoteAtY (p.y);
        if (note >= 0) { auditioningKey = true; proc.uiAuditionNote.store (note); }
        return;
    }
    // piano roll: click a cell to place / clear a note, drag to paint
    auto rn = rollNotesRect();
    if (! rn.isEmpty() && rn.contains (p))
    {
        // Any click in the grid clears the purple selection. In ARROW mode a drag then rubber-bands
        // a selection box instead of drawing.
        const bool hadSel = ! rollSel.empty();
        rollSel.clear();
        if (! rollPencil)
        {
            rollMarquee = true; rollMarqA = p; rollMarqB = p;
            grabKeyboardFocus();
            repaintDesign (rRollGrid);
            return;
        }
        if (hadSel) repaintDesign (rRollGrid);
        const float sw = (float) rn.getWidth() / (float) kSteps;
        const float lh = (float) rn.getHeight() / (float) kRollLanes;
        const int step = (int) ((p.x - rn.getX()) / sw);
        const int lane = (int) ((p.y - rn.getY()) / lh);
        if (step >= 0 && step < kSteps && lane >= 0 && lane < kRollLanes)
        {
            const int av = juce::jlimit (0, 4, activeVoice);
            const int idx = rollPageOffset() + step;
            const int pitch = rollViewBase[av] + (kRollLanes - 1 - lane);

            // CHORDS in FREE mode: per-pitch toggle so you can stack real chords in one column
            const bool freeChords = (av == 0 && proc.apvts.getRawParameterValue ("chords_auto_chord")->load() < 0.5f);
            if (freeChords)
            {
                const int kP = DigilordAudioProcessor::kChordPoly;
                bool removed = false;
                if (proc.voiceSeq[0][idx].load() == pitch)            // remove the primary; promote a stacked note
                {
                    int promote = -1, pk = -1;
                    for (int k = 0; k < kP; ++k) { const int e = proc.chordPoly[idx][k].load(); if (e >= 0) { promote = e; pk = k; break; } }
                    if (promote >= 0) { proc.voiceSeq[0][idx].store (promote); proc.chordPoly[idx][pk].store (-1); }
                    else { proc.voiceSeq[0][idx].store (-1); proc.voiceLen[0][idx].store (1); }
                    removed = true;
                }
                else for (int k = 0; k < kP; ++k) if (proc.chordPoly[idx][k].load() == pitch) { proc.chordPoly[idx][k].store (-1); removed = true; break; }

                if (! removed)
                {
                    if (proc.voiceSeq[0][idx].load() < 0)             // first note of the step -> primary (drag to lengthen)
                    { proc.voiceSeq[0][idx].store (pitch); proc.voiceLen[0][idx].store (1); proc.voiceAcc[0][idx].store (0);
                      rollPaintPitch = pitch; rollDragOnset = idx; paintingRoll = true; }
                    else for (int k = 0; k < kP; ++k) if (proc.chordPoly[idx][k].load() < 0) { proc.chordPoly[idx][k].store (pitch); break; }   // stack a chord note
                }
                rollAccentCand = -1;
                repaintDesign (rRollGrid);
                return;
            }

            // find the note whose span covers this step (its onset may be earlier for a long note)
            int onset = -1;
            for (int k = idx; k >= juce::jmax (0, idx - DigilordAudioProcessor::kRollSteps); --k)
                if (proc.voiceSeq[av][k].load() >= 0 && proc.voiceLen[av][k].load() > (idx - k)) { onset = k; break; }
            if (onset >= 0 && av != 1)                        // MELODY: clicking ANY cell of a note (onset or its
            {                                                 // sustained tail) removes the whole note
                proc.voiceSeq[av][onset].store (-1); proc.voiceLen[av][onset].store (1); proc.voiceAcc[av][onset].store (0);
                paintingRoll = false; rollDragOnset = -1;
            }
            else if (onset == idx)                            // BASS: clicked a note's own onset cell
            {
                // BASS: arm a drag-to-lengthen from this onset; a plain click (no drag) cycles
                // the accent (blue) / delete on mouse-up instead.
                rollPaintPitch = proc.voiceSeq[av][onset].load();
                rollDragOnset = onset; paintingRoll = true; rollAccentCand = onset;
            }
            else                                              // empty OR (bass) only covered by a previous note's tail:
            {                                                 // place a new note here (overlap -> SLIDE, like the Max roll)
                proc.voiceSeq[av][idx].store (pitch); proc.voiceLen[av][idx].store (1); proc.voiceAcc[av][idx].store (0);
                rollPaintPitch = pitch; rollDragOnset = idx; paintingRoll = true; rollAccentCand = -1;
            }
            repaintDesign (rRollGrid);
        }
    }
}

void DigilordAudioProcessorEditor::mouseDrag (const juce::MouseEvent& e)
{
    const float inv = (float) kDesignW / (float) juce::jmax (1, getWidth());
    const juce::Point<int> p ((int) (e.position.x * inv), (int) (e.position.y * inv));

    if (auditioningKey) { const int nn = rollNoteAtY (p.y); if (nn >= 0) proc.uiAuditionNote.store (nn); return; }  // glide across keys

    if (rollMarquee) { rollMarqB = p; repaintDesign (rRollGrid); return; }   // ARROW: rubber-band select box

    if (sampleDragHandle >= 0 && ! rRollGrid.isEmpty())    // SAMPLE EDIT: drag a waveform handle
    {
        static const char* ids[4] = { "sample_start", "sample_end", "sample_loop_start", "sample_loop_end" };
        const float v = juce::jlimit (0.0f, 1.0f, (float) (p.x - rRollGrid.getX()) / (float) rRollGrid.getWidth());
        if (auto* pr = proc.apvts.getParameter (ids[sampleDragHandle])) pr->setValueNotifyingHost (v);
        repaintDesign (rRollGrid);
        return;
    }

    if (songDragCell >= 0)                                  // SONG MODE: drag a block field
    {
        const int d = (int) std::round ((songDragY0 - (float) p.y) / 5.0f);   // ~5 px/step, up = raise
        int w = songDragV0 + d;
        const int c = songDragCell;
        if (songDragField == 0)
        { w = juce::jlimit (0, 16, w); proc.songPat[c].store (w);
          if (w >= 1 && proc.songTimes[c].load() < 1) proc.songTimes[c].store (1);
          if (w == 0) proc.songTimes[c].store (0); }
        else if (songDragField == 1) { proc.songBars [c].store (juce::jlimit (1, 8, w)); }
        else                         { proc.songTimes[c].store (juce::jlimit (0, 8, w)); }
        repaintDesign (rRoll);
        return;
    }
    if (draggingRollPitch && ! rRollGrid.isEmpty())        // scroll the roll's pitch view
    {
        auto rn = rollNotesRect();
        const float lh = (float) rn.getHeight() / (float) kRollLanes;
        const int d = (int) std::round (((float) p.y - rollPitchDragY0) / juce::jmax (1.0f, lh));
        const int av = juce::jlimit (0, 4, activeVoice);
        rollViewBase[av] = juce::jlimit (0, 128 - kRollLanes, rollPitchBase0 + d);   // drag down -> higher notes (Max)
        repaintDesign (rRollGrid);
        return;
    }
    if (draggingLen && ! rGrid.isEmpty())
    {
        const float cw = (float) rGrid.getWidth() / (float) kSteps;
        proc.uiDrumPatLen.store (juce::jlimit (1, kSteps, (int) std::round ((p.x - rGrid.getX()) / cw)));
        repaintDesign (rDrums);
        return;
    }
    if (smpBrushing)                                        // SMP GRID: drag to paint the row across steps
    {
        auto a = smpMainArea();
        if (a.getWidth() > 0 && p.x >= a.getX() && p.x < a.getRight())
        {
            const int s = juce::jlimit (0, kSteps - 1, (int) ((float) (p.x - a.getX()) / a.getWidth() * kSteps));
            proc.smpCell[smpBrushRow][s].store (smpBrushVal);
            repaintDesign (rDrums);
        }
        return;
    }
    // paint triggers while dragging across the grid
    if (paintingGrid && ! rGrid.isEmpty() && rGrid.contains (p))
    {
        const int step = (int) ((float) (p.x - rGrid.getX()) / rGrid.getWidth()  * (float) kSteps);
        const int lane = (int) ((float) (p.y - rGrid.getY()) / rGrid.getHeight() * kDrumLanes);
        if (step >= 0 && step < kSteps && lane >= 0 && lane < kDrumRows)
        {
            editRowData (lane)[step].store (paintValue);
            repaintDesign (rDrums);
        }
        return;
    }
    // piano-roll length drag
    if (draggingRollLen) { setViewedVoiceLen (p); repaintDesign (rRollGrid); return; }
    // drag right from a placed note to lengthen it (long notes, like the Max roll).
    if (paintingRoll && rollDragOnset >= 0 && rollPaintPitch >= 0)
    {
        auto rn = rollNotesRect();
        if (! rn.isEmpty())
        {
            const float sw = (float) rn.getWidth() / (float) kSteps;
            int step = (int) ((p.x - rn.getX()) / sw);
            step = juce::jlimit (0, kSteps - 1, step);
            const int av  = juce::jlimit (0, 4, activeVoice);
            const int idx = rollPageOffset() + step;
            if (idx >= rollDragOnset)
            {
                const int len = juce::jlimit (1, DigilordAudioProcessor::kRollSteps - rollDragOnset,
                                              idx - rollDragOnset + 1);
                if (len > 1) rollAccentCand = -1;             // a real drag -> lengthen, not an accent click
                proc.voiceLen[av][rollDragOnset].store (len);
                // clear any onsets covered by the sustained note so they don't retrigger
                for (int k = rollDragOnset + 1; k < rollDragOnset + len; ++k)
                { proc.voiceSeq[av][k].store (-1); proc.voiceLen[av][k].store (1); proc.voiceAcc[av][k].store (0); }
                repaintDesign (rRollGrid);
            }
        }
    }
}

void DigilordAudioProcessorEditor::mouseUp (const juce::MouseEvent&)
{
    // ARROW marquee released: select every note whose onset cell falls inside the box (purple).
    if (rollMarquee)
    {
        rollMarquee = false;
        auto rn = rollNotesRect();
        if (! rn.isEmpty())
        {
            const juce::Rectangle<int> box (juce::Point<int> (juce::jmin (rollMarqA.x, rollMarqB.x), juce::jmin (rollMarqA.y, rollMarqB.y)),
                                            juce::Point<int> (juce::jmax (rollMarqA.x, rollMarqB.x), juce::jmax (rollMarqA.y, rollMarqB.y)));
            const float sw = (float) rn.getWidth() / (float) kSteps;
            const float lh = (float) rn.getHeight() / (float) kRollLanes;
            const int av = juce::jlimit (0, 4, activeVoice);
            const int off = rollPageOffset();
            for (int s = 0; s < kSteps; ++s)
            {
                const int idx = off + s;
                const int n = proc.voiceSeq[av][idx].load();
                if (n < 0) continue;
                const int lane = (kRollLanes - 1) - (n - rollViewBase[av]);
                if (lane < 0 || lane >= kRollLanes) continue;
                juce::Rectangle<int> cell ((int) (rn.getX() + s * sw), (int) (rn.getY() + lane * lh),
                                           juce::jmax (1, (int) sw), juce::jmax (1, (int) lh));
                if (box.intersects (cell)) rollSel.insert (idx);
            }
        }
        repaintDesign (rRollGrid);
        return;
    }
    // BASS onset clicked without a lengthen-drag: cycle note -> accent (blue) -> delete
    if (rollAccentCand >= 0)
    {
        const int onset = rollAccentCand;
        if (proc.voiceLen[1][onset].load() <= 1)
        {
            if (proc.voiceAcc[1][onset].load() == 0) proc.voiceAcc[1][onset].store (1);         // -> accented
            else { proc.voiceSeq[1][onset].store (-1); proc.voiceLen[1][onset].store (1); proc.voiceAcc[1][onset].store (0); }  // -> delete
            repaintDesign (rRollGrid);
        }
        rollAccentCand = -1;
    }
    if (auditioningKey) { auditioningKey = false; proc.uiAuditionNote.store (-1); }   // release the auditioned key
    draggingLen = false; paintingGrid = false; smpBrushing = false; draggingRollLen = false; paintingRoll = false; rollDragOnset = -1;
    draggingRollPitch = false; songDragCell = -1; sampleDragHandle = -1;
}

bool DigilordAudioProcessorEditor::keyPressed (const juce::KeyPress& k)
{
    // ARROW-mode edits on the purple selection: Delete removes, arrow keys nudge step/pitch.
    if (rollSel.empty()) return false;
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { deleteSelectedNotes(); return true; }
    if (k == juce::KeyPress::leftKey)  { moveSelectedNotes (-1,  0); return true; }
    if (k == juce::KeyPress::rightKey) { moveSelectedNotes (+1,  0); return true; }
    if (k == juce::KeyPress::upKey)    { moveSelectedNotes ( 0, +1); return true; }
    if (k == juce::KeyPress::downKey)  { moveSelectedNotes ( 0, -1); return true; }
    return false;
}

void DigilordAudioProcessorEditor::deleteSelectedNotes()
{
    const int av = juce::jlimit (0, 4, activeVoice);
    for (int idx : rollSel)
        if (idx >= 0 && idx < DigilordAudioProcessor::kRollSteps)
        { proc.voiceSeq[av][idx].store (-1); proc.voiceLen[av][idx].store (1); proc.voiceAcc[av][idx].store (0); }
    rollSel.clear();
    repaintDesign (rRollGrid);
}

void DigilordAudioProcessorEditor::moveSelectedNotes (int dStep, int dPitch)
{
    const int av = juce::jlimit (0, 4, activeVoice);
    const int R  = DigilordAudioProcessor::kRollSteps;
    struct N { int idx, pitch, len, acc; };
    std::vector<N> notes;
    for (int idx : rollSel)
        if (idx >= 0 && idx < R && proc.voiceSeq[av][idx].load() >= 0)
            notes.push_back ({ idx, proc.voiceSeq[av][idx].load(), proc.voiceLen[av][idx].load(), proc.voiceAcc[av][idx].load() });
    if (notes.empty()) return;
    for (auto& nn : notes)                                   // block the whole move if any note would leave range
    {
        const int ns = nn.idx + dStep, np = nn.pitch + dPitch;
        if (ns < 0 || ns >= R || np < 0 || np > 127) return;
    }
    for (auto& nn : notes) { proc.voiceSeq[av][nn.idx].store (-1); proc.voiceLen[av][nn.idx].store (1); proc.voiceAcc[av][nn.idx].store (0); }
    std::set<int> moved;
    for (auto& nn : notes)
    {
        const int ni = nn.idx + dStep;
        proc.voiceSeq[av][ni].store (nn.pitch + dPitch);
        proc.voiceLen[av][ni].store (nn.len);
        proc.voiceAcc[av][ni].store (nn.acc);
        moved.insert (ni);
    }
    rollSel.swap (moved);
    repaintDesign (rRollGrid);
}

void DigilordAudioProcessorEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float inv = (float) kDesignW / (float) juce::jmax (1, getWidth());
    const juce::Point<int> p ((int) (e.position.x * inv), (int) (e.position.y * inv));
    // two-finger / wheel scroll of the piano-roll pitch view works ANYWHERE over the roll (not just
    // the keyboard strip). Scrolling is a distinct gesture from a click-drag edit, so it won't fight
    // note editing.
    if (! rRollGrid.isEmpty() && ! songView() && rRollGrid.contains (p))
    {
        const int av = juce::jlimit (0, 4, activeVoice);
        const int d  = (w.deltaY >= 0.0f ? 1 : -1) * juce::jmax (1, juce::roundToInt (std::abs (w.deltaY) * 3.0f));
        rollViewBase[av] = juce::jlimit (0, 128 - kRollLanes, rollViewBase[av] + d);   // wheel up -> higher notes
        repaintDesign (rRollGrid);
    }
}

void DigilordAudioProcessorEditor::timerCallback()
{
    updateWellLights (getMouseXYRelative(), isMouseOverOrDragging (true));
    // RECORD: scroll the piano roll so a just-recorded note lands in view (notes played in
    // another octave were being recorded off-screen)
    { const int rn = proc.uiLastRecNote.exchange (-1);
      if (rn >= 0)
      {
          const int av = juce::jlimit (0, 4, activeVoice);
          int base = rollViewBase[av];
          if (rn < base) base = rn;
          else if (rn >= base + kRollLanes) base = rn - kRollLanes + 1;
          base = juce::jlimit (0, 127 - kRollLanes, base);
          if (base != rollViewBase[av]) { rollViewBase[av] = base; repaintDesign (rRollGrid); }
      } }
    // KEY DETECTION -> MASTER: the key is detected from the MELODY track (see updateKeyDetection).
    // While key-lock is OFF, mirror that detected key+scale into the MASTER key/scale so the master
    // section reads (e.g.) C MAJOR as you define the melody; then the user flips key-lock ON (freezing
    // it) and GENERATE lays bass / chords / etc. to fit. Because detection follows only the melody,
    // switching INST SEL to another instrument does NOT change the key.
    if (proc.apvts.getRawParameterValue ("master_lock")->load() < 0.5f)
    {
        const int dk = proc.detectedKey.load();
        const int ds = proc.detectedScale.load();
        if (dk >= 0 && ds >= 0)
        {
            if (auto* pk = proc.apvts.getParameter ("master_key"))
                if ((int) std::round (proc.apvts.getRawParameterValue ("master_key")->load()) != dk)
                    pk->setValueNotifyingHost (pk->convertTo0to1 ((float) dk));
            if (auto* ps = proc.apvts.getParameter ("master_scale"))
                if ((int) std::round (proc.apvts.getRawParameterValue ("master_scale")->load()) != ds)
                    ps->setValueNotifyingHost (ps->convertTo0to1 ((float) ds));
        }
    }
    // keep the CHORD MODE readout live
    { const int cm = (int) std::round (proc.apvts.getRawParameterValue ("chords_auto_chord")->load());
      if (cm != lastChordMode) { lastChordMode = cm; repaintDesign (rChordMode); } }
    // SAMPLE EDIT view: move the START/END/LOOP waveform markers live as the encoders turn
    if (activeVoice == kSampleVoice && proc.getParam ("roll_sample_view") > 0.5f && ! songView())
    {
        const int se = (int) (proc.getParam ("sample_start")      * 2000) * 7
                     + (int) (proc.getParam ("sample_end")        * 2000) * 11
                     + (int) (proc.getParam ("sample_loop_start") * 2000) * 13
                     + (int) (proc.getParam ("sample_loop_end")   * 2000) * 17
                     + (proc.getParam ("sample_loop") > 0.5f ? 1 : 0);
        if (se != lastSampleEdit) { lastSampleEdit = se; repaintDesign (rRollGrid); }
    }
    const int cur = proc.currentStep.load();
    // Drum/SMP step cursor: repaint only the grid rectangle (not the whole DRUMS panel).
    // The piano-roll cursor is NOT repainted here - the RollPlayhead overlay animates it
    // on the display vblank, so the roll grid only repaints on actual note/layout edits.
    if (cur != lastStep) { lastStep = cur; repaintDesign (rGrid); }
    // piano-roll playhead: repaint the whole roll grid each frame while running so the cursor
    // glides smoothly and the notes are always redrawn in full (no partial-band artifacts). One
    // extra repaint on the running->stopped edge clears the cursor.
    { const bool run = proc.running.load();
      if (! rRollGrid.isEmpty() && ! songView() && (run || run != lastRollRunning)) repaintDesign (rRollGrid);
      lastRollRunning = run; }
    // GENERATE loop (infinity): while lit and playing, regenerate a new pattern every time the
    // sequence wraps back to the start, so it keeps producing fresh patterns until clicked off.
    if (proc.running.load() && genLoopInf.getToggleState())
    {
        const int gcur = proc.currentStep.load();
        if (gcur < genLoopLastStep) { proc.generateNotes(); repaintDesign (rRollGrid); }   // wrapped -> new pattern
        genLoopLastStep = gcur;
    }
    else genLoopLastStep = proc.currentStep.load();
    if (! rDjEqScreen.isEmpty()) repaintDesign (rDjEqScreen);   // live DJ EQ meters
    // DJ SCRATCH deck: animate the slide and highlight the active technique
    {
        const float target = showScratch ? 1.0f : 0.0f;
        if (std::abs (scratchSlide - target) > 0.001f)
        {
            scratchSlide += (target - scratchSlide) * 0.28f;
            if (std::abs (scratchSlide - target) < 0.004f) scratchSlide = target;
            resized();
        }
        proc.uiScratchShown.store (scratchSlide > 0.5f);   // influence cuts off as the deck slides away
        const bool autoGate = proc.uiScratchAutoGate.load();
        const bool autoScr  = proc.uiScratchAutoScratch.load();
        scratchDisplay.setEffectActive (autoGate || autoScr || proc.uiScratchGrabbed.load());
        // keep the toggle buttons in sync with the stored state (e.g. after a preset recall)
        if (scratchAutoGateBtn.getToggleState()    != autoGate) scratchAutoGateBtn.setToggleState (autoGate, juce::dontSendNotification);
        if (scratchAutoScratchBtn.getToggleState() != autoScr)  scratchAutoScratchBtn.setToggleState (autoScr, juce::dontSendNotification);
        // B/MIX switch is live only in AUTO scratch; leaving AUTO scratch turns it off
        scratchBBtn.setEnabled (autoScr);
        if (! autoScr && scratchBBtn.getToggleState())
        { scratchBBtn.setToggleState (false, juce::dontSendNotification); proc.uiScratchBMix.store (0.0f); }
        // with AUTO GATE on, the crossfader handle follows the gate database (value = 1 - openness)
        if (autoGate) scratchXfader.setValue (0.5f - 0.5f * proc.uiScratchXfadeNow.load(), juce::dontSendNotification);   // handle stays in the active A..centre half
        if (scratchSlide > 0.001f) tapeSlot.repaint();
    }
    // refresh the RATE readouts when their SYNC toggles (Hz <-> clock division)
    { const int cs = proc.getParam ("chords_lfo_sync") > 0.5f ? 1 : 0;
      const int ds = proc.getParam ("fx_tape_sync")   > 0.5f ? 1 : 0;
      if (cs != lastChordsLfoSync || ds != lastDelaySync)
      { lastChordsLfoSync = cs; lastDelaySync = ds;
        for (auto* c : ctls) { auto id = juce::String (dlp::PARAMS[c->def].id);
          if (id == "chords_lfo_rate" || id == "fx_tape_time") c->slider.updateText(); } } }
    { const int ti = proc.uiTransposeIdx.load();       // animate the running TRANSPOSE LEDs
      if (ti != lastTransposeIdx) { lastTransposeIdx = ti; if (! rTranspose.isEmpty()) repaintDesign (rTranspose); } }
    { const float sp = proc.uiSmpLoopPos.load();        // sweep the SMP waveform cursor smoothly
      if (std::abs (sp - lastSmpPos) > 0.003f) { lastSmpPos = sp; if (onSmpPage() && ! rGrid.isEmpty()) repaintDesign (rGrid); } }
    { const int dv = (int) std::round (proc.apvts.getRawParameterValue ("break_divisions")->load());   // DIV slice count
      if (dv != lastSmpDiv) { lastSmpDiv = dv; if (onSmpPage() && ! rGrid.isEmpty()) repaintDesign (rGrid); } }
    { const float tp = proc.uiTempo.load(); const int hs = proc.uiHostSync.load();   // refresh the tempo/SYNC readout
      if (std::abs (tp - lastTempo) > 0.05f || hs != lastHostSync) { lastTempo = tp; lastHostSync = hs; repaintDesign ({ 0, 0, kDesignW, 120 }); } }
    proc.uiRecord.store (proc.apvts.getRawParameterValue ("record")->load() > 0.5f);  // RECORD arm
    // SONG MODE: keep the button lit, and repaint the grid when the playing block advances
    if (songModeBtn) songModeBtn->setToggleState (songView(), juce::dontSendNotification);
    { const int sp = proc.uiSongPtr.load();
      if (sp != lastSongPtr) { lastSongPtr = sp; if (songView()) repaintDesign (rRoll); } }
    // keep the SONG PLAY / LOOP buttons fully redrawn when the run mode toggles (guards against
    // a dropped partial repaint leaving a button half-lit under the GPU renderer)
    { const int sr = proc.uiSongRun.load();
      if (sr != lastSongRun) { lastSongRun = sr; if (songView()) repaintDesign (rRoll); } }
    // piano-roll PAGE auto-follows the playhead while running, so the cursor stays
    // visible — but a manual PAGE click wins until the next measure, then auto resumes.
    // PAGE FOLLOW off: the view stays on the selected page (playback is unaffected - it
    // always plays both pages; roll_page only controls which page is shown/edited), which
    // makes it easy to enter a long sequence a page at a time.
    const bool pageFollow = proc.apvts.getRawParameterValue ("roll_page_follow")->load() > 0.5f;
    if (pageFollow && proc.running.load() && ! songView())
    {
        const int vlen = viewedVoiceLen();
        if (vlen > kSteps)
        {
            const long unit = proc.seqAbsUi.load() / kSteps;    // current page-sized measure
            const int  pos  = (int) (((proc.seqAbsUi.load() % vlen) + vlen) % vlen);
            const int  autoPg = pos / kSteps;                   // page the playhead is on
            if (auto* pp = proc.apvts.getParameter ("roll_page"))
            {
                const int curPg = (int) std::round (pp->convertFrom0to1 (pp->getValue()));
                if (curPg != lastAutoPage && curPg != autoPg)   // user picked a page: hold it this measure
                    pageHoldUnit = unit;
                if (unit != pageHoldUnit)                        // not holding -> follow the playhead
                {
                    if (curPg != autoPg) pp->setValueNotifyingHost (pp->convertTo0to1 ((float) autoPg));
                    lastAutoPage = autoPg;
                }
            }
        }
    }
    tapeDisplay.setRunning (proc.running.load());
    tapeDisplay.setReelSpeed (proc.uiTapeSpeed.load());    // reels follow varispeed/stop/reverse
    { const int k = proc.uiTapeStutterKick.load();          // reel hitches in sync with the stutter
      if (k != lastTapeKick) { lastTapeKick = k; tapeDisplay.kick(); } }
    tapeDisplay.setSidechain (proc.scReduction.load());    // meter lives on the cassette OLED now
    // PLAY lit when the tape is live (not stopped / reversed / stuttering / dragged); STOP reflects its state
    if (tapeBtns.size() >= 8)
    {
        const bool live = ! proc.uiTapeStopped.load() && ! proc.uiTapeRev.load()
                          && proc.uiTapeStutter.load() == 0 && ! proc.uiTapeDragging.load();
        tapeBtns[5]->setToggleState (live, juce::dontSendNotification);              // PLAY
        tapeBtns[6]->setToggleState (proc.uiTapeStopped.load(), juce::dontSendNotification);  // STOP
    }
    {   // cassette turns purple ONLY when the tape is not in normal play (stopped / reversed / stuttering / dragged)
        const bool fx = proc.uiTapeStopped.load() || proc.uiTapeRev.load()
                     || proc.uiTapeStutter.load() > 0 || proc.uiTapeDragging.load();
        tapeDisplay.setEffectActive (fx);
    }
}

// ================= TAL-style per-synth file presets =================
// 5 drums (.digidrums), 6 roll (.digiroll), 7 whole-device state (.digistate), else voice (.digipreset)
static const char* dlPresetExt (int v)
{ return v == 5 ? "digidrums" : v == 6 ? "digiroll" : v == 7 ? "digistate" : "digipreset"; }

static juce::String dlExportFor (DigilordAudioProcessor& proc, int v)
{
    if (v == 5) return proc.exportDrumPatternFile();
    if (v == 6) return proc.exportRollPattern();
    if (v == 7) return proc.exportDeviceState();
    // MELODY 2 writes into the pool of the engine it is running (TB -> Bass, SH -> Melody)
    if (v == 3) return (proc.getParam ("melody_2_engine") > 0.5f)
                     ? proc.exportVoicePresetMapped ("melody_2_tb_", "bass_")
                     : proc.exportVoicePresetMapped ("melody_2_", "melody_");
    return proc.exportVoicePreset (v);
}
static bool dlImportFor (DigilordAudioProcessor& proc, int v, const juce::String& t)
{
    if (v == 5) return proc.importDrumPatternFile (t);
    if (v == 6) return proc.importRollPattern (t);
    if (v == 7) return proc.importDeviceState (t);
    // MELODY 2 loads from the pool of the engine it is running, remapping the prefix onto its params
    if (v == 3) return (proc.getParam ("melody_2_engine") > 0.5f)
                     ? proc.importVoicePresetMapped ("bass_", "melody_2_tb_", t)
                     : proc.importVoicePresetMapped ("melody_", "melody_2_", t);
    return proc.importVoicePreset (v, t);
}

juce::File DigilordAudioProcessorEditor::voicePresetsDir (int v)
{
    // MELODY 2 shares the preset pool of whichever engine it is running: TB -> Bass, SH -> Melody
    if (v == 3) v = (proc.getParam ("melody_2_engine") > 0.5f) ? 1 : 2;
    static const char* vn[8] = { "Chords", "Bass", "Melody", "Melody2", "Sample", "Drums", "Roll", "States" };
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("DIGILORD").getChildFile ("Presets").getChildFile (vn[juce::jlimit (0, 7, v)]);
    dir.createDirectory();
    return dir;
}

void DigilordAudioProcessorEditor::applyPresetFile (int v, const juce::File& f)
{
    if (! f.existsAsFile()) return;
    if (dlImportFor (proc, v, f.loadFileAsString()))
    {
        presetCurName[v] = f.getFileNameWithoutExtension();
        presetNameBtn[v].setButtonText (presetCurName[v]);
        if (v == kDrumPreset || v == kRollPreset || v == kStatePreset)
        { updateVisibility(); resized(); repaint(); }   // a whole-state load can change everything
    }
}

void DigilordAudioProcessorEditor::savePresetDialog (int v)
{
    const juce::String ext = dlPresetExt (v);
    presetChooser = std::make_unique<juce::FileChooser> ("Save Preset", voicePresetsDir (v), "*." + ext);
    presetChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::warnAboutOverwriting,
        [this, v, ext] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File {}) return;
            if (! f.hasFileExtension (ext)) f = f.withFileExtension (ext);
            f.replaceWithText (dlExportFor (proc, v));
            presetCurName[v] = f.getFileNameWithoutExtension();
            presetNameBtn[v].setButtonText (presetCurName[v]);
        });
}

void DigilordAudioProcessorEditor::loadPresetDialog (int v)
{
    presetChooser = std::make_unique<juce::FileChooser> ("Load Preset", voicePresetsDir (v), "*." + juce::String (dlPresetExt (v)));
    presetChooser->launchAsync (juce::FileBrowserComponent::openMode
                                | juce::FileBrowserComponent::canSelectFiles,
        [this, v] (const juce::FileChooser& fc)
        { auto f = fc.getResult(); if (f != juce::File {}) applyPresetFile (v, f); });
}

void DigilordAudioProcessorEditor::showPresetMenu (int v)
{
    const juce::String wild = "*." + juce::String (dlPresetExt (v));
    juce::PopupMenu m;
    m.setLookAndFeel (&lnf);
    m.addItem (1, "Save Preset...");
    m.addItem (2, "Save as Default Preset");
    m.addItem (3, "Load Preset...");
    m.addSeparator();
    m.addItem (4, "Show Presets Folder...");
    m.addSeparator();

    auto dir = voicePresetsDir (v);
    auto fileMap = std::make_shared<std::map<int, juce::File>> ();
    int id = 100;
    // loose presets in the folder
    for (auto& f : dir.findChildFiles (juce::File::findFiles, false, wild))
    { m.addItem (id, f.getFileNameWithoutExtension(), true, f.getFileNameWithoutExtension() == presetCurName[v]); (*fileMap)[id++] = f; }
    // sub-folders (banks) as hover submenus
    for (auto& sub : dir.findChildFiles (juce::File::findDirectories, false))
    {
        auto files = sub.findChildFiles (juce::File::findFiles, false, wild);
        if (files.isEmpty()) continue;
        juce::PopupMenu sm;
        for (auto& f : files) { sm.addItem (id, f.getFileNameWithoutExtension(), true, f.getFileNameWithoutExtension() == presetCurName[v]); (*fileMap)[id++] = f; }
        m.addSubMenu (sub.getFileName(), sm);
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetNameBtn[v]),
        [this, v, fileMap] (int r)
        {
            if      (r == 1) savePresetDialog (v);
            else if (r == 2) voicePresetsDir (v).getChildFile (juce::String ("Default.") + dlPresetExt (v))
                                 .replaceWithText (dlExportFor (proc, v));
            else if (r == 3) loadPresetDialog (v);
            else if (r == 4) voicePresetsDir (v).revealToUser();
            else if (fileMap->count (r)) applyPresetFile (v, fileMap->at (r));
        });
}
