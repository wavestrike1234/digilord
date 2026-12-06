#include "PluginEditor.h"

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
    // chassis
    juce::ColourGradient grad (juce::Colour (0xffd2d2cc), 0, 0,
                               juce::Colour (0xffb2b2ab), 0, (float) getHeight(), false);
    g.setGradientFill (grad);
    g.fillAll();

    // branding
    g.setColour (juce::Colour (0xff1c1c1a));
    g.setFont (juce::Font (juce::FontOptions().withHeight (24.0f)).boldened().italicised());
    g.drawText ("DIGILORD", 18, 10, 300, 30, juce::Justification::left);
    g.setColour (juce::Colour (0xff55554f));
    g.setFont (juce::Font (juce::FontOptions().withHeight (13.0f)).italicised());
    g.drawText ("GROOVE SYNTHESIZER", getWidth() - 320, 16, 300, 20, juce::Justification::right);

    auto drawPanel = [&] (juce::Rectangle<int> r, const juce::String& title)
    {
        g.setColour (dl::panel);
        g.fillRoundedRectangle (r.toFloat(), 7.0f);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (r.toFloat(), 7.0f, 1.0f);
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

    // step indicator inside rSeq
    const int cur = proc.currentStep.load();
    const bool run = proc.running.load();
    const int sx = rSeq.getX() + 14;
    const int sy = rSeq.getBottom() - 30;
    const int cw = (rSeq.getWidth() - 28) / 16;
    for (int i = 0; i < 16; ++i)
    {
        juce::Rectangle<int> cell (sx + i * cw, sy, cw - 3, 14);
        const bool here = run && (i == cur);
        g.setColour (here ? dl::orangeLit : juce::Colour (0xff262626));
        g.fillRoundedRectangle (cell.toFloat(), 2.0f);
        if (i % 4 == 0)
        {
            g.setColour (dl::inkDim);
            g.drawRect (cell.expanded (1, 1), 1);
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

    // tempo knob in the seq panel (top-right area)
    auto seqInner = rSeq.reduced (10);
    seqInner.removeFromTop (18);
    auto tempoCol = seqInner.removeFromRight (90);
    auto tLbl = tempoCol.removeFromBottom (16);
    knobs[16]->slider.setBounds (tempoCol.reduced (6).removeFromTop (70));
    knobs[16]->label.setBounds (tLbl);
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
