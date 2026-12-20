#pragma once
// MelodyMarkov - melodic lines that actually sound like the uploaded melody MIDI database.
//
// Melodies live in their CONTOUR, not in absolute pitches: they move mostly stepwise, turn around,
// stay inside a limited range, and repeat little shapes. An absolute pitch model (what the bass uses)
// throws that away and "jumps all over". So this model is built on INTERVALS:
//   * every transition is an interval (semitones) from the previous note, learned from the corpus,
//     conditioned on the two previous intervals (order-2 -> order-1 -> marginal). The corpus is
//     overwhelmingly small intervals, so the generated line is stepwise like the source.
//   * the pitch is clamped to the corpus's observed RANGE, and an interval that would leave the range
//     is reflected back in - so the line wanders like a melody but never runs away.
//   * onsets follow a per-16th-step rhythm template taken from the corpus, and note lengths come from
//     the corpus duration histogram.
//   * starting pitch is sampled from where corpus melodies actually begin.
// The database drives ~75% of interval choices; ~25% falls back to the (still corpus-derived, still
// mostly-stepwise) marginal, so it is varied without becoming random. generateNotes() snaps the
// result to the current key/scale, so everything stays diatonic.
#include <vector>
#include <map>
#include <array>
#include <cmath>
#include <juce_core/juce_core.h>
#include "MelodyDb.h"

namespace dlmelodymarkov
{
    static constexpr int kBar = 16, kNone = -999;
    static constexpr double kDbInfluence = 0.75;
    inline int clampOff (int o) { return juce::jlimit (-24, 24, o); }
    inline int clampIv  (int d) { return juce::jlimit (-12, 12, d); }

    struct Model
    {
        int lo = -5, hi = 14;                            // melodic range (offset from C3 = 48)
        std::vector<std::pair<int,double>>  startW;      // where melodies begin
        std::map<int, std::map<int,double>> iv1;         // prevIv -> iv
        std::map<int, std::map<int,double>> iv2;         // (prevPrevIv, prevIv) -> iv
        std::map<int,double>                ivM;         // marginal interval distribution
        std::array<double,kBar>             onsetP {};   // onset probability per 16th position
        std::vector<std::pair<int,double>>  durW;        // note-length histogram
        bool ok = false;
    };

    inline void bump (std::vector<std::pair<int,double>>& h, int k) { for (auto& e : h) if (e.first == k) { e.second += 1.0; return; } h.push_back ({ k, 1.0 }); }

    inline const Model& model()
    {
        static Model m = []
        {
            Model q;
            int lo = 1 << 30, hi = -(1 << 30), nfiles = 0, nbars = 0;
            std::array<int,kBar> onsetCnt {};
            for (const auto& seq : dlmelodydb::seqs())
            {
                std::map<int,std::array<int,2>> bystep;          // step -> (pitch, dur), monophonic
                for (const auto& e : seq) { auto it = bystep.find (e.step); if (it == bystep.end() || e.pitch > it->second[0]) bystep[e.step] = { e.pitch, e.dur }; }
                if (bystep.empty()) continue;
                ++nfiles; nbars += bystep.rbegin()->first / kBar + 1;    // how many bars this file spans
                // octave-fold: the MIDI's absolute octave is arbitrary (only contour matters), so centre
                // every file's mean pitch near C3 - keeps all generated lines in one musical register.
                double mean = 0.0; for (const auto& kv : bystep) mean += kv.second[0] - 48; mean /= (double) bystep.size();
                const int octShift = -(int) std::lround (mean / 12.0) * 12;
                bool first = true; int prevOff = 0, ivA = kNone, ivB = kNone;
                for (const auto& kv : bystep)
                {
                    const int off = clampOff (kv.second[0] - 48 + octShift), dur = kv.second[1];
                    lo = juce::jmin (lo, off); hi = juce::jmax (hi, off);
                    onsetCnt[(size_t) (kv.first % kBar)]++;
                    bump (q.durW, juce::jlimit (1, 8, dur));
                    if (first) { bump (q.startW, off); first = false; }
                    else
                    {
                        const int iv = clampIv (off - prevOff);
                        q.ivM[iv] += 1.0;
                        if (ivB != kNone)               q.iv1[ivB][iv] += 1.0;
                        if (ivA != kNone && ivB != kNone) q.iv2[(ivA + 12) * 25 + (ivB + 12)][iv] += 1.0;
                        ivA = ivB; ivB = iv;
                    }
                    prevOff = off;
                }
            }
            if (nfiles > 0)
            {
                q.lo = lo; q.hi = hi;
                const int denom = juce::jmax (1, nbars);
                for (int p = 0; p < kBar; ++p) q.onsetP[(size_t) p] = juce::jlimit (0.04, 0.92, (double) onsetCnt[(size_t) p] / denom);
            }
            if (q.durW.empty())   q.durW = { {1,4.0},{2,2.0} };
            if (q.startW.empty()) q.startW = { {0,1.0} };
            if (q.ivM.empty())    q.ivM = { {0,1.0},{1,2.0},{-1,2.0},{2,1.0},{-2,1.0} };
            q.ok = (nfiles > 0);
            return q;
        }();
        return m;
    }

