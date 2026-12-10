#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <juce_gui_basics/juce_gui_basics.h>

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    DigilordAudioProcessor proc;
    proc.prepareToPlay (44100.0, 512);

    // Optional offline audio smoke-test: run the sequencer on every voice and
    // generate-notes test: fill the viewed voice and count notes (set DL_GENTEST=1, DL_VOICE=<0..4>).
    if (std::getenv ("DL_GENTEST"))
    {
        const int v = std::getenv ("DL_VOICE") ? atoi (std::getenv ("DL_VOICE")) : 2;
        proc.uiActiveVoice.store (v);
        proc.generateNotes();
        int cnt = 0; for (int s = 0; s < DigilordAudioProcessor::kRollSteps; ++s) if (proc.voiceSeq[v][s].load() >= 0) ++cnt;
        printf ("DL_GENTEST voice=%d notes=%d / %d\n", v, cnt, DigilordAudioProcessor::kRollSteps);
        return 0;
    }

    // sweep one param low->high on one voice and report RMS (set DL_PARAMSWEEP=<paramId>, DL_VOICE=<0..4>).
    if (auto* ps = std::getenv ("DL_PARAMSWEEP"))
    {
        const int voice = std::getenv ("DL_VOICE") ? atoi (std::getenv ("DL_VOICE")) : 0;
        auto rmsFor = [&] (float norm) -> double
        {
            if (auto* pr = proc.apvts.getParameter (ps)) pr->setValueNotifyingHost (norm);
            proc.uiActiveVoice.store (voice);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 0);
            double sum = 0.0; int ns = 0;
            for (int blk = 0; blk < 120; ++blk)
            { buf.clear(); proc.processBlock (buf, midi); midi.clear();
              for (int i = 0; i < 512; ++i) { double s = buf.getSample (0, i); sum += s*s; ++ns; } }
            return std::sqrt (sum / juce::jmax (1, ns));
        };
        const double lo = rmsFor (0.0f);
        proc.prepareToPlay (44100.0, 512);           // reset state between sweeps
        const double hi = rmsFor (1.0f);
        printf ("DL_PARAMSWEEP %s voice=%d  lo=%.5f  hi=%.5f  delta=%.5f %s\n",
                ps, voice, lo, hi, std::abs (hi - lo),
                std::abs (hi - lo) > 1.0e-4 ? "CHANGES" : "NO-CHANGE");
        return 0;
    }

    // tape-stop probe: run a beat, engage STOP, print per-block peak (set DL_TAPESTOP=1).
    if (std::getenv ("DL_TAPESTOP"))
    {
        proc.uiRun.store (true);
        if (auto* g = proc.apvts.getParameter ("drums_generate")) g->setValueNotifyingHost (1.0f);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
        const double sr = 48000.0; const double blkMs = 512.0 / sr * 1000.0;
        for (int blk = 0; blk < 60; ++blk)
        {
            if (blk == 20) proc.uiTapeStopped.store (true);   // hit STOP at ~213 ms
            buf.clear(); proc.processBlock (buf, midi);
            double pk = 0.0; for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 512; ++i) pk = juce::jmax (pk, (double) std::abs (buf.getSample (ch, i)));
            printf ("blk %2d  t=%6.1fms  %s peak=%.4f reel=%.3f\n", blk, blk * blkMs,
                    blk == 20 ? "[STOP]" : "      ", pk, (double) proc.uiTapeSpeed.load());
        }
        return 0;
    }
    // verify the output is finite and non-silent (set DL_AUDIOTEST=1).
    if (std::getenv ("DL_AUDIOTEST"))
    {
        proc.uiRun.store (true);
        if (auto* g = proc.apvts.getParameter ("drums_generate")) { g->setValueNotifyingHost (1.0f); }
        if (auto* k = proc.apvts.getParameter ("drum_kit")) { k->setValueNotifyingHost (1.0f); }  // KIT 7 samples
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        double peak = 0.0; bool bad = false;
        for (int voice = 0; voice < 5; ++voice)
        {
            proc.uiActiveVoice.store (voice);
            midi.clear(); midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 0);
            for (int blk = 0; blk < 200; ++blk)
            {
                buf.clear();
                proc.processBlock (buf, midi); midi.clear();
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i)
                    {
                        const float s = buf.getSample (ch, i);
                        if (! std::isfinite (s)) bad = true;
                        peak = juce::jmax (peak, (double) std::abs (s));
                    }
            }
        }
        juce::Logger::outputDebugString (juce::String ("DL_AUDIOTEST peak=") + juce::String (peak, 4)
                                         + (bad ? "  NONFINITE!" : "  ok"));
        printf ("DL_AUDIOTEST peak=%.4f %s\n", peak, bad ? "NONFINITE!" : "ok");
        return bad ? 2 : 0;
    }

    if (std::getenv ("DL_SMPEDIT"))              // SAMPLE voice EDIT waveform view
    {
        if (auto* p = proc.apvts.getParameter ("roll_sample_view")) p->setValueNotifyingHost (1.0f);
        for (int i = 0; i < DigilordAudioProcessor::kBreakPeaks; ++i)
            proc.rollPeaks[i].store (0.2f + 0.7f * std::abs (std::sin (i * 0.06f)) * std::exp (-i * 0.004f));
        proc.rollPeakCount.store (DigilordAudioProcessor::kBreakPeaks);
    }
    if (std::getenv ("DL_SONG"))                 // show the SONG MODE grid with a couple of blocks set
    {
        proc.uiSongView.store (1);
        proc.songPat[0].store (4); proc.songBars[0].store (1); proc.songTimes[0].store (1);
        proc.songPat[1].store (2); proc.songBars[1].store (2); proc.songTimes[1].store (3);
        proc.songPat[4].store (1); proc.songBars[4].store (4); proc.songTimes[4].store (2);
        proc.uiSongRun.store (2); proc.uiSongPtr.store (1);
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    ed->setBounds (0, 0, ed->getWidth(), ed->getHeight());
    juce::Image img = ed->createComponentSnapshot (ed->getLocalBounds());
    juce::File out ("/tmp/dl_editor.png");
    out.deleteFile();
    juce::FileOutputStream fos (out);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, fos);
    return 0;
}
