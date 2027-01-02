#include "PluginEditor.h"
#include <cstdlib>

// Skin-aware font for painted labels/headings: embedded Chicago (50% larger) in CLASSIC,
// the regular bold sans otherwise. Keeps every painted sub-label consistent with the skin.
static inline juce::Font skinFont (float h, bool bold = true)
{
    if (dl::skin == dl::Classic) return dl::classicFont (h * 1.5f);
    auto f = juce::Font (juce::FontOptions().withHeight (h));
    return bold ? f.boldened() : f;
}

// Build stamp shown in the header so you can confirm which build is loaded.
// Bump this every time we ship a change.
#define DL_BUILD "v10.472  2027-01-02"

namespace {
    // Per-part selectable synth: the param-namespace prefix for a given part (0 chords, 1 bass,
    // 2 melody) + engine type (0 POLY, 1 MONO, 2 TRANSISTOR). The part's NATIVE type reuses the
    // original prefix (so saved patches/presets are preserved); the others use the new namespaces.
    inline juce::String enginePrefix (int part, int ty)
    {
        if (part == 0) return ty == 0 ? "chords_" : ty == 1 ? "chords_mono_" : "chords_tr_";
        if (part == 1) return ty == 2 ? "bass_"   : ty == 0 ? "bass_poly_"   : "bass_mono_";
        if (part == 2) return ty == 1 ? "melody_" : ty == 0 ? "melody_poly_" : "melody_tr_";
        // MELODY 2: native MONO = melody_2_, TRANSISTOR = melody_2_tb_, POLY = melody_2_poly_
        return                 ty == 1 ? "melody_2_" : ty == 0 ? "melody_2_poly_" : "melody_2_tb_";
    }
    // Each SYNTH TYPE shares ONE preset pool, seeded by the part that natively used it:
    //   POLY -> Chords pool, MONO -> Melody pool, TRANSISTOR -> Bass pool. So a POLY patch saved
    //   on any part lands in the Chords pool and can be loaded onto any POLY part (the prefixes are
    //   remapped onto that part's own namespace). Swapping a part's synth just changes which pool
    //   its always-visible preset dropdown browses.
    inline int         poolDirFor    (int ty) { return ty == 0 ? 0 : ty == 1 ? 2 : 1; }           // Chords/Melody/Bass dir index
    inline juce::String poolPrefixFor (int ty) { return ty == 0 ? "chords_" : ty == 1 ? "melody_" : "bass_"; }
    // piano-roll selector order (matches the Max device): CHORDS / BASS / MELODY / MEL 2
    const char* kVoiceSection[5] = { "Chords", "Bass", "Melody", "Melody 2", "Sample" };
    const char* kVoiceLabel  [5] = { "CHORDS", "BASS", "MELODY", "MEL 2", "SAMPLE" };
    constexpr int kNumVoices = 5;
    constexpr int kSampleVoice = 4;
    // Roland TR-1000 order: lanes remapped to the matching voice params.
    const char* kDrumSection [8] = { "Kick","Snare","MidTom","Rim","Clap","C.Hat","O.Hat","Cowbell" };
    const char* kDrumLabel   [8] = { "BD",  "SD",   "MT",    "RS", "HC",  "CH",   "OH",   "CB" };
    // mixer channel bases (same order as the processor's chanDryMute[] / mixBase)
    const char* kEdMixBase [14] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell",
                                    "break","bass","chords","melody","melody_2","sample" };
    // TR-1000-style backlit hue per drum lane (CH and OH share the same yellow, per request).
    const juce::uint32 kDrumHue [9] = { 0xffff5a4a, 0xffff9a3a, 0xff3ad6c0, 0xffb86cff,
                                        0xff4aa3ff, 0xffffd23a, 0xffffd23a, 0xff5ad16a, 0xffeef1f5 };
    constexpr juce::uint32 kBacklitWhite = 0xffeef1f5;

    // Tag a button to render in the black backlit style (see DigilordLookAndFeel): dim when idle,
    // bright + glow in `hue` when selected/pressed.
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
    struct PanelRect { juce::Rectangle<int> r; juce::String title; int tabW = 0; int leftOpen = 0; };
    std::vector<PanelRect> gPanels;
}

