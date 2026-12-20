#pragma once
// ChordMarkov - build a first-order Markov model from the baked chord corpus (ChordDb.h)
// and SYNTHESISE NEW progressions from its statistics, instead of replaying a stored one
// verbatim. The model captures, across the whole corpus:
//   * chord QUALITY transitions   : P(next interval-class set | current interval-class set)
//   * ROOT-MOVEMENT distribution   : how often the root moves by each pitch-class interval
//   * DURATION distribution        : the spacing (in 16ths) between chord onsets
//   * START-QUALITY distribution   : which chord colours tend to open a progression
// Generation walks the quality chain but draws root movement and rhythm from their own
// distributions, so the (colour x motion x rhythm) combination is new - an amalgamation in
// the corpus's style, never one of the input progressions played back.
#include <vector>
#include <array>
#include <map>
#include <juce_core/juce_core.h>
#include "ChordDb.h"
#include "ChordsDb2.h"

namespace dlchordmarkov
{
    using Quality = std::vector<int>;   // sorted, unique interval classes (mod 12) relative to the root; always contains 0

    struct Model
    {
        std::vector<Quality>               qualities;   // id -> interval-class set
        std::vector<std::vector<double>>   qTrans;      // qTrans[cur][next] = transition count
        std::vector<double>                startW;      // per-quality weight of opening a progression
        std::vector<double>                qualityW;    // overall per-quality frequency (fallback)
        std::array<double,12>              rootMoveW {}; // histogram of root pitch-class movement
        std::vector<std::pair<int,double>> durW;        // (duration in 16ths, weight)
    };

    // reduce a chord voicing to (root offset, interval-class quality)
    inline Quality qualityOf (const std::vector<int>& notes, int& rootOut)
    {
        int root = notes[0];
        for (int n : notes) root = juce::jmin (root, n);
        rootOut = root;
        std::vector<int> ic;
        for (int n : notes) ic.push_back (((n - root) % 12 + 12) % 12);
        std::sort (ic.begin(), ic.end());
        ic.erase (std::unique (ic.begin(), ic.end()), ic.end());
        if (ic.empty() || ic[0] != 0) ic.insert (ic.begin(), 0);
        return ic;
    }

    inline const Model& model()
    {
        static Model m = []
        {
            Model q;
            std::map<Quality,int> idx;
            auto getId = [&] (const Quality& k) -> int
            {
                auto it = idx.find (k);
                if (it != idx.end()) return it->second;
                const int id = (int) q.qualities.size();
                idx[k] = id; q.qualities.push_back (k);
                q.qTrans.emplace_back(); q.startW.push_back (0.0); q.qualityW.push_back (0.0);
                return id;
            };

            // ingest a progression list, adding `w` to each statistic (so corpora can be blended)
            auto ingest = [&] (const auto& progList, double w)
            {
                for (const auto& prog : progList)
                {
                    int prevId = -1, prevRoot = 0, prevPos = -1;
                    bool first = true;
                    for (const auto& ch : prog)
                    {
                        if (ch.notes.empty()) continue;
                        int root = 0; const Quality ql = qualityOf (ch.notes, root);
                        const int id = getId (ql);
                        q.qualityW[(size_t) id] += w;
                        if (first) { q.startW[(size_t) id] += w; first = false; }
                        if (prevId >= 0)
                        {
                            auto& row = q.qTrans[(size_t) prevId];
                            if ((int) row.size() < (int) q.qualities.size()) row.resize (q.qualities.size(), 0.0);
                            row[(size_t) id] += w;
                            const int mv = ((root - prevRoot) % 12 + 12) % 12;
                            q.rootMoveW[(size_t) mv] += w;
                            const int d = juce::jlimit (1, 16, ch.pos - prevPos);
                            bool found = false;
                            for (auto& dw : q.durW) if (dw.first == d) { dw.second += w; found = true; break; }
                            if (! found) q.durW.push_back ({ d, w });
                        }
                        prevId = id; prevRoot = root; prevPos = ch.pos;
                    }
                }
            };

            // existing baked corpus at full weight, then the uploaded chords database blended in at
            // 50% influence (its total statistical mass = 0.5x the existing corpus's).
            auto countChords = [] (const auto& pl) { size_t c = 0; for (auto& p : pl) c += p.size(); return c; };
            ingest (dlchorddb::kProgs, 1.0);
            const double oldMass = (double) countChords (dlchorddb::kProgs);
            const double newMass = (double) countChords (dlchordsdb2::progs());
            if (newMass > 0.0) ingest (dlchordsdb2::progs(), 0.5 * oldMass / newMass);
            // square off every transition row to the final quality count
            for (auto& row : q.qTrans) row.resize (q.qualities.size(), 0.0);
            // guarantee a usable duration/root-move spread even if the corpus was tiny
            if (q.durW.empty()) { q.durW = { {4,1.0}, {8,1.0}, {2,0.5} }; }
            double rm = 0.0; for (double v : q.rootMoveW) rm += v;
            if (rm <= 0.0) { q.rootMoveW[0] = 2; q.rootMoveW[5] = 1; q.rootMoveW[7] = 1; }
            return q;
        }();
        return m;
    }

