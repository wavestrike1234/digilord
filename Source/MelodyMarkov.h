#pragma once
// MelodyMarkov - phrase-mosaic melody generation with split sourcing.
//
// Averaging all the corpus melodies together washes the PITCH character out to a bland middle. So the
// two dimensions are sourced differently:
//   * NOTE SELECTION (pitch): drawn from only kPitchFiles (3) melodies chosen at random each time.
//     Phrases from just those 3 are recombined (phrase mosaic) with the anti-verbatim cap, so the line
//     takes on the distinct character of those 3 without playing any of them verbatim. Picking a fresh
//     3 each GENERATE is what creates variation between generations.
//   * RHYTHM, PLACEMENT and NOTE TYPES (1/16..whole): drawn from the WHOLE database - each output bar
//     borrows the onset pattern and note durations of a random corpus bar, so the groove uses the full
//     rhythmic vocabulary.
// Every note is octave-folded to within +/-kClamp semitones of the C3 baseline. generateNotes() adds
// the key and snaps to scale.
#include <vector>
#include <map>
#include <set>
#include <array>
#include <algorithm>
#include <cmath>
#include <juce_core/juce_core.h>
#include "MelodyDb.h"

namespace dlmelodymarkov
{
    static constexpr int kBar = 16, kNone = -999, kClamp = 12;
    static constexpr int kPitchFiles = 3;                       // pitch is drawn from this many files at a time
    inline int clampOff (int o) { return juce::jlimit (-30, 30, o); }

    struct PNote  { int rel, off, dur; };
    struct Phrase { std::vector<PNote> notes; int span, startOff, endOff, file; std::vector<int> succ; };
    struct Bar    { std::vector<std::pair<int,int>> ons; };     // one corpus bar: (relStep 0..15, dur)

    struct Model
    {
        std::vector<Phrase>           phrases;
        std::vector<std::vector<int>> fileStarters, filePhrases;  // phrase indices, per source file
        std::vector<Bar>              bars;                        // whole-DB rhythm/placement/duration vocabulary
        std::vector<std::vector<std::pair<int,int>>> fileRhythm;  // per file: exact (absolute step, dur) onsets, in order
        int nfiles = 0, lo = -12, hi = 12;
        bool ok = false;
    };

    inline const Model& model()
    {
        static Model q = []
        {
            Model m;
            int lo = 1 << 30, hi = -(1 << 30);
            for (const auto& seq : dlmelodydb::seqs())
            {
                std::map<int,std::array<int,2>> bystep;          // step -> (pitch, dur), monophonic
                for (const auto& e : seq) { auto it = bystep.find (e.step); if (it == bystep.end() || e.pitch > it->second[0]) bystep[e.step] = { e.pitch, e.dur }; }
                if (bystep.empty()) continue;
                const int f = m.nfiles++;
                m.fileStarters.push_back ({}); m.filePhrases.push_back ({}); m.fileRhythm.push_back ({});

                double mean = 0.0; for (const auto& kv : bystep) mean += kv.second[0] - 48; mean /= (double) bystep.size();
                const int octShift = -(int) std::lround (mean / 12.0) * 12;     // octave-fold to a central register
                std::vector<std::array<int,3>> notes;            // (step, off, dur)
                for (const auto& kv : bystep) { const int off = clampOff (kv.second[0] - 48 + octShift); notes.push_back ({ kv.first, off, juce::jlimit (1, 16, kv.second[1]) }); lo = juce::jmin (lo, off); hi = juce::jmax (hi, off); }

                // --- phrases (pitch contours), tagged by file ---
                auto flush = [&] (int from, int to)
                {
                    if (to <= from) return;
                    Phrase ph; ph.file = f; const int base = notes[(size_t) from][0];
                    for (int i = from; i < to; ++i) ph.notes.push_back ({ notes[(size_t) i][0] - base, notes[(size_t) i][1], notes[(size_t) i][2] });
                    ph.span = (notes[(size_t)(to-1)][0] - base) + notes[(size_t)(to-1)][2];
                    ph.startOff = ph.notes.front().off; ph.endOff = ph.notes.back().off;
                    const int gidx = (int) m.phrases.size();
                    if (from == 0) m.fileStarters[(size_t) f].push_back (gidx);
                    else           m.phrases.back().succ.push_back (gidx);
                    m.filePhrases[(size_t) f].push_back (gidx);
                    m.phrases.push_back (std::move (ph));
                };
                int pStart = 0;
                for (int i = 1; i < (int) notes.size(); ++i)
                { const int sil = notes[(size_t) i][0] - (notes[(size_t)(i-1)][0] + notes[(size_t)(i-1)][2]);
                  const int span = notes[(size_t) i][0] - notes[(size_t) pStart][0];
                  if (sil >= 4 || span >= 24) { flush (pStart, i); pStart = i; } }
                flush (pStart, (int) notes.size());

                // --- rhythm vocabulary: each bar's onset placement + note durations ---
                std::map<int,Bar> barmap;
                for (const auto& n : notes) barmap[n[0] / kBar].ons.push_back ({ n[0] % kBar, n[2] });
                for (auto& kv : barmap) if (! kv.second.ons.empty()) m.bars.push_back (std::move (kv.second));

                // --- whole-file rhythm: this melody's exact onsets (absolute step + duration), in order ---
                for (const auto& n : notes) m.fileRhythm[(size_t) f].push_back ({ n[0], n[2] });
            }
            if (! m.phrases.empty() && ! m.bars.empty()) { m.lo = lo; m.hi = hi; m.ok = true; }
            return m;
        }();
        return q;
    }

