#include "PluginEditor.h"

//==============================================================================
DigilordAudioProcessorEditor::DigilordAudioProcessorEditor (DigilordAudioProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);

    // ---- panels laid out to mirror the paper drawing ----
    addPanel ("SYNTHESIZER", 5, {
        {"porta","PORTA"}, {"transpose","TRANSP"}, {"mod","MOD"},
        {"octjump","OCT JUMP"}, {"tbmode","TB MODE"} });

    addPanel ("VCO / VCF / VCA", 7, {
        {"sub","SUB"}, {"pulse","PULSE"}, {"pwm","PWM"}, {"noise","NOISE"},
        {"cutoff","CUTOFF"}, {"reso","RESO"}, {"drive","DRIVE"},
        {"hpf","HPF"}, {"chorus","CHORUS"}, {"attack","A"}, {"decay","D"},
        {"sustain","S"}, {"release","R"}, {"vca","VCA"} });

    addPanel ("REVERB", 4, {
        {"rev_size","SIZE"}, {"rev_decay","DECAY"}, {"rev_tone","TONE"}, {"rev_mix","MIX"} });
    addPanel ("DELAY", 4, {
        {"dly_time","TIME"}, {"dly_fb","FDBK"}, {"dly_tone","TONE"}, {"dly_mix","MIX"} });
    addPanel ("GATE", 4, {
        {"gate_rate","RATE"}, {"gate_dep","DEPTH"}, {"gate_shp","SHAPE"}, {"gate_mix","MIX"} });
    addPanel ("ARPEGGIO", 4, {
        {"arp_on","ON"}, {"arp_rate","RATE"}, {"arp_oct","OCT"}, {"arp_gate","GATE"} });

    addPanel ("DJ FILTER", 2, { {"dj_cut","FILTER"}, {"dj_res","RESO"} });
    addPanel ("SIDECHAIN", 2, {
        {"sc_src","SOURCE"}, {"sc_tgt","TARGET"}, {"sc_rel","REL"}, {"sc_dep","DEP"} });

    addPanel ("TRANSPOSER", 5, {
        {"tr1","1"}, {"tr2","2"}, {"tr3","3"}, {"tr4","4"}, {"tr5","5"} });
    addPanel ("TIME", 3, { {"swing","SWING"}, {"humanize","HUMAN"}, {"steplen","STEP"} });
    addPanel ("MASTER", 3, { {"key","KEY"}, {"scale","SCALE"}, {"gain","VOL"} });
    addPanel ("TAPE", 4, {
        {"tape_wow","WOW"}, {"tape_flut","FLUT"}, {"tape_sat","SAT"}, {"tape_mix","MIX"} });
    addPanel ("MIXER", 2, { {"synth","SYNTH"}, {"drum","DRUMS"} });
    addPanel ("TEMPO", 1, { {"tempo","BPM"} });

    // ---- crossfader (breakdown morph) on the left ----
    xfader.setSliderStyle (juce::Slider::LinearVertical);
    xfader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (xfader);
    xfadeAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, "xfade", xfader);

    setSize (1360, 880);
    startTimerHz (30);
}

DigilordAudioProcessorEditor::~DigilordAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

//==============================================================================
int DigilordAudioProcessorEditor::addKnob (const juce::String& paramId, const juce::String& text)
{
    auto* k = new Knob();
    k->slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (k->slider);

    k->label.setText (text, juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    k->label.setFont (juce::Font (juce::FontOptions().withHeight (10.0f)).boldened());
    k->label.setColour (juce::Label::textColourId, dl::ink);
    addAndMakeVisible (k->label);

    k->attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, paramId, k->slider);

    knobs.add (k);
    return knobs.size() - 1;
}

DigilordAudioProcessorEditor::Panel&
DigilordAudioProcessorEditor::addPanel (const juce::String& title, int cols,
    std::vector<std::pair<juce::String, juce::String>> items)
{
    Panel pnl;
    pnl.title = title;
    pnl.cols  = cols;
    for (auto& it : items)
        pnl.knobIdx.push_back (addKnob (it.first, it.second));
    panels.push_back (std::move (pnl));
    return panels.back();
}

