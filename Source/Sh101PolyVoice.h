#pragma once
#include "Sh101Voice.h"

// Polyphonic SH-101: a bank of the monophonic dlsh101::Engine (one per voice),
// with simple last-note voice allocation + release-aware stealing. Reuses the
// full SH-101 render path per voice so every voice sounds identical to MELODY's
// mono SH-101. Used by MELODY 2.
namespace dlsh101poly
{
    using Params = dlsh101::Params;

    struct Engine
    {
        static constexpr int kVoices = 6;
        std::vector<dlsh101::Engine> v;
        int      note[kVoices];
        bool     gated[kVoices];
        unsigned age[kVoices];
        unsigned ageCtr = 0;
        juce::AudioBuffer<float> vb;

        void prepare (double sr, int blockSize)
        {
            v.clear(); v.resize (kVoices);
            for (auto& e : v) e.prepare (sr, blockSize);
            for (int i = 0; i < kVoices; ++i) { note[i] = -1; gated[i] = false; age[i] = 0; }
            vb.setSize (2, blockSize > 0 ? blockSize : 512);
        }

        int alloc()
        {
            for (int i = 0; i < kVoices; ++i) if (! gated[i] && v[i].mstg == 0) return i;  // fully idle
            for (int i = 0; i < kVoices; ++i) if (! gated[i])                   return i;  // releasing tail
            int idx = 0; unsigned best = 0;                                                // steal oldest held
            for (int i = 0; i < kVoices; ++i) { unsigned a = ageCtr - age[i]; if (a >= best) { best = a; idx = i; } }
            return idx;
        }

        void noteOn (int n)
        {
            const int i = alloc();
            note[i] = n; gated[i] = true; age[i] = ++ageCtr;
            v[i].noteOn (n);
        }

        void noteOff (int n)
        {
            for (int i = 0; i < kVoices; ++i)
                if (gated[i] && note[i] == n) { v[i].noteOff (n); gated[i] = false; }
        }

        void allOff() { for (int i = 0; i < kVoices; ++i) { v[i].allOff(); gated[i] = false; note[i] = -1; } }

        void renderBlock (juce::AudioBuffer<float>& out, const Params& p, float unused)
        {
            const int ns = out.getNumSamples();
            out.clear();
            if (vb.getNumSamples() < ns) vb.setSize (2, ns, false, false, true);
            for (int i = 0; i < kVoices; ++i)
            {
                vb.setSize (2, ns, false, false, true); vb.clear();
                v[i].renderBlock (vb, p, unused);
                out.addFrom (0, 0, vb, 0, 0, ns);
                out.addFrom (1, 0, vb, 1, 0, ns);
            }
        }
    };
}