    struct Note { int step, offset, dur, accent; };

    // Grounded pitch stream restricted to a chosen set of phrases (from the 3 picked files), octave-
    // aligned between phrases, with the anti-verbatim cap (no more than 3 corpus notes in a row).
    inline std::vector<int> pitchStream (const Model& m, juce::Random& rng, int want,
                                         const std::vector<int>& allowed, const std::vector<int>& starters)
    {
        std::vector<int> ps;
        if (allowed.empty()) { ps.push_back (0); return ps; }
        std::set<int> allow (allowed.begin(), allowed.end());
        int idx = starters.empty() ? allowed[(size_t) rng.nextInt ((int) allowed.size())]
                                   : starters[(size_t) rng.nextInt ((int) starters.size())];
        int prevEnd = kNone, prevIdx = -1, run = 0, lastOff = kNone, safety = 0;
        while ((int) ps.size() < want && safety++ < 512)
        {
            const Phrase& ph = m.phrases[(size_t) idx];
            int shift = 0;
            if (prevEnd != kNone) { while (ph.startOff + shift - prevEnd > 7) shift -= 12; while (prevEnd - (ph.startOff + shift) > 7) shift += 12; }
            for (const auto& n : ph.notes)
            {
                int off = n.off + shift;
                if (++run >= 4 && lastOff != kNone)
                { const int orig = off; const int dir = (off > lastOff) ? 1 : (off < lastOff ? -1 : (rng.nextBool() ? 1 : -1));
                  int cand = lastOff + dir * 2; if (cand == orig) cand = lastOff - dir * 2; off = cand; run = 0; }
                ps.push_back (off); lastOff = off;
            }
            prevEnd = lastOff; const float r = rng.nextFloat(); prevIdx = idx;
            std::vector<int> succAllowed; for (int sc : ph.succ) if (allow.count (sc)) succAllowed.push_back (sc);
            if (r < 0.34f) { /* repeat phrase -> recurring motif */ }
            else if (! succAllowed.empty() && r < 0.62f) idx = succAllowed[(size_t) rng.nextInt ((int) succAllowed.size())];
            else
            {
                double tot = 0.0; std::vector<std::pair<int,double>> w;
                for (int i : allowed) { if (i == prevIdx) continue; const double d = std::abs (m.phrases[(size_t) i].startOff - prevEnd); const double wt = 1.0 / (1.0 + d); w.push_back ({ i, wt }); tot += wt; }
                double x = rng.nextDouble() * tot; idx = prevIdx;
                for (auto& e : w) { x -= e.second; if (x <= 0) { idx = e.first; break; } }
            }
        }
        if (ps.empty()) ps.push_back (0);
        return ps;
    }

