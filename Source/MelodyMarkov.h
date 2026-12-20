#pragma once
// MelodyMarkov - a first-order Markov model built from the melody MIDI database (MelodyDb.h,
// normalized to C), used to synthesise NEW melodic lines in the corpus's style. The uploaded
// database is given 75% of the influence; the remaining 25% is a generic diatonic step walk (the
// behaviour that was there before), so the corpus dominates without fully erasing the old feel.
// No submitted phrase is replayed verbatim: the pitch chain is Markov and the rhythm is drawn from
// its own histograms, so the (pitch x rhythm) combination is new.
#include <vector>
#include <array>
#include <juce_core/juce_core.h>
#include "MelodyDb.h"

namespace dlmelodymarkov
{
    static constexpr int kLo = -24, kHi = 24, kN = kHi - kLo + 1;   // semitone offset from C3 (gbase melody)
    static constexpr double kDbInfluence = 0.75;                    // database vs generic-walk weight
    inline int clampOff (int o) { return juce::jlimit (kLo, kHi, o); }
    inline int idx (int o)      { return clampOff (o) - kLo; }

    struct Model
    {
        std::vector<std::vector<double>>   trans;
        std::array<double, kN>             start {};
        std::array<double, kN>             freq  {};
        std::vector<std::pair<int,double>> gapW;
        std::vector<std::pair<int,double>> durW;
    };

    inline void bump (std::vector<std::pair<int,double>>& h, int k, double w = 1.0)
    { for (auto& e : h) if (e.first == k) { e.second += w; return; } h.push_back ({ k, w }); }

    inline const Model& model()
    {
        static Model m = []
        {
            Model q; q.trans.assign (kN, std::vector<double> (kN, 0.0));
            for (const auto& seq : dlmelodydb::seqs())
            {
                for (size_t k = 0; k < seq.size(); ++k)
                {
                    const int off = clampOff (seq[k].pitch - 48);
                    q.freq[(size_t) idx (off)] += 1.0;
                    bump (q.durW, juce::jlimit (1, 8, seq[k].dur));
                    if (k == 0) q.start[(size_t) idx (off)] += 1.0;
                    if (k + 1 < seq.size())
                    {
                        const int noff = clampOff (seq[k+1].pitch - 48);
                        q.trans[(size_t) idx (off)][(size_t) idx (noff)] += 1.0;
                        bump (q.gapW, juce::jlimit (1, 16, seq[k+1].step - seq[k].step));
                    }
                }
            }
            if (q.gapW.empty()) q.gapW = { {1,4.0},{2,3.0},{4,1.0} };
            if (q.durW.empty()) q.durW = { {1,4.0},{2,2.0} };
            return q;
        }();
        return m;
    }

    inline int pickW (const std::vector<double>& w, juce::Random& rng)
    { double s=0; for(double v:w) s+=v; if(s<=0) return -1; double r=rng.nextDouble()*s;
      for(int i=0;i<(int)w.size();++i){ r-=w[(size_t)i]; if(r<=0) return i;} return (int)w.size()-1; }
    inline int pickArr (const std::array<double,kN>& a, juce::Random& rng)
    { return pickW (std::vector<double>(a.begin(),a.end()), rng); }
    inline int pickPair (const std::vector<std::pair<int,double>>& h, juce::Random& rng)
    { std::vector<double> w; for(auto&e:h) w.push_back(e.second); int i=pickW(w,rng); return i<0?-1:h[(size_t)i].first; }

    struct Note { int step, offset, dur; };

    // generic diatonic-ish step (the 25% "what was already there"): small up/down moves
    inline int genericStep (int off, juce::Random& rng)
    {
        const float r = rng.nextFloat();
        int mv = (r < 0.28f) ? 2 : (r < 0.56f) ? -2 : (r < 0.72f) ? 1 : (r < 0.88f) ? -1 : (r < 0.94f) ? 3 : -3;
        return clampOff (off + mv);
    }

    // Generate a NEW melodic line (~vlen 16ths). `offset` is semitones from C3; the caller adds the
    // song key and snaps to scale.
    inline std::vector<Note> generate (juce::Random& rng, int vlen)
    {
        const Model& m = model();
        std::vector<Note> out; if (vlen <= 0) return out;
        int cur = pickArr (m.start, rng); if (cur < 0) cur = pickArr (m.freq, rng); if (cur < 0) cur = idx (0);
        int pos = 0, guard = 0;
        while (pos < vlen && guard++ < 512)
        {
            int dur = pickPair (m.durW, rng); if (dur < 1) dur = 1;
            out.push_back ({ pos, kLo + cur, juce::jlimit (1, 8, dur) });
            int gap = pickPair (m.gapW, rng); if (gap < 1) gap = 1;
            pos += gap;
            int nxt;
            if (rng.nextDouble() < kDbInfluence)       // 75%: database Markov (blended with freq for novelty)
            {
                const auto& row = m.trans[(size_t) cur];
                double rs = 0; for (double v : row) rs += v;
                nxt = (rs > 0 && rng.nextDouble() < 0.8) ? pickW (row, rng) : pickArr (m.freq, rng);
                if (nxt < 0) nxt = cur;
            }
            else nxt = idx (genericStep (kLo + cur, rng));   // 25%: generic diatonic walk
            cur = nxt;
        }
        return out;
    }
}