//==============================================================================
void DigilordAudioProcessorEditor::layoutPanel (const Panel& p)
{
    const int titleH = 18, pad = 8, labelH = 13;
    auto inner = p.bounds.reduced (pad);
    inner.removeFromTop (titleH);
    const int cols = juce::jmax (1, p.cols);
    const int rows = ((int) p.knobIdx.size() + cols - 1) / cols;
    const int cw = inner.getWidth() / cols;
    const int rh = rows > 0 ? inner.getHeight() / rows : inner.getHeight();

    for (int i = 0; i < (int) p.knobIdx.size(); ++i)
    {
        const int r = i / cols, c = i % cols;
        juce::Rectangle<int> cell (inner.getX() + c * cw, inner.getY() + r * rh, cw, rh);
        auto lbl = cell.removeFromBottom (labelH);
        auto* k = knobs[p.knobIdx[i]];
        k->slider.setBounds (cell.reduced (3));
        k->label.setBounds (lbl);
    }
}

void DigilordAudioProcessorEditor::resized()
{
    const int margin = 12, gap = 10;
    const int knobCell = 54, titleH = 18, pad = 8, labelH = 13, rowKnobH = 60;

    // crossfader column on the left
    rXfade = { margin, 54, 96, 352 };
    xfader.setBounds (rXfade.getX() + 34, rXfade.getY() + 40, 28, rXfade.getHeight() - 96);

    // reserved sequencer band at the bottom
    const int seqH = 196;
    rSeq = { margin, getHeight() - seqH - margin, getWidth() - 2 * margin, seqH };

    // flow the knob panels across the area right of the crossfader, above the grid
    const int startX = rXfade.getRight() + gap;
    const int rightX = getWidth() - margin;
    int x = startX, y = 54, rowH = 0;

    auto panelW = [&] (const Panel& p)
    {
        return juce::jmax (1, p.cols) * knobCell + 2 * pad;
    };
    auto panelH = [&] (const Panel& p)
    {
        const int cols = juce::jmax (1, p.cols);
        const int rows = ((int) p.knobIdx.size() + cols - 1) / cols;
        return titleH + 2 * pad + rows * rowKnobH;
    };

    for (auto& p : panels)
    {
        const int w = panelW (p), h = panelH (p);
        if (x + w > rightX) { x = startX; y += rowH + gap; rowH = 0; }
        p.bounds = { x, y, w, h };
        layoutPanel (p);
        x += w + gap;
        rowH = juce::jmax (rowH, h);
    }

    juce::ignoreUnused (labelH);

    // step grid inside rSeq (NOTE / KICK / SNR / HAT)
    auto seqInner = rSeq.reduced (10);
    seqInner.removeFromTop (18);
    seqInner.removeFromLeft (42);  // row-label gutter
    seqInner.removeFromRight (8);
    rGrid = seqInner.reduced (0, 4);
}