    // Generate a NEW melodic line: PITCHES from 3 random corpus melodies (phrase mosaic, anti-verbatim),
    // RHYTHM/placement/durations from the whole corpus (each bar borrowed from a random corpus bar),
    // every note octave-folded to within +/-12 semis of the C3 baseline.
    inline std::vector<Note> generate (juce::Random& rng, int vlen)
    {
        const Model& m = model();
        std::vector<Note> out;
        if (! m.ok || vlen <= 0) return out;

        // pick kPitchFiles distinct files for NOTE SELECTION
        std::vector<int> files (m.nfiles); for (int i = 0; i < m.nfiles; ++i) files[(size_t) i] = i;
        for (int i = (int) files.size() - 1; i > 0; --i) std::swap (files[(size_t) i], files[(size_t) rng.nextInt (i + 1)]);
        const int nf = juce::jmin (kPitchFiles, m.nfiles);
        std::vector<int> allowed, starters;
        for (int k = 0; k < nf; ++k) { const int f = files[(size_t) k]; for (int pi : m.filePhrases[(size_t) f]) allowed.push_back (pi); for (int sp : m.fileStarters[(size_t) f]) starters.push_back (sp); }
        const std::vector<int> ps = pitchStream (m, rng, vlen + 8, allowed, starters);

        // RHYTHM from the whole DB: each output bar takes a random corpus bar's placement + durations
        int pi = 0;
        for (int bar = 0; bar * kBar < vlen; ++bar)
        {
            const Bar& br = m.bars[(size_t) rng.nextInt ((int) m.bars.size())];
            for (const auto& o : br.ons)
            {
                const int s = bar * kBar + o.first; if (s >= vlen) break;
                int off = ps[(size_t) (pi++ % (int) ps.size())];
                while (off < -kClamp) off += 12;                 // low notes up an octave
                while (off >  kClamp) off -= 12;                 // high notes down an octave
                out.push_back ({ s, off, o.second, 0 });
            }
        }
        std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.step < b.step; });
        return out;
    }

    // Generate a NEW melodic line whose RHYTHM is the EXACT onset pattern + durations of ONE randomly
    // chosen corpus melody (same file for the whole line, picked fresh each call), laid out from step 0.
    // PITCHES still come from the 3-file phrase mosaic, so the tune is new but the groove traces back to
    // a single submitted melody. `srcFile` returns which corpus file (index) the rhythm came from, -1 none.
    inline std::vector<Note> generateOneRhythm (juce::Random& rng, int vlen, int& srcFile)
    {
        const Model& m = model();
        std::vector<Note> out; srcFile = -1;
        if (! m.ok || vlen <= 0) return out;

        // pick one source file that has onsets
        std::vector<int> cand;
        for (int f = 0; f < (int) m.fileRhythm.size(); ++f) if (! m.fileRhythm[(size_t) f].empty()) cand.push_back (f);
        if (cand.empty()) return out;
        const int rf = cand[(size_t) rng.nextInt ((int) cand.size())];
        srcFile = rf;

        // PITCH mosaic: the usual kPitchFiles random files (independent of the rhythm source)
        std::vector<int> files (m.nfiles); for (int i = 0; i < m.nfiles; ++i) files[(size_t) i] = i;
        for (int i = (int) files.size() - 1; i > 0; --i) std::swap (files[(size_t) i], files[(size_t) rng.nextInt (i + 1)]);
        const int nf = juce::jmin (kPitchFiles, m.nfiles);
        std::vector<int> allowed, starters;
        for (int k = 0; k < nf; ++k) { const int f = files[(size_t) k]; for (int pi : m.filePhrases[(size_t) f]) allowed.push_back (pi); for (int sp : m.fileStarters[(size_t) f]) starters.push_back (sp); }

        const auto& rh = m.fileRhythm[(size_t) rf];
        const std::vector<int> ps = pitchStream (m, rng, (int) rh.size() + 8, allowed, starters);
        int pi = 0;
        for (const auto& ev : rh)                        // ev = (absolute step, duration) - the file's exact rhythm
        {
            const int s = ev.first; if (s < 0 || s >= vlen) continue;
            int off = ps[(size_t) (pi++ % (int) ps.size())];
            while (off < -kClamp) off += 12;
            while (off >  kClamp) off -= 12;
            out.push_back ({ s, off, ev.second, 0 });
        }
        std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.step < b.step; });
        return out;
    }
}