//==============================================================================
DigilordAudioProcessorEditor::DigilordAudioProcessorEditor (DigilordAudioProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p)
{
    int skin0 = proc.uiSkin.load();
    if (auto* sk = std::getenv ("DL_SKIN")) skin0 = juce::jlimit (0, 1, atoi (sk));   // preview override
    dl::applySkin (skin0); lnf.refreshColours();
    setLookAndFeel (&lnf);
    buildControls();

    // DRUMS-group M: left-click toggles drums_mute (full), right-click = dry (handled in mouseDown).
    // When drums_mute changes, cascade it to all 8 drum mixer channels (so every drum M lights red/purple).
    if (int di = ctlIndex ("drums_mute"); di >= 0)
    {
        ctls[di]->button.addMouseListener (this, false);
        ctls[di]->button.setClickingTogglesState (false);   // driven by mouseDown so a DRY (right-click) mute latches
        if (auto* dp = proc.apvts.getParameter ("drums_mute"))
            drumsMuteCascade = std::make_unique<juce::ParameterAttachment> (*dp, [this] (float v)
            {
                const bool on = v > 0.5f;
                for (int ch = 0; ch < 8; ++ch) setChanMute (ch, on, on && drumsDryIntent);
                if (! on) drumsDryIntent = false;
                refreshMuteColours();
            });
    }

    if (std::getenv ("DL_POLY"))   // render harness: shortened lanes + running playheads
    {
        auto setLen = [this] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        setLen ("kick_length", 8.0f); setLen ("snare_length", 12.0f); setLen ("chat_length", 6.0f);
        proc.running.store (true); proc.seqAbsUi.store (20); proc.currentStep.store (20); proc.uiDrumPatLen.store (32);
    }

    // top-bar skin selector: cycles MODERN <-> CLASSIC, persists, relayouts.
    // MODERN skin shows the rendered MODERN cap art; CLASSIC skin keeps the plain text label.
    auto skinBtnLook = [this] (int sk)
    {
        skinBtn.setButtonText (sk == dl::Classic ? "CLASSIC" : "MODERN");
        if (sk == dl::Classic) skinBtn.getProperties().remove ("strip2");
        else                   skinBtn.getProperties().set ("strip2", "modern");
    };
    skinBtnLook (dl::skin);
    skinBtn.setLookAndFeel (&lnf);
    skinBtn.onClick = [this, skinBtnLook]
    {
        const int ns = (dl::skin == dl::Classic) ? dl::Modern : dl::Classic;
        dl::applySkin (ns); lnf.refreshColours();
        voiceKnobCap.setColour (juce::Label::textColourId, dl::ink);      // cached label colours must follow the skin
        rollLenCap.setColour  (juce::Label::textColourId, dl::inkDim);
        proc.uiSkin.store (ns);
        skinBtnLook (ns);
        resized(); repaint();
    };
    addAndMakeVisible (skinBtn);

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
            if      (id == "record")                 hue = 0xffff5436;   // REC red
            else if (id.endsWith ("_solo"))          hue = 0xff4aa3ff;   // SOLO blue
            else if (id.endsWith ("_mute"))          hue = 0xffff9a3a;   // MUTE amber
            makeBacklit (c->button, hue);
        }
        if (juce::String (dlp::PARAMS[c->def].id) == "song_mode" && c->isButton)
        { auto* b = &c->button; b->setColour (juce::TextButton::buttonOnColourId, dl::orange); songModeBtn = b;
          b->getProperties().set ("strip2", "song_mode"); }   // rendered SONG MODE cap (white off / red on)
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
    // BREAKDOWN CLEAR: wipe all 4 saved scenes (sits under the XFADE encoder)
    breakdownClearBtn.setLookAndFeel (&lnf);
    breakdownClearBtn.getProperties().set ("strip", "clear");
    breakdownClearBtn.onClick = [this] { proc.clearBreakdownScenes(); };
    addAndMakeVisible (breakdownClearBtn);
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

    // PER-PART SYNTH selector on the raised VOICE tab: POLY / MONO / TRANSISTOR. The selected part
    // (activeVoice) still comes from the INST selector; this picks the engine that plays that part.
    synthTypeBox.addItem ("POLY", 1); synthTypeBox.addItem ("MONO", 2); synthTypeBox.addItem ("TRANSISTOR", 3);
    // Styled to read as a section-tab heading: white bold text on the cream tab, no box outline
    synthTypeBox.setColour (juce::ComboBox::backgroundColourId, juce::Colours::transparentBlack);
    synthTypeBox.setColour (juce::ComboBox::textColourId,    juce::Colours::white);
    synthTypeBox.setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    synthTypeBox.setColour (juce::ComboBox::arrowColourId,   juce::Colours::white.withAlpha (0.75f));
    synthTypeBox.setJustificationType (juce::Justification::centredLeft);
    synthTypeBox.getProperties().set ("tabStyle", true);   // draw as a section-tab heading, not a boxed dropdown
    synthTypeBox.onChange = [this]
    {
        static const char* sp[4] = { "chords_synth", "bass_synth", "melody_synth", "melody_2_synth" };
        if (activeVoice >= 0 && activeVoice < 4)
            if (auto* p = proc.apvts.getParameter (sp[activeVoice]))
            {
                const int idx = juce::jlimit (0, 2, synthTypeBox.getSelectedId() - 1);
                p->setValueNotifyingHost (p->convertTo0to1 ((float) idx));
                refreshSynthPresetName (activeVoice);   // tab name follows the chosen synth's last patch
                updateVisibility(); resized(); repaint();
            }
    };
    addChildComponent (synthTypeBox);
    if (auto* e = std::getenv ("DL_VOICE")) activeVoice = juce::jlimit (0, 4, atoi (e));  // render harness helper
    if (auto* e = std::getenv ("DL_SYNTH")) {   // render harness: set the active part's engine type
        static const char* sidt[4] = { "chords_synth", "bass_synth", "melody_synth", "melody_2_synth" };
        const int av = juce::jlimit (0, 3, activeVoice);
        if (auto* p = proc.apvts.getParameter (sidt[av])) p->setValueNotifyingHost (p->convertTo0to1 ((float) juce::jlimit (0, 2, atoi (e)))); }
    if (auto* e = std::getenv ("DL_DRUM"))  { activeDrum = juce::jlimit (0, 8, atoi (e)); proc.uiActiveDrum.store (activeDrum); }  // render harness helper
    if (auto* e = std::getenv ("DL_SMPSCROLL")) smpRowScroll = atoi (e);
    if (std::getenv ("DL_VINYL")) { showScratch = true; scratchSlide = 1.0f; }            // render harness: force vinyl deck
    if (std::getenv ("DL_DRYMUTE")) { for (int ch = 0; ch < 8; ++ch) { proc.chanDryMute[ch].store (true);   // render harness: drums dry-muted (purple)
        if (auto* p = proc.apvts.getParameter (juce::String ("mixer_") + kEdMixBase[ch] + "_mute")) p->setValueNotifyingHost (1.0f); } }
    if (std::getenv ("DL_CUSTOMKIT")) { customKit = true; proc.uiCustomKit.store (true); }   // render harness: custom kit active
    if (std::getenv ("DL_CUSTOMEDIT")) { customKit = true; customKitEdit = true; proc.uiCustomKit.store (true); }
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
        b->onClick = [this, i] { activeVoice = i; proc.uiActiveVoice.store (i); bindRollLenKnob(); refreshSynthPresetName (i); updateVisibility(); resized(); repaint(); };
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
        activeVoice = i; proc.uiActiveVoice.store (i); bindRollLenKnob(); refreshSynthPresetName (i); updateVisibility(); resized(); repaint(); };
    addAndMakeVisible (voiceKnob);
    voiceKnobCap.setText ("GEN MODE", juce::dontSendNotification);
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
        b->getProperties().set ("strip", i < 8 ? juce::String (kDrumLabel[i]).toLowerCase() : juce::String ("smp"));
        addAndMakeVisible (b);
        drumSel.add (b);
    }

    runButton.setButtonText (juce::String());         // PLAY = the old RUN transport (now a play symbol)
    runButton.setClickingTogglesState (true);
    runButton.setColour (juce::TextButton::buttonColourId, dl::blue);
    runButton.setColour (juce::TextButton::buttonOnColourId, dl::green);
    runButton.onClick = [this] { proc.uiRun.store (runButton.getToggleState()); };
    makeBacklit (runButton, 0xff6ad16a);              // PLAY glows green
    runButton.getProperties().set ("strip", "tl_play");   // pre-rendered large PLAY key (lit green while running)
    addAndMakeVisible (runButton);

    snareRollBtn.setButtonText ("ROLL");
    snareRollBtn.setClickingTogglesState (false);         // momentary: held = rolling (driven by mouseDown/mouseUp)
    snareRollBtn.getProperties().set ("strip2", "roll");  // supplied Matched-Selector sprite: white OFF / red ON
    snareRollBtn.addMouseListener (this, false);
    addAndMakeVisible (snareRollBtn);

    // MIXER global clears: momentary buttons that turn ALL mutes / ALL solos off and
    // flash (red for mutes, blue for solos), matching the mixer M/S button look.
    {
        static const char* mixAll[14] = { "kick","snare","midtom","rim","clap","chat","ohat","cowbell",
                                          "break","bass","chords","melody","melody_2","sample" };
        auto wireClear = [this] (juce::TextButton& b, const char* suffix, juce::Colour flash)
        {
            b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff303236));
            b.setColour (juce::TextButton::textColourOffId, dl::ink);
            addAndMakeVisible (b);
            juce::Component::SafePointer<juce::TextButton> sb (&b);
            const juce::String suf (suffix);
            b.onClick = [this, sb, suf, flash]()
            {
                for (auto* base : mixAll)
                    if (auto* p = proc.apvts.getParameter (juce::String ("mixer_") + base + "_" + suf))
                        p->setValueNotifyingHost (0.0f);
                if (suf == "mute")   // ALSO clear every purple (send-only) right-click mute across all 14 channels
                {
                    for (int c = 0; c < 14; ++c) proc.chanDryMute[c].store (false);
                    refreshMuteColours();
                }
                if (sb) { sb->setColour (juce::TextButton::buttonColourId, flash); sb->repaint(); }
                juce::Timer::callAfterDelay (200, [sb]()
                    { if (sb) { sb->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff303236)); sb->repaint(); } });
            };
        };
        wireClear (mutesOffBtn, "mute", dl::red);
        wireClear (solosOffBtn, "solo", juce::Colour (0xff2f72b0));
        wireClear (revOffBtn,   "reverb", juce::Colour (0xff3fbf6a));   // flashes green
        wireClear (delOffBtn,   "delay",  dl::red);                     // flashes red
        makeBacklit (mutesOffBtn, 0xffff9a3a);        // MUTES OFF glows amber
        makeBacklit (solosOffBtn, 0xff4aa3ff);        // SOLOS OFF glows blue
        makeBacklit (revOffBtn, 0xff4ad07f);
        makeBacklit (delOffBtn, 0xffff6a5a);
        mutesOffBtn.getProperties().set ("strip", "m_off");   // pre-rendered M OFF / S OFF keys
        solosOffBtn.getProperties().set ("strip", "s_off");
        revOffBtn.getProperties().set ("strip", "rev_off");   // new Four-Additions sprites
        delOffBtn.getProperties().set ("strip", "del_off");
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
            g.setFont (skinFont (11.0f));
            auto cap = rTapeCap;
            auto textRow = cap.removeFromTop (12);
            g.drawText (dl::classicCase ("VARISPEED / TAPE STOP"), textRow, juce::Justification::centred, false);
            const float ax = (float) cap.getCentreX(), ay = (float) cap.getY(), ab = (float) cap.getBottom() - 1.0f;
            g.drawLine (ax, ay, ax, ab, 1.4f);
            g.drawLine (ax - 3.0f, ab - 4.0f, ax, ab, 1.4f);
            g.drawLine (ax + 3.0f, ab - 4.0f, ax, ab, 1.4f);
        }
        // SCRATCH: caption + A..B crossfader markings (the AUTO GATE / AUTO SCRATCH buttons draw themselves)
        if (scratchSlide > 0.001f && ! scratchAutoScratchBtn.getBounds().isEmpty())
        {
            if (! rScrXfRow.isEmpty())
            {
                g.setColour (dl::ink);
                g.setFont (juce::Font (juce::FontOptions().withHeight (12.0f)).boldened());
                g.drawText ("A", rScrXfRow.getX() - 1, rScrXfRow.getY(), 18, rScrXfRow.getHeight(), juce::Justification::centred, false);
                // "MIX" caption sits above the B button (the B button itself is drawn by the component)
                g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
                auto bb = scratchBBtn.getBounds();
                if (! bb.isEmpty()) g.drawText (dl::classicCase ("MIX"), bb.getX() - 6, bb.getY() - 10, bb.getWidth() + 12, 10, juce::Justification::centred, false);
            }
            // LFO / LINK / DEPTH / RECENTER captions (row order)
            g.setColour (dl::ink);
            g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
            auto lb = scratchLfoDiv.getBounds();
            if (! lb.isEmpty()) g.drawText (dl::classicCase ("LFO"), lb.getX() - 6, lb.getY() - 10, lb.getWidth() + 12, 10, juce::Justification::centred, false);
            if (scratchLinkSel) { auto kb = scratchLinkSel->getBounds();
                if (! kb.isEmpty()) g.drawText (dl::classicCase ("LINK"), kb.getX() - 8, kb.getY() - 12, kb.getWidth() + 16, 10, juce::Justification::centred, false); }
            auto db = scratchLfoDepth.getBounds();
            if (! db.isEmpty()) g.drawText (dl::classicCase ("DEPTH"), db.getX() - 10, db.getY() - 10, db.getWidth() + 20, 10, juce::Justification::centred, false);
            auto rb = scratchRecenter.getBounds();
            if (! rb.isEmpty()) g.drawText (dl::classicCase ("RECENTER"), rb.getX() - 14, rb.getY() - 10, rb.getWidth() + 28, 10, juce::Justification::centred, false);
        }
    };
    tapeSlot.addAndMakeVisible (tapeDisplay);
    tapeDisplay.onDragSpeed   = [this] (float s) { proc.uiTapeDragging.store (true); proc.uiTapeDragSpeed.store (s); };
    tapeDisplay.onDragRelease = [this] { proc.uiTapeDragging.store (false); };

    // ---- DJ SCRATCH deck (slides in over the TAPE slot) ----
    tapeSlot.addChildComponent (scratchDisplay);
    scratchDisplay.anglePhaseSource = [this] { return proc.uiScratchAngle.load(); };
    scratchDisplay.onScratch    = [this] (float pos)
    {
        proc.uiScratchGrabbed.store (true);  proc.uiScratchPos.store (pos);
        // also drive the host-mappable params (with gestures) so Ableton Configure learns the turntable by moving it
        if (auto* g = proc.apvts.getParameter ("scratch_grab"))
        { if (! scratchGrabGesture) { g->beginChangeGesture(); scratchGrabGesture = true; } g->setValueNotifyingHost (1.0f); }
        if (auto* j = proc.apvts.getParameter ("scratch_jog"))
        { if (! scratchJogGesture) { j->beginChangeGesture(); scratchJogGesture = true; }
          float frac = pos / juce::MathConstants<float>::twoPi; frac -= std::floor (frac); j->setValueNotifyingHost (frac); }
    };
    scratchDisplay.onScratchEnd = [this]
    {
        proc.uiScratchGrabbed.store (false); proc.uiScratchPos.store (0.0f);
        if (auto* g = proc.apvts.getParameter ("scratch_grab"))
        { g->setValueNotifyingHost (0.0f); if (scratchGrabGesture) { g->endChangeGesture(); scratchGrabGesture = false; } }
        if (auto* j = proc.apvts.getParameter ("scratch_jog"))
        { if (scratchJogGesture) { j->endChangeGesture(); scratchJogGesture = false; } }
    };
    // AUTO = momentary: HOLD it to run the automatic scratch while the main mix is muted (only the
    // scratch buffer is heard); release to return to the live mix. MANUAL has no button - grab the
    // record with the mouse to scratch the buffer for as long as you hold (see scratchDisplay.onScratch).
    // AUTO GATE (top) + AUTO SCRATCH (bottom): latching toggles - click on, click off, independent
    scratchAutoGateBtn.setClickingTogglesState (true);
    scratchAutoGateBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb266ff));
    scratchAutoGateBtn.setTooltip ("AUTO GATE: the crossfader chops the audio on the gate pattern.");
    scratchAutoGateBtn.onClick = [this] { proc.uiScratchAutoGate.store (scratchAutoGateBtn.getToggleState()); };
    tapeSlot.addChildComponent (scratchAutoGateBtn);
    scratchAutoScratchBtn.setClickingTogglesState (true);
    scratchAutoScratchBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb266ff));
    scratchAutoScratchBtn.getProperties().set ("strip", "auto");   // AUTO keycap
    scratchAutoScratchBtn.setTooltip ("AUTO: the record rocks back and forth on the LFO.");
    scratchAutoAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "scratch_auto_scratch", scratchAutoScratchBtn);
    tapeSlot.addChildComponent (scratchAutoScratchBtn);
    // SMPLR: latching toggle (persisted via param) - the deck plays the SAMPLE instrument's buffer
    scratchSmplrBtn.setClickingTogglesState (true);
    makeBacklit (scratchSmplrBtn, 0xff41d0c0);
    scratchSmplrBtn.getProperties().set ("strip2", "smpl");   // two-frame max-brightness art (classic shows the label)
    scratchSmplrBtn.setTooltip ("SMPLR: the vinyl plays the SAMPLE instrument's sample (one rotation = whole sample, loops at the end).");
    smplrAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "scratch_smplr", scratchSmplrBtn);
    tapeSlot.addChildComponent (scratchSmplrBtn);
    // 4 hot-cue buttons (different colours): jump SMPLR playback to marker N
    static const juce::uint32 kCueCol[4] = { 0xffe53935, 0xffffb300, 0xff43a047, 0xff1e88e5 };   // red / amber / green / blue
    static const char* kCueParam[4] = { "scratch_cue1", "scratch_cue2", "scratch_cue3", "scratch_cue4" };
    for (int i = 0; i < 4; ++i)
    {
        scratchCueBtn[i].setColour (juce::TextButton::buttonColourId, juce::Colour (kCueCol[i]));
        scratchCueBtn[i].setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        scratchCueBtn[i].getProperties().set ("cuecol", (int) kCueCol[i]);   // CLASSIC: colour the face
        scratchCueBtn[i].setTooltip ("Hot cue " + juce::String (i + 1) + ": play the sample from marker " + juce::String (i + 1) + ".");
        scratchCueBtn[i].onClick = [this, i] { proc.uiScratchCueReq.store (proc.apvts.getRawParameterValue (kCueParam[i])->load()); };
        scratchCueBtn[i].addMouseListener (this, false);   // right-click -> backwards-scratch sweep (handled in mouseDown)
        tapeSlot.addChildComponent (scratchCueBtn[i]);
    }
    scratchToggle.setClickingTogglesState (true);
    scratchToggle.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb266ff));
    makeBacklit (scratchToggle);                                   // keycap look (classic + fallback); label names the deck it switches TO
    scratchToggle.getProperties().set ("strip2", "vinyl_tape_switch");   // MODERN art: OFF=white VINYL, ON=red TAPE
    scratchToggle.setButtonText (showScratch ? "TAPE" : "VINYL");  // in TAPE -> button says VINYL; in VINYL -> says TAPE (classic text)
    scratchToggle.setTooltip ("Slide between the TAPE delay and the VINYL deck");
    scratchToggle.onClick = [this]
    {
        showScratch = scratchToggle.getToggleState();
        scratchToggle.setButtonText (showScratch ? "TAPE" : "VINYL");
        if (showScratch)   // deck popping back out -> reset the crossfader to the default (left / open)
            scratchXfader.setValue (0.0, juce::sendNotificationSync);   // updates the param + atomics via onValueChange
    };
    scratchToggle.setToggleState (showScratch, juce::dontSendNotification);   // keep the keycap lit state in step with the deck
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
    // bind the crossfader to a real parameter so the host (Ableton Configure / MIDI map) can control it
    scratchXfadeAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, "scratch_xfade", scratchXfader);
    tapeSlot.addChildComponent (scratchXfader);
    // B / MIX switch: lights when on, blends the record (A) against the rest of the mix (B). AUTO scratch only.
    scratchBBtn.setClickingTogglesState (true);
    scratchBBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb266ff));
    scratchBAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "scratch_bmix", scratchBBtn);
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
        // repaint the roll on a PAGE click - while the transport is stopped the timer doesn't
        // repaint the grid each frame, so without this the view wouldn't switch pages until play.
        pageSel->onChange = [this] (int) { repaintDesign (rRollGrid); };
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
        // SYNC switch (LED) beside the delay TIME encoder: S = tempo-synced divisions, HZ = free rate
        delaySyncSel = std::make_unique<LedSelector> (*sp, juce::StringArray { "HZ", "S" });
        addAndMakeVisible (*delaySyncSel);
    }

    // (MELODY 2's old SH/TB engine switch is gone - it now uses the POLY/MONO/TRANSISTOR dropdown
    //  on the raised tab, exactly like the other three parts.)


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

    // SYNTH GROUP SOLO -> the matching mixer channel solo, mirroring the drum cascade above. Without
    // this, soloing a synth group couldn't "join" a solo that the drum cascade had already started on
    // the mixer, so you heard only the drums. Now soloing drums + chords leaves BOTH audible.
    {
        static const std::pair<const char*, const char*> grpToMix[5] = {
            { "chords_solo",   "mixer_chords_solo"   }, { "bass_solo",   "mixer_bass_solo"   },
            { "melody_solo",   "mixer_melody_solo"   }, { "melody_2_solo", "mixer_melody_2_solo" },
            { "sample_solo",   "mixer_sample_solo"   } };
        for (auto& gm : grpToMix)
            if (auto* sp = proc.apvts.getParameter (gm.first))
            {
                const char* mixId = gm.second;
                grpSoloLinks.push_back (std::make_unique<juce::ParameterAttachment> (*sp,
                    [this, mixId] (float v) { if (auto* p = proc.apvts.getParameter (mixId)) p->setValueNotifyingHost (v > 0.5f ? 1.0f : 0.0f); },
                    nullptr));
            }
    }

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
            // signed transpose: C at centre (0), up to +/- one octave. Note name + octave marker.
            c->slider.textFromValueFunction = [] (double v) -> juce::String {
                static const char* note[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
                const int t  = juce::jlimit (-12, 12, (int) std::round (v));
                const int pc = ((t % 12) + 12) % 12;
                const int oc = (int) std::floor (t / 12.0);
                juce::String s = note[pc];
                if (oc > 0) s += " +" + juce::String (oc);
                else if (oc < 0) s += " " + juce::String (oc);
                return s;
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
    // SHIFT (< >) buttons removed: selected notes are now nudged with the computer arrow keys
    // (see keyPressed -> moveSelectedNotes). shiftL/shiftR are left unparented (not shown).

    // SMP-page MUTE / SOLO: control the mixer's SMP (break) channel, so a change here
    // shows on the mixer and vice-versa. Shown only on the SMP page (see resized()).
    smpMuteBtn.setClickingTogglesState (true); smpMuteBtn.setColour (juce::TextButton::buttonOnColourId, dl::orange); makeBacklit (smpMuteBtn, 0xffff9a3a); smpMuteBtn.getProperties().set ("strip", "mute"); addChildComponent (smpMuteBtn);
    smpSoloBtn.setClickingTogglesState (true); smpSoloBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3f8cff)); makeBacklit (smpSoloBtn, 0xff4aa3ff); smpSoloBtn.getProperties().set ("strip", "solo"); addChildComponent (smpSoloBtn);  // SOLO = blue (sprite)
    // PIANO-ROLL M/S: ONE M + ONE S that act on ALL synths together.
    //   M  = mute every synth (left-click FULL/red, right-click DRY/purple = sends+FX only)
    //   S  = solo every synth (solo bus: only soloed channels play, so synth-solo + drum-solo = both)
    for (auto* b : { &rollMuteBtn, &rollSoloBtn }) { b->setClickingTogglesState (true); makeBacklit (*b); }
    rollMuteBtn.setClickingTogglesState (false);   // M is driven entirely by mouseDown so a DRY (right-click) mute latches
    rollMuteBtn.getProperties().set ("strip", "mute"); rollMuteBtn.setColour (juce::TextButton::buttonOnColourId, dl::orange);
    rollSoloBtn.getProperties().set ("strip", "solo"); rollSoloBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3f8cff));
    rollSoloBtn.onClick = [this] { setAllSynthSolo (rollSoloBtn.getToggleState()); };
    rollMuteBtn.addMouseListener (this, false);
    addChildComponent (rollMuteBtn); addChildComponent (rollSoloBtn);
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
    rollLenCap.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());   // match the other roll captions
    rollLenCap.setColour (juce::Label::textColourId, dl::inkDim);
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
    genOnce.getProperties().set ("strip", "gen1");       // pre-rendered "1" (play once)
    genLoopInf.getProperties().set ("strip", "geninf");  // pre-rendered infinity (loop)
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
    timeStraight.getProperties().set ("strip", "straight");   // pre-rendered note glyphs
    timeTriplet .getProperties().set ("strip", "triplet");
    timeHalf    .getProperties().set ("strip", "half");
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
    mkSel ("drums_roll_div", { "16", "16T", "32" });   // ROLL subdivision selector (under the ROLL button)
    // Values keep their octaves (0=-1, 1=0 default, 2=+1); value 3 is the NEW extra-low "0" (-2 oct).
    // Custom display order puts them 8/4/2/0 top-to-bottom without renumbering the existing values,
    // so patches saved earlier are unchanged and generation stays at the same octave.
    mkSel ("chords_range",        { "2", "4", "8", "0" });
    if (auto& s = synthSel["chords_range"]) s->setOrder ({ 2, 1, 0, 3 });   // value->row: 8 top, 4, 2, 0 bottom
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
        if (v < 7) presetCurName[v] = proc.uiPresetName[v];   // pick up names from a state loaded before the editor opened
        if (v >= 0 && v <= 3) presetNamePerSynth[v][proc.partSynthType (v)] = presetCurName[v];   // seed per-synth memory
        b.setButtonText (presetCurName[v]);
        b.setColour (juce::TextButton::buttonColourId, dl::blue.withAlpha (0.30f));
        b.setColour (juce::TextButton::textColourOffId, dl::ink.brighter (0.4f));
        b.onClick = [this, v] { showPresetMenu (v); };
        makeBacklit (b);
        b.getProperties().set ("dropdown", true);   // draw a down-arrow so it reads as a dropdown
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

    // --- Per-part CROSS-engine selectors: the same LED selectors, replicated under each new
    //     (part,type) namespace, so the panel can show full controls for any part+engine. ---
    auto mkPolySel = [&] (juce::String pf) {
        mkSel ((pf + "range").toRawUTF8(),        { "2", "4", "8", "0" });
        if (auto& s = synthSel[pf + "range"]) s->setOrder ({ 2, 1, 0, 3 });
        mkSel ((pf + "pwm_mode").toRawUTF8(),     { "L", "M", "E" });
        mkSel ((pf + "env_polarity").toRawUTF8(), { "+", "-" });
        mkSel ((pf + "vca_mode").toRawUTF8(),     { "ENV", "GATE" });
        mkSel ((pf + "chorus").toRawUTF8(),       { "OFF", "1", "2" }); if (auto& s = synthSel[pf + "chorus"]) s->setHideFirst (true);
        mkSel ((pf + "lfo_wave").toRawUTF8(),     { "TRI", "SQR", "RND", "NOI" });
        mkSel ((pf + "lfo_sync").toRawUTF8(),     { "HZ", "SYNC" });
        mkSel ((pf + "lfo_trig").toRawUTF8(),     { "FREE", "RET" }); };
    auto mkMonoSel = [&] (juce::String pf) {
        mkSel ((pf + "range").toRawUTF8(),    { "16", "8", "4", "2" }, true);
        mkSel ((pf + "lfo_wave").toRawUTF8(), { "TRI", "SQR", "S&H", "NOI" });
        mkSel ((pf + "lfo_sync").toRawUTF8(), { "HZ", "SYNC" });
        mkSel ((pf + "lfo_clock").toRawUTF8(),{ "FREE", "RET" });
        mkSel ((pf + "pwmsrc").toRawUTF8(),   { "MAN", "LFO", "ENV" });
        mkSel ((pf + "suboct").toRawUTF8(),   { "-1", "-2", "2P" });
        mkSel ((pf + "env_trig").toRawUTF8(), { "GATE + TRIG", "GATE", "LFO" });
        mkSel ((pf + "vca").toRawUTF8(),      { "ENV", "GATE" }); };
    auto mkTrSel = [&] (juce::String pf) {
        mkSel ((pf + "wave").toRawUTF8(),       { "SAW", "SQUARE" });
        mkSel ((pf + "sustain").toRawUTF8(),    { "OFF", "ON" }); if (auto& s = synthSel[pf + "sustain"]) s->setHideFirst (true);
        mkSel ((pf + "rr").toRawUTF8(),         { "OFF", "ON" }); if (auto& s = synthSel[pf + "rr"]) s->setHideFirst (true);
        mkSel ((pf + "mod").toRawUTF8(),        { "OFF", "" });   if (auto& s = synthSel[pf + "mod"]) s->setHideFirst (true);
        mkSel ((pf + "osc").toRawUTF8(),        { "OFF", "" });   if (auto& s = synthSel[pf + "osc"]) s->setHideFirst (true);
        mkSel ((pf + "lfo1_sandh").toRawUTF8(), { "SINE", "S&H" });
        mkSel ((pf + "oct_jump").toRawUTF8(),   { "OFF", "1", "2" }); if (auto& s = synthSel[pf + "oct_jump"]) s->setHideFirst (true); };
    mkMonoSel ("chords_mono_"); mkTrSel   ("chords_tr_");
    mkPolySel ("bass_poly_");   mkMonoSel ("bass_mono_");
    mkPolySel ("melody_poly_"); mkTrSel   ("melody_tr_");
    mkPolySel ("melody_2_poly_");   // Melody 2 as POLY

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
        static const char* ks[5] = { "kit_ds", "kit_9", "kit_8", "kit_7", "custom" };
        for (int i = 0; i < 5; ++i)
        {
            auto* b = new juce::TextButton (kn[i]);
            if (i < 4) b->onClick = [this, kp, i] { customKit = false; customKitEdit = false; proc.uiCustomKit.store (false); kp->setValueNotifyingHost ((float) i / 3.0f); updateKitButtons(); resized(); repaint(); };
            else       b->onClick = [this]        { customKit = true;  customKitEdit = false; proc.uiCustomKit.store (true);  updateKitButtons(); resized(); repaint(); };   // show the grid with the purple custom layer; EDIT opens the drop-in screen
            makeBacklit (*b);
            b->getProperties().set ("strip", ks[i]);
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
    kitEditBtn->getProperties().set ("strip", "pencil");   // new Matched-Selector pencil (EDIT) art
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
                        : i == 6 ? juce::Colour (0xffb5301f)       // STOP lit = red
                                 : dl::orange);                    // everything else lit = orange
            makeBacklit (*b, i == 5 ? 0xff6ad16a : i == 6 ? 0xffff5436 : kBacklitWhite);   // PLAY green, STOP red
            static const char* tstrip[8] = { "tape_1bar", "tape_1_2", "tape_1_4", "tape_1_8", "tape_1_16",
                                             "t_play", "t_stop", "t_reverse" };
            b->getProperties().set ("strip", tstrip[i]);   // pre-rendered cassette keys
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
                                        tapeBtns[6]->setToggleState (false, juce::dontSendNotification); };
        // STOP = latch: click engages the motor brake and stays lit; click again (or PLAY) releases
        tapeBtns[6]->onClick = [this] { proc.uiTapeStopped.store (tapeBtns[6]->getToggleState()); };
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
    // host-mapping-only params: they mirror existing widgets or are read directly, so they must NOT
    // get an auto-generated on-screen control (that produced duplicate buttons in the TAPE/vinyl panels)
    static const std::set<juce::String> kNoUiParams = {
        "tape_stop", "tape_reverse", "tape_stut_16", "tape_stut_8", "tape_stut_4", "tape_stut_2", "tape_stut_bar",
        "scratch_grab", "scratch_jog", "scratch_auto_scratch", "scratch_bmix", "scratch_xfade",
        "scratch_cue1_hit", "scratch_cue2_hit", "scratch_cue3_hit", "scratch_cue4_hit"
    };
    for (int i = 0; i < dlp::NUM_PARAMS; ++i)
    {
        const auto& d = dlp::PARAMS[i];
        if (kNoUiParams.count (juce::String (d.id))) continue;   // no generic control for host-only params
        auto* c = new Ctl();
        c->def = i;
        c->isButton = (d.kind == dlp::Button);

        if (c->isButton)
        {
            c->button.setButtonText (d.label);
            c->button.setClickingTogglesState (true);
            c->button.setColour (juce::TextButton::buttonColourId, dl::blue);
            const bool isSolo = juce::String (d.id).contains ("solo");
            c->button.setColour (juce::TextButton::buttonOnColourId, isSolo ? juce::Colour (0xff3f8cff) : dl::orange);  // SOLO = blue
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
    const bool hideLabel = (label != nullptr && label[0] == '\0');   // "" -> no caption (reserve no height)
    const juce::String ltxt = hideLabel ? juce::String() : (label ? juce::String (label) : c.label.getText());
    // forcedLabH lets a whole row share one caption height so the encoders line up
    const float sc = capScale * (dl::skin == dl::Classic ? 1.5f : 1.0f);   // CLASSIC: 50% larger captions
    const int labH = hideLabel ? 0 : (int) std::round ((forcedLabH > 0 ? (float) forcedLabH
                        : (ltxt.containsChar ('\n') ? 20.0f : 11.0f)) * sc);
    const int availH = cell.getHeight() - boxH - labH;
    const int sz = juce::jmax (12, juce::jmin (juce::jmin (cell.getWidth(), availH), maxSz));
    c.showLabel = ! hideLabel;
    // caption pinned to the top of the cell (so a row's labels all align), body hugging below
    c.label.setBounds (cell.getX(), cell.getY(), cell.getWidth(), labH);
    c.label.setFont (juce::Font (juce::FontOptions().withHeight (9.0f * sc)));
    c.label.setColour (juce::Label::textColourId, dl::ink);   // refresh on skin switch (cached at build time otherwise)
    c.label.setJustificationType (juce::Justification::centred);
    if (label && ! hideLabel) c.label.setText (label, juce::dontSendNotification);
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
    // SIDECHAIN HOLD + RELEASE + DEPTH (and CHORDS AUTOPAN) read as whole numbers 0..10
    if (juce::String (dlp::PARAMS[c.def].id) == "sidechain_hold"
        || juce::String (dlp::PARAMS[c.def].id) == "sidechain_release"
        || juce::String (dlp::PARAMS[c.def].id) == "sidechain_depth"
        || juce::String (dlp::PARAMS[c.def].id) == "chords_autopan")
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
          const int t = juce::jlimit (-12, 12, (int) std::round (v));   // signed transpose, C centred
          const int pc = ((t % 12) + 12) % 12;
          const int oc = (int) std::floor (t / 12.0);
          juce::String s = n[pc];
          if (oc > 0) s += " +" + juce::String (oc);
          else if (oc < 0) s += " " + juce::String (oc);
          return s; };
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
    // POLY (Juno) LFO RATE: clock division when SYNC is on, otherwise Hz. The Hz readout MUST match the
    // engine's mapping (0.1 + v^2*9, i.e. 0.1..9.1 Hz) and show decimals below 1 Hz - the old readout used
    // a different curve AND rounded to whole Hz, so it printed "0 Hz" across the lower half of the knob.
    {
        const juce::String rid = dlp::PARAMS[c.def].id;
        if (rid == "chords_lfo_rate" || rid == "bass_poly_lfo_rate"
            || rid == "melody_poly_lfo_rate" || rid == "melody_2_poly_lfo_rate")
        {
            const juce::String syncId = rid.replace ("_lfo_rate", "_lfo_sync");
            c.slider.textFromValueFunction = [this, syncId] (double v) -> juce::String
            {
                if (proc.getParam (syncId.toRawUTF8()) > 0.5f)
                { static const char* d[6] = { "1/16","1/8","1/8.","1/4","1/2","1 bar" };
                  return d[juce::jlimit (0, 5, (int) std::round (v * 5.0))]; }
                const float hz = 0.1f + (float) v * (float) v * 9.0f;     // exactly the engine's LFO rate
                return juce::String (hz, hz < 1.0f ? 2 : 1) + " Hz";
            };
            c.slider.updateText();
        }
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
    // --- per-part selectable synth helpers ---
    auto selTypeFor = [this] (int part) {
        const char* id = part == 0 ? "chords_synth" : part == 1 ? "bass_synth" : "melody_synth";
        return juce::jlimit (0, 2, (int) std::round (proc.getParam (id))); };
    // cross (part,type) namespace -> part + type; true if id is a cross namespace
    auto crossNs = [] (const juce::String& id, int& part, int& ty) {
        if (id.startsWith ("chords_mono_")) { part = 0; ty = 1; return true; }
        if (id.startsWith ("chords_tr_"))   { part = 0; ty = 2; return true; }
        if (id.startsWith ("bass_poly_"))   { part = 1; ty = 0; return true; }
        if (id.startsWith ("bass_mono_"))   { part = 1; ty = 1; return true; }
        if (id.startsWith ("melody_poly_")) { part = 2; ty = 0; return true; }
        if (id.startsWith ("melody_tr_"))   { part = 2; ty = 2; return true; }
        return false; };
    // native prefix -> part + that part's NATIVE engine type
    auto nativeNs = [] (const juce::String& id, int& part, int& nativeTy) {
        if (id.startsWith ("chords_")) { part = 0; nativeTy = 0; return true; }
        if (id.startsWith ("bass_"))   { part = 1; nativeTy = 2; return true; }
        if (id.startsWith ("melody_") && ! id.startsWith ("melody_2_")) { part = 2; nativeTy = 1; return true; }
        return false; };
    // Part-level + note-generation controls stay visible on a part whatever engine is selected
    // (the cross panels place these); every other native-prefix control is an ENGINE control and
    // hides when the part is on a non-native engine (otherwise it would linger at a stale spot).
    static const std::set<juce::String> kPartKeep = {
        "chords_mute","chords_solo","chords_vca_level","chords_preset","chords_preset_store","chords_steps",
        "chords_synth","chords_arp","chords_auto_chord","chords_arp_pattern",
        "bass_mute","bass_solo","bass_volume","bass_preset","bass_preset_store","bass_steps","bass_synth",
        "melody_mute","melody_solo","melody_level","melody_preset","melody_preset_store","melody_steps","melody_synth" };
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
        // MELODY 2 follows its POLY/MONO/TRANSISTOR dropdown: melody_2_poly_* = POLY, melody_2_tb_* =
        // TRANSISTOR, the rest of melody_2_* = MONO (SH). Show only the selected engine's controls.
        if (activeVoice == 3 && cid.startsWith ("melody_2_") && ! cid.endsWith ("_steps")
            && cid != "melody_2_mute" && cid != "melody_2_solo"
            && cid != "melody_2_engine" && cid != "melody_2_voice" && cid != "melody_2_synth")
        {
            const int m2s = juce::jlimit (0, 2, (int) std::round (proc.getParam ("melody_2_synth")));
            const int ns  = cid.startsWith ("melody_2_poly_") ? 0 : cid.startsWith ("melody_2_tb_") ? 2 : 1;
            vis = vis && (ns == m2s);
            if (vis && cid.startsWith ("melody_2_poly_") && synthSel.find (cid) != synthSel.end()) vis = false;   // drawn as a selector
        }
        // --- per-part selectable synth gating ---
        { int cpart, cty;
          if (crossNs (cid, cpart, cty))
          {
              vis = (activeVoice == cpart && selTypeFor (cpart) == cty);
              if (vis && synthSel.find (cid) != synthSel.end()) vis = false;   // drawn as a selector, not a rotary
          }
          else { int np, nty;
              if (nativeNs (cid, np, nty) && activeVoice == np && selTypeFor (np) != nty
                  && ! kPartKeep.count (cid))
                  vis = false;   // this part is on a non-native engine -> hide its native engine control
          } }
        c->slider.setVisible (vis && ! c->isButton);
        c->label .setVisible (vis && ! c->isButton && c->showLabel);
        c->button.setVisible (vis && c->isButton);
    }
    if (euclidSel) euclidSel->setVisible (activeDrum < 8);   // NORMAL/EUC belongs to the drum pages, not SMP
    const int m2s = juce::jlimit (0, 2, (int) std::round (proc.getParam ("melody_2_synth")));   // Melody 2 engine
    for (auto& kv : synthSel)
        if (kv.second)
        {
            const bool m2    = kv.first.startsWith ("melody_2_");
            int cpart, cty, np, nty; bool show;
            if (crossNs (kv.first, cpart, cty))
                show = (activeVoice == cpart && selTypeFor (cpart) == cty);          // cross selectors
            else if (nativeNs (kv.first, np, nty) && ! m2)
                show = (activeVoice == np && selTypeFor (np) == nty);                // native selectors: only on native engine
            else if (m2)   // Melody 2: poly_ = POLY(0), tb_ = TRANSISTOR(2), else MONO(1)
                show = (activeVoice == 3
                        && m2s == (kv.first.startsWith ("melody_2_poly_") ? 0 : kv.first.startsWith ("melody_2_tb_") ? 2 : 1));
            else
                show = (activeVoice == kSampleVoice && kv.first.startsWith ("sample_"))
                    || (activeVoice == kSampleVoice && kv.first == "roll_sample_view")
                    || (activeDrum != 8 && kv.first == "drums_roll_div")             // ROLL subdivision: drum pages only
                    || (activeDrum == 8 && kv.first.startsWith ("break_"));
            kv.second->setVisible (show);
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
    // a whole-device state load restores the preset NAMES too -> show what each voice is actually playing
    for (int v = 0; v < 7; ++v)
    {
        presetCurName[v] = proc.uiPresetName[v];
        presetNameBtn[v].setButtonText (presetCurName[v]);
        // Re-seed the per-synth-type name memory for the roll voices. Without this, switching to a track's
        // tab runs refreshSynthPresetName(), which would read the STALE memory (e.g. "Init") and overwrite
        // the just-loaded name - so names appeared to load on some tracks but vanish as soon as you click them.
        if (v >= 0 && v <= 3) presetNamePerSynth[v][proc.partSynthType (v)] = presetCurName[v];
    }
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
        rSongPatTop = {};                         // PATTERN 1-16 selector removed (unused function)
        if (auto* sp = findCtl ("song_pattern")) { sp->showLabel = false; sp->slider.setVisible (false); }
        // whole-device STATE name button (TAL-style: Save/Load/Show Folder + browse .digistate)
        rSongStateCap = { sx, sy - 11, 150, 10 };
        presetNameBtn[kStatePreset].setBounds (sx, sy, 150, 26);
        // Piano-roll transport, right of the SAVE STATE dropdown (33% larger than before)
        { const int tbX = sx + 150 + 14, tbw = 58, th = 34, ty = sy - 4, tgap = 8;
          runButton.setBounds (tbX, ty, tbw, th);                                   // PLAY
          if (auto* rc = findCtl ("record"))
          { rc->button.setBounds (tbX + tbw + tgap, ty, tbw, th);
            rc->button.getProperties().set ("strip", "tl_record"); } }              // REC
        // MODERN / CLASSIC skin button over by DIGIPHEX ELECTRONICS (left edge of that header block)
        skinBtn.setBounds (kDesignW - 34 - 320 + 6, sy - 2, 76, 28);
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
    auto layChordsJuno = [this] (juce::Rectangle<int> band, juce::String pf, juce::String partPfx, int pv)
    {
        auto E = [pf]      (const char* s) { return pf + s; };
        auto P = [partPfx] (const char* s) { return partPfx + s; };
        const juce::String levelId = (pv == 0 ? "chords_vca_level" : pv == 1 ? "bass_volume" : pv == 2 ? "melody_level" : "melody_2_level");
        synthCaps.clear();
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title, 0, (title && title[0] == 0) ? 7 : 0 });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const juce::String& id, juce::Rectangle<int> cell, const char* lov) {
            int ip = -1; for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { ip = i; break; }
            if (ip < 0) return; placeKnob (*ctls[ip], cell, 36, 48, lov); };
        auto putSel = [this] (const juce::String& id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? (dl::skin == dl::Classic ? 17 : 11) : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;    // centre the button+LED block in the cell
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            auto body = juce::Rectangle<int> (bx, cell.getY() + labH + 1, cwid,
                                              juce::jmin (cell.getHeight() - labH - 1, juce::jmax (selH, 26)));
            it->second->setBounds (body); };
        auto twoRows = [] (juce::Rectangle<int> bd, int& topH) {
            topH = bd.getHeight() / 2; };
        auto putBtnLocal = [this] (const juce::String& id, juce::Rectangle<int> r, const char* lov, const char* strip = nullptr) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r);
                        if (strip) c.button.getProperties().set ("strip", strip); } return; } };
        juce::ComboBox& pbx = (pv == 0 ? chordsPresetBox : pv == 1 ? bassPresetBox : melodyPresetBox);

        // widths tuned to fill the ~1046px band
        // HEADER: MUTE / SOLO / PRESET dropdown + SAVE / VOICES
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          { const int msz = juce::jmin (rowM.getHeight(), 24);
            auto msp = rowM.withSizeKeepingCentre (msz * 2 + 4, msz);   // tight centred M+S pair
            putBtnLocal (P ("mute"), msp.removeFromLeft (msz), "MUTE", "mute");
            msp.removeFromLeft (4);
            putBtnLocal (P ("solo"), msp.removeFromLeft (msz), "SOLO", "solo"); }
          bd.removeFromTop (4);
          bd.removeFromTop (11);   // (preset dropdown already shows the name)
          { auto pr = bd.removeFromTop (22).reduced (2, 0); pbx.setBounds (pr);
            presetNameBtn[pv].setBounds (pr); }
          bd.removeFromTop (4);
          { const int kh = juce::jmin (bd.getHeight() / 2, 56);
            knob (E ("voices_ui"), bd.removeFromTop (kh), "VOICES");
            bd.removeFromTop (2);
            knob (E ("autopan"),   bd.removeFromTop (kh), "AUTOPAN"); } }
        // PORTAMENTO: amount (turning it up turns it on) + glide time
        { auto bd = panel ("PORTA", 88);
          knob (E ("portamento"), bd.removeFromTop (bd.getHeight() / 2), "PORTA");
          knob (E ("porta_time"), bd, "TIME"); }
        // LFO (SH-101): RATE / DELAY knobs + WAVE (4-LED) / SYNC (HZ·SYNC) / TRIG (FREE·RET) selectors
        { auto bd = panel ("LFO", 166);
          auto left = bd.removeFromLeft (56);
          { int h = left.getHeight() / 2;
            knob (E ("lfo_rate"),  left.removeFromTop (h), "RATE");
            knob (E ("lfo_delay"), left, "DELAY"); }
          auto top2 = bd.removeFromTop (bd.getHeight() / 2);
          putSel (E ("lfo_wave"), top2, "WAVE");
          putSel (E ("lfo_sync"), bd.removeFromTop (bd.getHeight() / 2), "SYNC");
          putSel (E ("lfo_trig"), bd, "TRIG"); }
        // DCO: RANGE sel, DCO LFO, PWM, PWM MODE / PULSE, SAW, SUB, NOISE
        { auto bd = panel ("DCO", 208); int h; twoRows (bd, h);
          auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int selW = 50, kW = (r1.getWidth() - 2 * selW) / 2;
          putSel (E ("range"),    { r1.getX(),                 r1.getY(), selW, r1.getHeight() }, "RANGE");
          knob   (E ("dco_lfo"),  { r1.getX() + selW,          r1.getY(), kW,   r1.getHeight() }, "LFO");
          knob   (E ("pwm"),      { r1.getX() + selW + kW,     r1.getY(), kW,   r1.getHeight() }, "PWM");
          putSel (E ("pwm_mode"), { r1.getRight() - selW,      r1.getY(), selW, r1.getHeight() }, "PWM MOD");
          const int cw = r2.getWidth() / 4;
          knob   (E ("pulse"),    { r2.getX(),          r2.getY(), cw, r2.getHeight() }, "PULSE");
          knob   (E ("saw"),      { r2.getX() + cw,     r2.getY(), cw, r2.getHeight() }, "SAW");
          knob   (E ("sub"),      { r2.getX() + 2 * cw, r2.getY(), cw, r2.getHeight() }, "SUB");
          knob   (E ("noise"),    { r2.getX() + 3 * cw, r2.getY(), cw, r2.getHeight() }, "NOISE"); }
        // HPF: smooth cutoff + resonance
        { auto bd = panel ("HPF", 92); int h; twoRows (bd, h);
          knob (E ("hpf"),     bd.removeFromTop (h), "FREQ");
          knob (E ("hpf_res"), bd, "RES"); }
        // VCF: FREQ / RES / KYBD + ENV / LFO / ENV POL
        { auto bd = panel ("VCF", 172); int h; twoRows (bd, h);
          auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          knob   (E ("vcf_freq"),     { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "FREQ");
          knob   (E ("vcf_res"),      { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "RES");
          knob   (E ("vcf_kybd"),     { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "KYBD");
          knob   (E ("vcf_env"),      { r2.getX(),          r2.getY(), cw, r2.getHeight() }, "ENV");
          putSel (E ("env_polarity"), { r2.getX() + cw,     r2.getY(), cw, r2.getHeight() }, "POL");
          knob   (E ("vcf_lfo"),      { r2.getX() + 2 * cw, r2.getY(), cw, r2.getHeight() }, "LFO"); }
        // VCA: MODE selector + LEVEL (VCA level is the voice volume; no separate VOLUME)
        { auto bd = panel ("VCA", 92);
          putSel (E ("vca_mode"), bd.removeFromTop (bd.getHeight() / 2), "MODE");
          knob   (levelId, bd, "LEVEL"); }
        // ENV: A D S R on top, ANALOG in the bottom half (aligned with the VCA LEVEL row, same knob size)
        { auto bd = panel ("ENV", 122);
          const int cw = bd.getWidth() / 4;
          auto top = bd.removeFromTop (bd.getHeight() / 2);
          knob (E ("attack"),  { top.getX(),          top.getY(), cw, top.getHeight() }, "A");
          knob (E ("decay"),   { top.getX() + cw,     top.getY(), cw, top.getHeight() }, "D");
          knob (E ("sustain"), { top.getX() + 2 * cw, top.getY(), cw, top.getHeight() }, "S");
          knob (E ("release"), { top.getX() + 3 * cw, top.getY(), cw, top.getHeight() }, "R");
          knob (E ("analog"),  bd, "ANALOG"); }
        // CHORUS
        { auto bd = panel ("CHORUS", 56);
          putSel (E ("chorus"), bd.withSizeKeepingCentre (bd.getWidth(), juce::jmin (bd.getHeight(), 60)), ""); }
    };

    // BASS laid out as a TB-303: HEADER / OSC / VCF / HPF / ENV / PATTERN / MOD / AMP
    auto layBassTB303 = [this] (juce::Rectangle<int> band, juce::String pf, juce::String partPfx, int pv)
    {
        auto E = [pf]      (const char* s) { return pf + s; };
        auto P = [partPfx] (const char* s) { return partPfx + s; };
        const juce::String levelId = (pv == 0 ? "chords_vca_level" : pv == 1 ? "bass_volume" : pv == 2 ? "melody_level" : "melody_2_level");
        synthCaps.clear();
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title, 0, (title && title[0] == 0) ? 7 : 0 });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const juce::String& id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 48, lov); return; } };
        auto putSel = [this] (const juce::String& id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? (dl::skin == dl::Classic ? 17 : 11) : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;    // centre the button+LED block in the cell
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            auto body = juce::Rectangle<int> (bx, cell.getY() + labH + 1, cwid,
                                              juce::jmin (cell.getHeight() - labH - 1, juce::jmax (selH, 26)));
            it->second->setBounds (body); };
        auto putBtnLocal = [this] (const juce::String& id, juce::Rectangle<int> r, const char* lov, const char* strip = nullptr) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r);
                        if (strip) c.button.getProperties().set ("strip", strip); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };
        juce::ComboBox& pbx = (pv == 0 ? chordsPresetBox : pv == 1 ? bassPresetBox : melodyPresetBox);

        // HEADER: MUTE / SOLO / PRESET dropdown + SAVE
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          { const int msz = juce::jmin (rowM.getHeight(), 24);
            auto msp = rowM.withSizeKeepingCentre (msz * 2 + 4, msz);   // tight centred M+S pair
            putBtnLocal (P ("mute"), msp.removeFromLeft (msz), "MUTE", "mute");
            msp.removeFromLeft (4);
            putBtnLocal (P ("solo"), msp.removeFromLeft (msz), "SOLO", "solo"); }
          bd.removeFromTop (6);
          bd.removeFromTop (11);   // (preset dropdown already shows the name)
          { auto pr = bd.removeFromTop (22).reduced (2, 0); pbx.setBounds (pr);
            presetNameBtn[pv].setBounds (pr); }
          bd.removeFromTop (juce::jmax (14, (bd.getHeight() - 60) / 2));   // centre the dial, clear of the dropdown
          knob (E ("analog"), bd.removeFromTop (60).withSizeKeepingCentre (54, 60), "ANALOG"); }
        // OSC: WAVE (SAW/SQUARE) + OSC2 PITCH + OCT JUMP/SUSTAIN/RR pattern controls
        { auto bd = panel ("OSC", 330);
          // left column: WAVE (upper left); OSC2 on/off + OSC2 PITCH (lower left)
          auto leftCol = bd.removeFromLeft (112);
          { int lh = half (leftCol);
            putSel (E ("wave"), leftCol.removeFromTop (lh), "WAVE");
            auto sw = leftCol.removeFromLeft (46);          // OSC2 on/off button + LED (left)
            putSel (E ("osc"), sw, "OSC 2");
            knob   (E ("osc2_pitch"), leftCol, "PITCH"); } // encoder moved right, just enough room
          // right area: OCT JUMP + EVERY + PAN on top; SUSTAIN + EVERY + RR below
          int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          putSel (E ("oct_jump"),       { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "OCT JUMP");
          knob   (E ("oct_jump_every"), { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "EVERY");
          knob   (E ("pano"),           { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "PAN");
          putSel (E ("sustain"),        { r2.getX(),          r2.getY(), cw, r2.getHeight() }, "SUSTAIN");
          knob   (E ("sustain_every"),  { r2.getX() + cw,     r2.getY(), cw, r2.getHeight() }, "EVERY");
          putSel (E ("rr"),             { r2.getX() + 2 * cw, r2.getY(), cw, r2.getHeight() }, "RR"); }
        // VCF: aligned 3-col grid — CUTOFF + MOD on top; RESO / ENV MOD / DRIVE below
        { auto bd = panel ("VCF", 170); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          knob   (E ("cutoff"), { r1.getX(),      r1.getY(), cw, r1.getHeight() }, "CUTOFF");
          putSel (E ("mod"),    { r1.getX() + cw, r1.getY(), cw, r1.getHeight() }, "MOD");
          knob   (E ("reso"),    { r2.getX(),           r2.getY(), cw, r2.getHeight() }, "RESO");
          knob   (E ("env_mod"), { r2.getX() + cw,      r2.getY(), cw, r2.getHeight() }, "ENV MOD");
          knob   (E ("drive"),   { r2.getX() + 2 * cw,  r2.getY(), cw, r2.getHeight() }, "DRIVE"); }
        // HPF: HPF / HP RES / HP LFO / HP DEPTH (2x2) - native BASS only (the DJ HP is part of the
        // TB bass voice; on a cross part these ids don't exist, so the sub-panel is simply empty)
        { auto bd = panel ("HPF", 170); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 2;
          knob (E ("hpf"),      { r1.getX(),      r1.getY(), cw, r1.getHeight() }, "FREQ");
          knob (E ("hp_res"),   { r1.getX() + cw, r1.getY(), cw, r1.getHeight() }, "RES");
          knob (E ("hp_lfo"),   { r2.getX(),      r2.getY(), cw, r2.getHeight() }, "LFO");
          knob (E ("hp_depth"), { r2.getX() + cw, r2.getY(), cw, r2.getHeight() }, "DEPTH"); }
        // ENV: DECAY / ACCENT / SLIDE stacked in a column
        { auto bd = panel ("ENV", 90); const int rh = bd.getHeight() / 3;
          knob (E ("decay"),  { bd.getX(), bd.getY(),            bd.getWidth(), rh }, "DECAY");
          knob (E ("accent"), { bd.getX(), bd.getY() + rh,       bd.getWidth(), rh }, "ACCENT");
          knob (E ("slide"),  { bd.getX(), bd.getY() + 2 * rh,   bd.getWidth(), rh }, "SLIDE"); }
        // MOD: FILTER on top (RATE / AMT / SINE·S&H), RESONANCE at the bottom (RATE / AMT)
        { auto bd = panel ("MOD", 170);        // wider -> room for the enlarged S&H square at the right
          auto topH = bd.removeFromTop (bd.getHeight() / 2); auto botH = bd;
          { synthCaps.push_back ({ topH.removeFromTop (13), "FILTER" });
            const int cw = topH.getWidth() / 3;
            knob   (E ("lfo1_rate"),  { topH.getX(),          topH.getY(), cw, topH.getHeight() }, "RATE");
            knob   (E ("lfo1_amt"),   { topH.getX() + cw,     topH.getY(), cw, topH.getHeight() }, "AMT");
            putSel (E ("lfo1_sandh"), { topH.getX() + 2 * cw, topH.getY(), cw, topH.getHeight() }, ""); }
          { synthCaps.push_back ({ botH.removeFromTop (13), "RESONANCE" });
            const int cw = botH.getWidth() / 3;
            knob (E ("lfo2_rate"), { botH.getX(),      botH.getY(), cw, botH.getHeight() }, "RATE");
            knob (E ("lfo2_amt"),  { botH.getX() + cw, botH.getY(), cw, botH.getHeight() }, "AMT"); } }
        // AMP: VOL + OVERDRIVE (guitar-pedal overdrive)
        { auto bd = panel ("AMP", 66); const int rh = bd.getHeight() / 2;   // narrowed to give MOD its space
          knob (levelId,        { bd.getX(), bd.getY(),      bd.getWidth(), rh }, "VOL");
          knob (E ("overdrive"), { bd.getX(), bd.getY() + rh, bd.getWidth(), rh }, "OD"); }
    };

    // MELODY laid out as a Juno-106: HEADER / LFO / DCO / VCF / ENV / VCA (first pass)
    auto layMelody = [this] (juce::Rectangle<int> band, juce::String pf, juce::String partPfx, int pv)
    {
        auto E = [pf]      (const char* s) { return pf + s; };        // engine param (this part+type namespace)
        auto P = [partPfx] (const char* s) { return partPfx + s; };   // part-level / note-generation param
        synthCaps.clear();
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title, 0, (title && title[0] == 0) ? 7 : 0 });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const juce::String& id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 46, lov); return; } };
        auto putSel = [this] (const juce::String& id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? (dl::skin == dl::Classic ? 17 : 11) : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            it->second->setBounds ({ bx, cell.getY() + labH + 1, cwid, juce::jmin (cell.getHeight() - labH - 1, juce::jmax (selH, 26)) }); };
        auto putBtnLocal = [this] (const juce::String& id, juce::Rectangle<int> r, const char* lov, const char* strip = nullptr) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r);
                        if (strip) c.button.getProperties().set ("strip", strip); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };
        juce::ComboBox& pbx = (pv == 0 ? chordsPresetBox : pv == 1 ? bassPresetBox : melodyPresetBox);

        // HEADER
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          { const int msz = juce::jmin (rowM.getHeight(), 24);
            auto msp = rowM.withSizeKeepingCentre (msz * 2 + 4, msz);   // tight centred M+S pair
            putBtnLocal (P ("mute"), msp.removeFromLeft (msz), "MUTE", "mute");
            msp.removeFromLeft (4);
            putBtnLocal (P ("solo"), msp.removeFromLeft (msz), "SOLO", "solo"); }
          bd.removeFromTop (6);
          bd.removeFromTop (11);   // (preset dropdown already shows the name)
          { auto pr = bd.removeFromTop (22).reduced (2, 0); pbx.setBounds (pr);
            presetNameBtn[pv].setBounds (pr); }
          bd.removeFromTop (juce::jmax (14, (bd.getHeight() - 60) / 2));   // centre the dial, clear of the dropdown
          knob (E ("analog"), bd.removeFromTop (60).withSizeKeepingCentre (54, 60), "ANALOG"); }
        // TUNE: PORTA/TRANSP, OCT JUMP/EVERY and TB MODE stacked (oscillator OCTAVE now lives in VCO)
        { auto bd = panel ("TUNE", 112);
          const int rh = bd.getHeight() / 3;
          auto top = bd.removeFromTop (rh); auto mid = bd.removeFromTop (rh); auto bot = bd;
          { const int tw = 57;                               // TRANSP needs room for "+12"/"-12"
            const int pw = top.getWidth() - tw;
            knob   (E ("glide"),     { top.getX(),      top.getY(), pw, top.getHeight() }, "PORTA");
            putSel (P ("transpose"), { top.getX() + pw, top.getY(), tw, top.getHeight() }, "TRANSP"); }
          { const int cw = mid.getWidth() / 2;
            putSel (P ("oct_jump"),       { mid.getX(),      mid.getY(), cw, mid.getHeight() }, "OCT JUMP");
            knob   (P ("oct_jump_every"), { mid.getX() + cw, mid.getY(), cw, mid.getHeight() }, "EVERY"); }
          putSel (P ("tb_mode"), bot, "TB MODE"); }
        // LFO: WAVE / RATE  +  SYNC / TRIGGER (no VIB)
        { auto bd = panel ("LFO", 160); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 2;
          auto c = [&] (juce::Rectangle<int> row, int k) { return juce::Rectangle<int> (row.getX() + k * cw, row.getY(), cw, row.getHeight()); };
          putSel (E ("lfo_wave"),  c (r1, 0), "WAVE");
          knob   (E ("rate"),      c (r1, 1), "RATE");
          putSel (E ("lfo_sync"),  c (r2, 0), "SYNC");
          putSel (E ("lfo_clock"), c (r2, 1), "TRIGGER"); }
        // VCO (SH-101): MOD / OCT / PW / PWM / SOURCE  +  SOURCE MIXER row (octave selector to the right of MOD)
        { auto bd = panel ("VCO", 318);
          auto r1 = bd.removeFromTop (bd.getHeight() * 46 / 100);
          rSourceMixer = bd.removeFromTop (12);          // "SOURCE MIXER" sub-heading (paint, left-aligned)
          auto r2 = bd;
          { const int cw = r1.getWidth() / 5;
            knob   (E ("vib"),    { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "MOD");
            putSel (E ("range"),  { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "OCT");
            knob   (E ("pw"),     { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "PW");
            knob   (E ("pwm"),    { r1.getX() + 3 * cw, r1.getY(), cw, r1.getHeight() }, "PWM");
            putSel (E ("pwmsrc"), { r1.getX() + 4 * cw, r1.getY(), cw, r1.getHeight() }, "SOURCE"); }
          { const int cw = r2.getWidth() / 5;
            auto c = [&] (int k) { return juce::Rectangle<int> (r2.getX() + k * cw, r2.getY(), cw, r2.getHeight()); };
            knob   (E ("pls"),    c (0), "PLS");
            knob   (E ("saw"),    c (1), "SAW");
            knob   (E ("sub"),    c (2), "SUB");
            putSel (E ("suboct"), c (3), "SUB OCT");
            knob   (E ("noi"),    c (4), "NOISE"); } }
        // VCF: CUTOFF / RESO / ENV  +  KEYF / VCF MOD
        { auto bd = panel ("VCF", 150); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 3;
          auto c = [&] (juce::Rectangle<int> row, int k) { return juce::Rectangle<int> (row.getX() + k * cw, row.getY(), cw, row.getHeight()); };
          knob   (E ("cutoff"),  c (r1, 0), "CUTOFF");
          knob   (E ("reso"),    c (r1, 1), "RESO");
          knob   (E ("env"),     c (r1, 2), "ENV");
          knob   (E ("keyf"),    c (r2, 0), "KEYF");
          knob   (E ("vcf_mod"), c (r2, 1), "VCF MOD"); }
        // ENV: A D S R  +  TRIGGER (GATE / AUTO / OFF)
        { auto bd = panel ("ENV", 156); int h = half (bd); auto r1 = bd.removeFromTop (h); auto r2 = bd;
          const int cw = r1.getWidth() / 4;
          knob (E ("a"), { r1.getX(),          r1.getY(), cw, r1.getHeight() }, "A");
          knob (E ("d"), { r1.getX() + cw,     r1.getY(), cw, r1.getHeight() }, "D");
          knob (E ("s"), { r1.getX() + 2 * cw, r1.getY(), cw, r1.getHeight() }, "S");
          knob (E ("r"), { r1.getX() + 3 * cw, r1.getY(), cw, r1.getHeight() }, "R");
          putSel (E ("env_trig"), r2, "TRIGGER"); }
        // VCA: VCA mode + LEVEL
        { auto bd = panel ("VCA", 100);
          putSel (E ("vca"),   bd.removeFromTop (half (bd)), "VCA");
          knob   (P ("level"), bd, "LEVEL"); }
    };

    // SAMPLE voice: sample player treated as a poly SH-101-style synth voice
    //   HEADER / TUNE / LFO / SAMPLE(SRC) / VCF / ENV / VCA
    auto layMel2TB = [this] (juce::Rectangle<int> band)
    {
        synthCaps.clear();
        auto panel = [this, &band] (const char* title, int w) -> juce::Rectangle<int> {
            auto r = band.removeFromLeft (w);
            gPanels.push_back ({ r.reduced (1), title, 0, (title && title[0] == 0) ? 7 : 0 });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const char* id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 48, lov); return; } };
        auto putSel = [this] (const char* id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? (dl::skin == dl::Classic ? 17 : 11) : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;    // centre the button+LED block in the cell
            // caption centred over the full cell (content is centred too), so it sits over the control without clipping
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            auto body = juce::Rectangle<int> (bx, cell.getY() + labH + 1, cwid,
                                              juce::jmin (cell.getHeight() - labH - 1, juce::jmax (selH, 26)));
            it->second->setBounds (body); };
        auto putBtnLocal = [this] (const char* id, juce::Rectangle<int> r, const char* lov, const char* strip = nullptr) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r);
                        if (strip) c.button.getProperties().set ("strip", strip); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };

        // HEADER: MUTE / SOLO / PRESET dropdown + SAVE
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          { const int msz = juce::jmin (rowM.getHeight(), 24);
            auto msp = rowM.withSizeKeepingCentre (msz * 2 + 4, msz);   // tight centred M+S pair
            putBtnLocal ("melody_2_mute", msp.removeFromLeft (msz), "MUTE", "mute");
            msp.removeFromLeft (4);
            putBtnLocal ("melody_2_solo", msp.removeFromLeft (msz), "SOLO", "solo"); }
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
            gPanels.push_back ({ r.reduced (1), title, 0, (title && title[0] == 0) ? 7 : 0 });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const char* id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 46, lov); return; } };
        auto putSel = [this] (const char* id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? (dl::skin == dl::Classic ? 17 : 11) : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            it->second->setBounds ({ bx, cell.getY() + labH + 1, cwid, juce::jmin (cell.getHeight() - labH - 1, juce::jmax (selH, 26)) }); };
        auto putBtnLocal = [this] (const char* id, juce::Rectangle<int> r, const char* lov, const char* strip = nullptr) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r);
                        if (strip) c.button.getProperties().set ("strip", strip); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };

        // HEADER
        { auto bd = panel ("", 112);
          auto rowM = bd.removeFromTop (24);
          { const int msz = juce::jmin (rowM.getHeight(), 24);
            auto msp = rowM.withSizeKeepingCentre (msz * 2 + 4, msz);   // tight centred M+S pair
            putBtnLocal ("melody_2_mute", msp.removeFromLeft (msz), "MUTE", "mute");
            msp.removeFromLeft (4);
            putBtnLocal ("melody_2_solo", msp.removeFromLeft (msz), "SOLO", "solo"); }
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
            gPanels.push_back ({ r.reduced (1), title, 0, (title && title[0] == 0) ? 7 : 0 });
            auto bd = r.reduced (4); bd.removeFromTop (12);
            return bd; };
        auto knob = [this] (const char* id, juce::Rectangle<int> cell, const char* lov) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) { placeKnob (*ctls[i], cell, 36, 46, lov); return; } };
        auto putSel = [this] (const char* id, juce::Rectangle<int> cell, const char* cap) {
            auto it = synthSel.find (id); if (it == synthSel.end() || ! it->second) return;
            const int labH = (cap && *cap) ? (dl::skin == dl::Classic ? 17 : 11) : 0;
            const int cwid = juce::jmin (cell.getWidth(), it->second->contentWidth());
            const int bx = cell.getCentreX() - cwid / 2;
            if (labH) synthCaps.push_back ({ { cell.getX(), cell.getY(), cell.getWidth(), labH }, cap });
            const int selH = it->second->contentHeight();
            it->second->setBounds ({ bx, cell.getY() + labH + 1, cwid, juce::jmin (cell.getHeight() - labH - 1, juce::jmax (selH, 26)) }); };
        auto putBtnLocal = [this] (const char* id, juce::Rectangle<int> r, const char* lov, const char* strip = nullptr) {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) {
                    auto& c = *ctls[i]; if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r);
                        if (strip) c.button.getProperties().set ("strip", strip); } return; } };
        auto half = [] (juce::Rectangle<int> bd) { return bd.getHeight() / 2; };

        // HEADER
        { auto bd = panel ("", 104);
          auto rowM = bd.removeFromTop (24);
          { const int msz = juce::jmin (rowM.getHeight(), 24);
            auto msp = rowM.withSizeKeepingCentre (msz * 2 + 4, msz);   // tight centred M+S pair
            putBtnLocal ("sample_mute", msp.removeFromLeft (msz), "MUTE", "mute");
            msp.removeFromLeft (4);
            putBtnLocal ("sample_solo", msp.removeFromLeft (msz), "SOLO", "solo"); }
          // PRESET name button (click -> Save/Load/browse, saves the sample + all synth settings)
          bd.removeFromTop (6);
          synthCaps.push_back ({ { bd.getX(), bd.getY(), bd.getWidth(), 11 }, "PRESET" });
          presetNameBtn[kSampleVoice].setBounds (bd.getX() + 2, bd.getY() + 12, bd.getWidth() - 4, 22);
          bd.removeFromTop (44);   // past the PRESET caption + button
          bd.removeFromTop (juce::jmax (12, (bd.getHeight() - 60) / 2));   // centre the dial, clear of the dropdown
          knob ("sample_analog", bd.removeFromTop (60).withSizeKeepingCentre (54, 60), "ANALOG"); }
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

        const bool brk = (activeDrum == 8);     // SAMPLE row selected -> BREAK slicer page
        // LEFT control column on BOTH pages: the drum page fills it with M/S + PATTERN/GEN/CLEAR/UNDO/
        // REDO; the SMP page uses only its top for M/S. Carving it on both pages (and dropping the old
        // top M/S strip) keeps the grid + BD/CB lane buttons at the same height on every page.
        auto drumLeftCol = inner.removeFromLeft (98);
        const int ncol = brk ? 6 : 5;
        auto colArea = inner.removeFromRight (brk ? 552 : 420);   // drum page: narrower knob block -> wider grid
        const int cw = colArea.getWidth() / ncol;
        juce::Rectangle<int> C[6];
        for (int i = 0; i < ncol; ++i) C[i] = colArea.removeFromLeft (i < ncol - 1 ? cw : colArea.getWidth());
        breakPatternBox.setVisible (false);   // PATTERN dropdown removed from the SMP page
        drumsPatternBox.setVisible (false);              // numbered PATTERN dropdown removed - named save replaces it
        presetNameBtn[kDrumPreset].setVisible (! brk);   // drum pattern name shows on the drum page only
        snareRollBtn.setVisible (! brk);                 // ROLL button only on the drum page
        if (auto& s = synthSel["drums_roll_div"]) s->setVisible (! brk);   // its 16/16T/32 selector too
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
              auto placeTall = [this] (int idx, juce::Rectangle<int> cell, const char* lbl, const char* strip = nullptr) {
                  if (idx < 0) return; auto& c = *ctls[idx];
                  c.button.setButtonText (lbl);
                  if (strip) c.button.getProperties().set ("strip", strip);
                  c.button.setBounds (cell.reduced (4, 2)
                                          .withSizeKeepingCentre (juce::jmin (cell.getWidth() - 6, 76),
                                                                  juce::jlimit (18, 22, cell.getHeight() - 4))); };   // cap height
              placeTall (bid ("_bounce"),      { btns.getX(), btns.getY(),          btns.getWidth(), bh }, "BOUNCE", "bounce");
              placeTall (bid ("_bounce_sync"), { btns.getX(), btns.getY() + bh,     btns.getWidth(), bh }, "SYNC", "sync");
              placeTall (bid ("_bounce_rev"),  { btns.getX(), btns.getY() + 2 * bh, btns.getWidth(), bh }, "REV", "rev");
              placeCtl (bid ("_bounce_time"), c4, "TIME");               // bottom = TIME knob
              // ACCENT in col 2, bottom row - in line with POLYMETER (col 1, row 3)
              placeCtl (byId ("drum_accent"), slot (C[1], 2, 3));
              // ANALOG knob directly RIGHT of ACCENT (timing humanize amount)
              placeCtl (byId ("drums_analog"), slot (C[2], 2, 3), "ANALOG");
              // ROLL: momentary snare-roll button (below R.PITCH) with its 16/16T/32 subdivision
              // selector directly underneath.
              { auto rc = slot (C[4], 1, 2);
                auto selRect = rc.removeFromBottom (juce::jmin (rc.getHeight() * 62 / 100, 62));   // selector in the lower part
                // ROLL button sits at the BOTTOM of the remaining top space, right above the selector.
                // Size it to the supplied sprite's aspect (360x168) so the art fills it cleanly.
                const int rh = juce::jlimit (20, 30, rc.getHeight() - 2);
                const int rw = juce::jmin (rc.getWidth() - 4, (int) std::round (rh * 360.0 / 168.0));
                snareRollBtn.setBounds (rc.getCentreX() - rw / 2, rc.getBottom() - rh, rw, rh);
                if (auto& s = synthSel["drums_roll_div"])
                    s->setBounds (selRect.reduced (3, 1).withSizeKeepingCentre (
                        juce::jmin (selRect.getWidth() - 4, 74), juce::jmin (selRect.getHeight() - 2, 56))); } }
            // col 5: RANDOM PITCH (active drum lane, so it drives the per-lane detune)
            placeCtl (drumP ("RANDOM PITCH"), slot (C[4], 0, 2), "R.PITCH");
            // LEFT COLUMN: M/S (mixer-sized) on top, then PATTERN dropdown / GEN / CLEAR / UNDO / REDO
            { auto col = drumLeftCol.reduced (3, 0);
              auto msRow = col.removeFromTop (24);                // M/S row, small squares like the mixer
              const int mw = 32;
              if (int i = byId ("drums_mute"); i >= 0) { ctls[i]->button.getProperties().set ("strip", "mute"); ctls[i]->button.setBounds (msRow.getX(),          msRow.getY(), mw, 24); ctls[i]->button.setVisible (true); }
              if (int i = byId ("drums_solo"); i >= 0) { ctls[i]->button.getProperties().set ("strip", "solo"); ctls[i]->button.setBounds (msRow.getX() + mw + 2, msRow.getY(), mw, 24); ctls[i]->button.setVisible (true); }
              col.removeFromTop (8);
              const int rows = 5;                                 // dropdown + GEN / CLEAR / UNDO / REDO
              const int bh = juce::jlimit (20, 30, col.getHeight() / rows - 4);
              const int pitch = (col.getHeight() - bh) / (rows - 1);
              const int y0 = col.getY(), x = col.getX(), w = col.getWidth();
              auto rowRect = [&] (int i) { return juce::Rectangle<int> (x, y0 + i * pitch, w, bh); };
              auto setBtn  = [&] (const char* id, juce::Rectangle<int> r, const char* lbl, const char* strip = nullptr)
                  { const int bi = byId (id); if (bi < 0) return; auto& c = *ctls[bi]; c.button.setButtonText (lbl);
                    c.button.setBounds (r.withSizeKeepingCentre (juce::roundToInt (r.getWidth() * 0.85f),      // GEN/CLEAR/UNDO/REDO 15% smaller
                                                                 juce::roundToInt (r.getHeight() * 0.85f)));
                    if (strip) c.button.getProperties().set ("strip", strip); };
              presetNameBtn[kDrumPreset].setBounds (rowRect (0));
              setBtn ("drums_generate",    rowRect (1), "GENERATE",   "gen");
              setBtn ("drums_clear_grid",  rowRect (2), "CLEAR GRID", "clear");
              setBtn ("drums_clear_edits", rowRect (3), "UNDO",       "undo");
              setBtn ("drums_redo",        rowRect (4), "REDO",       "redo"); }
            capScale = 1.0f;             // end drum-heading scale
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
            if (int bbi = byId ("break_bounce"); bbi >= 0 && ctls[bbi]->isButton)
                ctls[bbi]->button.getProperties().set ("strip", "bounce");
            placeCtl (byId ("break_bounce_time"), slot (C[4], 1, 3), "TIME");
            { auto sr = slot (C[4], 2, 3);
              const int gap = 5;
              const int bw = juce::jmin (sr.getWidth(), 64);                   // full-width (no longer squeezed to half)
              const int bh = 24;                                              // SYNC stacked above REV as a column
              const int x0 = sr.getCentreX() - bw / 2;
              const int by = sr.getY() - 14;
              auto placeSmpBtn = [this] (int idx, juce::Rectangle<int> b, const char* lbl, const char* strip = nullptr) {
                  if (idx < 0) return; auto& c = *ctls[idx]; c.button.setButtonText (lbl); c.button.setBounds (b);
                  if (strip) c.button.getProperties().set ("strip", strip); };
              placeSmpBtn (byId ("break_bounce_sync"), { x0, by,              bw, bh }, "SYNC", "sync");
              placeSmpBtn (byId ("break_bounce_rev"),  { x0, by + bh + gap,   bw, bh }, "REV",  "rev"); }
            // col 6: STORE / CLEAR GRID / RESET / GENERATE (PATTERN dropdown removed)
            placeCtl (byId ("break_preset_store"), slot (C[5], 0, 4), "SAVE");
            placeCtl (byId ("break_clear_grid"),   slot (C[5], 1, 4), "CLEAR GRID");
            placeCtl (byId ("break_reset"),        slot (C[5], 2, 4), "RESET");
            placeCtl (byId ("break_generate"),     slot (C[5], 3, 4), "GENERATE");
            // give the SMP break-page buttons the new Matched-Selector sprites
            auto brkStrip = [this, &byId] (const char* id, const char* strip) {
                const int bi = byId (id); if (bi >= 0 && ctls[bi]->isButton) ctls[bi]->button.getProperties().set ("strip", strip); };
            brkStrip ("break_clear_sample", "clr_smp");
            brkStrip ("break_random",       "rand");
            brkStrip ("break_reverse",      "rev");
            brkStrip ("break_gate",         "gate");
            brkStrip ("break_preset_store", "save");
            brkStrip ("break_clear_grid",   "clear");
            brkStrip ("break_reset",        "reset");
            brkStrip ("break_generate",     "gen");
        }

        // M/S live at the top of the left control column on every page, so no strip is removed above
        // the grid and the grid + BD/CB lane buttons sit at the same height on the drum and SMP pages.
        const bool smp = onSmpPage();                     // SMP page -> its own M/S (the mixer SMP channel)
        if (brk)   // SMP / sample / custom-kit pages place M/S at the top of the (otherwise empty) left column
        {
            const int mw = 32;
            auto msRow = drumLeftCol.reduced (3, 0).removeFromTop (24);
            smpMuteBtn.setBounds (msRow.getX(),          msRow.getY(), mw, 22); smpMuteBtn.setVisible (smp);
            smpSoloBtn.setBounds (msRow.getX() + mw + 2, msRow.getY(), mw, 22); smpSoloBtn.setVisible (smp);
            // the drum-group M/S show on the sample / custom-kit pages, hidden on the SMP page
            if (int i = byId ("drums_mute"); i >= 0) { ctls[i]->button.getProperties().set ("strip", "mute"); ctls[i]->button.setBounds (msRow.getX(),          msRow.getY(), mw, 22); ctls[i]->button.setVisible (! smp); }
            if (int i = byId ("drums_solo"); i >= 0) { ctls[i]->button.getProperties().set ("strip", "solo"); ctls[i]->button.setBounds (msRow.getX() + mw + 2, msRow.getY(), mw, 22); ctls[i]->button.setVisible (! smp); }
        }
        else { smpMuteBtn.setVisible (false); smpSoloBtn.setVisible (false); }   // drum page: M/S are in the left column

        // grid + selector buttons (left remainder). Wider lane buttons on both the drum and SMP pages.
        auto selCol = inner.removeFromRight (66);
        // KIT DS / 9 / 8 / 7 buttons directly above the grid display
        auto kitRow = inner.removeFromTop (30);
        // fixed width, just wider than the longest label ("CUSTOM" / "KIT DS"), all equal,
        // grouped at the left - not stretched across the whole row.
        const int kbw = 80, kgap = 6;
        for (int i = 0; i < kitBtns.size(); ++i)
            kitBtns[i]->setBounds (kitRow.getX() + i * (kbw + kgap), kitRow.getY() + 1, kbw, kitRow.getHeight() - 2);
        if (kitEditBtn)   // EDIT sits right after the CUSTOM button, shown only when the custom kit is active
        {
            const int ex = kitRow.getX() + kitBtns.size() * (kbw + kgap);
            kitEditBtn->setBounds (ex, kitRow.getY() + 1, kitRow.getHeight() - 2, kitRow.getHeight() - 2);   // square pencil
            kitEditBtn->setVisible (customKit);
            kitEditBtn->setToggleState (customKitEdit, juce::dontSendNotification);
        }
        rGrid = inner.reduced (2);
        // match the grid's float row boundaries exactly (integer laneH drifted down the lanes)
        const float laneHf = (float) rGrid.getHeight() / (float) kDrumLanes;
        for (int i = 0; i < drumSel.size(); ++i)
        {
            const int y0 = rGrid.getY() + (int) std::round ((float) i       * laneHf);
            const int y1 = rGrid.getY() + (int) std::round ((float) (i + 1) * laneHf);
            drumSel[i]->setBounds (selCol.getX() + 2, y0 + 1, selCol.getWidth() - 4, (y1 - y0) - 2);
        }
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
        // ON button centred at the top
        auto onRow = inner.removeFromTop (30);
        if (onb >= 0) { ctls[onb]->button.setButtonText ("ON"); ctls[onb]->button.getProperties().set ("strip", "arp_on"); ctls[onb]->button.setBounds (onRow.withSizeKeepingCentre (52, 27)); }
        inner.removeFromTop (4);
        // PATTERN (left) + RATE (right) side by side
        juce::ignoreUnused (pat);
        auto prRow = inner.removeFromTop (56);
        auto rateCell = prRow.removeFromRight (prRow.getWidth() / 2);
        auto patCell  = prRow;
        if (rate >= 0) placeKnob (*ctls[rate], rateCell, 36, 48);        // RATE (knob caption from its param label)
        { auto pd = patCell; pd.removeFromTop (14);                      // "PATTERN" caption painted over the box
          arpPatternBox.setBounds (pd.withSizeKeepingCentre (juce::jmin (pd.getWidth() - 6, 92), 24)); }
        if (arpLeds) arpLeds->setVisible (false);   // CUSTOM pattern removed -> no step LEDs

        // TRANSPOSE SPEED on one caption line + a compact knob -> frees height for the 4 bar knobs
        inner.removeFromTop (6);
        auto tid = [this] (const char* id) -> int {
            for (int i = 0; i < ctls.size(); ++i) if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) return i; return -1; };
        rTransposeCap = inner.removeFromTop (12);           // "TRANSPOSE SPEED" one-line caption (paint)
        auto speedRow = inner.removeFromTop (40);
        if (int s = tid ("transpose_speed"); s >= 0)
            placeKnob (*ctls[s], speedRow.withSizeKeepingCentre (62, speedRow.getHeight()), 30, 44, "");   // no sub-label (caption above)
        inner.removeFromTop (2);
        rTranspose = inner;                                 // timer animates the bar LEDs within this rect
        barLedRects.clear();
        const char* bars[4] = { "transpose_bar_1", "transpose_bar_2", "transpose_bar_3", "transpose_bar_4" };
        const char* blab[4] = { "1", "2", "3", "4" };
        const int cw = inner.getWidth() / 2, rh = inner.getHeight() / 2;
        for (int k = 0; k < 4; ++k)                         // bigger, less crowded 2x2 grid
        {
            juce::Rectangle<int> cell (inner.getX() + (k % 2) * cw, inner.getY() + (k / 2) * rh, cw, rh);
            auto led = cell.removeFromRight (12);
            barLedRects.push_back ({ led.getCentreX() - 3, led.getY() + 12, 6, 6 });
            if (int b = tid (bars[k]); b >= 0) placeKnob (*ctls[b], cell, 40, 48, blab[k]);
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
        inner.removeFromBottom (12);                 // gap -> lift KEY LOCK up off the bottom border
        auto lockStrip = inner.removeFromBottom (28);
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
            ctls[lockIdx]->button.getProperties().set ("strip", "key_lock");   // pre-rendered keycap
            // width = just wider than the label (not the whole panel strip), centred
            juce::Font lf (juce::FontOptions (14.0f).withStyle ("Bold"));
            const int lw = (int) ((lf.getStringWidth ("KEY LOCK") + 30) * 1.1f);   // 10% larger
            ctls[lockIdx]->button.setBounds (lockStrip.withSizeKeepingCentre (lw, lockStrip.getHeight() - 2));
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
        auto putBtn = [this] (int idx, juce::Rectangle<int> r, const char* lov, const char* strip = nullptr) {
            if (idx < 0) return; auto& c = *ctls[idx];
            if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r.reduced (2));
                if (strip) c.button.getProperties().set ("strip", strip); } };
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

        // TOP: M/S squares on the left, the pattern dropdown filling the rest (like the drums panel).
        { auto top = leftCol.removeFromTop (24);
          const int ms = 22;
          rollMuteBtn.setBounds (top.getX(),          top.getY() + 1, ms, ms);
          rollSoloBtn.setBounds (top.getX() + ms + 3, top.getY() + 1, ms, ms);
          rollMuteBtn.setVisible (true); rollSoloBtn.setVisible (true);
          rollMuteBtn.setToggleState (proc.apvts.getRawParameterValue (juce::String ("mixer_") + kEdMixBase[9] + "_mute")->load() > 0.5f, juce::dontSendNotification);
          rollSoloBtn.setToggleState (proc.apvts.getRawParameterValue (juce::String ("mixer_") + kEdMixBase[9] + "_solo")->load() > 0.5f, juce::dontSendNotification);
          rollMuteBtn.getProperties().set ("strip", proc.chanDryMute[9].load() ? "mute_purple" : "mute");
          auto dd = top.withTrimmedLeft (ms * 2 + 11);
          presetNameBtn[kRollPreset].setBounds (dd.getX(), dd.getY() + 1, dd.getWidth(), 22); }
        leftCol.removeFromTop (8);

        // Two sub-columns. LEFT = CLEAR/COPY/PASTE then PAGE / PAGE FOLLOW; RIGHT = INST SEL + LENGTH knobs.
        auto Lsub = leftCol.removeFromLeft (82);
        leftCol.removeFromLeft (4);
        auto Rsub = leftCol;

        // RIGHT sub-column: INST SEL encoder (pencil at its top-right) over the LENGTH encoder.
        // Equal knob + caption sizes, spread evenly over the two halves (more space between rows).
        { const int knobW = 60, pencW = 22, capH = 12;
          const int half = Rsub.getHeight() / 2;
          auto r = Rsub.removeFromTop (half);
          auto l = Rsub;
          voiceKnobCap.setBounds (r.getX(), r.getY() + 8, r.getWidth(), capH);
          voiceKnob.setBounds (r.getCentreX() - knobW / 2, r.getY() + 8 + capH + 3, knobW, knobW);
          juce::ignoreUnused (pencW);   // pencil moved to the GENERATE column (above the "1" button)
          voiceKnob.setValue ((double) activeVoice, juce::dontSendNotification);
          voiceKnob.updateText();
          rollLenCap.setBounds (l.getX(), l.getY() - 4, l.getWidth(), capH);   // raised to clear the synth tab
          rollLenKnob.setBounds (l.getCentreX() - knobW / 2, l.getY() - 4 + capH + 3, knobW, knobW); }

        // LEFT sub-column: CLEAR / COPY / PASTE stacked, then PAGE (1/2) and PAGE FOLLOW.
        { const int bh = 32, bg = 4;                               // larger CLEAR / COPY / PASTE
          auto b1 = Lsub.removeFromTop (bh); putBtn (rid ("roll_clear"), { b1.getX(), b1.getY(), b1.getWidth(), bh }, "CLEAR", "clear"); Lsub.removeFromTop (bg);
          auto b2 = Lsub.removeFromTop (bh); putBtn (rid ("roll_copy"),  { b2.getX(), b2.getY(), b2.getWidth(), bh }, "COPY",  "copy");  Lsub.removeFromTop (bg);
          auto b3 = Lsub.removeFromTop (bh); putBtn (rid ("roll_paste"), { b3.getX(), b3.getY(), b3.getWidth(), bh }, "PASTE", "paste"); Lsub.removeFromTop (8);   // raised PAGE / PAGE FOLLOW to clear the synth tab below
          auto pg = Lsub.removeFromTop (40);
          rollCaps.push_back ({ { pg.getX(), pg.getY(), pg.getWidth(), 11 }, "PAGE" });
          if (pageSel) pageSel->setBounds (pg.getX() + 2, pg.getY() + 14, juce::jmin (pg.getWidth() - 4, 56), 24);
          Lsub.removeFromTop (4);
          auto pf = Lsub.removeFromTop (40);
          rollCaps.push_back ({ { pf.getX(), pf.getY(), pf.getWidth(), 11 }, "PAGE FOLLOW" });
          if (pageFollowSel)
          {
              const int w = juce::jmin (pf.getWidth() - 4, pageFollowSel->contentWidth());
              const int h = juce::jmin (pf.getHeight() - 16, 30);
              const int x = pf.getX() + juce::jmax (2, (pf.getWidth() - w) / 2);
              pageFollowSel->setBounds (x, pf.getY() + 15, w, h);
          } }

        // SAMPLE instrument: no drop-zone strip (it shrank the roll). Instead, dropping a sample
        // ANYWHERE on the full piano roll loads it into the player (see filesDropped). The hidden
        // pad still owns the sample path so preset/state code keeps working.
        rollSampler.setVisible (false);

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
        // PENCIL / arrow tool: above the "1" button (top-left of GENERATE).
        { auto pr = gL.removeFromTop (24); gR.removeFromTop (24);
          const int pencW = 24;
          pencilBtn.setBounds (pr.getX() + 8, pr.getY() + 1, pencW, pencW); }
        // left column: 1 / infinity, DENSITY
        { auto ir = gL.removeFromTop (40).reduced (8, 8); const int bw2 = (ir.getWidth() - 6) / 2;
          const int bh2 = ir.getHeight();
          juce::Rectangle<int> r1 (ir.getX(),           ir.getY(), bw2, bh2);
          juce::Rectangle<int> r2 (ir.getX() + bw2 + 6, ir.getY(), bw2, bh2);
          genOnce.setBounds    (r1.withSizeKeepingCentre (bw2 * 11 / 10, bh2 * 11 / 10));   // 10% larger
          genLoopInf.setBounds (r2.withSizeKeepingCentre (bw2 * 11 / 10, bh2 * 11 / 10)); }
        // right column row 1: NORMAL/ACID
        if (genModeSel) genModeSel->setBounds (gR.removeFromTop (40).reduced (6, 4));
        // space, then DENS / DENSITY / NOTES moved down (headings aligned along the row top)
        gL.removeFromTop (12); gR.removeFromTop (12);
        { auto rowL = gL.removeFromTop (66); gR.removeFromTop (66);
          juce::Rectangle<int> row (gL.getX(), rowL.getY(), gR.getRight() - gL.getX(), 66);
          auto densCell = row.removeFromLeft (74);                         // DENS 2-LED selector (caption above)
          rDensCap = { densCell.getX(), densCell.getY(), densCell.getWidth(), 11 };   // aligned with DENSITY / NOTES
          if (genDensSel) genDensSel->setBounds (densCell.withTrimmedTop (16).reduced (6, 6));
          auto densKnob = row.removeFromLeft (row.getWidth() / 2);
          encBox (rid ("generate_dens"),  densKnob, "DENSITY");
          encBox (rid ("generate_notes"), row,      "NOTES"); }
        // space above, then CHORD MODE knob moved down. Same knob size as DENSITY/NOTES, centred
        // across both columns, with a FREE/AUTO/DB readout drawn in paint() below it.
        gL.removeFromTop (16); gR.removeFromTop (16);
        { auto acRow = gL; gR.removeFromTop (gR.getHeight());
          juce::Rectangle<int> full (gL.getX(), acRow.getY(), gR.getRight() - gL.getX(), acRow.getHeight());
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
              const int rw = 56, rh = 24;              // larger square readout (FREE/AUTO/DB), like the knob value boxes
              rChordMode = { full.getCentreX() - rw / 2, full.getY() + 10 + sz + 6, rw, rh };
          } }
        // PLAY / REC transport moved to the top bar (right of the SAVE STATE dropdown), which frees
        // this space on the right of the piano roll for the GENERATE controls.
    }
    // ===== FX: REVERB / DELAY / GATE (three stacked sections) =====
    rFX = { 1110, top + 308, 450, 282 };
    gPanels.push_back ({ rFX, "FX" });
    {
        auto fid = [this] (const char* id) -> int {
            for (int i = 0; i < ctls.size(); ++i)
                if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) return i;
            return -1; };
        auto mBtn = [this] (int idx, juce::Rectangle<int> r, const char* lov, const char* strip = nullptr) {
            if (idx < 0) return; auto& c = *ctls[idx];
            if (c.isButton) { c.button.setButtonText (lov); c.button.setBounds (r);
                if (strip) c.button.getProperties().set ("strip", strip); } };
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
          mBtn (fid ("fx_reverb_mute"), juce::Rectangle<int> (left.getX() + 2, left.getCentreY() - 12, 26, 24), "M", "mute");
          auto selc = sec.removeFromRight (92);
          if (revTypeSel) revTypeSel->setBounds (selc.reduced (6, 8));
          rReverbHd = sec.removeFromTop (14);
          encRow (sec.reduced (2, 2), { {"fx_reverb_size","SIZE"}, {"fx_reverb_decay","DECAY"},
                                        {"fx_reverb_tone","TONE"}, {"fx_reverb_level","LEVEL"} }); }

        // ---- DELAY ----
        { auto sec = inner.removeFromTop (secH);
          auto left = sec.removeFromLeft (34);
          mBtn (fid ("fx_tape_mute"), juce::Rectangle<int> (left.getX() + 2, left.getCentreY() - 25, 26, 24), "M", "mute");   // match REVERB M
          mBtn (fid ("fx_ping_pong"), juce::Rectangle<int> (left.getX() + 1, left.getCentreY() + 1,  31, 29), "PP", "pp");   // 20% larger
          rDelayHd = sec.removeFromTop (14);
          auto body = sec.reduced (2, 2);
          const int sw = 56;                                         // HZ/S switch strip (wide enough for the labels)
          const int cw = (body.getWidth() - sw) / 4;                 // 4 encoders share the rest
          auto timeCell = body.removeFromLeft (cw);
          encRow (timeCell, { {"fx_tape_time","TIME"} });
          { auto ss = body.removeFromLeft (sw);                      // HZ/S switch, pulled close to the TIME knob
            if (delaySyncSel) delaySyncSel->setBounds (ss.getX() - 6, ss.getCentreY() - 18, sw - 2, 36); }
          encRow (body, { {"fx_tape_feedback","F.BACK"}, {"fx_tape_age","AGE"}, {"fx_tape_level","LEVEL"} }); }

        // ---- GATE: ON activator + PATTERN / LENGTH / DEPTH / TARGET encoders ----
        // Uses the SAME 34px left column as REVERB/DELAY so the ON button lines up under the
        // M buttons and the encoder columns align with the rows above. Heading nudged down.
        { auto sec = inner;
          sec.removeFromTop (3);                       // move the GATE label/row down a little
          rGateHd = sec.removeFromTop (14);
          auto left = sec.removeFromLeft (46);         // wider column for the enlarged ON button
          mBtn (fid ("fx_gate_mute"),
                juce::Rectangle<int> (left.getCentreX() - 22, left.getCentreY() - 18, 44, 36), "ON", "on_blue");   // 50% larger
          encRow (sec.reduced (2, 2), { {"fx_gate_pattern","RATE"}, {"fx_gate_length","WIDTH"},
                                        {"fx_gate_depth","DEPTH"}, {"fx_gate_target","TARGET"} }); }
    }

    // ===== ROW 3: VOICE (one wide strip) | DJ FILTER | TRANSPOSE / TIME =====
    rVoice = { 40, top + 598, 1120, 250 };
    // SYNTH parts (chords/bass/melody/melody 2) show the POLY/MONO/TRANSISTOR dropdown on the raised
    // tab in place of the label; SAMPLE keeps its text title.
    const bool isSynthPart = (activeVoice >= 0 && activeVoice < 4);
    const int  synthTabW = 132;                        // folder-tab width that hosts the synth dropdown
    gPanels.push_back ({ rVoice, isSynthPart ? juce::String()
                                             : juce::String (kVoiceLabel[activeVoice]) + " SYNTH",
                         isSynthPart ? synthTabW : 0 });
    if (isSynthPart)
    {
        static const char* sp[4] = { "chords_synth", "bass_synth", "melody_synth", "melody_2_synth" };
        const int t = juce::jlimit (0, 2, (int) std::round (proc.getParam (sp[activeVoice])));
        synthTypeBox.setSelectedId (t + 1, juce::dontSendNotification);
        // sit inside the folder-tab (20px tall), inset a touch from the left spine, clear of the angled edge
        synthTypeBox.setBounds (rVoice.getX() + 9, rVoice.getY() - 19, synthTabW - 20, 17);
        synthTypeBox.setVisible (true);
    }
    else synthTypeBox.setVisible (false);
    synthCaps.clear(); rSourceMixer = {};
    { auto b = rVoice.reduced (6); b.removeFromTop (16);
      if (activeVoice >= 0 && activeVoice <= 2)
      {
          // Panel FOLLOWS the dropdown: show the SELECTED engine's layout, with its knobs bound to
          // this part's own (part,type) namespace. Part-level + note-generation controls stay on the
          // part's native namespace. Native selection reuses the native prefix -> identical to before.
          static const char* synId[3] = { "chords_synth", "bass_synth", "melody_synth" };
          const int ty = juce::jlimit (0, 2, (int) std::round (proc.getParam (synId[activeVoice])));
          const juce::String partPfx = activeVoice == 0 ? "chords_" : activeVoice == 1 ? "bass_" : "melody_";
          const juce::String pf = enginePrefix (activeVoice, ty);
          if      (ty == 0) layChordsJuno (b, pf, partPfx, activeVoice);   // POLY  (Juno-60)
          else if (ty == 2) layBassTB303  (b, pf, partPfx, activeVoice);   // TRANSISTOR (TB-303)
          else              layMelody     (b, pf, partPfx, activeVoice);   // MONO  (SH-101)
      }
      else if (activeVoice == kSampleVoice)
          laySample (b);                      // SAMPLE = sample player as a poly SH-101 voice
      else   // MELODY 2 follows the dropdown too: POLY = generic Juno panel; MONO = its SH panel; TRANSISTOR = its TB panel
      {
          const int m2ty = juce::jlimit (0, 2, (int) std::round (proc.getParam ("melody_2_synth")));
          if      (m2ty == 0) layChordsJuno (b, "melody_2_poly_", "melody_2_", 3);   // POLY
          else if (m2ty == 2) layMel2TB (b);                                         // TRANSISTOR (its own TB panel)
          else                layMel2SH (b);                                         // MONO (its own SH panel)
      } }
    // MEL2 header stack (to match every other voice): PRESET dropdown directly under M/S, then the
    // SH/TB engine selector, then the ANALOG dial.
    if (activeVoice == 3)
    {
        synthCaps.push_back ({ { rVoice.getX() + 14, rVoice.getY() + 70, 92, 11 }, "PRESET" });
        presetNameBtn[3].setBounds (rVoice.getX() + 14, rVoice.getY() + 82, 92, 22);
        // per-synth ANALOG below the engine selector, full knob size
        for (int i = 0; i < ctls.size(); ++i)
            if (juce::String (dlp::PARAMS[ctls[i]->def].id) == "melody_2_analog")
            { placeKnob (*ctls[i], { rVoice.getX() + 14 + 19, rVoice.getY() + 150, 54, 60 }, 36, 46, "ANALOG"); break; }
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
        const int sq = 43, gap = 24;   // +20% larger note-value buttons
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
        auto bottomBar = inner.removeFromBottom (28);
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
            // M / S push buttons, centred as a pair — enlarged to use the column width
            auto ms = c2.removeFromTop (30);
            const int bw = juce::jmin (28, (ms.getWidth() - 3) / 2);
            auto msc = ms.withSizeKeepingCentre (bw * 2 + 3, ms.getHeight());
            if (mute >= 0) { ctls[mute]->button.getProperties().set ("strip", "mute"); ctls[mute]->button.setBounds (msc.removeFromLeft (bw)); }
            msc.removeFromLeft (3);
            if (solo >= 0) { ctls[solo]->button.getProperties().set ("strip", "solo"); ctls[solo]->button.setBounds (msc.removeFromLeft (bw)); }
            c2.removeFromTop (4);
            // REV / DLY / PAN / VOL knobs — four equal cells down the strip
            const int mixKnob = 37;                 // 15% larger (was 32); room in the column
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
        // global clears across the bottom: MUTES OFF / SOLOS OFF / REV OFF / DLY OFF
        const int gbw = 96, gh = juce::jmin (26, bottomBar.getHeight()), ggap = 10;
        auto gb = bottomBar.withSizeKeepingCentre (gbw * 4 + ggap * 3, gh);
        mutesOffBtn.setBounds (gb.removeFromLeft (gbw)); gb.removeFromLeft (ggap);
        solosOffBtn.setBounds (gb.removeFromLeft (gbw)); gb.removeFromLeft (ggap);
        revOffBtn  .setBounds (gb.removeFromLeft (gbw)); gb.removeFromLeft (ggap);
        delOffBtn  .setBounds (gb.removeFromLeft (gbw));
    }
    refreshMuteColours();   // keep every M button red (full) / purple (dry) in sync with the layout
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
        rightCol.removeFromTop (22);                  // push WOW/FLUTTER (and the tape knob block) down, clear of the VINYL button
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
        // crossfader sits DIRECTLY UNDER the turntable (A .. B/MIX, drawn by XfaderLNF)
        auto xfRow = sbody.removeFromBottom (34); sbody.removeFromBottom (4);
        scratchDisplay.setBounds (sbody.reduced (0, 2));
        { rScrXfRow = xfRow;
          auto fr = xfRow; fr.removeFromLeft (18); fr.removeFromRight (22);
          scratchXfader.setBounds (fr.reduced (2, 10));
          scratchBBtn.setBounds (xfRow.getRight() - 20, xfRow.getY() + 8, 19, xfRow.getHeight() - 14); }
        { auto col = sRight;
          col.removeFromLeft (12);                           // nudge the controls right, give the column some air
          col.removeFromTop (16);
          // AUTO button (SMPLR toggle + hot cues removed - that feature is reserved for later)
          { auto topRow = col.removeFromTop (28);
            scratchAutoScratchBtn.setBounds (topRow.removeFromLeft (112).reduced (4, 1)); }
          // LFO ROW: rate encoder, LINK switch, DEPTH (RECENTER + SHAPE moved/removed)
          col.removeFromTop (18);
          auto knobRow = col.removeFromTop (58);
          scratchLfoDiv.setBounds (knobRow.removeFromLeft (56).reduced (6, 2));
          if (scratchLinkSel) scratchLinkSel->setBounds (knobRow.removeFromLeft (46).reduced (4, 14));
          auto depthCell = knobRow.removeFromLeft (60);
          scratchLfoDepth.setBounds (depthCell.reduced (6, 2));
          // bottom row: SYNC/HZ + RND on the left, RECENTER moved down on the right (SHAPE removed)
          col.removeFromTop (16);
          auto botRow = col.removeFromTop (58);
          auto swCol = botRow.removeFromLeft (96);
          auto syncR = swCol.removeFromTop (30);
          if (scratchSyncSel) scratchSyncSel->setBounds (syncR.reduced (6, 1));
          if (scratchRandSel) scratchRandSel->setBounds (swCol.reduced (6, 2));
          scratchRecenter.setBounds (botRow.removeFromLeft (64).reduced (6, 2)); }   // RECENTER moved down

        // visibility follows the slide; the DJ toggle sits in the panel's top-right corner (always on)
        const bool tapeVis = scratchSlide < 0.999f, scrVis = scratchSlide > 0.001f;
        tapeDisplay.setVisible (tapeVis);
        for (int i = 0; i < 5; ++i) tapeBtns[i]->setVisible (tapeVis);
        for (int i = 5; i < 8; ++i) tapeBtns[i]->setVisible (tapeVis);
        for (int gi : group ("Tape"))        // tape knobs follow the tape side
        { auto* c = ctls[gi]; c->slider.setVisible (tapeVis); c->label.setVisible (tapeVis);
          if (c->isButton) c->button.setVisible (tapeVis); }
        scratchDisplay.setVisible (scrVis);
        scratchAutoGateBtn.setVisible (false);              // AUTO GATE removed
        scratchAutoScratchBtn.setVisible (scrVis);
        scratchSmplrBtn.setVisible (false);                    // SMPLR + hot cues removed (reserved for later)
        for (auto& cb : scratchCueBtn) cb.setVisible (false);
        scratchXfader.setVisible (scrVis);
        scratchBBtn.setVisible (scrVis);
        scratchLfoDiv.setVisible (scrVis);
        scratchRecenter.setVisible (scrVis);
        scratchLfoDepth.setVisible (scrVis);
        scratchLfoShape.setVisible (false);                 // SHAPE encoder removed
        if (scratchSyncSel) scratchSyncSel->setVisible (scrVis);
        if (scratchRandSel) scratchRandSel->setVisible (scrVis);
        if (scratchLinkSel) scratchLinkSel->setVisible (scrVis);
        scratchToggle.setBounds (rTape.getRight() - 66, rTape.getY() + 4, 58, 22);   // VINYL button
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
            save->button.getProperties().set ("strip", "save");   // pre-rendered keycap
            const int saveY = leftCell.getY() + labH + 1 + bodyH + 5;
            save->button.setBounds (rightCell.getX() + 3, saveY, rightCell.getWidth() - 6,
                                    juce::jmin (22, saveRow.getBottom() - saveY));
            // CLEAR under the XFADE encoder, mirroring SAVE under SLOT
            breakdownClearBtn.setBounds (leftCell.getX() + 3, saveY, leftCell.getWidth() - 6,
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
void DigilordAudioProcessorEditor::panelBox (juce::Graphics& g, juce::Rectangle<int> r,
                                             const juce::String& title, int tabW, int leftOpen)
{
    if (dl::skin == dl::Classic)
    {
        if (leftOpen > 0)   // header sub-panel flush to the section's left spine: no own left edge
        {
            auto rr = r; rr.setLeft (r.getX() - leftOpen);
            g.setColour (dl::cream); g.fillRect (rr);
            g.setColour (juce::Colours::black);
            g.drawHorizontalLine (rr.getY(), (float) rr.getX(), (float) rr.getRight());       // top
            g.drawHorizontalLine (rr.getBottom() - 1, (float) rr.getX(), (float) rr.getRight()); // bottom
            g.drawVerticalLine (rr.getRight() - 1, (float) rr.getY(), (float) rr.getBottom()); // right
            return;
        }
        // "low" sunken tab panel: light from upper-left -> dark top/left, light bottom/right
        g.setColour (dl::cream);
        g.fillRect (r);
        DigilordLookAndFeel::classicBevel (g, r, true);
        if (title.isNotEmpty() || tabW > 0)
        {
            const juce::String tt = dl::classicCase (title);
            juce::Font f = dl::classicFont (14.6f);                            // 33% larger section titles
            const int tw = tabW > 0 ? tabW : f.getStringWidth (tt) + 18;
            juce::Rectangle<int> tab (r.getX() + 6, r.getY() - 9, tw, 20);     // raised title tab on the top edge
            g.setColour (dl::cream); g.fillRect (tab);
            DigilordLookAndFeel::classicBevel (g, tab, false);
            if (title.isNotEmpty())   // tabW-only tabs host a dropdown instead of text
            { g.setColour (juce::Colours::black); g.setFont (f); g.drawText (tt, tab, juce::Justification::centred); }
        }
        return;
    }
    auto rf = r.toFloat();
    if (leftOpen > 0)   // header sub-panel sits flush to the section's left spine: no own left edge,
    {                   // its top/bottom extend left to the spine so there is a single line, not a double
        const float rrc = 7.0f;
        const float bx0 = rf.getX() - (float) leftOpen, bx2 = rf.getRight(), by1 = rf.getY(), by2 = rf.getBottom();
        g.setColour (dl::cream);
        g.fillRect (juce::Rectangle<float> (bx0, by1, bx2 - bx0, by2 - by1));
        juce::Path q;
        q.startNewSubPath (bx0, by1);
        q.lineTo (bx2 - rrc, by1);
        q.quadraticTo (bx2, by1, bx2, by1 + rrc);
        q.lineTo (bx2, by2 - rrc);
        q.quadraticTo (bx2, by2, bx2 - rrc, by2);
        q.lineTo (bx0, by2);
        g.setColour (dl::border.withAlpha (0.92f));
        g.strokePath (q, juce::PathStrokeType (1.8f));
        return;
    }
#if DL_VIRUS
    // Access Virus: the section name sits in a folder-tab that is part of the
    // outline and protrudes up into the space above, so panels interlock
    // instead of floating as separate squares.
    const float rr = 7.0f;
    const float bx1 = rf.getX(), by1 = rf.getY(), bx2 = rf.getRight(), by2 = rf.getBottom();
    juce::Font f (juce::FontOptions().withHeight (13.0f)); f = f.boldened();
    const bool hasTab = title.isNotEmpty() || tabW > 0;     // tabW > 0 = a tab that hosts a dropdown (no text)
    const float tw   = tabW > 0 ? (float) tabW : (hasTab ? (float) title.length() * 8.4f + 22.0f : 0.0f);
    const float tr   = 4.0f;                            // tab corner radius
    const float bxt  = bx1 + tw;                        // tab right (tab starts at the left edge)
    const float prot = (tabW > 0 ? 20.0f : 14.0f);      // dropdown tabs are taller so the box reads as a tab
    const float slant = prot;                           // angled right edge (like the Virus)
    const float tTop = by1 - prot;

    juce::Path p;
    if (hasTab)
    {
        // left edge rises continuously into the tab (thick L-bracket at top-left),
        // flat top, then an angled line down the right side into the body top edge
        p.startNewSubPath (bx1, tTop + tr);
        p.quadraticTo (bx1, tTop, bx1 + tr, tTop);
        p.lineTo (bxt, tTop);
        p.lineTo (bxt + slant, by1);                    // angled right edge
        p.lineTo (bx2 - rr, by1);
    }
    else
    {
        p.startNewSubPath (bx1 + rr, by1);
        p.lineTo (bx2 - rr, by1);
    }
    p.quadraticTo (bx2, by1, bx2, by1 + rr);
    p.lineTo (bx2, by2 - rr);
    p.quadraticTo (bx2, by2, bx2 - rr, by2);
    p.lineTo (bx1 + rr, by2);
    p.quadraticTo (bx1, by2, bx1, by2 - rr);
    p.lineTo (bx1, hasTab ? tTop + tr : by1 + rr);     // up the left spine, back into the tab
    if (! hasTab) p.quadraticTo (bx1, by1, bx1 + rr, by1);
    p.closeSubPath();

    g.setColour (juce::Colour (0xff000000));            // clear the bg behind the protruding tab
    if (hasTab)                                         // follow the angled right edge (no black corner)
    {
        juce::Path clear;
        clear.startNewSubPath (bx1 - 1.0f, tTop - 1.0f);
        clear.lineTo (bxt, tTop - 1.0f);
        clear.lineTo (bxt + slant, by1 + 1.0f);
        clear.lineTo (bx1 - 1.0f, by1 + 1.0f);
        clear.closeSubPath();
        g.fillPath (clear);
    }
    g.setColour (dl::cream);
    g.fillPath (p);
    g.setColour (dl::border.withAlpha (0.92f));
    g.strokePath (p, juce::PathStrokeType (1.8f));
    // thicker spine up the left side + tab
    g.drawLine (bx1, by2 - rr, bx1, tTop + tr, 3.2f);
    if (hasTab && title.isNotEmpty())                   // tabW-only tabs host a dropdown instead of text
    {
        g.setColour (juce::Colours::white);             // section headings bright white
        g.setFont (f);
        g.drawText (title, juce::Rectangle<float> (bx1 + 10.0f, tTop, tw - 8.0f, (by1 - tTop) + 2.0f),
                    juce::Justification::centredLeft, false);
    }
#else
    // TR-909: off-white section with a faint scribe outline + orange label
    g.setColour (dl::cream.brighter (0.03f));
    g.fillRoundedRectangle (rf, 4.0f);
    g.setColour (juce::Colour (0xfff4f3ef).withAlpha (0.7f));
    g.drawRoundedRectangle (rf.reduced (1.2f), 4.0f, 1.0f);
    g.setColour (juce::Colour (0xffbdbcb6));
    g.drawRoundedRectangle (rf.reduced (0.3f), 4.0f, 1.0f);
    if (title.isNotEmpty())
    {
        juce::Font f (juce::FontOptions().withHeight (11.0f)); f = f.boldened();
        g.setFont (f);
        g.setColour (dl::orange);
        g.drawText (title, r.getX() + 8, r.getY() + 3, r.getWidth() - 16, 13,
                    juce::Justification::centredLeft, false);
        g.setColour (dl::orange.withAlpha (0.5f));
        g.fillRect ((float) (r.getX() + 8), (float) (r.getY() + 17), (float) (r.getWidth() - 16), 1.0f);
    }
#endif
}

void DigilordAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.addTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kDesignW));  // scale to window
    const int woodW = 34;
    const float W = (float) kDesignW, H = (float) kDesignH;

    if (dl::skin == dl::Classic)
    {
        g.fillAll (dl::creamHi);                                    // clean flat grey window
        juce::Rectangle<int> win (0, 0, (int) W, (int) H);
        DigilordLookAndFeel::classicBevel (g, win, false, 2.0f);   // raised outer window edge
        g.setColour (juce::Colours::black); g.drawRect (win, 2.0f);
    }
    else {
    // ---- brushed anodized-aluminium faceplate ----
    juce::Rectangle<float> fp (woodW - 2.0f, 0, W - 2 * (woodW - 2.0f), H);
    juce::ColourGradient grad (dl::creamHi, 0, 0, dl::creamLo, 0, H, false);
    g.setGradientFill (grad);
    g.fillRect (fp);
    // fine horizontal brush grain
    {
        juce::Random rnd (7);
        for (int yy = 0; yy < (int) H; yy += 2)
        {
            const float a = 0.018f + rnd.nextFloat() * 0.028f;
            g.setColour ((yy & 2) ? juce::Colours::white.withAlpha (a)
                                  : juce::Colours::black.withAlpha (a * 0.7f));
            g.drawHorizontalLine (yy, fp.getX(), fp.getRight());
        }
    }

    // ---- mahogany wood end-cheeks ----
    auto drawWood = [&] (juce::Rectangle<float> r, bool leftSide)
    {
        juce::ColourGradient wg (dl::woodLite, r.getX(), 0, dl::woodDark, r.getRight(), 0, false);
        if (leftSide) wg = juce::ColourGradient (dl::woodDark, r.getX(), 0, dl::woodLite, r.getRight(), 0, false);
        g.setGradientFill (wg);
        g.fillRoundedRectangle (r, 8.0f);
        // grain
        juce::Random rnd (leftSide ? 11 : 29);
        for (int i = 0; i < 26; ++i)
        {
            const float gx = r.getX() + rnd.nextFloat() * r.getWidth();
            g.setColour (juce::Colours::black.withAlpha (0.05f + rnd.nextFloat() * 0.06f));
            g.drawLine (gx, r.getY() + 4, gx + (rnd.nextFloat() - 0.5f) * 6.0f, r.getBottom() - 4, 1.0f);
        }
        g.setColour (juce::Colour (0x55000000));
        g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    };
    drawWood ({ 0, 0, (float) woodW, H }, true);
    drawWood ({ W - woodW, 0, (float) woodW, H }, false);
    }  // end modern faceplate/wood

    // ---- header: DIGILORD GROOVEBOX on one line (big logo) ----
    juce::Rectangle<int> logo (woodW + 10, 4, 580, 58);
    g.setColour (dl::creamHi);               // black, blends with the rest of the top portion
    g.fillRoundedRectangle (logo.toFloat(), 4.0f);
    const int bx = logo.getX() + 14;
    const bool hdrClassic = (dl::skin == dl::Classic);
    const int hx = bx + (hdrClassic ? 40 : 0);                           // CLASSIC: shift the logo to the right
    juce::Font big = hdrClassic ? dl::classicFont (38.0f)                 // CLASSIC: bigger logo
                                : dl::divineFont (46.0f);                 // MODERN: bigger Divine logo face
    g.setColour (hdrClassic ? juce::Colours::black : juce::Colour (0xffe53935));  // CLASSIC Digilord black / MODERN red
    g.setFont (big);
    const juce::String title1 = hdrClassic ? dl::classicCase ("DIGILORD") : juce::String ("digilord");
    g.drawText (title1, hx, logo.getY() + 4, 340, 52, juce::Justification::left);
    const int w1 = big.getStringWidth (title1);
    const int gap = hdrClassic ? 8 : 16;                                 // CLASSIC: tight single-space gap
    juce::Font sub = hdrClassic ? dl::classicFont (31.0f)                 // GROOVEBOX a touch smaller than the logo
                                : juce::Font (juce::FontOptions().withHeight (15.0f)).boldened();
    g.setColour (juce::Colours::white);                                  // GROOVEBOX white
    g.setFont (sub);
    g.drawText (dl::classicCase ("GROOVEBOX"), hx + w1 + gap, logo.getY() + 4, 320, 52,
                hdrClassic ? juce::Justification::left : juce::Justification::centredLeft);
    // build stamp — version only (date dropped), green, under "A Digital Effects Company" (drawn below)
    g.setColour (dl::red);
    g.setFont (juce::Font (juce::FontOptions().withHeight (10.0f)).boldened());
    g.drawText (juce::String (DL_BUILD).upToFirstOccurrenceOf (" ", false, false),
                kDesignW - woodW - 320, 45, 310, 13, juce::Justification::right);
    // (top-bar BPM / SYNC readout removed)

    // SONG MODE pattern/state box outline + caption (controls themselves are child components)
    if (! rSongPatTop.isEmpty())
    {
        auto b = rSongPatTop.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillRoundedRectangle (b, 3.0f);
        g.setColour (dl::phos.withAlpha (0.5f));             g.drawRoundedRectangle (b, 3.0f, 1.0f);
        g.setColour (dl::phos.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        g.drawText (dl::classicCase ("PATTERN"), rSongPatTop.getX(), rSongPatTop.getY() - 11, rSongPatTop.getWidth(), 10, juce::Justification::centred);
    }
    if (! rSongStateCap.isEmpty())
    {
        g.setColour (dl::phos.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        g.drawText (dl::classicCase ("SAVE STATE"), rSongStateCap, juce::Justification::centred);
    }

    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (juce::FontOptions().withHeight (14.0f)).boldened());
    g.drawText ("DIGIPHEX ELECTRONICS", kDesignW - woodW - 320, 12, 310, 17,
                juce::Justification::right);
    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)));
    g.drawText ("A Digital Effects Company", kDesignW - woodW - 320, 30, 310, 14,
                juce::Justification::right);

    for (auto& p : gPanels) panelBox (g, p.r, p.title, p.tabW, p.leftOpen);

    // SIDECHAIN meter across the top of the cassette: label + segmented pump meter
    // (sidechain meter now lives on the cassette OLED — see TapeDisplay)

    // BREAKDOWN: XFADE caption over the crossfader encoder
    if (! rXfadeCap.isEmpty())
    {
        g.setColour (dl::ink);
        g.setFont (skinFont (9.0f, false));
        g.drawText (dl::classicCase ("XFADE"), rXfadeCap, juce::Justification::centred, false);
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
            g.drawText (dl::classicCase (cap.second), cap.first, juce::Justification::centred, false);

    // GENERATE sub-column heading (no tab; it is part of the piano roll)
    if (! rGenerate.isEmpty())
    {
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions().withHeight (13.0f)).boldened());
        g.drawText (dl::classicCase ("GENERATE"), rGenerate.getX(), rGenerate.getY(), rGenerate.getWidth(), 15,
                    juce::Justification::centred, false);
        if (! rDensCap.isEmpty())                        // "DENS" caption above the OFF/ON selector
        {
            g.setColour (dl::ink);                        // match the knob labels (getLabelFont: 11px, regular)
            g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)));
            g.drawText (dl::classicCase ("DENS"), rDensCap, juce::Justification::centred, false);
        }
    }

    // voice switch-selector captions — same font as the knob labels
    if (! synthCaps.empty())
    {
        g.setColour (dl::ink);
        g.setFont (skinFont (11.0f, false));   // match knob-label size (getLabelFont)
        for (auto& cap : synthCaps)
            if (! cap.first.isEmpty()) g.drawFittedText (dl::classicCase (cap.second), cap.first, juce::Justification::centred, 1, 0.6f);
    }

    // TRANSPOSE: red LED beside each bar (active bar lit, others dim)
    const int tActive = proc.uiTransposeIdx.load();
    for (int li = 0; li < (int) barLedRects.size(); ++li)
    {
        auto& r = barLedRects[li];
        const bool on = (li == tActive && proc.running.load());
        if (dl::skin == dl::Classic)
        {
            g.setColour (juce::Colours::white); g.fillEllipse (r.toFloat());
            g.setColour (juce::Colours::black);
            if (on) g.fillEllipse (r.toFloat()); else g.drawEllipse (r.toFloat(), 1.0f);
            continue;
        }
        g.setColour (juce::Colour (0xffff2a1a).withAlpha (on ? 0.5f : 0.12f));
        g.fillEllipse (r.toFloat().expanded (2.0f));
        g.setColour (on ? juce::Colour (0xffff5544) : juce::Colour (0xff6e1a14));
        g.fillEllipse (r.toFloat());
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawEllipse (r.toFloat(), 0.6f);
    }
    // TRANSPOSE sub-caption inside the ARP box
    if (! rTransposeCap.isEmpty())
    {
        g.setColour (dl::ink.withAlpha (0.7f));
        g.setFont (skinFont (10.0f));
        g.drawText (dl::classicCase ("TRANSPOSE SPEED"), rTransposeCap, juce::Justification::centred);
    }
    // DJ EQ: OLED display with a horizontal EQ curve over 10 live vertical level meters
    if (! rDjEqScreen.isEmpty())
    {
        auto s = rDjEqScreen.toFloat();
        g.setColour (dl::skin == dl::Classic ? dl::oledBg : juce::Colour (0xff09130f)); g.fillRoundedRectangle (s, 3.0f);
        g.setColour (dl::skin == dl::Classic ? juce::Colours::black : dl::phos.withAlpha (0.35f)); g.drawRoundedRectangle (s, 3.0f, 1.0f);
        auto in = rDjEqScreen.reduced (4);
        // 10 live vertical meters
        constexpr int NB = 10;
        const float bw = in.getWidth() / (float) NB;
        for (int b = 0; b < NB; ++b)
        {
            const float lv = juce::jlimit (0.0f, 1.0f, proc.djEqMeter[b].load());
            const float h  = lv * in.getHeight();
            g.setColour (dl::phos.withAlpha (0.5f));
            g.fillRect (juce::Rectangle<float> (in.getX() + b * bw + 1.0f, in.getBottom() - h, bw - 2.0f, h));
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
        g.setFont (skinFont (9.0f, false));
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
        g.setFont (skinFont (9.0f));
        const int kcx = rDJ.getCentreX(), kr = 22, ky = rDJ.getY() + 64;
        g.drawText ("LP", kcx - kr - 24, ky, 22, 12, juce::Justification::centredRight, false);
        g.drawText ("HP", kcx + kr + 2,  ky, 22, 12, juce::Justification::centredLeft,  false);
    }

    // MELODY VCO: SOURCE MIXER sub-heading, left-aligned to the VCO tab title
    if (! rSourceMixer.isEmpty())
    {
        g.setColour (dl::ink);
        g.setFont (skinFont (9.0f, false));
        g.drawText (dl::classicCase ("SOURCE MIXER"), rSourceMixer.getX() + 7, rSourceMixer.getY(),
                    rSourceMixer.getWidth() - 7, rSourceMixer.getHeight(), juce::Justification::centredLeft, false);
    }

    // FX section headings (REVERB / DELAY / GATE)
    {
        g.setColour (dl::skin == dl::Classic ? juce::Colours::black : juce::Colours::white);
        g.setFont (skinFont (12.0f));
        if (! rReverbHd.isEmpty()) g.drawText (dl::classicCase ("REVERB"), rReverbHd, juce::Justification::centredLeft, false);
        if (! rDelayHd .isEmpty()) g.drawText (dl::classicCase ("DELAY"),  rDelayHd,  juce::Justification::centredLeft, false);
        if (! rGateHd  .isEmpty()) g.drawText (dl::classicCase ("GATE"),   rGateHd,   juce::Justification::centredLeft, false);
    }

    // (PAGE caption is now a rollCap, aligned with SHIFT)

    // ARP pattern + custom-pattern captions
    g.setColour (dl::inkDim);
    g.setFont (skinFont (9.0f));
    if (! arpPatternBox.getBounds().isEmpty())
        g.drawText (dl::classicCase ("PATTERN"), arpPatternBox.getBounds().translated (0, -13).withHeight (12),
                    juce::Justification::centred, false);
    if (arpLeds != nullptr && arpLeds->isVisible() && ! arpLeds->getBounds().isEmpty())
        g.drawText (dl::classicCase ("CUSTOM PATTERN"), arpLeds->getBounds().translated (0, -13).withHeight (12),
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
        const int kk = locked ? ((((int) std::round (proc.apvts.getRawParameterValue ("master_key")->load())) % 12) + 12) % 12
                              : juce::jlimit (0, 11, proc.effectiveKey());
        const int ks = locked ? juce::jlimit (0, 4,  (int) std::round (proc.apvts.getRawParameterValue ("master_scale")->load()))
                              : juce::jlimit (0, 4,  proc.effectiveScale());
        const bool det = ! locked && proc.detectedKey.load() >= 0;
        g.setColour (juce::Colours::white.withAlpha (0.85f));   // white so the caption is readable
        g.setFont (juce::Font (juce::FontOptions().withHeight (8.0f)).boldened());
        g.drawText (locked ? "KEY / SCALE (LOCK)" : (det ? "KEY / SCALE (DET)" : "KEY / SCALE"), kb.removeFromTop (9.0f), juce::Justification::centred, false);
        g.setColour (juce::Colours::white);                     // white detected key + scale
        g.setFont (juce::Font (juce::FontOptions().withHeight (13.0f)).boldened());
        g.drawText (juce::String (kN[kk]) + "  " + kS[ks], kb, juce::Justification::centred, false);
    }

    // CHORD MODE readout (FREE / AUTO / DB), drawn large under the knob
    if (! rChordMode.isEmpty())
    {
        auto mb = rChordMode.toFloat();
        static const char* cm[3] = { "FREE", "AUTO", "DB" };
        const int mv = juce::jlimit (0, 2, (int) std::round (proc.apvts.getRawParameterValue ("chords_auto_chord")->load()));
        if (dl::skin == dl::Classic)
        {
            auto mbi = rChordMode;                                   // "low" sunken white info panel
            g.setColour (juce::Colours::white); g.fillRect (mbi);
            DigilordLookAndFeel::classicBevel (g, mbi, true);
            g.setColour (juce::Colours::black);
            g.setFont (dl::classicFont (juce::jmin (15.0f, (float) mbi.getHeight() * 0.68f)));
            g.drawText (dl::classicCase (cm[mv]), mbi, juce::Justification::centred, false);
        }
        else
        {
            g.setColour (dl::panel.darker (0.3f)); g.fillRoundedRectangle (mb, 4.0f);
            g.setColour (dl::border);              g.drawRoundedRectangle (mb, 4.0f, 1.0f);
            g.setColour (dl::orangeLit);
            g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).boldened());
            g.drawText (cm[mv], mb, juce::Justification::centred, false);
        }
    }

    // mixer row labels (gutter) + channel names
    if (! rMixer.isEmpty())
    {
        auto inner = rMixer.reduced (8); inner.removeFromTop (16);
        auto nameStrip = inner.removeFromTop (17);  // channel names at the TOP (above M/S)
        inner.removeFromBottom (31);              // mirror the reserved global-button bar (28 + 3)
        const int gx = inner.getX();              // gutter sits in the 30px removed by the layout
        auto cols = inner; cols.removeFromLeft (30);
        // Mirror the column layout's vertical math so each gutter label lines up with its row.
        const int y0 = inner.getY();              // == channel column top (col.reduced(2) -> +2)
        const int knobTop = y0 + 2 + 30 + 4;      // after M/S row (30) + gap (4)
        const int knobH   = (inner.getHeight() - 4 - 30 - 4) / 4;   // four equal knob cells
        const bool mxClassic = (dl::skin == dl::Classic);
        g.setColour (dl::inkDim);
        g.setFont (mxClassic ? dl::classicFont (16.0f) : juce::Font (juce::FontOptions().withHeight (10.2f)).boldened());   // +20%
        auto rowLbl = [&] (const char* t, int centreY)
        { g.drawFittedText (t, gx - 8, centreY - 10, 34, 20, juce::Justification::right, 1, 0.8f); };
        // "M S" row label dropped - the M and S switches are already labelled
        rowLbl ("REV", knobTop + knobH / 2);                      // REV knob row
        rowLbl ("DLY", knobTop + knobH + knobH / 2);              // DLY knob row
        rowLbl ("PAN", knobTop + 2 * knobH + knobH / 2);          // PAN knob row
        rowLbl ("VOL", knobTop + 3 * knobH + knobH / 2);          // VOL knob row
        // channel names at the top, DRUM order with MT (MidTom) added
        static const char* nm[14] = { "BD","SD","MT","RS","HC","CH","OH","CB","SMP","BASS","CHORDS","MEL","MEL2","SAMP" };
        const int cw = cols.getWidth() / 14;
        g.setColour (dl::ink);
        g.setFont (mxClassic ? dl::classicFont (14.0f) : juce::Font (juce::FontOptions().withHeight (10.5f)).boldened());
        for (int ch = 0; ch < 14; ++ch)
            g.drawFittedText (nm[ch], cols.getX() + ch * cw, nameStrip.getY() + 1, cw, 15, juce::Justification::centred, 1, 0.8f);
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
            g.setColour (dl::phos.withAlpha (0.85f));   // gray, matching the drum/SMP waveform
            for (int x = 0; x < wave.getWidth(); ++x)
            {
                const int pi = (int) ((double) x / wave.getWidth() * n);
                const float pk = proc.rollPeaks[juce::jlimit (0, n - 1, pi)].load();
                const float h = pk * half;
                g.drawVerticalLine (wave.getX() + x, midY - h, midY + h);
            }
        }
        else
        {
            g.setColour (dl::phos.withAlpha (0.5f));
            g.setFont (juce::Font (13.0f));
            g.drawText ("drop a sample anywhere on the roll to load the player", wave, juce::Justification::centred);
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

            // 4 hot-cue markers (coloured flags matching the vinyl cue buttons 1-4) - only in SMPLR mode
            static const juce::uint32 cueCol[4] = { 0xffe53935, 0xffffb300, 0xff43a047, 0xff1e88e5 };
            const bool smplrOn = proc.getParam ("scratch_smplr") > 0.5f;
            for (int ci = 0; smplrOn && ci < 4; ++ci)
            {
                const juce::String cid = "scratch_cue" + juce::String (ci + 1);
                const int mx = wave.getX() + (int) (juce::jlimit (0.0f, 1.0f, proc.getParam (cid.toRawUTF8())) * wave.getWidth());
                g.setColour (juce::Colour (cueCol[ci]));
                g.fillRect (mx - 1, wave.getY(), 2, wave.getHeight());
                g.fillRect (mx - 1, wave.getY(), 13, 13);                 // number flag
                g.setColour (juce::Colours::white);
                g.setFont (juce::Font (juce::FontOptions().withHeight (10.0f)).boldened());
                g.drawText (juce::String (ci + 1), mx - 1, wave.getY(), 13, 13, juce::Justification::centred);
            }

            // playback cursor: a white line sweeping the waveform while the sample sounds (or the SMPLR deck plays)
            float pp = proc.uiSamplePlayPos.load();
            const float smpPos = proc.uiScratchSmplrPos.load();
            if (smpPos >= 0.0f) pp = smpPos;
            if (pp >= 0.0f)
            {
                const int cxp = wave.getX() + (int) (juce::jlimit (0.0f, 1.0f, pp) * wave.getWidth());
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.fillRect (cxp - 1, wave.getY(), 2, wave.getHeight());
            }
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

        g.setColour (dl::oledBg);
        g.fillRect (rNotes);
        // shade the WHITE-key rows a touch lighter (dark gray) so you can tell which pitch-line you
        // are on from across the grid; black-key rows keep the plain OLED background.
        {
            const int shadeBase = rollViewBase[av];
            for (int i = 0; i < lanes; ++i)
            {
                const int pitch = shadeBase + (lanes - 1 - i);
                const int pc = ((pitch % 12) + 12) % 12;
                const bool white = (pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11);
                // CLASSIC: gray goes with the DARK (sharp) keys; MODERN keeps its wash on the white lanes
                const bool shadeThis = (dl::skin == dl::Classic) ? (! white) : white;
                if (shadeThis)
                {
                    // darker than the drum cells' own colour: these fill the whole row solid (no dark
                    // gaps between chiclets), so a lower, darker wash reads the same as the drum grid.
                    g.setColour (dl::skin == dl::Classic ? juce::Colour (0xffcccccc)
                                                         : juce::Colour (0xff2e323a).withAlpha (0.55f));
                    g.fillRect (juce::Rectangle<float> ((float) rNotes.getX(), rNotes.getY() + (float) i * lh,
                                                        (float) rNotes.getWidth(), lh));
                }
            }
        }
        // horizontal lane lines
        g.setColour (dl::phos.withAlpha (0.16f));
        for (int i = 1; i < lanes; ++i)
            g.drawHorizontalLine (rNotes.getY() + (int) ((float) i * lh), (float) rNotes.getX(), (float) rNotes.getRight());
        // vertical step lines
        for (int s = 0; s <= kSteps; ++s)
        {
            g.setColour (dl::phos.withAlpha ((s % 4 == 0) ? (s % 16 == 0 ? 0.45f : 0.30f) : 0.10f));
            g.drawVerticalLine (rNotes.getX() + (int) ((float) s * sw), (float) rNotes.getY(), (float) rNotes.getBottom());
        }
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
                    auto cc = juce::Rectangle<float> (rNotes.getX() + (float) s * sw,
                               rNotes.getY() + (float) cl * lh, w, lh).reduced (2.0f);
                    g.setColour (dl::orange.withAlpha (0.28f)); g.fillRoundedRectangle (cc, 2.0f);
                }

            const int lane = noteLane (n);
            if (lane < 0 || lane >= lanes) continue;            // off the visible range (scroll to see it)
            auto cell = juce::Rectangle<float> (rNotes.getX() + (float) s * sw,
                                                rNotes.getY() + (float) lane * lh, w, lh).reduced (2.0f);
            // BASS accented steps (second click) render blue; selected (ARROW mode) render purple;
            // everything else orange
            const bool accented = (av == 1) && proc.voiceAcc[av][off + s].load() > 0;
            const bool selected = rollSel.count (off + s) > 0;
            if (dl::skin == dl::Classic)
            {
                // CLASSIC: normal note = solid black; accent = hollow RED outline (selected stays solid black)
                if (accented && ! selected) { g.setColour (juce::Colour (0xffe53935)); g.drawRect (cell, 1.6f); }
                else                        { g.setColour (juce::Colours::black);       g.fillRect (cell); }
            }
            else if (accented && ! selected)
            {
                // ACCENT = hollow RED outline spanning the whole note (not a blue fill)
                g.setColour (juce::Colour (0xffe53935));
                g.drawRoundedRectangle (cell, 2.0f, 1.8f);
            }
            else
            {
                juce::Colour glow = dl::orange, body = dl::orangeLit;
                if (selected) { glow = juce::Colour (0xff8a3df0); body = juce::Colour (0xffb06bff); }
                g.setColour (glow.withAlpha (0.30f)); g.fillRoundedRectangle (cell.expanded (1.5f), 2.0f);
                g.setColour (body); g.fillRoundedRectangle (cell, 2.0f);
            }

            // CHORDS FREE mode: stacked chord notes, drawn solid like the primary
            if (av == 0)
                for (int k = 0; k < DigilordAudioProcessor::kChordPoly; ++k)
                {
                    const int e = proc.chordPoly[off + s][k].load();
                    if (e < 0) continue;
                    const int el = noteLane (e);
                    if (el < 0 || el >= lanes) continue;
                    auto ec = juce::Rectangle<float> (rNotes.getX() + (float) s * sw,
                                                      rNotes.getY() + (float) el * lh, w, lh).reduced (2.0f);
                    const juce::Colour pGlow = selected ? juce::Colour (0xff8a3df0) : dl::orange;     // chord tones follow the step's selection
                    const juce::Colour pBody = selected ? juce::Colour (0xffb06bff) : dl::orangeLit;
                    g.setColour (pGlow.withAlpha (0.30f)); g.fillRoundedRectangle (ec.expanded (1.5f), 2.0f);
                    g.setColour (pBody);                   g.fillRoundedRectangle (ec, 2.0f);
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
          g.setColour (dl::orange); g.fillRoundedRectangle (hr.toFloat(), 2.0f);
          g.setColour (juce::Colours::black.withAlpha (0.55f));
          for (int k = -1; k <= 1; ++k) g.drawVerticalLine (hr.getCentreX() + k * 3, (float) hr.getY() + 2, (float) hr.getBottom() - 2); }

        // keyboard keys (one per lane; black keys shaded). lane 0 = top = highest note
        static const bool blackKey[12] = { false,true,false,true,false,false,true,false,true,false,true,false };
        g.setColour (dl::oledBg); g.fillRect (rKeys);
        for (int i = 0; i < lanes; ++i)
        {
            const int semi = ((vbase + (kRollLanes - 1 - i)) % 12 + 12) % 12;   // note of this lane
            auto kr = juce::Rectangle<float> ((float) rKeys.getX(), rNotes.getY() + (float) i * lh, (float) rKeys.getWidth(), lh);
            if (dl::skin == dl::Classic)
                g.setColour (blackKey[semi] ? juce::Colour (0xff000000) : juce::Colour (0xffffffff));
            else
                g.setColour (blackKey[semi] ? juce::Colour (0xff202228) : juce::Colour (0xffd8dadf));
            g.fillRect (kr.reduced (0.0f, 0.5f));
            g.setColour (dl::border.withAlpha (0.5f));
            g.drawHorizontalLine ((int) kr.getY(), (float) rKeys.getX(), (float) rKeys.getRight());
            if (semi == 0)   // C key: big BLACK note+octave label, e.g. C3 (MIDI 60 = C3 -> oct = midi/12 - 2)
            {
                const int midi = vbase + (kRollLanes - 1 - i);
                const int oct  = midi / 12 - 2;
                auto kb = kr.reduced (0.5f);                               // use nearly the whole key
                // big + bold: glyphs almost touch the key's top and bottom border (height-driven,
                // capped so "C3" still fits the key width)
                const float fh = juce::jmin (kb.getHeight() * 1.45f, kb.getWidth() * 0.72f);
                juce::Font f (juce::FontOptions().withHeight (fh)); f.setBold (true);
                g.setColour (juce::Colours::black);
                g.setFont (f);
                g.drawText ("C" + juce::String (oct), kb, juce::Justification::centred, false);
            }
        }
        g.setColour (dl::phos.withAlpha (0.55f));
        g.drawRect (rNotes, 1);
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
                g.setColour (dl::orange.withAlpha (0.22f));
                g.fillRect (juce::Rectangle<float> (cx, (float) rNotes.getY(), sw, (float) rNotes.getHeight())
                                .getIntersection (rNotes.toFloat()));
            }
        }
        // ARROW-mode marquee selection box
        if (rollMarquee)
        {
            juce::Rectangle<int> box (juce::Point<int> (juce::jmin (rollMarqA.x, rollMarqB.x), juce::jmin (rollMarqA.y, rollMarqB.y)),
                                      juce::Point<int> (juce::jmax (rollMarqA.x, rollMarqB.x), juce::jmax (rollMarqA.y, rollMarqB.y)));
            box = box.getIntersection (rNotes);
            g.setColour (juce::Colour (0xffb06bff).withAlpha (0.18f)); g.fillRect (box);
            g.setColour (juce::Colour (0xffb06bff).withAlpha (0.90f)); g.drawRect (box, 1);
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
        // OLED screen — fill (and clip) a few px wider horizontally so the leftmost
        // column isn't sliced by the clip seam under fractional UI scaling (which left
        // a cut-off look + residual sliver when a left-edge trigger was cleared).
        auto oled = rGrid.expanded (3, 0);
        g.setColour (dl::oledBg);
        g.fillRect (oled);
        juce::Graphics::ScopedSaveState clipState (g);
        g.reduceClipRegion (oled);                     // horizontal breathing room; vertical stays tight
        // lane backgrounds (active lane a faint phosphor wash) + separators
        for (int lane = 0; lane < kDrumLanes; ++lane)
        {
            juce::Rectangle<float> laneR ((float) rGrid.getX(), rGrid.getY() + (float) lane * ch,
                                          (float) rGrid.getWidth(), ch);
            if (lane == activeDrum)
            {
                g.setColour (dl::phos.withAlpha (0.07f));
                g.fillRect (laneR);
            }
            g.setColour (dl::phos.withAlpha (0.12f));
            g.drawHorizontalLine ((int) laneR.getY(), (float) rGrid.getX(), (float) rGrid.getRight());
        }
        // (master playhead column is drawn LAST, on top of the cells, so it reads as a complete
        //  full-height bar across every row - see below.)
        // (POLYMETER per-lane darkening + per-lane playheads are drawn AFTER the cells, below.)
        // trigger cells (lit = orange phosphor with glow). Only the 8 drum rows have
        // cells; the SMP selector has no sequencer row (it opens its own slice grid).
        for (int lane = 0; lane < kDrumRows; ++lane)
        {
            auto* data = rowData (lane);
            for (int s = 0; s < kSteps; ++s)
            {
                auto cell = cellRect (lane, s);
                const bool red    = data[s].load() != 0;
                const bool classic = (dl::skin == dl::Classic);
                if (red)
                {
                    // RATCHET: a step split into N even sub-hits draws as N divided pieces. A FADING roll
                    // (value >= 100) draws as a single hit here and is overlaid across 4 cells below.
                    const int rraw = (lane < 8) ? proc.drumRatchet[lane][s].load() : 1;
                    const bool ghost = (rraw == DigilordAudioProcessor::kGhostRatchet);   // single quiet hit -> dim
                    const int rN = (rraw >= 100 || ghost) ? 1 : juce::jlimit (1, 8, rraw);
                    if (classic)
                    {
                        g.setColour (ghost ? juce::Colours::black.withAlpha (0.42f) : juce::Colours::black);   // ghost = faint
                        auto cr = cell.toFloat().reduced (1.0f);
                        if (rN <= 1) g.fillRect (cr);
                        else { const float gap = 1.6f; const float pw = (cr.getWidth() - gap * (rN - 1)) / (float) rN;
                               for (int k = 0; k < rN; ++k) g.fillRect (cr.getX() + (float) k * (pw + gap), cr.getY(), pw, cr.getHeight()); }
                    }
                    else
                    {
                        // glow expands only vertically + to the right/inside, never past the left column edge
                        auto glow = cell.toFloat().expanded (0.0f, 1.5f);
                        g.setColour (dl::orange.withAlpha (ghost ? 0.12f : 0.30f));
                        g.fillRoundedRectangle (glow, 2.0f);
                        g.setColour (ghost ? dl::orangeLit.withAlpha (0.45f) : dl::orangeLit);   // ghost note = dim hit
                        auto cr = cell.toFloat();
                        if (rN <= 1) g.fillRoundedRectangle (cr, 1.0f);
                        else { const float gap = 1.6f; const float pw = (cr.getWidth() - gap * (rN - 1)) / (float) rN;
                               for (int k = 0; k < rN; ++k) g.fillRoundedRectangle (cr.getX() + (float) k * (pw + gap), cr.getY(), pw, cr.getHeight(), 1.0f); }
                    }
                }
                else
                {
                    const bool beat = (s % 4 == 0);           // accent the downbeat columns
                    if (classic)
                    {
                        g.setColour (juce::Colours::white);
                        g.fillRect (cell.toFloat());
                        g.setColour (juce::Colours::black.withAlpha (beat ? 0.45f : 0.22f));
                        g.drawRect (cell.toFloat(), 0.6f);
                    }
                    else
                    {
                        g.setColour (juce::Colour (0xff3a3f47).withAlpha (beat ? 0.80f : 0.55f));
                        g.fillRoundedRectangle (cell.toFloat(), 1.5f);   // visible empty slot
                        g.setColour (dl::border.withAlpha (0.55f));
                        g.drawRoundedRectangle (cell.toFloat(), 1.5f, 0.7f);
                    }
                }
            }
        }
        // FADING ROLL overlay: a step encoded >= 100 plays 8 thirty-second notes across the next 4 steps
        // (one beat). Draw the 8 pieces spanning those 4 cells, stepping down in brightness to show the fade.
        for (int lane = 0; lane < kDrumRows && lane < 8; ++lane)
            for (int s = 0; s < kSteps; ++s)
                if (proc.drumRatchet[lane][s].load() >= 100 && rowData (lane)[s].load())
                {
                    const bool classic = (dl::skin == dl::Classic);
                    auto a = cellRect (lane, s);
                    auto b = cellRect (lane, juce::jmin (s + 3, kSteps - 1));
                    const float x0 = (float) a.getX(), y0 = (float) a.getY(), hgt = (float) a.getHeight();
                    const float wsp = (float) b.getRight() - x0;
                    const int N = 8; const float gap = 1.4f;
                    const float pw = (wsp - gap * (float) (N - 1)) / (float) N;
                    for (int k = 0; k < N; ++k)
                    {
                        const float al = juce::jmax (0.22f, std::pow (0.72f, (float) k));
                        g.setColour ((classic ? juce::Colours::black : dl::orangeLit).withAlpha (al));
                        if (classic) g.fillRect (x0 + (float) k * (pw + gap), y0 + 1.0f, pw, hgt - 2.0f);
                        else         g.fillRoundedRectangle (x0 + (float) k * (pw + gap), y0, pw, hgt, 1.0f);
                    }
                }
        // bar separators every 4 steps
        for (int b = 0; b <= kSteps; b += 4)
        {
            g.setColour (dl::phos.withAlpha (0.28f));
            g.drawVerticalLine (rGrid.getX() + (int) ((float) b * cw), (float) rGrid.getY(), (float) rGrid.getBottom());
        }
        g.setColour (dl::phos.withAlpha (0.55f));
        g.drawRect (rGrid, 1);
        // PER-LANE PLAYHEAD + POLYMETER: each lane plays at its OWN loop length. A lane shortened by
        // polymeter loops within its length and goes DARK beyond it (no marker); full-length lanes
        // share the main playhead that sweeps to the end. Matches the DSP: effLen = min(patLen, len).
        {
            static const char* lenIds[8] = { "kick_length","snare_length","midtom_length","rim_length",
                                             "clap_length","chat_length","ohat_length","cowbell_length" };
            const int  patLenP = juce::jlimit (1, kSteps, proc.uiDrumPatLen.load());
            const long sa = proc.seqAbsUi.load();
            for (int lane = 0; lane < kDrumLanes; ++lane)
            {
                int laneLen = kSteps;
                if (lane < 8) if (auto* lp = proc.apvts.getRawParameterValue (lenIds[lane]))
                    laneLen = juce::jlimit (1, kSteps, (int) std::round (lp->load()));
                const float ly = rGrid.getY() + (float) lane * ch;
                if (laneLen < kSteps)                                   // dark beyond the lane's polymeter length
                {
                    g.setColour (juce::Colours::black.withAlpha (0.6f));
                    g.fillRect (juce::Rectangle<float> (rGrid.getX() + (float) laneLen * cw, ly,
                                                        (float) (kSteps - laneLen) * cw, ch));
                }
                if (run)                                               // this lane's playhead at its own position
                {
                    const int effLen = juce::jmax (1, juce::jmin (patLenP, laneLen));
                    const int pos = (int) (((sa % effLen) + effLen) % effLen);
                    g.setColour (dl::orange.withAlpha (0.22f));
                    g.fillRect (juce::Rectangle<float> (rGrid.getX() + (float) pos * cw, ly, cw, ch));
                }
            }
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
        g.setColour (dl::orange);
        g.fillRoundedRectangle (hr.toFloat(), 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        for (int k = -1; k <= 1; ++k)
            g.drawVerticalLine (hr.getCentreX() + k * 3, (float) hr.getY() + 2, (float) hr.getBottom() - 2);

    }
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

// Every kit (CUSTOM included) edits the SAME shared drum grid - only the sound source changes with the kit.
std::atomic<int>* DigilordAudioProcessorEditor::editRowData (int lane) const
{
    return rowData (lane);
}

bool DigilordAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& fs)
{
    // MIDI files -> import into the piano roll (any melodic voice, roll view)
    if (! songView() && ! rRollGrid.isEmpty())
        for (auto& f : fs)
            if (f.endsWithIgnoreCase (".mid") || f.endsWithIgnoreCase (".midi")) return true;
    // accept audio drops on the SMP/break page, or anywhere while the SAMPLE instrument is selected
    const bool smpTarget = onSmpPage() || (activeVoice == kSampleVoice && ! songView());
    if (! smpTarget) return false;
    for (auto& f : fs)
        if (f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif") || f.endsWithIgnoreCase (".aiff")
            || f.endsWithIgnoreCase (".mp3") || f.endsWithIgnoreCase (".flac") || f.endsWithIgnoreCase (".ogg"))
            return true;
    return false;
}

void DigilordAudioProcessorEditor::filesDropped (const juce::StringArray& fs, int x, int y)
{
    if (fs.isEmpty()) return;
    const float inv = (float) kDesignW / (float) juce::jmax (1, getWidth());
    const juce::Point<int> p ((int) (x * inv), (int) (y * inv));
    // MIDI file dropped on the piano roll -> import the first 4 measures into the viewed voice
    if ((fs[0].endsWithIgnoreCase (".mid") || fs[0].endsWithIgnoreCase (".midi"))
        && ! songView() && ! rRollGrid.isEmpty() && rRollGrid.contains (p))
    {
        if (proc.loadMidiToVoice (juce::File (fs[0]), activeVoice))
        {
            // The dropped MIDI dictates the key: detect its key+scale and move the KEY (C-centred) and
            // SCALE readouts to it. The dropped notes themselves are left verbatim; setting the knob to the
            // detected key means the live transpose is 0, so they play exactly as dropped.
            proc.updateKeyDetection();
            const int dk = proc.detectedKey.load(), ds = proc.detectedScale.load();
            if (dk >= 0 && ds >= 0)
            {
                const int signedK = (dk <= 6) ? dk : dk - 12;             // C-centred: B->-1, D->+2, F#->+6
                if (auto* pk = proc.apvts.getParameter ("master_key"))   pk->setValueNotifyingHost (pk->convertTo0to1 ((float) signedK));
                if (auto* ps = proc.apvts.getParameter ("master_scale")) ps->setValueNotifyingHost (ps->convertTo0to1 ((float) ds));
            }
            resized(); repaintDesign (rRollGrid);
        }
        return;
    }
    // SAMPLE instrument: a drop ANYWHERE on the piano roll loads the player (no drop-zone strip)
    if (activeVoice == kSampleVoice && ! songView() && ! rRollGrid.isEmpty() && rRollGrid.contains (p))
    { proc.setRollSample (fs[0]); rollSampler.setPath (proc.getRollSample()); repaintDesign (rRollGrid); return; }
    if (! onSmpPage()) return;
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
    // muted dark-grey chrome. dl::phos is a COOL-WHITE (0xffd6e4ff), so using it for the
    // grid border/separators drew them as bright white lines; use a dark neutral instead.
    const juce::Colour smpGridLine (0xff3b424c);

    // ---- audition pads: ALWAYS shown (EDIT and GRID); one per slice, count follows DIV ----
    g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).boldened());
    for (int i = 0; i < div; ++i)
    {
        auto pr = smpPadRect (i).reduced (2).toFloat();
        const bool sel = (i == selSlice);
        g.setColour (dl::phos.withAlpha (sel ? 0.14f : 0.05f));            // black-ish, matches the custom-edit slots
        g.fillRoundedRectangle (pr, 3.0f);
        g.setColour (sel ? dl::orange : dl::phos.withAlpha (0.55f));       // frame: selected = orange, else grey
        g.drawRoundedRectangle (pr, 3.0f, sel ? 1.6f : 1.0f);
        g.setColour (juce::Colours::white);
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
        g.setColour (dl::phos.withAlpha (0.85f));
        for (int x = 0; x < main.getWidth(); ++x)
        {
            const int pi = juce::jlimit (0, n - 1, x * n / juce::jmax (1, main.getWidth()));
            const float pk = proc.breakPeaks[pi].load();
            g.drawVerticalLine (main.getX() + x, midY - pk * halfH, midY + pk * halfH);
        }
        g.setColour (dl::orange.withAlpha (0.75f));
        for (int d = 1; d < div; ++d)
            g.drawVerticalLine (main.getX() + (int) ((float) d / div * main.getWidth()),
                                (float) main.getY(), (float) main.getBottom());
        const float pp = proc.uiSmpLoopPos.load();
        if (pp >= 0.0f)
        { const float cx = main.getX() + pp * main.getWidth();
          g.setColour (juce::Colours::white.withAlpha (0.9f)); g.drawVerticalLine ((int) cx, (float) main.getY(), (float) main.getBottom()); }
        return;
    }

    // ---- GRID: slice step-grid, 8 rows visible. When DIV > 8 the extra slice rows are reached by
    //      SCROLLING (mouse wheel / two-finger). smpRowScroll is the first visible slice row. ----
    const int   gridRows = 8;
    smpRowScroll = juce::jlimit (0, juce::jmax (0, div - gridRows), smpRowScroll);   // keep valid as DIV changes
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
    const int selSliceRow = proc.uiSmpSelSlice.load();
    for (int r = 0; r < gridRows; ++r)
    {
        const int sliceRow = smpRowScroll + r;              // actual slice this visible row maps to
        if (sliceRow >= div) break;
        const float ry = main.getY() + r * rh;
        g.setColour (sliceRow == selSliceRow ? dl::orange.withAlpha (0.9f) : dl::ink.withAlpha (0.5f));
        g.drawText (juce::String (sliceRow + 1), main.getX() - 16, (int) ry, 14, (int) rh, juce::Justification::centredRight, false);
        for (int s = 0; s < kSteps; ++s)
            if (proc.smpCell[sliceRow][s].load())
            { auto cell = juce::Rectangle<float> (main.getX() + s * cw, ry, cw, rh).reduced (1.5f);
              g.setColour (dl::orangeLit); g.fillRoundedRectangle (cell, 2.0f); }
    }
    // scroll indicator inside the right edge when there are more slice rows than fit
    if (div > gridRows)
    {
        const float tx = (float) main.getRight() - 4.0f;
        g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRect (juce::Rectangle<float> (tx, (float) main.getY(), 3.0f, gh));
        const float th = juce::jmax (8.0f, gh * (float) gridRows / (float) div);
        const float ty = main.getY() + (gh - th) * (float) smpRowScroll / (float) juce::jmax (1, div - gridRows);
        g.setColour (dl::orange.withAlpha (0.9f)); g.fillRoundedRectangle (juce::Rectangle<float> (tx, ty, 3.0f, th), 1.5f);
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
    return { bx - 2, rGrid.getY() - 1, 12, 11 };      // grab tab sits at/right of the length boundary, clear of the last cell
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
    g.setColour (juce::Colour (0xff141414));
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
        g.setColour (isPlay ? dl::orangeLit : (filled ? dl::cream : dl::creamLo.withAlpha (0.6f)));
        g.fillRoundedRectangle (cell.toFloat(), 3.0f);
        g.setColour (isPlay ? dl::orange : dl::border.withAlpha (0.6f));
        g.drawRoundedRectangle (cell.toFloat(), 3.0f, isPlay ? 2.0f : 1.0f);

        auto ink = isPlay ? juce::Colours::white : dl::ink;
        // block index, top-left
        g.setColour (ink.withAlpha (0.7f));
        g.setFont (juce::Font (11.0f));
        g.drawText (juce::String (i + 1), cell.getX() + 4, cell.getY() + 2, 24, 13, juce::Justification::left);
        // saved-pattern NAME (or dash) centred in the upper portion; a tiny caret marks the dropdown
        auto nameArea = cell.withTrimmedBottom (cell.getHeight() * 2 / 5).reduced (6, 2);
        if (filled)
        {
            juce::String nm = proc.songName[i];
            if (nm.isEmpty()) nm = "PATTERN " + juce::String (pat);   // fallback for legacy numbered blocks
            float fh = 17.0f;
            juce::Font nf (fh, juce::Font::bold);
            while (fh > 9.0f && nf.getStringWidthFloat (nm) > (float) nameArea.getWidth())
            { fh -= 0.5f; nf = juce::Font (fh, juce::Font::bold); }
            g.setColour (ink);
            g.setFont (nf);
            g.drawFittedText (nm, nameArea, juce::Justification::centred, 2, 0.9f);
        }
        else
        {
            g.setColour (ink.withAlpha (0.8f));
            g.setFont (juce::Font (28.0f, juce::Font::bold));
            g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")), nameArea, juce::Justification::centred);
        }
        // dropdown caret, top-right
        { juce::Path car; auto cr = cell.getRight() - 12; auto cyr = cell.getY() + 6;
          car.addTriangle ((float) cr, (float) cyr, (float) cr + 7, (float) cyr, (float) cr + 3.5f, (float) cyr + 5);
          g.setColour (ink.withAlpha (0.5f)); g.fillPath (car); }
        // BARS / TIMES stacked along the bottom - font maximised so "TIMES + double digit" fits one line
        if (filled)
        {
            auto bot = cell.removeFromBottom (juce::jmin (48, cell.getHeight() / 2)).reduced (4, 1);
            auto r1 = bot.removeFromTop (bot.getHeight() / 2);
            auto r2 = bot;
            float fh = (float) juce::jmin (r1.getHeight(), 20);
            juce::Font f (fh, juce::Font::bold);
            while (fh > 8.0f && f.getStringWidthFloat ("TIMES 88") > (float) r1.getWidth())
            { fh -= 0.5f; f = juce::Font (fh, juce::Font::bold); }
            auto drawRow = [&] (juce::Rectangle<int> row, const char* label, int val)
            {
                g.setFont (juce::Font (fh, juce::Font::bold));
                g.setColour (ink.withAlpha (0.72f));
                g.drawText (label, row, juce::Justification::centredLeft, false);
                g.setColour (ink);
                g.drawText (juce::String (val), row, juce::Justification::centredRight, false);
            };
            drawRow (r1, "BARS",  bars);
            drawRow (r2, "TIMES", times);
        }
    }
    // play-to-end + loop buttons (right strip)
    auto drawBtn = [&] (juce::Rectangle<int> r, int myMode, const juce::String& glyph, const juce::String& cap, float glyphFont = 24.0f)
    {
        const bool on = (mode == myMode);
        g.setColour (on ? dl::orange : dl::cream);
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (dl::border);
        g.drawRoundedRectangle (r.toFloat(), 4.0f, 1.0f);
        g.setColour (on ? juce::Colours::white : dl::ink);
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

int DigilordAudioProcessorEditor::ctlIndex (const juce::String& id) const
{
    for (int i = 0; i < ctls.size(); ++i)
        if (juce::String (dlp::PARAMS[ctls[i]->def].id) == id) return i;
    return -1;
}

void DigilordAudioProcessorEditor::setChanMute (int ch, bool on, bool dry)
{
    if (ch < 0 || ch >= 14) return;
    proc.chanDryMute[ch].store (on && dry);           // purple only while muted
    if (auto* p = proc.apvts.getParameter (juce::String ("mixer_") + kEdMixBase[ch] + "_mute"))
        p->setValueNotifyingHost (on ? 1.0f : 0.0f);  // drives the mixer M button toggle via its attachment
}

// the five SYNTH mixer channels (bass, chords, melody, melody 2, sample) - drums are 0..8
static const int kSynthChans[5] = { 9, 10, 11, 12, 13 };

void DigilordAudioProcessorEditor::setAllSynthMute (bool on, bool dry)
{
    for (int ch : kSynthChans) setChanMute (ch, on, on && dry);
    refreshMuteColours();
}

void DigilordAudioProcessorEditor::setAllSynthSolo (bool on)
{
    for (int ch : kSynthChans)
        if (auto* p = proc.apvts.getParameter (juce::String ("mixer_") + kEdMixBase[ch] + "_solo"))
            p->setValueNotifyingHost (on ? 1.0f : 0.0f);
}

void DigilordAudioProcessorEditor::refreshMuteColours()
{
    auto setStrip = [this] (juce::Button* b, int ch)
    {
        if (b == nullptr) return;
        const bool dry = proc.chanDryMute[ch].load();
        const juce::String want = dry ? "mute_purple" : "mute";
        if (b->getProperties()["strip"].toString() != want) { b->getProperties().set ("strip", want); b->repaint(); }
    };
    for (int ch = 0; ch < 14; ++ch)
    {
        const int ci = ctlIndex ((juce::String ("mixer_") + kEdMixBase[ch] + "_mute").toRawUTF8());
        if (ci >= 0) setStrip (&ctls[ci]->button, ch);
    }
    // drums-group M (reflects the drum channels) + piano-roll M (reflects the viewed voice's channel)
    if (int di = ctlIndex ("drums_mute"); di >= 0) setStrip (&ctls[di]->button, 0);
    setStrip (&rollMuteBtn, 9);                         // piano-roll M = ALL synths: purple when DRY-muted
}

void DigilordAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    // ROLL: momentary snare-roll fill - held down = rolling, released = stop.
    if (e.eventComponent == &snareRollBtn)
    { proc.uiSnareRoll.store (true); snareRollBtn.setToggleState (true, juce::dontSendNotification); return; }

    // M buttons: LEFT = FULL (red) mute, RIGHT = DRY (purple) mute. Each click TOGGLES its own kind and the
    // button stays latched (down) until clicked again - the button itself no longer self-toggles, so there is
    // nothing to undo the state on mouse-up. Clicking the other kind switches straight to it.
    const bool rc = e.mods.isRightButtonDown();

    // ---- ABOUT / credits: click the "DIGIPHEX ELECTRONICS" header (top-right) ----
    if (e.eventComponent == this)
    {
        const float s = (float) getWidth() / (float) kDesignW;   // paint scales design->pixels by this
        const juce::Rectangle<int> aboutHit ((int) ((kDesignW - 34 - 320) * s), (int) (10 * s),
                                             (int) (310 * s), (int) (36 * s));
        if (aboutHit.contains (e.getEventRelativeTo (this).getPosition()))
        {
            const juce::String cpy = juce::String (juce::CharPointer_UTF8 ("\xC2\xA9"));   // ©
            const juce::String credits =
                  juce::String ("DIGILORD  ") + DL_BUILD + "\n"
                + cpy + " 2026 Digiphex Electronics\n\n"
                + "Built with JUCE (JUCE 8 Starter licence).\n\n"
                + "Juno-style chorus based on the Junologue Chorus,\n"
                + cpy + " 2020 Peter Allwin, used under the MIT License.\n\n"
                + "Modern (MDRN) time-stretching and pitch-shifting powered by\n"
                + "Signalsmith Audio. Licensed under the MIT License.\n\n"
                + "VST is a trademark of Steinberg Media Technologies GmbH,\n"
                + "registered in Europe and other countries.";
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                    "About DIGILORD", credits);
            return;
        }
    }

    if (e.eventComponent == &rollMuteBtn)
    {
        // ALL-SYNTHS mute. LEFT = FULL (red), RIGHT = DRY (purple, sends+FX only). Bass channel = group state.
        const bool muted = proc.apvts.getRawParameterValue (juce::String ("mixer_") + kEdMixBase[9] + "_mute")->load() > 0.5f;
        const bool dry   = proc.chanDryMute[9].load();
        const bool sameKind = muted && (dry == rc);               // clicking the kind that is already on -> release
        const bool on = ! sameKind;
        rollDryIntent = on && rc;
        rollMuteBtn.setToggleState (on, juce::dontSendNotification);
        setAllSynthMute (on, rc); return;
    }
    if (int di = ctlIndex ("drums_mute"); di >= 0 && e.eventComponent == &ctls[di]->button)
    {
        const bool muted = proc.apvts.getRawParameterValue ("drums_mute")->load() > 0.5f;
        const bool dry   = proc.chanDryMute[0].load();            // ch0 reflects the drum group
        const bool sameKind = muted && (dry == rc);
        const bool on = ! sameKind;
        drumsDryIntent = on && rc;                                // the cascade reads this when the param changes
        if (auto* p = proc.apvts.getParameter ("drums_mute")) p->setValueNotifyingHost (on ? 1.0f : 0.0f);
        refreshMuteColours(); return;
    }
    // right-click a hot cue -> fast BACKWARDS scratch to that marker (instead of an instant jump)
    for (int i = 0; i < 4; ++i)
        if (e.eventComponent == &scratchCueBtn[i] && e.mods.isRightButtonDown())
        {
            static const char* cueP[4] = { "scratch_cue1", "scratch_cue2", "scratch_cue3", "scratch_cue4" };
            proc.uiScratchCueSweep.store (proc.apvts.getRawParameterValue (cueP[i])->load());
            return;
        }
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
            static const char* cueIds[4] = { "scratch_cue1", "scratch_cue2", "scratch_cue3", "scratch_cue4" };
            const bool topFlags = (p.y - rRollGrid.getY()) < 16        // the cue flags live along the top edge
                                && proc.getParam ("scratch_smplr") > 0.5f;   // only when SMPLR markers are shown
            std::vector<H> hs;
            if (topFlags)
                for (int ci = 0; ci < 4; ++ci) hs.push_back ({ cueIds[ci], hx (cueIds[ci]) });
            else
            {
                hs.push_back ({ "sample_start", hx ("sample_start") });
                hs.push_back ({ "sample_end",   hx ("sample_end") });
                if (loopOn) { hs.push_back ({ "sample_loop_start", hx ("sample_loop_start") });
                              hs.push_back ({ "sample_loop_end",   hx ("sample_loop_end") }); }
            }
            int best = 0, bestD = 1 << 30;
            for (int i = 0; i < (int) hs.size(); ++i) { int d = std::abs (hs[i].x - p.x); if (d < bestD) { bestD = d; best = i; } }
            static const std::map<juce::String,int> hid = { {"sample_start",0},{"sample_end",1},{"sample_loop_start",2},{"sample_loop_end",3},
                                                            {"scratch_cue1",4},{"scratch_cue2",5},{"scratch_cue3",6},{"scratch_cue4",7} };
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
                proc.uiSmpSelSlice.store (sl); proc.uiSmpAudition.store (sl);
                if (sl < smpRowScroll) smpRowScroll = sl;                          // auto-scroll the grid so the
                else if (sl >= smpRowScroll + 8) smpRowScroll = sl - 8 + 1;        // selected slice's row is visible
                repaintDesign (rDrums);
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

    // grid step-length handle — grabbable along the whole boundary column height AND straddling the
    // boundary on both sides (~half a cell each way), so grabbing just left of the boundary (on the
    // last active cell) to pull it shorter is never mistaken for painting a row of triggers.
    auto gridHandleHit = [this] () -> juce::Rectangle<int> {
        if (rGrid.isEmpty()) return {};
        const float cw = (float) rGrid.getWidth() / (float) kSteps;
        const int   bx = rGrid.getX() + (int) ((float) juce::jlimit (1, kSteps, proc.uiDrumPatLen.load()) * cw);
        const int   pad = juce::jmax (7, (int) (cw * 0.5f));   // grab tolerance on EACH side of the boundary
        return juce::Rectangle<int> (bx - pad, rGrid.getY() - 2, pad * 2 + 2, rGrid.getHeight() + 4); };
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
            const bool ratchetable = (lane < 8);   // CUSTOM shares the grid, so ratchet works for it too
            // RIGHT-CLICK cycles the step: single -> GHOST (one hit at 50% velocity) ->
            // 32nd fading roll (encoded >=100) -> single.
            if (e.mods.isRightButtonDown() && ratchetable)
            {
                proc.pushDrumUndo();
                const int cur = proc.drumRatchet[lane][step].load();
                const int next = (cur >= 100) ? 1 : (cur >= 2) ? 108 : DigilordAudioProcessor::kGhostRatchet;   // single -> ghost -> roll -> single
                d[step].store (1);                                          // ensure the step is on
                proc.drumRatchet[lane][step].store (next);
                repaintDesign (rDrums);
                return;
            }
            proc.pushDrumUndo();                       // snapshot for UNDO before the edit (one per stroke)
            paintValue = d[step].load() ? 0 : 1;        // drag paints this value across cells
            paintingGrid = true;
            d[step].store (paintValue);
            if (ratchetable) proc.drumRatchet[lane][step].store (1);   // left-click = plain single hit
            repaintDesign (rDrums);
        }
        return;
    }
    // SONG MODE grid: click play/loop, or click a block then drag up/down to set
    // its pattern (top), bars (middle) or times (bottom). Intercepts the roll area.
    if (songView() && ! rRollGrid.isEmpty() && rRollGrid.contains (p))
    {
        auto toggleMode = [this] (int m) {
            proc.uiSongRun.store (proc.uiSongRun.load() == m ? 0 : m); repaintDesign (rRoll); };
        if (songRunBtnRect().contains (p))  { toggleMode (1); return; }
        if (songLoopBtnRect().contains (p)) { toggleMode (2); return; }
        for (int i = 0; i < DigilordAudioProcessor::kSongBlocks; ++i)
            if (songCellRect (i).contains (p))
            {
                const int pat = proc.songPat[i].load();
                const float fy = (float) (p.y - songCellRect (i).getY()) / (float) juce::jmax (1, songCellRect (i).getHeight());
                int field = (fy < 0.44f) ? 0 : (fy < 0.72f ? 1 : 2);
                if (pat < 1) field = 0;                       // empty block: only the pattern is assignable
                if (field == 0) { showSongBlockMenu (i); return; }   // top: pick a saved pattern by name
                songDragCell = i; songDragField = field; songDragY0 = (float) p.y;   // mid/bottom: drag BARS / TIMES
                songDragV0 = (field == 1 ? proc.songBars[i].load() : proc.songTimes[i].load());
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
        rollKeyDragArmed = ! songView();        // click + drag out the keyboard strip -> export this voice as MIDI
        rollKeyDragStart = p;
        return;
    }
    // piano roll: click a cell to place / clear a note, drag to paint
    auto rn = rollNotesRect();
    if (! rn.isEmpty() && rn.contains (p))
    {
        const bool hadSel = ! rollSel.empty();
        if (! rollPencil)
        {
            // ARROW / SELECT mode: click a note to select it (turns purple); Shift+click adds or
            // toggles; clicking empty space clears; dragging from empty rubber-bands a box. Selection
            // is by STEP, so a chord column (root + stacked notes) selects and moves as one.
            const float sw = (float) rn.getWidth() / (float) kSteps;
            const int   step = (int) ((p.x - rn.getX()) / sw);
            const int   av   = juce::jlimit (0, 4, activeVoice);
            const int   idx  = rollPageOffset() + step;
            const bool  shift = e.mods.isShiftDown();
            const int clickedPitch = rollNoteAtY (p.y);              // the pitch ROW the click landed on
            int onsetAt = -1;                                        // onset step of a note actually under the cursor
            if (step >= 0 && step < kSteps)
                for (int kk = idx; kk >= juce::jmax (0, idx - DigilordAudioProcessor::kRollSteps + 1); --kk)
                    if (proc.voiceSeq[av][kk].load() >= 0)
                    {
                        if (kk + juce::jmax (1, proc.voiceLen[av][kk].load()) > idx)   // a note's span covers this column
                        {
                            // Require the click to be ON the note's row (its pitch, or - for the chords
                            // voice - a stacked chord tone). Clicking empty space above/below a note in
                            // the same column must NOT select it; only a click on a note, or a marquee, does.
                            bool onRow = (proc.voiceSeq[av][kk].load() == clickedPitch);
                            if (! onRow && av == 0)
                                for (int c = 0; c < DigilordAudioProcessor::kChordPoly; ++c)
                                    if (proc.chordPoly[kk][c].load() == clickedPitch) { onRow = true; break; }
                            if (onRow) onsetAt = kk;
                        }
                        break;
                    }
            if (onsetAt >= 0)                                        // clicked a note -> select its step
            {
                if (! shift) rollSel.clear();
                if (shift && rollSel.count (onsetAt)) rollSel.erase (onsetAt);   // Shift toggles off
                else rollSel.insert (onsetAt);
                grabKeyboardFocus();
                repaintDesign (rRollGrid);
                return;
            }
            if (! shift) rollSel.clear();                           // empty space -> clear (unless adding) + marquee
            rollMarquee = true; rollMarqA = p; rollMarqB = p;
            grabKeyboardFocus();
            repaintDesign (rRollGrid);
            return;
        }
        rollSel.clear();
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

    // keyboard-strip drag-out: export the viewed voice's roll as a MIDI file into the host (Ableton etc.)
    if (rollKeyDragArmed && p.getDistanceFrom (rollKeyDragStart) > 10)
    {
        rollKeyDragArmed = false; auditioningKey = false; proc.uiAuditionNote.store (-1);
        static const char* vname[5] = { "Chords", "Bass", "Melody", "Mel2", "Sample" };
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile (juce::String ("Digilord ") + vname[juce::jlimit (0, 4, activeVoice)] + ".mid");
        if (proc.writeVoiceMidi (tmp, activeVoice))
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ tmp.getFullPathName() }, false, this);
        return;
    }
    if (auditioningKey) { const int nn = rollNoteAtY (p.y); if (nn >= 0) proc.uiAuditionNote.store (nn); return; }  // glide across keys

    if (rollMarquee) { rollMarqB = p; repaintDesign (rRollGrid); return; }   // ARROW: rubber-band select box

    if (sampleDragHandle >= 0 && ! rRollGrid.isEmpty())    // SAMPLE EDIT: drag a waveform handle
    {
        static const char* ids[8] = { "sample_start", "sample_end", "sample_loop_start", "sample_loop_end",
                                      "scratch_cue1", "scratch_cue2", "scratch_cue3", "scratch_cue4" };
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
                // Clear only SAME-pitch onsets the sustain swallows (they'd just retrigger the same note).
                // A DIFFERENT-pitch note under the tail is a SLIDE target (overlap = slide, like a TB-303) -
                // keep it, so dragging a note into another note makes a slide instead of deleting it.
                for (int k = rollDragOnset + 1; k < rollDragOnset + len; ++k)
                    if (proc.voiceSeq[av][k].load() == rollPaintPitch)
                    { proc.voiceSeq[av][k].store (-1); proc.voiceLen[av][k].store (1); proc.voiceAcc[av][k].store (0); }
                repaintDesign (rRollGrid);
            }
        }
    }
}