    inline int pick (const std::map<int,double>& m, juce::Random& rng, double temp = 1.0)
    {
        if (m.empty()) return kNone;
        double tot = 0.0; std::vector<std::pair<int,double>> w;
        for (auto& e : m) { const double x = std::pow (e.second, 1.0 / temp); w.push_back ({ e.first, x }); tot += x; }
        double r = rng.nextDouble() * tot;
        for (auto& e : w) { r -= e.second; if (r <= 0.0) return e.first; }
        return w.back().first;
    }
    inline int pickPair (const std::vector<std::pair<int,double>>& h, juce::Random& rng)
    { double s = 0; for (auto& e : h) s += e.second; if (s <= 0) return 0; double r = rng.nextDouble() * s; for (auto& e : h) { r -= e.second; if (r <= 0) return e.first; } return h.back().first; }

    struct Note { int step, offset, dur, accent; };

    // Generate a NEW melodic line (~vlen 16ths). `offset` is semitones from C3 (48); generateNotes
    // adds the key and snaps to scale.
    inline std::vector<Note> generate (juce::Random& rng, int vlen)
    {
        const Model& m = model();
        std::vector<Note> out;
        if (! m.ok || vlen <= 0) return out;
        int off = juce::jlimit (m.lo, m.hi, pickPair (m.startW, rng));
        int ivA = kNone, ivB = kNone; bool placed = false;
        for (int s = 0; s < vlen; ++s)
        {
            if (rng.nextDouble() > m.onsetP[(size_t) (s % kBar)]) continue;          // rest (corpus rhythm)
            if (! placed) placed = true;                                             // first note keeps the sampled start
            else
            {
                int iv = kNone;
                if (rng.nextDouble() < kDbInfluence)                                 // 75% conditioned on recent contour
                {
                    if (ivA != kNone && ivB != kNone) { auto it = m.iv2.find ((ivA + 12) * 25 + (ivB + 12)); if (it != m.iv2.end() && it->second.size() >= 2) iv = pick (it->second, rng); }
                    if (iv == kNone && ivB != kNone)  { auto it = m.iv1.find (ivB);                           if (it != m.iv1.end() && it->second.size() >= 2) iv = pick (it->second, rng); }
                }
                if (iv == kNone) iv = pick (m.ivM, rng, 1.1);                         // 25% (or fallback): corpus marginal
                if (iv == kNone) iv = 0;
                int cand = off + iv;
                if (cand > m.hi || cand < m.lo) { iv = -iv; cand = off + iv; }        // reflect back into range
                off = juce::jlimit (m.lo - 1, m.hi + 1, cand);
                ivA = ivB; ivB = iv;
            }
            out.push_back ({ s, off, pickPair (m.durW, rng), 0 });
        }
        return out;
    }
}
