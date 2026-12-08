#include "PluginEditor.h"

namespace {
    // piano-roll selector order (matches the Max device): CHORDS / BASS / MELODY / MEL 2
    const char* kVoiceSection[4] = { "Chords", "Bass", "Melody", "Melody 2" };
    const char* kVoiceLabel  [4] = { "CHORDS", "BASS", "MELODY", "MEL 2" };
    const char* kDrumSection [8] = { "Kick","Rim","Snare","Clap","C.Hat","O.Hat","Cowbell","Break" };
    const char* kDrumLabel   [8] = { "KICK","RIM","SNARE","CLAP","C.HAT","O.HAT","COWB","BRK" };

    bool isVoice (const juce::String& s)
    { for (auto* v : kVoiceSection) if (s == v) return true; return false; }
    bool isDrum (const juce::String& s)
    { for (auto* d : kDrumSection) if (s == d) return true; return false; }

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

    // crossfader
    xfader.setSliderStyle (juce::Slider::LinearVertical);
    xfader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (xfader);
    xfadeAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, "xfade", xfader);

    // voice selector (in the piano-roll header)
    for (int i = 0; i < 4; ++i)
    {
        auto* b = new juce::TextButton (kVoiceLabel[i]);
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonColourId, dl::blue);
        b->onClick = [this, i] { activeVoice = i; updateVisibility(); resized(); repaint(); };
        addAndMakeVisible (b);
        voiceSel.add (b);
    }
    // drum selector
    for (int i = 0; i < 8; ++i)
    {
        auto* b = new juce::TextButton (kDrumLabel[i]);
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { activeDrum = i; updateVisibility(); resized(); repaint(); };
        addAndMakeVisible (b);
        drumSel.add (b);
    }

    runButton.setClickingTogglesState (true);
    runButton.setColour (juce::TextButton::buttonColourId, dl::blue);
    runButton.setColour (juce::TextButton::buttonOnColourId, dl::green);
    runButton.onClick = [this] { proc.uiRun.store (runButton.getToggleState()); };
    addAndMakeVisible (runButton);

    setSize (1600, 1236);
    updateVisibility();
    startTimerHz (30);
}

DigilordAudioProcessorEditor::~DigilordAudioProcessorEditor() { setLookAndFeel (nullptr); }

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
            c->button.setColour (juce::TextButton::buttonOnColourId, dl::orange);
            addAndMakeVisible (c->button);
            c->ba = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
                proc.apvts, d.id, c->button);
        }
        else
        {
            c->slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
            c->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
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

std::vector<int> DigilordAudioProcessorEditor::group (const char* section, const char* grp) const
{
    std::vector<int> out;
    for (int i = 0; i < ctls.size(); ++i)
    {
        const auto& d = dlp::PARAMS[ctls[i]->def];
        if (juce::String (d.section) != section) continue;
        if (grp && juce::String (d.group) != grp) continue;
        out.push_back (i);
    }
    return out;
}

void DigilordAudioProcessorEditor::updateVisibility()
{
    const juce::String av = kVoiceSection[activeVoice];
    const juce::String ad = kDrumSection[activeDrum];
    for (auto* c : ctls)
    {
        const juce::String s = dlp::PARAMS[c->def].section;
        bool vis = true;
        if (isVoice (s)) vis = (s == av);
        else if (isDrum (s)) vis = (s == ad);
        c->slider.setVisible (vis && ! c->isButton);
        c->label .setVisible (vis && ! c->isButton);
        c->button.setVisible (vis && c->isButton);
    }
    for (int i = 0; i < voiceSel.size(); ++i)
        voiceSel[i]->setColour (juce::TextButton::buttonColourId,
                                i == activeVoice ? dl::orange : dl::blue);
    for (int i = 0; i < drumSel.size(); ++i)
        drumSel[i]->setColour (juce::TextButton::buttonColourId,
                               i == activeDrum ? dl::orange : dl::blue);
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
            auto lbl = cell.removeFromBottom (11);
            const int sz = juce::jmin (juce::jmin (cell.getWidth(), cell.getHeight()), 44);
            c->slider.setBounds (juce::Rectangle<int> (0, 0, sz, sz).withCentre (cell.getCentre()));
            c->label.setBounds (lbl);
        }
    }
}

