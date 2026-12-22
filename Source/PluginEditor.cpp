#include "PluginEditor.h"

namespace
{
    const juce::Image& powderCoat()
    {
        static const auto tile = []
        {
            juce::Image image (juce::Image::ARGB, 192, 192, true);
            juce::Random rng (0x4413);
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                {
                    const float grain = rng.nextFloat() - 0.5f;
                    image.setPixelAt (x, y, (grain > 0.0f ? juce::Colours::white
                                                          : juce::Colours::black)
                                             .withAlpha (std::abs (grain) * 0.15f));
                }
            return image;
        }();
        return tile;
    }

    void drawStepKey (juce::Graphics& g, juce::Rectangle<float> cell, bool on,
                      bool note, bool playhead)
    {
        if (cell.getWidth() < 8.0f || cell.getHeight() < 8.0f)
            return;

        const auto well = cell.reduced (0.7f);
        g.setColour (juce::Colour (0xff111313));
        g.fillRoundedRectangle (well, 3.5f);
        const auto key = well.reduced (1.2f).translated (0.0f, on ? 0.65f : 0.0f);
        const auto top = juce::Colour (on ? 0xff3f3b33 : 0xff555b59);
        const auto bottom = juce::Colour (on ? 0xff282621 : 0xff2b302f);
        g.setGradientFill (juce::ColourGradient (top, key.getX(), key.getY(),
                                                 bottom, key.getX(), key.getBottom(), false));
        g.fillRoundedRectangle (key, 2.8f);
        g.setColour (dl::ink.withAlpha (on ? 0.12f : 0.23f));
        g.drawRoundedRectangle (key.reduced (0.55f), 2.4f, 1.0f);
        auto lens = juce::Rectangle<float> (0.0f, 0.0f, 10.0f, 2.8f)
                        .withCentre (key.getCentre());
        if (on)
        {
            g.setColour (dl::orange.withAlpha (0.22f));
            g.fillRoundedRectangle (lens.expanded (2.0f, 1.0f), 2.1f);
        }
        g.setColour (on ? (note ? dl::orangeLit : dl::orange) : juce::Colour (0xff202522));
        g.fillRoundedRectangle (lens, 1.2f);
        if (playhead)
        {
            g.setColour (dl::ink.withAlpha (0.93f));
            g.drawRoundedRectangle (well.reduced (0.45f), 3.1f, 1.2f);
        }
    }
}

//==============================================================================
DigilordAudioProcessorEditor::DigilordAudioProcessorEditor (DigilordAudioProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);

    // 0..5  JUNO DCO
    addKnob ("sub",     "SUB");
    addKnob ("pulse",   "PULSE");
    addKnob ("pwm",     "PWM");
    addKnob ("noise",   "NOISE");
    addKnob ("hpf",     "HPF");
    addKnob ("chorus",  "CHORUS");
    // 6..8  SYNTH FILTER
    addKnob ("cutoff",  "CUTOFF");
    addKnob ("reso",    "RESO");
    addKnob ("drive",   "DRIVE");
    // 9..12 ENVELOPE
    addKnob ("attack",  "A");
    addKnob ("decay",   "D");
    addKnob ("sustain", "S");
    addKnob ("release", "R");
    // 13..15 MIX
    addKnob ("synth",   "SYNTH");
    addKnob ("drum",    "DRUMS");
    addKnob ("gain",    "MASTER");
    // 16 TEMPO
    addKnob ("tempo",   "TEMPO");

    setSize (1180, 620);
    startTimerHz (30);
}

DigilordAudioProcessorEditor::~DigilordAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

DigilordAudioProcessorEditor::Knob&
DigilordAudioProcessorEditor::addKnob (const juce::String& paramId, const juce::String& text)
{
    auto* k = new Knob();
    k->slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (k->slider);

    k->label.setText (text, juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    k->label.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).boldened());
    k->label.setColour (juce::Label::textColourId, dl::ink);
    addAndMakeVisible (k->label);

    k->attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, paramId, k->slider);

    knobs.add (k);
    return *k;
}

