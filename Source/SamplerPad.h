#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DigilordLookAndFeel.h"

//==============================================================================
// Piano-roll SAMPLE instrument: a drop zone that takes one audio file to be
// played polyphonically (pitched) by the piano-roll notes.
//==============================================================================
class SamplerPad : public juce::Component,
                   public juce::FileDragAndDropTarget
{
public:
    SamplerPad() = default;
    std::function<void (const juce::String&)> onAssign;   // full path

    bool isInterestedInFileDrag (const juce::StringArray& fs) override
    {
        for (auto& f : fs)
            if (f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif") || f.endsWithIgnoreCase (".aiff")
                || f.endsWithIgnoreCase (".mp3") || f.endsWithIgnoreCase (".flac") || f.endsWithIgnoreCase (".ogg"))
                return true;
        return false;
    }
    void fileDragEnter (const juce::StringArray&, int, int) override { hover = true;  repaint(); }
    void fileDragExit  (const juce::StringArray&)           override { hover = false; repaint(); }
    void filesDropped  (const juce::StringArray& fs, int, int) override
    {
        if (fs.size() > 0) { path = fs[0]; if (onAssign) onAssign (path); }
        hover = false; repaint();
    }

    void setPath (const juce::String& p) { path = p; repaint(); }

    // Click to browse — a reliable fallback when dragging from a host browser
    // (e.g. Ableton's) doesn't deliver a file path to the plugin.
    void mouseDown (const juce::MouseEvent&) override
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a sample", juce::File(),
                                                       "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f.existsAsFile()) { path = f.getFullPathName(); if (onAssign) onAssign (path); repaint(); }
            });
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xffc5c5c5));
        g.fillRect (b);
        g.setColour (juce::Colour (hover ? 0xff101010 : 0xff777777));
        g.drawRect (b.reduced (1.0f), hover ? 1.6f : 1.0f);
        g.setFont (juce::Font (juce::FontOptions().withName (juce::Font::getDefaultMonospacedFontName()).withHeight (11.0f)).boldened());
        if (path.isNotEmpty())
        {
            g.setColour (juce::Colour (0xff080808));
            g.drawText ("SAMPLE:  " + juce::File (path).getFileNameWithoutExtension(),
                        getLocalBounds(), juce::Justification::centred, true);
        }
        else
        {
            g.setColour (juce::Colour (0xff555555));
            g.drawText ("drop or click to load a sample  -  played polyphonically", getLocalBounds(),
                        juce::Justification::centred, false);
        }
    }

private:
    juce::String path;
    bool hover { false };
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerPad)
};
