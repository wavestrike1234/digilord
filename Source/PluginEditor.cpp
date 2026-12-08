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
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a3550));
        b->setColour (juce::TextButton::buttonOnColourId, dl::orange);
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
    runButton.setColour (juce::TextButton::buttonOnColourId, dl::green);
    runButton.onClick = [this] { proc.uiRun.store (runButton.getToggleState()); };
    addAndMakeVisible (runButton);

    setSize (1600, 900);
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
                                i == activeVoice ? dl::orange : juce::Colour (0xff2a3550));
    for (int i = 0; i < drumSel.size(); ++i)
        drumSel[i]->setColour (juce::TextButton::buttonColourId,
                               i == activeDrum ? dl::orange : juce::Colour (0xff3a3a3a));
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
    const int M = 10;
    const int W = getWidth();

    // crossfader strip
    rXfade = { M, 50, 82, 330 };
    xfader.setBounds (rXfade.getX() + 30, rXfade.getY() + 34, 24, rXfade.getHeight() - 80);

    // ---- VOICE panel (left): active voice's sub-groups ----
    rVoice = { rXfade.getRight() + M, 50, 772, 300 };
    gPanels.push_back ({ rVoice, juce::String (kVoiceLabel[activeVoice]) + "  SYNTH" });
    {
        const char* order[6] = { "HEADER", "MOD", "OSC", "FILTER", "ENV", "AMP" };
        const char* onm  [6] = { "", "MODULATOR", "VCO / SOURCE", "VCF", "ENV", "VCA" };
        auto inner = rVoice.reduced (8); inner.removeFromTop (16);
        // width-weighted columns by control count
        int counts[6]; int total = 0;
        std::vector<int> gi[6];
        for (int g = 0; g < 6; ++g) { gi[g] = group (kVoiceSection[activeVoice], order[g]); counts[g] = (int) gi[g].size(); total += counts[g]; }
        if (total < 1) total = 1;
        int x = inner.getX();
        for (int g = 0; g < 6; ++g)
        {
            if (counts[g] == 0) continue;
            int w = juce::jmax (60, inner.getWidth() * counts[g] / total);
            juce::Rectangle<int> sub (x, inner.getY(), w, inner.getHeight());
            if (juce::String (onm[g]).isNotEmpty())
                gPanels.push_back ({ sub.reduced (1), onm[g] });
            auto body = sub.reduced (4); body.removeFromTop (12);
            layoutGroup (gi[g], body, juce::jmax (1, counts[g] <= 4 ? 1 : 2));
            x += w;
        }
    }

    // ---- PIANO ROLL (right): selector + grid + roll controls + generate ----
    rRoll = { rVoice.getRight() + M, 50, W - (rVoice.getRight() + M) - M, 300 };
    gPanels.push_back ({ rRoll, "PIANO ROLL" });
    {
        auto inner = rRoll.reduced (8); inner.removeFromTop (16);
        auto top = inner.removeFromTop (24);
        const int bw = 68;
        for (int i = 0; i < 4; ++i)
            voiceSel[i]->setBounds (top.getX() + i * (bw + 4), top.getY(), bw, 22);
        // pattern/save/song row
        auto gens = group ("Song");            // Song Pattern / Save / Mode
        auto genr = group ("Generate");
        auto roll = group ("Roll");
        auto botRow = inner.removeFromBottom (44);
        layoutGroup (genr, botRow, (int) genr.size());
        auto rightCol = inner.removeFromRight (150);
        layoutGroup (roll, rightCol, 2);
        layoutGroup (gens, inner.removeFromTop (40), juce::jmax (1, (int) gens.size()));
        rRollGrid = inner.reduced (2);
    }

    // ---- DRUMS: kit tabs + drum-voice selector + active drum controls + grid ----
    rDrums = { M, 362, 940, 236 };
    gPanels.push_back ({ rDrums, "DRUMS" });
    {
        auto inner = rDrums.reduced (8); inner.removeFromTop (16);
        auto selCol = inner.removeFromLeft (70);
        for (int i = 0; i < 8; ++i)
            drumSel[i]->setBounds (selCol.getX(), selCol.getY() + i * 26, 64, 22);
        // active drum voice controls (top), global drum controls, grid (bottom)
        auto ctlRow = inner.removeFromTop (96);
        auto di = group (kDrumSection[activeDrum]);
        layoutGroup (di, ctlRow, juce::jmax (1, ((int) di.size() + 1) / 2));
        auto gd = group ("Drum"); auto gds = group ("Drums");
        layoutGroup (gd, inner.removeFromTop (40), juce::jmax (1, (int) gd.size()));
        layoutGroup (gds, inner.removeFromTop (28), juce::jmax (1, (int) gds.size()));
        rGrid = inner.reduced (2);
    }

    // ---- MIXER: 12 channels ----
    rMixer = { rDrums.getRight() + M, 362, W - (rDrums.getRight() + M) - M, 236 };
    gPanels.push_back ({ rMixer, "MIXER" });
    {
        static const char* chans[12] = { "Kick","Rim","Snare","Clap","C.Hat","O.Hat",
                                          "Cowbell","Bass","Chords","Melody","Melody 2","Break" };
        auto inner = rMixer.reduced (8); inner.removeFromTop (16);
        const int n = 12, cw = inner.getWidth() / n;
        for (int ch = 0; ch < n; ++ch)
        {
            juce::Rectangle<int> col (inner.getX() + ch * cw, inner.getY(), cw, inner.getHeight());
            // gather this channel's mixer controls (Mixer <chan> <attr>), matching
            // the attribute suffix exactly so "Melody" doesn't swallow "Melody 2"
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

    // ---- GLOBAL strip: FX / SIDECHAIN / TRANSPOSE / TIME / ARP / MASTER / TAPE / DJ ----
    rGlobal = { M, 606, W - 2 * M, 284 };
    {
        struct G { const char* sec; const char* title; int cols; };
        static const G gl[] = {
            {"FX","FX",4},{"Sidechain","SIDECHAIN",2},{"Transpose","TRANSPOSE",3},
            {"Time","TIME",1},{"Arp","ARP",4},{"Master","MASTER",3},{"Tape","TAPE",2},{"DJ","DJ FILTER",2}
        };
        int x = rGlobal.getX(), y = rGlobal.getY(), rowH = 0;
        for (auto& g : gl)
        {
            auto idx = group (g.sec);
            if (idx.empty()) continue;
            int rows = ((int) idx.size() + g.cols - 1) / g.cols;
            int w = juce::jmax (120, g.cols * 52 + 16);
            int h = 22 + rows * 54;
            if (x + w > rGlobal.getRight()) { x = rGlobal.getX(); y += rowH + M; rowH = 0; }
            juce::Rectangle<int> pr (x, y, w, h);
            gPanels.push_back ({ pr, g.title });
            auto body = pr.reduced (6); body.removeFromTop (14);
            layoutGroup (idx, body, g.cols);
            x += w + M; rowH = juce::jmax (rowH, h);
        }
    }

    // transport RUN inside the breakdown strip (below the fader)
    runButton.setBounds (rXfade.getX() + 6, rXfade.getBottom() - 34, rXfade.getWidth() - 12, 26);

    updateVisibility();
}

//==============================================================================
void DigilordAudioProcessorEditor::panelBox (juce::Graphics& g, juce::Rectangle<int> r,
                                             const juce::String& title)
{
    g.setColour (dl::panel);
    g.fillRoundedRectangle (r.toFloat(), 6.0f);
    g.setColour (juce::Colours::black);
    g.drawRoundedRectangle (r.toFloat(), 6.0f, 1.0f);
    if (title.isNotEmpty())
    {
        g.setColour (dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (10.0f)).boldened());
        g.drawText (title, r.getX() + 8, r.getY() + 3, r.getWidth() - 16, 13,
                    juce::Justification::left);
    }
}

