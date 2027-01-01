#pragma once
// BassMarkov - generate basslines that stay in the style of the in-house bass corpus instead of
// wandering. Lessons applied (for a small, consistent, loop-based corpus):
//   * NO PITCH DRIFT: pitch is stored ABSOLUTELY as an offset (scale-degree + octave) from the song
//     root, never as a cumulative interval - so the line can't random-walk out of key.
//   * GRID + POSITION: one state per 16th step, and every transition is keyed by the step's position
//     in the bar, so the root pedal stays on the strong beats and fills land where the artist puts them.
//   * VARIABLE ORDER (2 -> 1 -> position marginal), only taking a higher-order bucket when it offers a
//     real choice (>= 2 distinct exits) so motifs are reproduced but never copied verbatim.
//   * TEMPERATURE to surface the artist's rare (~5%) quirks.
//   * LOOP: the corpus is overwhelmingly a single 16-step bar repeated, so we synthesise one bar and
//     tile it - the output loops like the source rather than evolving aimlessly.
#include <vector>
#include <map>
#include <array>
#include <cmath>
#include <juce_core/juce_core.h>
#include "BassDb.h"

namespace dlbassmarkov
{
    static constexpr int kBar = 16, kRest = 0;
    inline int clampOff (int o) { return juce::jlimit (-24, 24, o); }
    inline int tokOf (int off, int acc) { return 1 + (clampOff (off) + 24) + 49 * (acc ? 1 : 0); }   // 1..98
    inline bool isRest (int t) { return t == kRest; }
    inline int  offOf (int t)  { int x = t - 1; return (x % 49) - 24; }
    inline int  accOf (int t)  { return (t - 1) / 49; }

    struct Model
    {
        std::array<std::map<int,double>, kBar>  posM;    // per step-position token distribution
        std::map<int64_t, std::map<int,double>> o1, o2;  // (pos,prev[,prev2]) -> token
        bool ok = false;
    };

    inline const Model& model()
    {
        static Model m = []
        {
            Model q;
            for (const auto& seq : dlbassdb::seqs())
            {
                std::map<int,std::pair<int,int>> bystep;   // step -> (pitch, vel), lowest note
                int lo = 1<<30, hi = -(1<<30);
                for (const auto& e : seq)
                {
                    auto it = bystep.find (e.step);
                    if (it == bystep.end() || e.pitch < it->second.first) bystep[e.step] = { e.pitch, e.vel };
                    lo = juce::jmin (lo, e.step); hi = juce::jmax (hi, e.step);
                }
                if (bystep.empty()) continue;
                std::vector<int> toks;
                for (int s = lo; s <= hi; ++s)
                {
                    auto it = bystep.find (s);
                    toks.push_back (it == bystep.end() ? kRest : tokOf (clampOff (it->second.first - 36), it->second.second >= 100));
                }
                for (int i = 0; i < (int) toks.size(); ++i)
                {
                    const int pos = i % kBar;
                    q.posM[(size_t) pos][toks[(size_t) i]] += 1.0;
                    if (i >= 1) q.o1[(int64_t) pos * 100 + toks[(size_t)(i-1)]][toks[(size_t) i]] += 1.0;
                    if (i >= 2) q.o2[((int64_t) pos * 100 + toks[(size_t)(i-2)]) * 100 + toks[(size_t)(i-1)]][toks[(size_t) i]] += 1.0;
                }
            }
            q.ok = ! q.posM[0].empty();
            return q;
        }();
        return m;
    }

    inline int pick (const std::map<int,double>& m, juce::Random& rng, double temp)
    {
        if (m.empty()) return -1;
        double tot = 0.0; std::vector<std::pair<int,double>> w;
        for (auto& e : m) { const double x = std::pow (e.second, 1.0 / temp); w.push_back ({ e.first, x }); tot += x; }
        double r = rng.nextDouble() * tot;
        for (auto& e : w) { r -= e.second; if (r <= 0.0) return e.first; }
        return w.back().first;
    }

    struct Note { int step, offset, dur, accent; };

    // Generate a NEW bassline: synthesise one 16-step bar from the grid model, then tile to vlen.
    inline std::vector<Note> generate (juce::Random& rng, int vlen, double temp = 1.25)
    {
        const Model& m = model();
        std::vector<Note> out;
        if (! m.ok || vlen <= 0) return out;

        std::array<int, kBar> bar;
        int h1 = -1, h2 = -1;
        for (int i = 0; i < kBar; ++i)
        {
            const int pos = i;
            int t = -1;
            if (h2 >= 0 && h1 >= 0)
            { auto it = m.o2.find (((int64_t) pos * 100 + h2) * 100 + h1); if (it != m.o2.end() && it->second.size() >= 2) t = pick (it->second, rng, temp); }
            if (t < 0 && h1 >= 0)
            { auto it = m.o1.find ((int64_t) pos * 100 + h1); if (it != m.o1.end() && it->second.size() >= 2) t = pick (it->second, rng, temp); }
            if (t < 0) t = pick (m.posM[(size_t) pos], rng, temp);
            if (t < 0) t = kRest;
            if (i == 0 && isRest (t)) t = tokOf (0, 1);     // downbeat anchor: root hit
            bar[(size_t) i] = t; h2 = h1; h1 = t;
        }
        for (int s = 0; s < vlen; ++s)
        {
            const int t = bar[(size_t)(s % kBar)];
            if (isRest (t)) continue;
            out.push_back ({ s, offOf (t), 1, accOf (t) });
        }
        return out;
    }
}
