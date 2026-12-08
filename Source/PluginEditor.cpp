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

    setSize (1560, 812);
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
    const int woodW = 34, top = 70;
    const int W = getWidth();

    auto findCtl = [this] (const char* id) -> Ctl*
    {
        for (auto* c : ctls)
            if (juce::String (dlp::PARAMS[c->def].id) == id) return c;
        return nullptr;
    };
    auto layBox = [this] (const juce::String& title, juce::Rectangle<int> r,
                          const std::vector<int>& idx, int cols)
    {
        gPanels.push_back ({ r, title });
        auto body = r.reduced (7); body.removeFromTop (16);
        layoutGroup (idx, body, cols);
    };

    // paper-drawing column grid
    const int lX = woodW + 8,  lW = 356;
    const int cX = lX + lW + 8, cW = 430;
    const int r1X = cX + cW + 8, r1W = 258;
    const int r2X = r1X + r1W + 8, r2W = 196;
    const int r3X = r2X + r2W + 8, r3W = W - woodW - 8 - r3X;
    const int bottom = top + 720;

    // ===== LEFT: RUN + VOL + VOICE editor =====
    runButton.setBounds (lX, top, 56, 46);
    if (auto* v = findCtl ("master_volume"))
    {
        juce::Rectangle<int> vb (lX + 64, top, 58, 62);
        auto lbl = vb.removeFromBottom (11);
        const int sz = juce::jmin (vb.getWidth(), vb.getHeight());
        v->slider.setBounds (juce::Rectangle<int> (0, 0, sz, sz).withCentre (vb.getCentre()));
        v->label.setBounds (lbl);
        v->label.setText ("VOL", juce::dontSendNotification);
    }

    rVoice = { lX, top + 72, lW, bottom - (top + 72) };
    gPanels.push_back ({ rVoice, juce::String (kVoiceLabel[activeVoice]) + " SYNTH" });
    {
        const char* order[6] = { "HEADER", "MOD", "OSC", "FILTER", "ENV", "AMP" };
        const char* onm  [6] = { "", "MODULATOR", "VCO / SOURCE MIX", "VCF", "ENV", "VCA" };
        const int cols = 6;
        auto inner = rVoice.reduced (7); inner.removeFromTop (18);
        std::vector<int> gi[6]; int rws[6]; int totalRows = 0;
        for (int g = 0; g < 6; ++g)
        {
            gi[g] = group (kVoiceSection[activeVoice], order[g]);
            rws[g] = gi[g].empty() ? 0 : (((int) gi[g].size() + cols - 1) / cols);
            totalRows += rws[g];
        }
        if (totalRows < 1) totalRows = 1;
        int y = inner.getY();
        for (int g = 0; g < 6; ++g)
        {
            if (rws[g] == 0) continue;
            int h = inner.getHeight() * rws[g] / totalRows;
            juce::Rectangle<int> sub (inner.getX(), y, inner.getWidth(), h);
            if (juce::String (onm[g]).isNotEmpty()) gPanels.push_back ({ sub.reduced (1), onm[g] });
            auto body = sub.reduced (4); body.removeFromTop (12);
            layoutGroup (gi[g], body, juce::jmin (cols, juce::jmax (1, (int) gi[g].size())));
            y += h;
        }
    }

    // ===== CENTER: DRUMS / PIANO ROLL / MIXER =====
    rDrums = { cX, top, cW, 290 };
    gPanels.push_back ({ rDrums, "DRUMS" });
    {
        auto inner = rDrums.reduced (8); inner.removeFromTop (16);
        auto selCol = inner.removeFromLeft (62);
        for (int i = 0; i < 8; ++i)
            drumSel[i]->setBounds (selCol.getX(), selCol.getY() + i * 28, 58, 24);
        auto di = group (kDrumSection[activeDrum]);
        layoutGroup (di, inner.removeFromTop (100), juce::jmax (1, ((int) di.size() + 1) / 2));
        layoutGroup (group ("Drum"), inner.removeFromTop (40), 4);
        layoutGroup (group ("Drums"), inner.removeFromTop (26), 4);
        rGrid = inner.reduced (2);
    }

    rRoll = { cX, top + 298, cW, 196 };
    gPanels.push_back ({ rRoll, "PIANO ROLL" });
    {
        auto inner = rRoll.reduced (8); inner.removeFromTop (16);
        auto selR = inner.removeFromTop (24);
        const int bw = (selR.getWidth() - 12) / 4;
        for (int i = 0; i < 4; ++i)
            voiceSel[i]->setBounds (selR.getX() + i * (bw + 3), selR.getY(), bw, 22);
        layoutGroup (group ("Generate"), inner.removeFromBottom (40),
                     juce::jmax (1, (int) group ("Generate").size()));
        layoutGroup (group ("Song"), inner.removeFromTop (32),
                     juce::jmax (1, (int) group ("Song").size()));
        layoutGroup (group ("Roll"), inner.removeFromRight (116), 2);
        rRollGrid = inner.reduced (2);
    }

    rMixer = { cX, top + 502, cW, 218 };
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

    // ===== CENTER-RIGHT: FX / ARP =====
    layBox ("FX",  { r1X, top, r1W, 290 }, group ("FX"), 4);
    layBox ("ARP", { r1X, top + 298, r1W, bottom - (top + 298) }, group ("Arp"), 4);

    // ===== RIGHT: DJ / SIDECHAIN / TRANSPOSE / TIME / BREAKDOWN =====
    layBox ("DJ FILTER", { r2X, top, r2W, 80 }, group ("DJ"), 2);
    layBox ("SIDECHAIN", { r2X, top + 88, r2W, 150 }, group ("Sidechain"), 2);
    layBox ("TRANSPOSE", { r2X, top + 246, r2W, 120 }, group ("Transpose"), 3);
    layBox ("TIME",      { r2X, top + 374, r2W, 70 },  group ("Time"), 1);
    rXfade = { r2X, top + 452, r2W, bottom - (top + 452) };
    gPanels.push_back ({ rXfade, "BREAKDOWN" });
    {
        auto inner = rXfade.reduced (8); inner.removeFromTop (16);
        layoutGroup (group ("Xfade"), inner.removeFromBottom (44),
                     juce::jmax (1, (int) group ("Xfade").size()));
        xfader.setBounds (inner.withSizeKeepingCentre (30, inner.getHeight() - 8));
    }

    // ===== FAR RIGHT: MASTER / TAPE =====
    std::vector<int> mg;
    for (int i : group ("Master"))
        if (juce::String (dlp::PARAMS[ctls[i]->def].id) != "master_volume") mg.push_back (i);
    layBox ("MASTER", { r3X, top, r3W, 290 }, mg, 3);
    layBox ("TAPE",   { r3X, top + 298, r3W, bottom - (top + 298) }, group ("Tape"), 2);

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

    // ---- branding: DIGILORD on cream + black MicroComposer strip ----
    g.setColour (dl::ink);
    g.setFont (juce::Font (juce::FontOptions().withHeight (22.0f)).boldened());
    g.drawText ("DIGILORD", woodW + 14, 8, 360, 26, juce::Justification::left);

    juce::Rectangle<int> strip (woodW + 8, 38, getWidth() - 2 * (woodW + 8), 24);
    g.setColour (dl::panel);
    g.fillRoundedRectangle (strip.toFloat(), 3.0f);
    g.setColour (dl::headerInk);
    g.setFont (juce::Font (juce::FontOptions().withHeight (15.0f)).italicised());
    g.drawText ("MicroComposer", strip.getRight() - 170, strip.getY(), 162, strip.getHeight(),
                juce::Justification::centredRight);
    g.setColour (juce::Colour (0xff4a4a46));
    g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)));
    for (int i = 0; i < 16; ++i)
        g.drawText (juce::String (i + 1), strip.getX() + 10 + i * 22, strip.getY(), 16,
                    strip.getHeight(), juce::Justification::centred);

    for (auto& p : gPanels) panelBox (g, p.r, p.title);

    panelBox (g, rXfade, "BREAKDOWN");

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