void DigilordAudioProcessorEditor::resized()
{
    gPanels.clear();
    const int top = 66;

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
            layoutGroup (gs[k], body, juce::jmax (1, juce::jmin (3, (int) gs[k].size())));
            x += w;
        }
    };

    // TEMPO / MEAS VFD lives in the header (drawn in paint)
    rTempo = { 338, 6, 346, 54 };

    // ===== ROW 1: DRUMS | ARP | MASTER =====
    rDrums = { 40, top, 1000, 316 };
    gPanels.push_back ({ rDrums, "DRUMS" });
    {
        auto inner = rDrums.reduced (8); inner.removeFromTop (16);
        layoutGroup (group ("Drums"), inner.removeFromRight (118), 2);     // pattern/store/clear/reset/gen
        layoutGroup (group (kDrumSection[activeDrum]), inner.removeFromRight (300), 5);
        auto selCol = inner.removeFromRight (58);
        for (int i = 0; i < 8; ++i) drumSel[i]->setBounds (selCol.getX(), selCol.getY() + i * 30, 54, 26);
        layoutGroup (group ("Drum"), inner.removeFromTop (36), 4);          // kit / edit / drive / accent
        rGrid = inner.reduced (2);
    }
    layBox ("ARP",    { 1048, top, 230, 316 }, group ("Arp"), 2);
    layBox ("MASTER", { 1286, top, 274, 316 }, group ("Master"), 2);

    // ===== ROW 2: PIANO ROLL | GENERATE | RUN | FX =====
    rRoll = { 40, top + 324, 820, 266 };
    gPanels.push_back ({ rRoll, "PIANO ROLL" });
    {
        auto inner = rRoll.reduced (8); inner.removeFromTop (16);
        auto selR = inner.removeFromTop (24);
        const int bw = (selR.getWidth() - 12) / 4;
        for (int i = 0; i < 4; ++i) voiceSel[i]->setBounds (selR.getX() + i * (bw + 3), selR.getY(), bw, 22);
        layoutGroup (group ("Roll"), inner.removeFromLeft (120), 2);
        layoutGroup (group ("Song"), inner.removeFromBottom (30), juce::jmax (1, (int) group ("Song").size()));
        rRollGrid = inner.reduced (2);
    }
    layBox ("GENERATE", { 868, top + 324, 154, 266 }, grp ("Generate", { "Record" }), 2);
    gPanels.push_back ({ { 1030, top + 324, 96, 130 }, "" });
    runButton.setBounds (1042, top + 352, 72, 70);
    layBox ("FX", { 1134, top + 324, 426, 266 }, group ("FX"), 4);

    // ===== ROW 3: VOICE (one wide strip) | DJ FILTER | TRANSPOSE / TIME =====
    rVoice = { 40, top + 598, 1058, 250 };
    gPanels.push_back ({ rVoice, juce::String (kVoiceLabel[activeVoice]) + " SYNTH" });
    { auto b = rVoice.reduced (6); b.removeFromTop (16);
      layVoiceBand (b, { {"HEADER",""}, {"MOD","MODULATOR"}, {"OSC","VCO / SOURCE"},
                         {"FILTER","VCF"}, {"ENV","ENV"}, {"AMP","VCA"} }); }
    layBox ("DJ FILTER", { 1106, top + 598, 180, 250 }, group ("DJ"), 1);
    layBox ("TRANSPOSE", { 1294, top + 598, 266, 120 }, group ("Transpose"), 3);
    layBox ("TIME",      { 1294, top + 726, 266, 122 }, group ("Time"), 1);

    // ===== ROW 4: MIXER | TAPE | SIDECHAIN + BREAKDOWN =====
    rMixer = { 40, top + 856, 1000, 290 };
    gPanels.push_back ({ rMixer, "MIXER" });
    {
        static const char* chans[12] = { "Kick","Rim","Snare","Clap","C.Hat","O.Hat",
                                          "Cowbell","Bass","Chords","Melody","Melody 2","Break" };
        auto inner = rMixer.reduced (8); inner.removeFromTop (16);
        const int n = 12, cw = inner.getWidth() / n;
        for (int ch = 0; ch < n; ++ch)
        {
            juce::Rectangle<int> col (inner.getX() + ch * cw, inner.getY(), cw, inner.getHeight());
            std::vector<int> mi;
            juce::String pref = juce::String ("Mixer ") + chans[ch] + " ";
            for (int i = 0; i < ctls.size(); ++i)
            {
                const juce::String nm = dlp::PARAMS[ctls[i]->def].name;
                if (! nm.startsWith (pref)) continue;
                const juce::String attr = nm.substring (pref.length());
                if (attr == "Mute" || attr == "Solo" || attr == "Reverb"
                    || attr == "Delay" || attr == "Pan" || attr == "Volume")
                    mi.push_back (i);
            }
            layoutGroup (mi, col.reduced (1), 1);
        }
    }
    layBox ("TAPE", { 1048, top + 856, 300, 290 }, group ("Tape"), 2);
    layBox ("SIDECHAIN", { 1356, top + 856, 204, 140 }, group ("Sidechain"), 2);
    rXfade = { 1356, top + 1000, 204, 146 };
    gPanels.push_back ({ rXfade, "BREAKDOWN" });
    {
        auto inner = rXfade.reduced (8); inner.removeFromTop (16);
        layoutGroup (group ("Xfade"), inner.removeFromBottom (40), juce::jmax (1, (int) group ("Xfade").size()));
        xfader.setBounds (inner.withSizeKeepingCentre (28, inner.getHeight() - 8));
    }

    updateVisibility();
}

