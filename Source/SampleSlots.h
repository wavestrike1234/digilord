#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DigilordLookAndFeel.h"

//==============================================================================
// Custom-kit sample slots: a grid of labelled boxes (KICK, SNARE, ...).  The
// user drags audio files from the OS onto a box to assign a sample to that
// drum voice.  Shown in place of the step grid when the CUSTOM kit is selected.
//==============================================================================
class SampleSlots : public juce::Component,
                    public juce::FileDragAndDropTarget
{
public:
    explicit SampleSlots (juce::StringArray slotLabels)
        : labels (std::move (slotLabels))
    {
        for (int i = 0; i < labels.size(); ++i) files.add (juce::String());
    }

    bool isInterestedInFileDrag (const juce::StringArray& dragged) override
    {
        for (auto& f : dragged)
            if (f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif")
                || f.endsWithIgnoreCase (".aiff") || f.endsWithIgnoreCase (".mp3")
                || f.endsWithIgnoreCase (".flac") || f.endsWithIgnoreCase (".ogg"))
                return true;
        return false;
    }

    void fileDragEnter (const juce::StringArray&, int x, int y) override { hover = slotAt (x, y); repaint(); }
    void fileDragMove  (const juce::StringArray&, int x, int y) override { hover = slotAt (x, y); repaint(); }
    void fileDragExit  (const juce::StringArray&) override               { hover = -1; repaint(); }

    void filesDropped (const juce::StringArray& dropped, int x, int y) override
    {
        const int s = slotAt (x, y);
        if (s >= 0 && dropped.size() > 0)
        {
            files.set (s, dropped[0]);               // store the full path
            if (onAssign) onAssign (s, dropped[0]);
        }
        hover = -1;
        repaint();
    }

    // called by the editor to restore persisted paths (no callback fired)
    void setSlotPath (int slot, const juce::String& fullPath)
    {
        if (juce::isPositiveAndBelow (slot, files.size())) { files.set (slot, fullPath); repaint(); }
    }

    // Click a slot to browse for a file — reliable when a host browser drag
    // (e.g. Ableton's) doesn't deliver a path to the plugin.
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int s = slotAt (e.x, e.y);
        if (s < 0) return;
        chooser = std::make_unique<juce::FileChooser> ("Choose a sample for " + labels[s], juce::File(),
                                                       "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, s] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f.existsAsFile()) { files.set (s, f.getFullPathName()); if (onAssign) onAssign (s, f.getFullPathName()); repaint(); }
            });
    }

    std::function<void (int, const juce::String&)> onAssign;   // (slot, full path)

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        g.setColour (dl::oledBg);
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (dl::phos.withAlpha (0.5f));
        g.drawRoundedRectangle (area, 4.0f, 1.0f);

        const int n = labels.size();
        for (int i = 0; i < n; ++i)
        {
            auto cell = cellBounds (i).reduced (4.0f);
            const bool hot = (i == hover);
            g.setColour (hot ? dl::phos.withAlpha (0.18f) : dl::phos.withAlpha (0.05f));
            g.fillRoundedRectangle (cell, 4.0f);
            g.setColour (hot ? juce::Colour (0xffff3326) : dl::phos.withAlpha (0.55f));
            g.drawRoundedRectangle (cell, 4.0f, hot ? 1.6f : 1.0f);

            auto top = cell.removeFromTop (cell.getHeight() * 0.42f);
            g.setColour (dl::phos);
            g.setFont (juce::Font (juce::FontOptions().withHeight (12.0f)).boldened());
            g.drawText (labels[i], top, juce::Justification::centred, false);

            g.setFont (juce::Font (juce::FontOptions().withHeight (10.0f)));
            if (files[i].isNotEmpty())
            {
                g.setColour (juce::Colour (0xffff7a2f));
                g.drawText (juce::File (files[i]).getFileNameWithoutExtension(), cell, juce::Justification::centred, true);
            }
            else
            {
                g.setColour (dl::phos.withAlpha (0.4f));
                g.drawText ("drop / click", cell, juce::Justification::centred, false);
            }
        }
    }

private:
    juce::Rectangle<float> cellBounds (int i) const
    {
        const int cols = 4, rows = (labels.size() + cols - 1) / cols;
        auto b = getLocalBounds().toFloat().reduced (3.0f);
        const float cw = b.getWidth() / (float) cols, ch = b.getHeight() / (float) rows;
        const int r = i / cols, c = i % cols;
        return { b.getX() + c * cw, b.getY() + r * ch, cw, ch };
    }

    int slotAt (int x, int y) const
    {
        for (int i = 0; i < labels.size(); ++i)
            if (cellBounds (i).contains ((float) x, (float) y)) return i;
        return -1;
    }

    juce::StringArray labels;
    juce::StringArray files;
    int hover { -1 };
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleSlots)
};
