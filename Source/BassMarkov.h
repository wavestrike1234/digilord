#pragma once
// BassMarkov - build a first-order Markov model from the baked bass corpus (BassDb.h, normalized to
// C) and SYNTHESISE NEW basslines from its statistics, so none of the submitted MIDI is replayed
// verbatim but the result shares the corpus's compositional style. The model captures:
//   * PITCH movement : P(next semitone-offset-from-C2 | current) - harmony + octave leaps
//   * RHYTHM         : inter-onset gap histogram + note-duration histogram (in 16ths)
//   * START          : which offset tends to open a line
// Generation walks the pitch chain but draws rhythm from its own histograms, so the
// (pitch x rhythm) combination is new. Slides/accents are added afterwards by the TB pass.
#include <vector>
#include <array>
#include <juce_core/juce_core.h>
#include "BassDb.h"

namespace dlbassmarkov
{
    static constexpr int kLo = -24, kHi = 24, kN = kHi - kLo + 1;   // offset range (semitones from C2)
    inline int clampOff (int o) { return juce::jlimit (kLo, kHi, o); }
    inline int idx (int o)      { return clampOff (o) - kLo; }

    struct Model
    {
        std::vector<std::vector<double>>   trans;    // trans[cur][next] transition counts (offset chain)
        std::array<double, kN>             start {}; // opening-offset weights
        std::array<double, kN>             freq  {}; // overall offset frequency (fallback)
        std::vector<std::pair<int,double>> gapW;     // inter-onset gap (16ths) histogram
        std::vector<std::pair<int,double>> durW;     // note-duration histogram
    };

    inline void bump (std::vector<std::pair<int,double>>& h, int k, double w = 1.0)
    {
        for (auto& e : h) if (e.first == k) { e.second += w; return; }
        h.push_back ({ k, w });
    }

    inline const Model& model()
    {
        static Model m = []
        {
            Model q; q.trans.assign (kN, std::vector<double> (kN, 0.0));
            for (const auto& seq : dlbassdb::seqs())
            {
                // monophonic onset stream (collapse chords to their lowest note per onset)
                std::vector<std::pair<int,int>> onsets;   // (step, offset)
                std::vector<int> durs;
                int lastStep = -1;
                for (const auto& e : seq)
                {
                    const int off = clampOff (e.pitch - 36);
                    if (e.step != lastStep) { onsets.push_back ({ e.step, off }); durs.push_back (e.dur); lastStep = e.step; }
                    else if (off < onsets.back().second) onsets.back().second = off;   // keep the lowest
                }
                if (onsets.empty()) continue;
                q.start[(size_t) idx (onsets[0].second)] += 1.0;
                for (size_t k = 0; k < onsets.size(); ++k)
                {
                    q.freq[(size_t) idx (onsets[k].second)] += 1.0;
                    bump (q.durW, juce::jlimit (1, 8, durs[k]));
                    if (k + 1 < onsets.size())
                    {
                        q.trans[(size_t) idx (onsets[k].second)][(size_t) idx (onsets[k+1].second)] += 1.0;
                        bump (q.gapW, juce::jlimit (1, 16, onsets[k+1].first - onsets[k].first));
                    }
                }
            }
            if (q.gapW.empty()) q.gapW = { {1,8.0},{2,2.0} };
            if (q.durW.empty()) q.durW = { {1,8.0},{2,2.0} };
            return q;
        }();
        return m;
    }

    inline int pickW (const std::vector<double>& w, juce::Random& rng)
    {
        double s = 0.0; for (double v : w) s += v; if (s <= 0.0) return -1;
        double r = rng.nextDouble() * s;
        for (int i = 0; i < (int) w.size(); ++i) { r -= w[(size_t) i]; if (r <= 0.0) return i; }
        return (int) w.size() - 1;
    }
    inline int pickArr (const std::array<double,kN>& a, juce::Random& rng)
    {
        return pickW (std::vector<double> (a.begin(), a.end()), rng);
    }
    inline int pickPair (const std::vector<std::pair<int,double>>& h, juce::Random& rng)
    {
        std::vector<double> w; for (auto& e : h) w.push_back (e.second);
        const int i = pickW (w, rng); return i < 0 ? -1 : h[(size_t) i].first;
    }

    struct Note { int step, offset, dur; };

    // Generate a NEW bassline that fills ~vlen 16ths. `offset` is semitones from C2 (the caller adds
    // the song key and snaps to scale); the TB pass then adds the 10% slides / 30% accents.
    inline std::vector<Note> generate (juce::Random& rng, int vlen)
    {
        const Model& m = model();
        std::vector<Note> out;
        if (vlen <= 0) return out;
        int cur = pickArr (m.start, rng); if (cur < 0) cur = pickArr (m.freq, rng); if (cur < 0) cur = idx (0);
        int pos = 0, guard = 0;
        while (pos < vlen && guard++ < 512)
        {
            int dur = pickPair (m.durW, rng); if (dur < 1) dur = 1;
            out.push_back ({ pos, kLo + cur, juce::jlimit (1, 8, dur) });
            int gap = pickPair (m.gapW, rng); if (gap < 1) gap = 1;
            pos += gap;
            // next offset: Markov step blended with overall frequency so a rarely-seen offset can't
            // force a verbatim replay
            const auto& row = m.trans[(size_t) cur];
            double rs = 0.0; for (double v : row) rs += v;
            int nxt = -1;
            if (rs > 0.0 && rng.nextDouble() < 0.78) nxt = pickW (row, rng);
            if (nxt < 0) nxt = pickArr (m.freq, rng);
            if (nxt < 0) nxt = cur;
            cur = nxt;
        }
        return out;
    }
}