//==============================================================================
void DigilordAudioProcessorEditor::panelBox (juce::Graphics& g, juce::Rectangle<int> r,
                                             const juce::String& title)
{
    // section engraved into the brushed-silver faceplate: faint fill + a dark
    // scribe line with a light highlight just inside it (routed-groove look)
    auto rf = r.toFloat();
    g.setColour (dl::cream.brighter (0.03f));
    g.fillRoundedRectangle (rf, 4.0f);
    g.setColour (juce::Colour (0xfff0f0ec).withAlpha (0.6f));
    g.drawRoundedRectangle (rf.reduced (1.2f), 4.0f, 1.0f);   // inner highlight
    g.setColour (juce::Colour (0xff7d7d78));
    g.drawRoundedRectangle (rf.reduced (0.3f), 4.0f, 1.0f);   // scribe line

    if (title.isNotEmpty())
    {
        // black header block with light text (like the device's labels)
        juce::Font f (juce::FontOptions().withHeight (10.0f));
        f = f.boldened();
        const int tw = juce::jmin (r.getWidth() - 10, title.length() * 7 + 14);
        juce::Rectangle<int> hdr (r.getX() + 5, r.getY() + 4, tw, 14);
        g.setColour (dl::panel);
        g.fillRoundedRectangle (hdr.toFloat(), 2.0f);
        g.setColour (dl::headerInk);
        g.setFont (f);
        g.drawText (title, hdr, juce::Justification::centred, false);
    }
}

