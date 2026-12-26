#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "SmpStretch.h"
#include <cmath>
#include <cstring>

//==============================================================================
// Time-preserving pitch shifter (2-grain delay-line, triangular crossfade). Shifts
// pitch WITHOUT changing playback duration, so the break can play through exactly
// once per measure at any pitch. ratio = output pitch multiplier (1 = no shift).
//==============================================================================
struct BreakPitchShift
{
    void reset() { for (auto& b : buf) b = 0.0f; wp = 0; ph = 0.0f; }

    // algo 0 = AK (2-grain triangular, grainy Akai character); 1 = MDRN (4-grain Hann
    // overlap-add, much cleaner with fewer artifacts on pitch raise/lower)
    float process (float x, float ratio, int algo = 0)
    {
        buf[wp] = x;
        const int wpc = wp;
        wp = (wp + 1) % SIZE;
        if (ratio > 0.999f && ratio < 1.001f) return x;          // unity: passthrough

        // 4-point Hermite (cubic) interpolation of the delay line - far smoother than linear,
        // which is the main source of the grainy "zipper" on pitch shift.
        auto rd = [this, wpc] (float d) -> float
        {
            const float rpos = (float) wpc - d;
            int i1 = (int) std::floor (rpos);
            const float fr = rpos - (float) i1;
            const int im1 = ((i1 - 1) % SIZE + SIZE) % SIZE;
            const int i0  = ((i1)     % SIZE + SIZE) % SIZE;
            const int ip1 = ((i1 + 1) % SIZE + SIZE) % SIZE;
            const int ip2 = ((i1 + 2) % SIZE + SIZE) % SIZE;
            const float xm1 = buf[im1], x0 = buf[i0], x1 = buf[ip1], x2 = buf[ip2];
            const float c0 = x0;
            const float c1 = 0.5f * (x1 - xm1);
            const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
            const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
            return ((c3 * fr + c2) * fr + c1) * fr + c0;
        };

        if (algo >= 1)
        {
            // MDRN: short grains with high overlap (8 grains, Hann windowed, COLA). More,
            // shorter, cubic-interpolated grains + heavy overlap = no audible graininess.
            const float g = (float) GRAIN_M;
            ph += (1.0f - ratio);
            while (ph >= g)   ph -= g;
            while (ph < 0.0f) ph += g;
            constexpr int NG = 8;
            float out = 0.0f, wsum = 0.0f;
            for (int k = 0; k < NG; ++k)
            {
                float phk = ph + g * ((float) k / (float) NG);
                if (phk >= g) phk -= g;
                const float w = 0.5f - 0.5f * std::cos (6.2831853f * phk / g);   // Hann
                out  += rd (phk) * w;
                wsum += w;
            }
            return wsum > 1.0e-6f ? out / wsum : out;
        }

        // AK: 2-grain triangular crossfade (original grainy character)
        const float g = (float) GRAIN;
        ph += (1.0f - ratio);                                     // delay advances; sets the shift
        if (ph >= g)   ph -= g;
        if (ph < 0.0f) ph += g;
        const float ph2 = (ph >= g * 0.5f) ? (ph - g * 0.5f) : (ph + g * 0.5f);
        const float w1 = 1.0f - std::abs (ph  - g * 0.5f) / (g * 0.5f);   // triangular windows
        const float w2 = 1.0f - std::abs (ph2 - g * 0.5f) / (g * 0.5f);
        return rd (ph) * w1 + rd (ph2) * w2;
    }
    static constexpr int GRAIN   = 2400;   // ~50 ms grain (AK)
    static constexpr int GRAIN_M = 1200;   // ~25 ms grain (MDRN, shorter + 8x overlap, cubic)
    static constexpr int SIZE    = 8192;
    float buf[SIZE] = { 0.0f };
    int   wp = 0;
    float ph = 0.0f;
};

//==============================================================================
// SMP / BREAK slicer: holds its own sample, divided into N slices. Plays slices
// polyphonically (for the SMP step grid and for auditioning), or loops the whole
// sample (LOOP mode). Independent of the piano-roll SAMPLER voice.
//==============================================================================
class BreakSlicer
{
public:
    void prepare (double sr) { sampleRate = sr; smpStretch.prepare (sr); allOff(); }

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
    double getFileRate() const { return fileRate; }

    // restore embedded (saved) audio directly, bypassing the file path
    void loadData (const float* d, int n, double rate)
    {
        if (d == nullptr || n < 2) { buffer.setSize (0, 0); allOff(); return; }
        buffer.setSize (1, n); buffer.clear();
        std::memcpy (buffer.getWritePointer (0), d, sizeof (float) * (size_t) n);
        fileRate = rate > 0 ? rate : 48000.0;
        allOff();
    }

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
            const int i1 = (int) v.pos;
            if (i1 < 0 || i1 >= N) { v.active = false; continue; }
            const float fr = (float) (v.pos - i1);
            // 4-point Hermite (cubic) interpolation - clean vari-speed pitch (no grainy aliasing)
            const float xm1 = b[juce::jlimit (0, N - 1, i1 - 1)];
            const float x0  = b[i1];
            const float x1  = b[juce::jlimit (0, N - 1, i1 + 1)];
            const float x2  = b[juce::jlimit (0, N - 1, i1 + 2)];
            const float c1 = 0.5f * (x1 - xm1);
            const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
            const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
            out += (((c3 * fr + c2) * fr + c1) * fr + x0) * v.level;
            if (v.rev) { v.pos -= v.rate; if (v.pos <= v.start) { if (v.loop) v.pos = v.end - 1.0; else v.active = false; } }
            else       { v.pos += v.rate; if (v.pos >= v.end)   { if (v.loop) v.pos = v.start;     else v.active = false; } }
        }
        return out;
    }

    void allOff() { for (auto& v : voices) v = Voice{}; pshift.reset(); smpStretch.reset(); }

    // time-preserving pitch shift of the (already measure-locked) break output, so the pitch
    // changes while the playback still runs through once per measure, in step with the cursor
    // AK (algo 0) = the grainy 2-grain Akai shifter; MDRN (algo 1) = Signalsmith Stretch (clean spectral)
    float pitchShift (float x, float ratio, int algo = 0)
    {
        const float r = juce::jlimit (0.25f, 4.0f, ratio);
        return algo >= 1 ? smpStretch.process (x, r) : pshift.process (x, r, 0);
    }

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
    BreakPitchShift pshift;        // AK algo (grainy)
    SmpStretch      smpStretch;    // MDRN algo (Signalsmith spectral)
    double sampleRate = 44100.0, fileRate = 48000.0;
};