//==============================================================================
void DigilordAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (dl::chassis.brighter (0.22f), 0.0f, 0.0f,
                                             dl::chassis.darker (0.33f), 0.0f,
                                             (float) getHeight(), false));
    g.fillAll();
    g.setTiledImageFill (powderCoat(), 0, 0, 1.0f);
    g.fillAll();

    const auto edge = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (dl::ink.withAlpha (0.20f));
    g.drawRoundedRectangle (edge, 5.0f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.40f));
    g.drawRoundedRectangle (edge.reduced (2.0f), 4.0f, 1.0f);

    g.setColour (dl::ink);
    g.setFont (juce::Font (juce::FontOptions().withHeight (24.0f)).boldened().italicised());
    g.drawText ("DIGILORD", 18, 10, 300, 30, juce::Justification::left);
    g.setColour (dl::inkDim);
    g.setFont (juce::Font (juce::FontOptions().withHeight (12.0f)));
    g.drawText ("GROOVE SYNTHESIZER", getWidth() - 320, 16, 300, 20, juce::Justification::right);

    auto drawPanel = [&] (juce::Rectangle<int> r, const juce::String& title)
    {
        const auto panel = r.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.43f));
        g.fillRoundedRectangle (panel.translated (0.0f, 1.5f), 6.0f);
        g.setGradientFill (juce::ColourGradient (dl::panel.brighter (0.16f), panel.getX(), panel.getY(),
                                                 dl::panel.darker (0.18f), panel.getX(), panel.getBottom(), false));
        g.fillRoundedRectangle (panel, 6.0f);
        g.setColour (dl::ink.withAlpha (0.14f));
        g.drawRoundedRectangle (panel.reduced (0.6f), 5.5f, 1.0f);
        g.setColour (dl::ink);
        g.setFont (juce::Font (juce::FontOptions().withHeight (11.0f)).boldened());
        g.drawText (title, r.getX() + 10, r.getY() + 6, r.getWidth() - 20, 14,
                    juce::Justification::left);
    };

    drawPanel (rJuno,  "JUNO 60 DCO");
    drawPanel (rSynth, "SYNTH FILTER");
    drawPanel (rEnv,   "ENVELOPE");
    drawPanel (rMix,   "MIX");
    drawPanel (rSeq,   "SEQUENCER");

    // editable step grid inside rSeq
    const int cur = proc.currentStep.load();
    const bool run = proc.running.load();
    const char* rowNames[kRows] = { "NOTE", "KICK", "SNR", "HAT" };

    for (int r = 0; r < kRows; ++r)
    {
        auto first = cellRect (r, 0);
        g.setColour (dl::inkDim);
        g.setFont (juce::Font (juce::FontOptions().withHeight (9.0f)).boldened());
        g.drawText (rowNames[r], rGrid.getX() - 36, first.getY(), 32, first.getHeight(),
                    juce::Justification::right);

        auto* data = rowData (r);
        for (int c = 0; c < 16; ++c)
        {
            auto cell = cellRect (r, c);
            const bool on   = (r == 0) ? (data[c].load() >= 0) : (data[c].load() != 0);
            const bool here = run && (c == cur);
            drawStepKey (g, cell.toFloat(), on, r == 0, here);
            if (c % 4 == 0)
            {
                g.setColour (dl::inkDim.withAlpha (0.35f));
                g.drawLine ((float) cell.getX() - 1.0f, (float) cell.getY(),
                            (float) cell.getX() - 1.0f, (float) cell.getBottom());
            }
        }
    }

    // run LED
    g.setColour (run ? dl::green : juce::Colour (0xff204020));
    g.fillEllipse ((float) rSeq.getRight() - 24, (float) rSeq.getY() + 6, 10.0f, 10.0f);
}

//==============================================================================
void DigilordAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    area.removeFromTop (34); // branding

    const int gap = 12;

    auto row1 = area.removeFromTop (180);
    rJuno  = row1.removeFromLeft (640);
    row1.removeFromLeft (gap);
    rSynth = row1;

    area.removeFromTop (gap);
    auto row2 = area.removeFromTop (180);
    rEnv = row2.removeFromLeft (440);
    row2.removeFromLeft (gap);
    rMix = row2;

    area.removeFromTop (gap);
    rSeq = area.removeFromTop (150);

    auto place = [&] (juce::Rectangle<int> panel, int start, int count)
    {
        auto inner = panel.reduced (10);
        inner.removeFromTop (18); // header
        const int kw = inner.getWidth() / count;
        for (int i = 0; i < count; ++i)
        {
            auto col = inner.removeFromLeft (kw);
            auto lbl = col.removeFromBottom (16);
            knobs[start + i]->slider.setBounds (col.reduced (4));
            knobs[start + i]->label.setBounds (lbl);
        }
    };

    place (rJuno,  0, 6);
    place (rSynth, 6, 3);
    place (rEnv,   9, 4);
    place (rMix,  13, 3);

    // tempo knob (right) + editable grid (centre) in the seq panel
    auto seqInner = rSeq.reduced (10);
    seqInner.removeFromTop (18);
    auto tempoCol = seqInner.removeFromRight (90);
    auto tLbl = tempoCol.removeFromBottom (16);
    knobs[16]->slider.setBounds (tempoCol.reduced (6).removeFromTop (70));
    knobs[16]->label.setBounds (tLbl);

    seqInner.removeFromLeft (40);  // row-label gutter
    seqInner.removeFromRight (8);
    rGrid = seqInner.reduced (0, 4);
}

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
    static const int scale[7] { 0, 3, 5, 7, 10, 12, 14 }; // minor-ish
    const auto p = e.getPosition();
    for (int r = 0; r < kRows; ++r)
        for (int c = 0; c < 16; ++c)
            if (cellRect (r, c).contains (p))
            {
                auto* data = rowData (r);
                if (r == 0)
                {
                    const int v = data[c].load();
                    data[c].store (v >= 0 ? -1 : 48 + scale[c % 7]);
                }
                else
                {
                    data[c].store (data[c].load() ? 0 : 1);
                }
                repaint (rSeq);
                return;
            }
}

void DigilordAudioProcessorEditor::timerCallback()
{
    const int cur = proc.currentStep.load();
    if (cur != lastStep)
    {
        lastStep = cur;
        repaint (rSeq);
    }
}