//==============================================================================
void DigilordAudioProcessorEditor::paint (juce::Graphics& g)
{
    juce::ColourGradient grad (juce::Colour (0xffd2d2cc), 0, 0,
                               juce::Colour (0xffb2b2ab), 0, (float) getHeight(), false);
    g.setGradientFill (grad);
    g.fillAll();

    // branding
    g.setColour (juce::Colour (0xff1c1c1a));
    g.setFont (juce::Font (juce::FontOptions().withHeight (26.0f)).boldened().italicised());
    g.drawText ("DIGILORD", 18, 10, 360, 32, juce::Justification::left);
    g.setColour (juce::Colour (0xff55554f));
    g.setFont (juce::Font (juce::FontOptions().withHeight (13.0f)).italicised());
    g.drawText ("MICROCOMPOSER  -  VST3 / AU", getWidth() - 360, 18, 340, 20,
                juce::Justification::right);

    auto drawPanel = [&] (juce::Rectangle<int> r, const juce::String& title)
    {
        g.setColour (dl::panel);
        g.fillRoundedRectangle (r.toFloat(), 7.0f);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (r.toFloat(), 7.0f, 1.0f);
        g.setColour (dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).boldened());
        g.drawText (title, r.getX() + 10, r.getY() + 5, r.getWidth() - 20, 14,
                    juce::Justification::left);
    };

    for (auto& p : panels)
        drawPanel (p.bounds, p.title);

    // ---- crossfader panel ----
    drawPanel (rXfade, "BREAKDOWN");
    {
        const char* letters[4] = { "A", "B", "C", "D" };
        g.setColour (dl::inkDim);
        g.setFont (juce::Font (juce::FontOptions().withHeight (10.0f)).boldened());
        const int top = rXfade.getY() + 40, bot = rXfade.getBottom() - 56;
        for (int i = 0; i < 4; ++i)
        {
            const int yy = top + (bot - top) * i / 3 - 6;
            g.drawText (letters[i], rXfade.getX() + 8, yy, 18, 12, juce::Justification::centred);
        }
        // SAVE tab
        g.setColour (juce::Colour (0xff2a2a2a));
        juce::Rectangle<int> save (rXfade.getX() + 12, rXfade.getBottom() - 30, rXfade.getWidth() - 24, 18);
        g.fillRoundedRectangle (save.toFloat(), 3.0f);
        g.setColour (dl::ink);
        g.drawText ("SAVE", save, juce::Justification::centred);
    }

    // ---- sequencer grid ----
    drawPanel (rSeq, "SEQUENCER");
    const int cur = proc.currentStep.load();
    const bool run = proc.running.load();
    const char* rowNames[kRows] = { "NOTE", "KICK", "SNR", "HAT" };

    for (int r = 0; r < kRows; ++r)
    {
        auto first = cellRect (r, 0);
        g.setColour (dl::inkDim);
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        g.drawText (rowNames[r], rGrid.getX() - 38, first.getY(), 34, first.getHeight(),
                    juce::Justification::right);

        auto* data = rowData (r);
        for (int c = 0; c < 16; ++c)
        {
            auto cell = cellRect (r, c);
            const bool on   = (r == 0) ? (data[c].load() >= 0) : (data[c].load() != 0);
            const bool here = run && (c == cur);
            juce::Colour col = on ? (r == 0 ? dl::orangeLit : dl::orange) : juce::Colour (0xff242424);
            if (here) col = col.brighter (0.35f);
            g.setColour (col);
            g.fillRoundedRectangle (cell.toFloat(), 2.0f);
            if (here) { g.setColour (juce::Colours::white); g.drawRoundedRectangle (cell.toFloat(), 2.0f, 1.0f); }
        }
    }

    g.setColour (run ? dl::green : juce::Colour (0xff204020));
    g.fillEllipse ((float) rSeq.getRight() - 24, (float) rSeq.getY() + 6, 10.0f, 10.0f);
}

//==============================================================================
juce::Rectangle<int> DigilordAudioProcessorEditor::cellRect (int row, int col) const
{
    const int cw = rGrid.getWidth() / 16;
    const int ch = rGrid.getHeight() / kRows;
    return { rGrid.getX() + col * cw, rGrid.getY() + row * ch,
             juce::jmax (2, cw - 2), juce::jmax (2, ch - 2) };
}

std::atomic<int>* DigilordAudioProcessorEditor::rowData (int row) const
{
    switch (row)
    {
        case 0:  return proc.noteSeq;
        case 1:  return proc.kickSeq;
        case 2:  return proc.snrSeq;
        default: return proc.hatSeq;
    }
}

void DigilordAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    static const int scale[7] { 0, 3, 5, 7, 10, 12, 14 };
    const auto p = e.getPosition();
    for (int r = 0; r < kRows; ++r)
        for (int c = 0; c < 16; ++c)
            if (cellRect (r, c).contains (p))
            {
                auto* data = rowData (r);
                if (r == 0) { const int v = data[c].load(); data[c].store (v >= 0 ? -1 : 48 + scale[c % 7]); }
                else        { data[c].store (data[c].load() ? 0 : 1); }
                repaint (rSeq);
                return;
            }
}

void DigilordAudioProcessorEditor::timerCallback()
{
    const int cur = proc.currentStep.load();
    if (cur != lastStep) { lastStep = cur; repaint (rSeq); }
}