    // weighted pick from a vector of weights; returns -1 if all zero
    inline int pick (const std::vector<double>& w, juce::Random& rng)
    {
        double sum = 0.0; for (double v : w) sum += v;
        if (sum <= 0.0) return -1;
        double r = rng.nextDouble() * sum;
        for (int i = 0; i < (int) w.size(); ++i) { r -= w[(size_t) i]; if (r <= 0.0) return i; }
        return (int) w.size() - 1;
    }

    // Generate a NEW progression that fills ~vlen 16ths. Positions are cumulative; `notes` are
    // semitone offsets relative to the tonic (root folded near 0 so the bass stays centred). The
    // caller snaps base+offset to the active key/scale, exactly as it did for a stored progression.
    inline std::vector<dlchorddb::Chord> generate (juce::Random& rng, int vlen)
    {
        const Model& m = model();
        std::vector<dlchorddb::Chord> out;
        if (m.qualities.empty() || vlen <= 0) return out;

        // opening chord: from the start distribution (fall back to overall frequency)
        int cur = pick (m.startW, rng);
        if (cur < 0) cur = pick (m.qualityW, rng);
        if (cur < 0) cur = 0;

        int root = 0;                 // tonic, signed and folded to [-5, 6]
        int pos  = 0;
        int guard = 0;
        while (pos < vlen && guard++ < 128)
        {
            // emit current chord (root offset + its interval classes), lightly de-duplicated
            dlchorddb::Chord ch; ch.pos = pos; ch.dur = 2;
            std::vector<int> notes;
            for (int ic : m.qualities[(size_t) cur]) notes.push_back (root + ic);
            std::sort (notes.begin(), notes.end());
            notes.erase (std::unique (notes.begin(), notes.end()), notes.end());
            ch.notes = notes;
            out.push_back (ch);

            // rhythm: next onset is this one + a duration drawn from the corpus spacing
            std::vector<double> dw; std::vector<int> dv;
            for (auto& p : m.durW) { dv.push_back (p.first); dw.push_back (p.second); }
            int di = pick (dw, rng);
            int dur = (di >= 0 ? dv[(size_t) di] : 4);
            dur = juce::jlimit (2, 16, dur);
            pos += dur;

            // root movement: drawn from the corpus histogram, independent of the quality chain
            std::vector<double> rmw (m.rootMoveW.begin(), m.rootMoveW.end());
            int mv = pick (rmw, rng); if (mv < 0) mv = 0;
            root += mv; while (root > 6) root -= 12; while (root < -5) root += 12;

            // next quality: Markov step on the quality chain, blended with the overall frequency so
            // a quality that was only ever seen once in the corpus can't force a verbatim replay
            int next = -1;
            const auto& row = m.qTrans[(size_t) cur];
            double rowSum = 0.0; for (double v : row) rowSum += v;
            if (rowSum > 0.0 && rng.nextDouble() < 0.75) next = pick (row, rng);
            if (next < 0) next = pick (m.qualityW, rng);
            if (next < 0) next = cur;
            cur = next;
        }
        return out;
    }
}
