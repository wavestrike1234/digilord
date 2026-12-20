#pragma once
// MelodyMarkov - melodic lines in the style of the melody MIDI database, built the same drift-proof
// way as the bass: pitch stored ABSOLUTELY (scale-degree + octave from the root, never cumulative
// intervals), one state per 16th step, transitions keyed by step position, variable order (2 -> 1 ->
// position marginal) with a >=2-distinct-exit rule, and temperature to surface rare moves. Unlike the
// bass it FLOWS across the whole pattern (melodies evolve, they are not a one-bar loop) and carries
// per-note durations sampled from the corpus. The uploaded database drives ~75% of the choices; the
// other ~25% falls back to the broader position marginal so it is not rigidly deterministic.
#include <vector>
#include <map>
#include <array>
#include <cmath>
#include <juce_core/juce_core.h>
#include "MelodyDb.h"

namespace dlmelodymarkov
{
    static constexpr int kBar = 16, kRest = 0;
    static constexpr double kDbInfluence = 0.75;
    inline int clampOff (int o) { return juce::jlimit (-24, 24, o); }
    inline int tokOf (int off, int acc) { return 1 + (clampOff (off) + 24) + 49 * (acc ? 1 : 0); }
    inline bool isRest (int t) { return t == kRest; }
    inline int  offOf (int t)  { int x = t - 1; return (x % 49) - 24; }
    inline int  accOf (int t)  { return (t - 1) / 49; }

    struct Model
    {
        std::array<std::map<int,double>, kBar>  posM;
        std::map<int64_t, std::map<int,double>> o1, o2;
        std::vector<std::pair<int,double>>      durW;    // onset-duration histogram (16ths)
        bool ok = false;
    };

    inline void bump (std::vector<std::pair<int,double>>& h, int k) { for (auto& e : h) if (e.first == k) { e.second += 1.0; return; } h.push_back ({ k, 1.0 }); }

    inline const Model& model()
    {
        static Model m = []
        {
            Model q;
            for (const auto& seq : dlmelodydb::seqs())
            {
                std::map<int,std::array<int,3>> bystep;   // step -> (pitch, vel, dur) highest note
                int lo = 1<<30, hi = -(1<<30);
                for (const auto& e : seq)
                {
                    auto it = bystep.find (e.step);
                    if (it == bystep.end() || e.pitch > it->second[0]) bystep[e.step] = { e.pitch, e.vel, e.dur };
                    lo = juce::jmin (lo, e.step); hi = juce::jmax (hi, e.step);
                }
                if (bystep.empty()) continue;
                std::vector<int> toks;
                for (int s = lo; s <= hi; ++s)
                {
                    auto it = bystep.find (s);
                    if (it == bystep.end()) toks.push_back (kRest);
                    else { toks.push_back (tokOf (clampOff (it->second[0] - 48), it->second[1] >= 100)); bump (q.durW, juce::jlimit (1, 8, it->second[2])); }
                }
                for (int i = 0; i < (int) toks.size(); ++i)
                {
                    const int pos = i % kBar;
                    q.posM[(size_t) pos][toks[(size_t) i]] += 1.0;
                    if (i >= 1) q.o1[(int64_t) pos * 100 + toks[(size_t)(i-1)]][toks[(size_t) i]] += 1.0;
                    if (i >= 2) q.o2[((int64_t) pos * 100 + toks[(size_t)(i-2)]) * 100 + toks[(size_t)(i-1)]][toks[(size_t) i]] += 1.0;
                }
            }
            if (q.durW.empty()) q.durW = { {1,4.0},{2,2.0} };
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
    inline int pickPair (const std::vector<std::pair<int,double>>& h, juce::Random& rng)
    { double s=0; for(auto&e:h) s+=e.second; if(s<=0) return 1; double r=rng.nextDouble()*s; for(auto&e:h){ r-=e.second; if(r<=0) return e.first; } return h.back().first; }

    struct Note { int step, offset, dur, accent; };

    // Generate a NEW melodic line (~vlen 16ths), flowing. `offset` is semitones from C3.
    inline std::vector<Note> generate (juce::Random& rng, int vlen, double temp = 1.3)
    {
        const Model& m = model();
        std::vector<Note> out;
        if (! m.ok || vlen <= 0) return out;
        int h1 = -1, h2 = -1;
        for (int i = 0; i < vlen; ++i)
        {
            const int pos = i % kBar;
            int t = -1;
            const bool useDb = rng.nextDouble() < kDbInfluence;   // 75% conditioned, 25% broader marginal
            if (useDb)
            {
                if (h2 >= 0 && h1 >= 0)
                { auto it = m.o2.find (((int64_t) pos * 100 + h2) * 100 + h1); if (it != m.o2.end() && it->second.size() >= 2) t = pick (it->second, rng, temp); }
                if (t < 0 && h1 >= 0)
                { auto it = m.o1.find ((int64_t) pos * 100 + h1); if (it != m.o1.end() && it->second.size() >= 2) t = pick (it->second, rng, temp); }
            }
            if (t < 0) t = pick (m.posM[(size_t) pos], rng, temp * 1.15);   // marginal, a touch flatter
            if (t < 0) t = kRest;
            h2 = h1; h1 = t;
            if (! isRest (t)) out.push_back ({ i, offOf (t), pickPair (m.durW, rng), accOf (t) });
        }
        return out;
    }
}