void DigilordAudioProcessorEditor::paint (juce::Graphics& g)
{
    const int woodW = 34;
    const float W = (float) getWidth(), H = (float) getHeight();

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

    // ---- header: DIGILORD logo block + TEMPO VFD + MicroComposer ----
    juce::Rectangle<int> logo (woodW + 10, 6, 300, 54);
    g.setColour (dl::panel);
    g.fillRoundedRectangle (logo.toFloat(), 4.0f);
    g.setColour (dl::headerInk);
    g.setFont (juce::Font (juce::FontOptions().withHeight (30.0f)).boldened());
    g.drawText ("DIGILORD", logo.getX() + 12, logo.getY() + 4, logo.getWidth() - 20, 30, juce::Justification::left);
    g.setColour (juce::Colour (0xffb8b2a4));
    g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).italicised());
    g.drawText ("Music Programmer", logo.getX() + 14, logo.getBottom() - 16, 200, 12, juce::Justification::left);

    g.setColour (juce::Colour (0xff55554f));
    g.setFont (juce::Font (juce::FontOptions().withHeight (13.0f)).italicised());
    g.drawText ("MicroComposer  -  VST3 / AU", getWidth() - woodW - 260, 20, 250, 18,
                juce::Justification::right);

    // TEMPO / MEAS·BEAT·STEP VFD
    if (! rTempo.isEmpty())
    {
        g.setColour (juce::Colour (0xff0a0e0a));
        g.fillRoundedRectangle (rTempo.toFloat(), 3.0f);
        g.setColour (juce::Colour (0xff35e0b0));   // teal VFD
        g.setFont (juce::Font (juce::FontOptions().withHeight (28.0f)).boldened());
        g.drawText ("120.0", rTempo.getX() + 14, rTempo.getY() + 2, 130, 34, juce::Justification::centredLeft);
        g.setFont (juce::Font (juce::FontOptions().withHeight (24.0f)).boldened());
        g.drawText ("-.-.-", rTempo.getX() + 170, rTempo.getY() + 2, 150, 34, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff1c6b55));
        g.setFont (juce::Font (juce::FontOptions().withHeight (8.0f)));
        g.drawText ("TEMPO", rTempo.getX() + 14, rTempo.getBottom() - 13, 60, 10, juce::Justification::centredLeft);
        g.drawText ("MEAS  BEAT  STEP", rTempo.getX() + 170, rTempo.getBottom() - 13, 150, 10, juce::Justification::centredLeft);
    }

    for (auto& p : gPanels) panelBox (g, p.r, p.title);

    // piano-roll grid (empty lanes for now; sequencing wires in a later phase)
    if (! rRollGrid.isEmpty())
    {
        g.setColour (juce::Colour (0xfff3efe4));
        g.fillRect (rRollGrid);
        const int lanes = 12;
        const float lh = (float) rRollGrid.getHeight() / (float) lanes;
        g.setColour (juce::Colour (0xffcbc5b5));
        for (int i = 1; i < lanes; ++i)
            g.drawHorizontalLine (rRollGrid.getY() + (int) ((float) i * lh),
                                  (float) rRollGrid.getX(), (float) rRollGrid.getRight());
        const float sw = (float) rRollGrid.getWidth() / 16.0f;
        for (int s = 0; s <= 16; ++s)
        {
            g.setColour ((s % 4 == 0) ? juce::Colour (0xff9c968a) : juce::Colour (0xffd8d2c3));
            g.drawVerticalLine (rRollGrid.getX() + (int) ((float) s * sw),
                                (float) rRollGrid.getY(), (float) rRollGrid.getBottom());
        }
        g.setColour (juce::Colour (0xff8d887b));
        g.drawRect (rRollGrid, 1);
    }

    // sequencer grid inside the drums panel (NOTE/KICK/SNR/HAT, shared for now)
    const int cur = proc.currentStep.load();
    const bool run = proc.running.load();
    const char* rowNames[kSeqRows] = { "NOTE", "KICK", "SNR", "HAT" };
    for (int r = 0; r < kSeqRows; ++r)
    {
        auto first = cellRect (r, 0);
        g.setColour (dl::inkDim);
        g.setFont (juce::Font (juce::FontOptions().withHeight (8.0f)));
        g.drawText (rowNames[r], rGrid.getX() - 32, first.getY(), 30, first.getHeight(),
                    juce::Justification::right);
        auto* data = rowData (r);
        for (int c = 0; c < 16; ++c)
        {
            auto cell = cellRect (r, c);
            const bool on = (r == 0) ? (data[c].load() >= 0) : (data[c].load() != 0);
            const bool here = run && (c == cur);
            juce::Colour col = on ? (r == 0 ? dl::orangeLit : dl::orange) : juce::Colour (0xffc7c1b2);
            if (here) col = on ? col.brighter (0.3f) : juce::Colour (0xffb0a99a);
            g.setColour (col);
            g.fillRoundedRectangle (cell.toFloat(), 1.5f);
            g.setColour (juce::Colour (0x22000000));
            g.drawRoundedRectangle (cell.toFloat(), 1.5f, 0.6f);
        }
    }
    g.setColour (run ? dl::green : juce::Colour (0xff204020));
    g.fillEllipse ((float) rDrums.getRight() - 22, (float) rDrums.getY() + 5, 9.0f, 9.0f);
}

//==============================================================================
juce::Rectangle<int> DigilordAudioProcessorEditor::cellRect (int row, int col) const
{
    const int cw = juce::jmax (4, rGrid.getWidth() / 16);
    const int ch = juce::jmax (4, rGrid.getHeight() / kSeqRows);
    return { rGrid.getX() + col * cw, rGrid.getY() + row * ch,
             juce::jmax (2, cw - 2), juce::jmax (2, ch - 2) };
}

std::atomic<int>* DigilordAudioProcessorEditor::rowData (int row) const
{
    switch (row) { case 0: return proc.noteSeq; case 1: return proc.kickSeq;
                   case 2: return proc.snrSeq; default: return proc.hatSeq; }
}

void DigilordAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    static const int scale[7] { 0, 3, 5, 7, 10, 12, 14 };
    const auto p = e.getPosition();
    for (int r = 0; r < kSeqRows; ++r)
        for (int c = 0; c < 16; ++c)
            if (cellRect (r, c).contains (p))
            {
                auto* data = rowData (r);
                if (r == 0) { const int v = data[c].load(); data[c].store (v >= 0 ? -1 : 48 + scale[c % 7]); }
                else        { data[c].store (data[c].load() ? 0 : 1); }
                repaint (rDrums);
                return;
            }
}

void DigilordAudioProcessorEditor::timerCallback()
{
    const int cur = proc.currentStep.load();
    if (cur != lastStep) { lastStep = cur; repaint (rDrums); }
}
