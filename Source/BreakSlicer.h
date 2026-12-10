#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>

//==============================================================================
// SMP / BREAK slicer: holds its own sample, divided into N slices. Plays slices
// polyphonically (for the SMP step grid and for auditioning), or loops the whole
// sample (LOOP mode). Independent of the piano-roll SAMPLER voice.
//==============================================================================
class BreakSlicer
{
public:
    void prepare (double sr) { sampleRate = sr; allOff(); }

    bool loadFile (const juce::File& f)
    {
        allOff();
        if (! f.existsAsFile()) { buffer.setSize (0, 0); return false; }
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
        if (rd == nullptr || rd->lengthInSamples < 2) { buffer.setSize (0, 0); return false; }
        juce::AudioBuffer<float> tmp ((int) rd->numChannels, (int) rd->lengthInSamples);
        rd->read (&tmp, 0, (int) rd->lengthInSamples, 0, true, true);
        buffer.setSize (1, (int) rd->lengthInSamples); buffer.clear();
        for (int ch = 0; ch < tmp.getNumChannels(); ++ch)
            buffer.addFrom (0, 0, tmp, ch, 0, tmp.getNumSamples(), 1.0f / juce::jmax (1, tmp.getNumChannels()));
        fileRate = rd->sampleRate > 0 ? rd->sampleRate : 48000.0;
        return true;
    }

    void clear() { buffer.setSize (0, 0); allOff(); }
    bool hasSample() const { return buffer.getNumSamples() > 2; }
    int  numSamples() const { return buffer.getNumSamples(); }
    const float* data() const { return buffer.getNumSamples() > 0 ? buffer.getReadPointer (0) : nullptr; }

    // Trigger slice `idx` of `div` equal slices.
    // warpToSamples>0: time-warp so the WHOLE sample would span that many output samples
    // (i.e. one measure) - each slice then plays at the same warped rate, so the break is
    // locked to the grid regardless of its native length or the tempo. `pitch` multiplies
    // the rate on top (vari-speed: changes pitch/speed but the grid timing is unchanged).
    void playSlice (int idx, int div, float pitch, bool reverse, float level, double warpToSamples = 0.0)
    {
        if (! hasSample() || div < 1) return;
        idx = juce::jlimit (0, div - 1, idx);
        const double N = buffer.getNumSamples();
        auto* v = alloc();
        v->active = true; v->loop = false; v->rev = reverse; v->level = level;
        v->rate  = (warpToSamples > 1.0 ? (N / warpToSamples)
                                        : (double) fileRate / sampleRate) * juce::jlimit (0.25f, 4.0f, pitch);
        v->start = N * idx / div; v->end = N * (idx + 1) / div;
        v->pos   = reverse ? v->end - 1.0 : v->start;
    }

    // LOOP mode: one voice loops the whole sample (optionally reversed).
    void startLoop (float pitch, bool reverse = false)
    {
        if (! hasSample()) return;
        auto& v = voices[0];
        if (v.loop) { v.rate = (fileRate / sampleRate) * juce::jlimit (0.25f, 4.0f, pitch); v.rev = reverse; return; }
        v.active = true; v.loop = true; v.rev = reverse; v.level = 1.0f;
        v.rate = (fileRate / sampleRate) * juce::jlimit (0.25f, 4.0f, pitch);
        v.start = 0.0; v.end = buffer.getNumSamples(); v.pos = reverse ? (double) buffer.getNumSamples() - 1.0 : 0.0;
    }
    void stopLoop() { voices[0].loop = false; voices[0].active = false; }

    // restart the loop from its start (used to phase-lock the loop to the drum grid's bar)
    void syncLoopToStart() { if (voices[0].loop) voices[0].pos = voices[0].rev ? voices[0].end - 1.0 : voices[0].start; }

    // TEMPO-SYNC the loop: re-pitch so one full pass of the sample spans exactly
    // `durSamples` (the drum pattern length at the host tempo). This locks the loop's
    // playback speed - and therefore the waveform cursor - to the grid. pitch still
    // nudges it. durSamples<=0 restores natural (unsynced) playback.
    void syncLoopRate (double durSamples, float pitch)
    {
        if (! voices[0].loop) return;
        const double N = (double) buffer.getNumSamples();
        if (durSamples > 1.0 && N > 1.0)
            voices[0].rate = (N / durSamples) * juce::jlimit (0.25f, 4.0f, pitch);
        else
            voices[0].rate = (fileRate / sampleRate) * juce::jlimit (0.25f, 4.0f, pitch);
    }

    float process()
    {
        if (! hasSample()) return 0.0f;
        const float* b = buffer.getReadPointer (0);
        const int N = buffer.getNumSamples();
        float out = 0.0f;
        for (auto& v : voices)
        {
            if (! v.active) continue;
            const int i0 = (int) v.pos;
            if (i0 < 0 || i0 >= N) { v.active = false; continue; }
            const int i1 = juce::jmin (N - 1, i0 + 1);
            const float fr = (float) (v.pos - i0);
            out += (b[i0] + (b[i1] - b[i0]) * fr) * v.level;
            if (v.rev) { v.pos -= v.rate; if (v.pos <= v.start) { if (v.loop) v.pos = v.end - 1.0; else v.active = false; } }
            else       { v.pos += v.rate; if (v.pos >= v.end)   { if (v.loop) v.pos = v.start;     else v.active = false; } }
        }
        return out;
    }

    void allOff() { for (auto& v : voices) v = Voice{}; }

    // normalized playback position (0..1) of the loop or the newest one-shot, or -1 if silent,
    // so the UI can sweep a cursor across the waveform
    float playPos() const
    {
        const double N = (double) buffer.getNumSamples(); if (N < 2) return -1.0f;
        if (voices[0].active && voices[0].loop) return (float) juce::jlimit (0.0, 1.0, voices[0].pos / N);
        for (int i = 1; i < kVoices; ++i) if (voices[i].active) return (float) juce::jlimit (0.0, 1.0, voices[i].pos / N);
        return -1.0f;
    }

private:
    struct Voice { bool active = false, rev = false, loop = false; double pos = 0, start = 0, end = 0, rate = 1; float level = 1; };
    Voice* alloc()
    {
        // voices[0] is reserved for LOOP mode (stopLoop() clears it every block), so
        // one-shots (auditions + sequenced slices) use voices[1..] and never get cut.
        for (int i = 1; i < kVoices; ++i) if (! voices[i].active) return &voices[i];
        Voice* oldest = &voices[1]; double best = -1;
        for (int i = 1; i < kVoices; ++i) { const double a = voices[i].rev ? (voices[i].end - voices[i].pos) : (voices[i].pos - voices[i].start); if (a > best) { best = a; oldest = &voices[i]; } }
        return oldest;
    }
    static constexpr int kVoices = 12;
    Voice voices[kVoices];
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0, fileRate = 48000.0;
};