void DigilordAudioProcessorEditor::mouseUp (const juce::MouseEvent&)
{
    // ROLL released (anywhere) stops the snare-roll fill.
    if (proc.uiSnareRoll.load())
    { proc.uiSnareRoll.store (false); snareRollBtn.setToggleState (false, juce::dontSendNotification); }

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
                auto cellOf = [&] (int note) -> juce::Rectangle<int>
                {
                    const int lane = (kRollLanes - 1) - (note - rollViewBase[av]);
                    if (lane < 0 || lane >= kRollLanes) return {};
                    return { (int) (rn.getX() + s * sw), (int) (rn.getY() + lane * lh),
                             juce::jmax (1, (int) sw), juce::jmax (1, (int) lh) };
                };
                bool hit = box.intersects (cellOf (n));
                if (! hit && av == 0)                                   // chords: box touching ANY stacked tone selects the column
                    for (int k = 0; k < DigilordAudioProcessor::kChordPoly; ++k)
                    { const int e = proc.chordPoly[idx][k].load(); if (e >= 0 && box.intersects (cellOf (e))) { hit = true; break; } }
                if (hit) rollSel.insert (idx);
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
    draggingRollPitch = false; rollKeyDragArmed = false; songDragCell = -1; sampleDragHandle = -1;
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
    const int kP = DigilordAudioProcessor::kChordPoly;
    for (int idx : rollSel)
        if (idx >= 0 && idx < DigilordAudioProcessor::kRollSteps)
        { proc.voiceSeq[av][idx].store (-1); proc.voiceLen[av][idx].store (1); proc.voiceAcc[av][idx].store (0);
          if (av == 0) for (int k = 0; k < kP; ++k) proc.chordPoly[idx][k].store (-1); }   // chords: clear the stacked tones too
    rollSel.clear();
    repaintDesign (rRollGrid);
}

