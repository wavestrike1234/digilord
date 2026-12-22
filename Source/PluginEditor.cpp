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

    constexpr int defaultPitch (int step)
    {
        const int scale[] { 0, 3, 5, 7, 10, 12, 14 };
        return 48 + scale[step % 7];
    }

    juce::Font displayFont (float size)
    {
        return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(),
                                             size, juce::Font::plain));
    }

    void drawStepNumber (juce::Graphics& g, int number, juce::Rectangle<int> area)
    {
        static constexpr unsigned char masks[] { 0x3f, 0x06, 0x5b, 0x4f, 0x66,
                                                  0x6d, 0x7d, 0x07, 0x7f, 0x6f };
        const int digit[] { number / 10, number % 10 };
        const int x = area.getCentreX() - 7;
        const int y = area.getCentreY() - 5;
        for (int n = 0; n < 2; ++n)
        {
            const int dx = x + n * 8;
            const juce::Rectangle<int> segment[] {
                { dx + 1, y, 4, 1 }, { dx + 5, y + 1, 1, 4 },
                { dx + 5, y + 6, 1, 4 }, { dx + 1, y + 10, 4, 1 },
                { dx, y + 6, 1, 4 }, { dx, y + 1, 1, 4 },
                { dx + 1, y + 5, 4, 1 }
            };
            for (int i = 0; i < 7; ++i)
                if ((masks[digit[n]] & (1 << i)) != 0)
                    g.fillRect (segment[i]);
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

    setSize (1180, 704);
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

    const int current = proc.currentStep.load();
    const bool running = proc.running.load();
    const juce::Colour lcd { 0xff141911 }, line { 0xff333e2a }, muted { 0xffaab692 };
    const juce::Colour amber { 0xffffb763 }, phosphor { 0xffd7e0ad };

    g.setColour (juce::Colour (0xff080b08));
    g.fillRoundedRectangle (rDisplay.toFloat(), 5.0f);
    g.setColour (lcd);
    g.fillRoundedRectangle (rDisplay.reduced (2).toFloat(), 3.0f);
    g.setColour (muted.withAlpha (0.30f));
    g.drawRoundedRectangle (rDisplay.toFloat().reduced (0.5f), 5.0f, 1.0f);

    for (int note = kHighNote; note >= kLowNote; --note)
    {
        const auto row = noteCell (note, 0).withWidth (rPitch.getWidth());
        const int semitone = note % 12;
        const bool blackKey = semitone == 1 || semitone == 3 || semitone == 6
                              || semitone == 8 || semitone == 10;
        g.setColour ((blackKey ? juce::Colours::black : muted).withAlpha (blackKey ? 0.24f : 0.045f));
        g.fillRect (row);
        g.setColour (line.withAlpha (semitone == 0 ? 1.0f : 0.60f));
        g.fillRect (row.getX(), row.getBottom() - 1, row.getWidth(), 1);

        if (semitone == 0 || semitone == 7 || note == kLowNote)
        {
            g.setColour (muted);
            g.setFont (displayFont (10.0f));
            g.drawText (juce::MidiMessage::getMidiNoteName (note, true, true, 3),
                        rDisplay.getX() + 5, row.getY() - 2, 44, row.getHeight() + 4,
                        juce::Justification::centredRight);
        }
    }

    const char* drumNames[] { "KICK", "SNARE", "HAT" };
    for (int row = 0; row < kDrums; ++row)
    {
        const auto lane = drumCell (row, 0);
        g.setColour (muted);
        g.setFont (displayFont (10.0f));
        g.drawText (drumNames[row], rDisplay.getX() + 5, lane.getY(), 44, lane.getHeight(),
                    juce::Justification::centredRight);
    }

    for (int step = 0; step < kSteps; ++step)
    {
        const auto column = stepColumn (step);
        const bool playing = running && current == step;
        if (step == hoverStep || playing)
        {
            g.setColour (phosphor.withAlpha (playing ? 0.13f : 0.06f));
            g.fillRect (column);
        }
        g.setColour (line.withAlpha (step % 4 == 0 ? 1.0f : 0.68f));
        g.fillRect (column.getX(), rPitch.getY(), step % 4 == 0 ? 2 : 1,
                    rDrums.getBottom() - rPitch.getY());

        const int pitch = proc.noteSeq[step].load();
        const bool hasNote = pitch >= 0;
        auto block = noteCell (juce::jlimit (kLowNote, kHighNote, hasNote ? pitch : defaultPitch (step)), step)
                         .reduced (4, 1);
        g.setColour (hasNote ? amber : line);
        if (hasNote)
        {
            g.fillRect (block);
            g.setColour (juce::Colour (0xffffd89b));
            g.fillRect (block.removeFromTop (1));
        }
        else
        {
            g.drawRect (block, 1);
        }

        for (int row = 0; row < kDrums; ++row)
        {
            const auto pad = drumCell (row, step).reduced (4, 2);
            g.setColour (juce::Colour (0xff232b1c));
            g.fillRect (pad);
            const bool on = rowData (row + 1)[step].load() != 0;
            g.setColour (on ? amber : line);
            const auto mark = on ? pad.reduced (3, 3) : pad.withSizeKeepingCentre (4, 2);
            g.fillRect (mark);
        }

        g.setColour (playing ? phosphor : muted);
        drawStepNumber (g, step + 1,
                        { column.getX(), rSteps.getY(), column.getWidth(), rSteps.getHeight() });

        if (playing)
        {
            g.setColour (phosphor.withAlpha (0.75f));
            g.drawRect (juce::Rectangle<int> (column.getX(), rPitch.getY(), column.getWidth(),
                                              rDrums.getBottom() - rPitch.getY()), 1);
        }
    }

    juce::String readout { "PIANO / DRUM  //  16 STEP" };
    if (hoverStep >= 0)
    {
        readout = juce::String ("STEP ") + juce::String (hoverStep + 1).paddedLeft ('0', 2) + "  ";
        if (hoverLane == 0)
        {
            const int pitch = proc.noteSeq[hoverStep].load();
            readout += juce::MidiMessage::getMidiNoteName (pitch >= 0 ? pitch : defaultPitch (hoverStep),
                                                          true, true, 3);
            readout += pitch >= 0 ? "  NOTE ON" : "  NOTE OFF";
        }
        else if (hoverLane > 0)
        {
            readout += drumNames[hoverLane - 1];
            readout += rowData (hoverLane)[hoverStep].load() != 0 ? "  TRIG ON" : "  TRIG OFF";
        }
    }
    g.setFont (displayFont (11.0f));
    g.setColour (phosphor);
    g.drawText (readout, rDisplay.getX() + 9, rDisplay.getY() + 3,
                rDisplay.getWidth() - 22, 17, juce::Justification::centredRight);

    g.setColour (running ? dl::green : juce::Colour (0xff344636));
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
    rSeq = area.removeFromTop (236);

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

    auto seqInner = rSeq.reduced (10);
    seqInner.removeFromTop (18);
    auto tempoCol = seqInner.removeFromRight (90);
    auto tLbl = tempoCol.removeFromBottom (16);
    knobs[16]->slider.setBounds (tempoCol.reduced (6).removeFromTop (76));
    knobs[16]->label.setBounds (tLbl);

    rDisplay = seqInner.withTrimmedRight (8);
    auto grid = rDisplay.reduced (9, 7);
    grid.removeFromLeft (49);
    grid.removeFromTop (12);
    rSteps = grid.removeFromTop (17);
    rDrums = grid.removeFromBottom (51);
    grid.removeFromBottom (3);
    rPitch = grid;
}

juce::Rectangle<int> DigilordAudioProcessorEditor::stepColumn (int col) const
{
    const int x = rPitch.getX() + col * rPitch.getWidth() / kSteps;
    const int next = rPitch.getX() + (col + 1) * rPitch.getWidth() / kSteps;
    return { x, rSteps.getY(), next - x, rDrums.getBottom() - rSteps.getY() };
}

juce::Rectangle<int> DigilordAudioProcessorEditor::noteCell (int note, int col) const
{
    const auto step = stepColumn (col);
    const int row = kHighNote - note;
    const int count = kHighNote - kLowNote + 1;
    const int y = rPitch.getY() + row * rPitch.getHeight() / count;
    const int next = rPitch.getY() + (row + 1) * rPitch.getHeight() / count;
    return { step.getX(), y, step.getWidth(), next - y };
}

juce::Rectangle<int> DigilordAudioProcessorEditor::drumCell (int row, int col) const
{
    const auto step = stepColumn (col);
    const int y = rDrums.getY() + row * rDrums.getHeight() / kDrums;
    const int next = rDrums.getY() + (row + 1) * rDrums.getHeight() / kDrums;
    return { step.getX(), y, step.getWidth(), next - y };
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

void DigilordAudioProcessorEditor::updateDisplayHover (juce::Point<int> pos)
{
    int step = -1, lane = -1;
    for (int i = 0; i < kSteps; ++i)
        if (stepColumn (i).contains (pos))
        {
            step = i;
            if (rPitch.contains (pos))
                lane = 0;
            for (int row = 0; row < kDrums; ++row)
                if (drumCell (row, i).contains (pos))
                    lane = row + 1;
            break;
        }

    if (step != hoverStep || lane != hoverLane)
    {
        hoverStep = step;
        hoverLane = lane;
        repaint (rSeq);
    }
}

void DigilordAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    updateDisplayHover (e.getPosition());
    if (hoverStep < 0 || hoverLane < 0)
        return;

    auto& value = rowData (hoverLane)[hoverStep];
    const int before = value.load();
    value.store (hoverLane == 0 ? (before >= 0 ? -1 : defaultPitch (hoverStep))
                               : (before != 0 ? 0 : 1));
    repaint (rSeq);
}

void DigilordAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{
    updateDisplayHover (e.getPosition());
}

void DigilordAudioProcessorEditor::mouseExit (const juce::MouseEvent&)
{
    updateDisplayHover ({ -1, -1 });
}

void DigilordAudioProcessorEditor::timerCallback()
{
    const int current = proc.currentStep.load();
    const bool running = proc.running.load();
    if (current != lastStep || running != lastRunning)
    {
        lastStep = current;
        lastRunning = running;
        repaint (rSeq);
    }
}