void DigilordAudioProcessorEditor::paint (juce::Graphics& g)
{
    juce::ColourGradient grad (juce::Colour (0xffd2d2cc), 0, 0,
                               juce::Colour (0xffb0b0a9), 0, (float) getHeight(), false);
    g.setGradientFill (grad);
    g.fillAll();

    g.setColour (juce::Colour (0xff1c1c1a));
    g.setFont (juce::Font (juce::FontOptions().withHeight (24.0f)).boldened().italicised());
    g.drawText ("DIGILORD", 16, 8, 320, 30, juce::Justification::left);
    g.setColour (juce::Colour (0xff55554f));
    g.setFont (juce::Font (juce::FontOptions().withHeight (12.0f)).italicised());
    g.drawText ("MICROCOMPOSER  -  VST3 / AU", getWidth() - 320, 14, 300, 18,
                juce::Justification::right);

    for (auto& p : gPanels) panelBox (g, p.r, p.title);

    panelBox (g, rXfade, "BREAKDOWN");

    // piano-roll grid (empty lanes for now; sequencing wires in a later phase)
    if (! rRollGrid.isEmpty())
    {
        g.setColour (juce::Colour (0xff101010));
        g.fillRect (rRollGrid);
        const int lanes = 12;
        const float lh = (float) rRollGrid.getHeight() / (float) lanes;
        g.setColour (juce::Colour (0xff202020));
        for (int i = 1; i < lanes; ++i)
            g.drawHorizontalLine (rRollGrid.getY() + (int) ((float) i * lh),
                                  (float) rRollGrid.getX(), (float) rRollGrid.getRight());
        const float sw = (float) rRollGrid.getWidth() / 16.0f;
        for (int s = 0; s <= 16; ++s)
        {
            g.setColour ((s % 4 == 0) ? juce::Colour (0xff3a3a3a) : juce::Colour (0xff1c1c1c));
            g.drawVerticalLine (rRollGrid.getX() + (int) ((float) s * sw),
                                (float) rRollGrid.getY(), (float) rRollGrid.getBottom());
        }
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
            juce::Colour col = on ? (r == 0 ? dl::orangeLit : dl::orange) : juce::Colour (0xff242424);
            if (here) col = col.brighter (0.35f);
            g.setColour (col);
            g.fillRoundedRectangle (cell.toFloat(), 2.0f);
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