void DigilordAudioProcessorEditor::moveSelectedNotes (int dStep, int dPitch)
{
    const int av = juce::jlimit (0, 4, activeVoice);
    const int R  = DigilordAudioProcessor::kRollSteps;
    const int kP = DigilordAudioProcessor::kChordPoly;
    const bool chords = (av == 0);
    struct N { int idx, pitch, len, acc; std::vector<int> poly; };   // poly = stacked chord tones at this step
    std::vector<N> notes;
    for (int idx : rollSel)
        if (idx >= 0 && idx < R && proc.voiceSeq[av][idx].load() >= 0)
        {
            N n { idx, proc.voiceSeq[av][idx].load(), proc.voiceLen[av][idx].load(), proc.voiceAcc[av][idx].load(), {} };
            if (chords) for (int k = 0; k < kP; ++k) { const int e = proc.chordPoly[idx][k].load(); if (e >= 0) n.poly.push_back (e); }
            notes.push_back (std::move (n));
        }
    if (notes.empty()) return;
    for (auto& nn : notes)                                   // block the WHOLE move if any note (root or chord tone) would leave range
    {
        const int ns = nn.idx + dStep, np = nn.pitch + dPitch;
        if (ns < 0 || ns >= R || np < 0 || np > 127) return;
        for (int e : nn.poly) { const int ep = e + dPitch; if (ep < 0 || ep > 127) return; }
    }
    for (auto& nn : notes)                                   // lift all old notes first
    {
        proc.voiceSeq[av][nn.idx].store (-1); proc.voiceLen[av][nn.idx].store (1); proc.voiceAcc[av][nn.idx].store (0);
        if (chords) for (int k = 0; k < kP; ++k) proc.chordPoly[nn.idx][k].store (-1);
    }
    std::set<int> moved;
    for (auto& nn : notes)                                   // write them at the shifted position
    {
        const int ni = nn.idx + dStep;
        proc.voiceSeq[av][ni].store (nn.pitch + dPitch);
        proc.voiceLen[av][ni].store (nn.len);
        proc.voiceAcc[av][ni].store (nn.acc);
        if (chords) { int k = 0; for (int e : nn.poly) if (k < kP) proc.chordPoly[ni][k++].store (e + dPitch); }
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
        return;
    }
    // SMP sequence grid: scroll through the slice rows when DIV > 8 (two-finger / wheel)
    if (onSmpPage() && proc.apvts.getRawParameterValue ("break_grid_mode")->load() < 0.5f && smpMainArea().contains (p))
    {
        const int div = juce::jlimit (1, DigilordAudioProcessor::kSmpSlices, (int) std::round (proc.apvts.getRawParameterValue ("break_divisions")->load()));
        const int d   = (w.deltaY >= 0.0f ? 1 : -1) * juce::jmax (1, juce::roundToInt (std::abs (w.deltaY) * 3.0f));
        smpRowScroll = juce::jlimit (0, juce::jmax (0, div - 8), smpRowScroll + d);     // wheel up -> higher slice numbers
        repaintDesign (rDrums);
    }
}

void DigilordAudioProcessorEditor::timerCallback()
{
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
    // KEY DETECTION -> MASTER: the key is detected from the MELODY track (see updateKeyDetection). When
    // that detected key/scale CHANGES (you drew, recorded or dropped a new melody), move the KEY
    // (C-centred) + SCALE readouts to it - in ANY lock state, so "the key and scale read out what I
    // played in". It only follows on a CHANGE, so turning the KEY knob by hand is not fought (the detected
    // key stays put, so the turn becomes a live transpose instead of snapping back).
    {
        const int dk = proc.detectedKey.load();
        const int ds = proc.detectedScale.load();
        if (dk >= 0 && ds >= 0 && (dk != lastDetKey || ds != lastDetScale))
        {
            lastDetKey = dk; lastDetScale = ds;
            const int signedK = (dk <= 6) ? dk : dk - 12;               // C-centred signed key (B->-1, D->+2)
            if (auto* pk = proc.apvts.getParameter ("master_key"))   pk->setValueNotifyingHost (pk->convertTo0to1 ((float) signedK));
            if (auto* ps = proc.apvts.getParameter ("master_scale")) ps->setValueNotifyingHost (ps->convertTo0to1 ((float) ds));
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
            // flip the keycap label at the slide midpoint: it names the deck it switches TO (opposite of the tab)
            const char* want = scratchSlide > 0.5f ? "TAPE" : "VINYL";
            if (scratchToggle.getButtonText() != want) scratchToggle.setButtonText (want);
            resized();
        }
        proc.uiScratchShown.store (scratchSlide > 0.5f);   // influence cuts off as the deck slides away
        const bool autoGate = proc.uiScratchAutoGate.load();
        const bool autoScr  = proc.getParam ("scratch_auto_scratch") > 0.5f;
        scratchDisplay.setEffectActive (autoGate || autoScr || proc.uiScratchGrabbed.load() || proc.getParam ("scratch_grab") > 0.5f);
        // AUTO SCRATCH / B buttons stay in sync through their parameter attachments (host + preset safe).
        // B now works in every mode, so it is always enabled.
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
    // RUN/PLAY can be engaged by SONG MODE (launch from a stopped transport) - mirror it on the button
    if (runButton.getToggleState() != proc.uiRun.load())
        runButton.setToggleState (proc.uiRun.load(), juce::dontSendNotification);
    // piano-roll M/S (ALL synths): lit only when EVERY synth channel is muted / soloed (tracks mixer edits)
    { bool allM = true, allS = true;
      for (int ch : { 9, 10, 11, 12, 13 })
      { if (proc.apvts.getRawParameterValue (juce::String ("mixer_") + kEdMixBase[ch] + "_mute")->load() < 0.5f) allM = false;
        if (proc.apvts.getRawParameterValue (juce::String ("mixer_") + kEdMixBase[ch] + "_solo")->load() < 0.5f) allS = false; }
      if (rollMuteBtn.getToggleState() != allM) rollMuteBtn.setToggleState (allM, juce::dontSendNotification);
      if (rollSoloBtn.getToggleState() != allS) rollSoloBtn.setToggleState (allS, juce::dontSendNotification); }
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
    // CHORDS / BASS / MELODY / MELODY 2: write into the SELECTED synth's shared pool, mapping this
    // part's (part,type) namespace onto the pool's prefix (identity map on the part's native synth)
    if (v >= 0 && v <= 3)
    { const int ty = proc.partSynthType (v); return proc.exportVoicePresetMapped (enginePrefix (v, ty), poolPrefixFor (ty)); }
    return proc.exportVoicePreset (v);
}
static bool dlImportFor (DigilordAudioProcessor& proc, int v, const juce::String& t)
{
    if (v == 5) return proc.importDrumPatternFile (t);
    if (v == 6) return proc.importRollPattern (t);
    if (v == 7) return proc.importDeviceState (t);
    // CHORDS / BASS / MELODY / MELODY 2: load from the SELECTED synth's shared pool, mapping the pool's
    // prefix onto this part's (part,type) namespace (identity map on the part's native synth)
    if (v >= 0 && v <= 3)
    { const int ty = proc.partSynthType (v); return proc.importVoicePresetMapped (poolPrefixFor (ty), enginePrefix (v, ty), t); }
    return proc.importVoicePreset (v, t);
}

juce::File DigilordAudioProcessorEditor::voicePresetsDir (int v)
{
    // CHORDS / BASS / MELODY / MELODY 2 browse the SELECTED synth's shared pool (POLY->Chords,
    // MONO->Melody, TRANSISTOR->Bass), so the always-visible preset dropdown shows that synth's presets.
    if (v >= 0 && v <= 3) v = poolDirFor (proc.partSynthType (v));
    static const char* vn[8] = { "Chords", "Bass", "Melody", "Melody2", "Sample", "Drums", "Roll", "States" };
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("DIGILORD").getChildFile ("Presets").getChildFile (vn[juce::jlimit (0, 7, v)]);
    dir.createDirectory();
    return dir;
}

// Show the patch name for a part's CURRENTLY selected synth on the tab (parts 0-3), remembering
// each synth's last patch so cycling synths back and forth restores the right name.
void DigilordAudioProcessorEditor::refreshSynthPresetName (int v)
{
    if (v < 0 || v > 3) return;
    const int ty = proc.partSynthType (v);
    presetCurName[v] = presetNamePerSynth[v][ty];
    presetNameBtn[v].setButtonText (presetCurName[v]);
    proc.uiPresetName[v] = presetCurName[v];
}

void DigilordAudioProcessorEditor::applyPresetFile (int v, const juce::File& f)
{
    if (! f.existsAsFile()) return;
    if (dlImportFor (proc, v, f.loadFileAsString()))
    {
        presetCurName[v] = f.getFileNameWithoutExtension();
        presetNameBtn[v].setButtonText (presetCurName[v]);
        if (v >= 0 && v <= 3) presetNamePerSynth[v][proc.partSynthType (v)] = presetCurName[v];   // remember per synth
        if (v < 7) proc.uiPresetName[v] = presetCurName[v];   // mirror to the processor so it rides in the save state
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
            if (v >= 0 && v <= 3) presetNamePerSynth[v][proc.partSynthType (v)] = presetCurName[v];   // remember per synth
            if (v < 7) proc.uiPresetName[v] = presetCurName[v];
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

// SONG MODE: pick a saved whole-device STATE preset (by name) for an arrangement block. The chosen
// file is parsed once into the block's in-memory song slot so bar-line switching stays instant.
void DigilordAudioProcessorEditor::showSongBlockMenu (int block)
{
    const juce::String wild = "*." + juce::String (dlPresetExt (kStatePreset));
    auto dir = voicePresetsDir (kStatePreset);
    const juce::String cur = proc.songName[block];
    juce::PopupMenu m;
    auto fileMap = std::make_shared<std::map<int, juce::File>> ();
    int id = 100;
    for (auto& f : dir.findChildFiles (juce::File::findFiles, false, wild))
    { m.addItem (id, f.getFileNameWithoutExtension(), true, f.getFileNameWithoutExtension() == cur); (*fileMap)[id++] = f; }
    for (auto& sub : dir.findChildFiles (juce::File::findDirectories, false))
    {
        auto files = sub.findChildFiles (juce::File::findFiles, false, wild);
        if (files.isEmpty()) continue;
        juce::PopupMenu sm;
        for (auto& f : files) { sm.addItem (id, f.getFileNameWithoutExtension(), true, f.getFileNameWithoutExtension() == cur); (*fileMap)[id++] = f; }
        m.addSubMenu (sub.getFileName(), sm);
    }
    if (fileMap->empty()) m.addItem (1, "(no saved patterns \xe2\x80\x94 save a STATE preset first)", false);
    m.addSeparator();
    m.addItem (2, "Clear block", proc.songPat[block].load() >= 1);

    auto topBar = songCellRect (block).withHeight (16);   // the little bar at the top of the block (where you click)
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (topBar))
                                               .withMinimumWidth (juce::jmax (120, songCellRect (block).getWidth())),
        [this, block, fileMap] (int r)
        {
            if (r == 2) { proc.songPat[block].store (0); proc.songName[block].clear(); repaintDesign (rRoll); return; }
            auto it = fileMap->find (r);
            if (it == fileMap->end()) return;
            auto f = it->second;
            if (proc.loadStatePresetIntoSongSlot (block + 1, f.loadFileAsString()))
            {
                proc.songPat[block].store (block + 1);
                if (proc.songBars [block].load() < 1) proc.songBars [block].store (1);
                if (proc.songTimes[block].load() < 1) proc.songTimes[block].store (1);
                proc.songName[block] = f.getFileNameWithoutExtension();
                repaintDesign (rRoll);
            }
        });
}
