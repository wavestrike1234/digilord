#pragma once
// MelodyMarkov - "phrase mosaic" melody generation.
//
// A Markov chain (even an order-2 interval one) only captures LOCAL statistics: every note is
// individually plausible but the line has no memory of a tune, so it wanders and sounds random.
// Melodies live in their PHRASES and in the repetition of them, which note-by-note models destroy.
//
// So this does not generate notes - it generates PHRASES, reusing the actual melodic fragments from
// the uploaded MIDI. Build time: every corpus melody is octave-folded to a central register and cut
// into phrases at its rests; each phrase keeps its notes intact (rhythm bound to pitch). Generation:
// lay real phrases end to end - start on a phrase that opened a corpus melody, then either REPEAT the
// current phrase (motifs recur - the single biggest "this is a tune" cue), follow the phrase that
// actually came next in the corpus, or jump to another phrase whose first note sits near the last
// note just played (a smooth join). Each phrase is octave-shifted so it continues in register. The
// result is built entirely from real fragments of the source - so you hear the source - while the
// ORDER, the cross-file recombination and the octave moves make every full line new (never a verbatim
// copy of one file). generateNotes() adds the key and snaps to scale.
#include <vector>
#include <map>
#include <cmath>
#include <juce_core/juce_core.h>
#include "MelodyDb.h"

namespace dlmelodymarkov
{
    static constexpr int kBar = 16, kNone = -999;
    inline int clampOff (int o) { return juce::jlimit (-30, 30, o); }

    static constexpr int kClamp = 12;                           // notes stay within +/-12 semis of baseline

    struct PNote  { int rel, off, dur; };                       // rel = steps from phrase start
    struct Phrase { std::vector<PNote> notes; int span, startOff, endOff; std::vector<int> succ; };
    struct Rhythm { std::vector<std::pair<int,int>> ons; int span; };   // (step,dur) of one corpus file + bar span

    struct Model
    {
        std::vector<Phrase> phrases;
        std::vector<int>    starters;                           // phrases that open a corpus melody
        std::vector<std::pair<int,double>> gapW;                // silences between consecutive phrases
        std::vector<Rhythm> rhythms;                            // each corpus file's timing/spacing, intact
        int lo = -12, hi = 12;
        bool ok = false;
    };

    inline void bump (std::vector<std::pair<int,double>>& h, int k) { for (auto& e : h) if (e.first == k) { e.second += 1.0; return; } h.push_back ({ k, 1.0 }); }

    inline const Model& model()
    {
        static Model q = []
        {
            Model m;
            int lo = 1 << 30, hi = -(1 << 30);
            for (const auto& seq : dlmelodydb::seqs())
            {
                std::map<int,std::array<int,2>> bystep;         // step -> (pitch, dur), monophonic
                for (const auto& e : seq) { auto it = bystep.find (e.step); if (it == bystep.end() || e.pitch > it->second[0]) bystep[e.step] = { e.pitch, e.dur }; }
                if (bystep.empty()) continue;
                // octave-fold the whole file to a central register (absolute octave is arbitrary)
                double mean = 0.0; for (const auto& kv : bystep) mean += kv.second[0] - 48; mean /= (double) bystep.size();
                const int octShift = -(int) std::lround (mean / 12.0) * 12;

                std::vector<std::array<int,3>> notes;           // (step, off, dur)
                for (const auto& kv : bystep) { const int off = clampOff (kv.second[0] - 48 + octShift); notes.push_back ({ kv.first, off, juce::jlimit (1, 8, kv.second[1]) }); lo = juce::jmin (lo, off); hi = juce::jmax (hi, off); }

                // keep this file's RHYTHM (onset steps + durations) intact, as one reusable skeleton
                { Rhythm rh; int maxEnd = 0; for (const auto& n : notes) { rh.ons.push_back ({ n[0], n[2] }); maxEnd = juce::jmax (maxEnd, n[0] + n[2]); }
                  rh.span = ((juce::jmax (1, maxEnd) - 1) / kBar + 1) * kBar; m.rhythms.push_back (std::move (rh)); }

                // cut into phrases at rests (>= 2 empty steps after a note) or when a phrase gets long
                int fileFirstPhrase = (int) m.phrases.size();
                int pStart = 0; int prevPhraseEnd = kNone;
                auto flush = [&] (int from, int to)             // notes[from..to) -> one phrase
                {
                    if (to <= from) return;
                    Phrase ph; const int base = notes[(size_t) from][0];
                    for (int i = from; i < to; ++i) ph.notes.push_back ({ notes[(size_t) i][0] - base, notes[(size_t) i][1], notes[(size_t) i][2] });
                    ph.span     = (notes[(size_t)(to-1)][0] - base) + notes[(size_t)(to-1)][2];
                    ph.startOff = ph.notes.front().off; ph.endOff = ph.notes.back().off;
                    const int gidx = (int) m.phrases.size();
                    if (from == 0) m.starters.push_back (gidx);  // opens the file
                    else { m.phrases.back().succ.push_back (gidx);               // follows the previous phrase
                           if (prevPhraseEnd != kNone) bump (m.gapW, juce::jlimit (0, 8, base - prevPhraseEnd)); }
                    prevPhraseEnd = notes[(size_t)(to-1)][0] + notes[(size_t)(to-1)][2];
                    m.phrases.push_back (std::move (ph));
                };
                for (int i = 1; i < (int) notes.size(); ++i)
                {
                    const int sil  = notes[(size_t) i][0] - (notes[(size_t)(i-1)][0] + notes[(size_t)(i-1)][2]);
                    const int span = notes[(size_t) i][0] - notes[(size_t) pStart][0];
                    // split only at a real break (>= a quarter rest) or once a phrase runs long, so
                    // multi-note motifs stay whole instead of fragmenting into single notes
                    if (sil >= 4 || span >= 24) { flush (pStart, i); pStart = i; }
                }
                flush (pStart, (int) notes.size());
                juce::ignoreUnused (fileFirstPhrase);
            }
            if (! m.phrases.empty()) { m.lo = lo; m.hi = hi; m.ok = true; }
            if (m.starters.empty()) for (int i = 0; i < (int) m.phrases.size(); ++i) m.starters.push_back (i);
            if (m.gapW.empty()) m.gapW = { {0,3.0},{1,2.0},{2,1.0} };
            return m;
        }();
        return q;
    }

    inline int pickPair (const std::vector<std::pair<int,double>>& h, juce::Random& rng)
    { double s = 0; for (auto& e : h) s += e.second; if (s <= 0) return 0; double r = rng.nextDouble() * s; for (auto& e : h) { r -= e.second; if (r <= 0) return e.first; } return h.back().first; }

    struct Note { int step, offset, dur, accent; };

    // Build a GROUNDED pitch stream (>= want notes) by walking real corpus phrase contours - octave-
    // aligned between phrases, with the anti-verbatim cap (no more than 3 corpus notes in a row; the
    // 4th is nudged a step to a nearby tone). Only the pitch ORDER is produced here; rhythm is applied
    // separately from a single chosen file.
    inline std::vector<int> pitchStream (const Model& m, juce::Random& rng, int want)
    {
        std::vector<int> ps;
        int idx = m.starters[(size_t) rng.nextInt ((int) m.starters.size())];
        int prevEnd = kNone, prevIdx = -1, run = 0, lastOff = kNone, safety = 0;
        while ((int) ps.size() < want && safety++ < 512)
        {
            const Phrase& ph = m.phrases[(size_t) idx];
            int shift = 0;
            if (prevEnd != kNone) { while (ph.startOff + shift - prevEnd > 7) shift -= 12; while (prevEnd - (ph.startOff + shift) > 7) shift += 12; }
            for (const auto& n : ph.notes)
            {
                int off = n.off + shift;
                if (++run >= 4 && lastOff != kNone)                      // anti-verbatim: break runs of 4
                { const int orig = off; const int dir = (off > lastOff) ? 1 : (off < lastOff ? -1 : (rng.nextBool() ? 1 : -1));
                  int cand = lastOff + dir * 2; if (cand == orig) cand = lastOff - dir * 2; off = cand; run = 0; }
                ps.push_back (off); lastOff = off;
            }
            prevEnd = lastOff;
            const float r = rng.nextFloat(); prevIdx = idx;
            if (r < 0.34f) { /* repeat phrase -> recurring motif */ }
            else if (! ph.succ.empty() && r < 0.62f) idx = ph.succ[(size_t) rng.nextInt ((int) ph.succ.size())];
            else
            {
                double tot = 0.0; std::vector<std::pair<int,double>> w;
                for (int i = 0; i < (int) m.phrases.size(); ++i) { if (i == prevIdx) continue; const double d = std::abs (m.phrases[(size_t) i].startOff - prevEnd); const double wt = 1.0 / (1.0 + d); w.push_back ({ i, wt }); tot += wt; }
                double x = rng.nextDouble() * tot; idx = prevIdx;
                for (auto& e : w) { x -= e.second; if (x <= 0) { idx = e.first; break; } }
            }
        }
        if (ps.empty()) ps.push_back (0);
        return ps;
    }

    // Generate a NEW melodic line: the TIMING and note spacing come from ONE randomly chosen corpus
    // MIDI (its rhythm kept intact, tiled to fill vlen); the PITCHES are freshly generated from the
    // corpus contour. Every note is octave-folded to within +/-12 semitones of the C3 baseline, so
    // nothing drops super low. `offset` is semitones from C3 (48); generateNotes adds key + snaps.
    inline std::vector<Note> generate (juce::Random& rng, int vlen)
    {
        const Model& m = model();
        std::vector<Note> out;
        if (! m.ok || vlen <= 0 || m.rhythms.empty()) return out;

        const Rhythm& rh = m.rhythms[(size_t) rng.nextInt ((int) m.rhythms.size())];   // one random file's rhythm
        if (rh.ons.empty()) return out;
        const int span = juce::jmax (kBar, rh.span);
        const std::vector<int> ps = pitchStream (m, rng, vlen + (int) rh.ons.size());

        int pi = 0;
        for (int b = 0; b < vlen; b += span)
            for (const auto& o : rh.ons)
            {
                const int s = b + o.first; if (s >= vlen) break;
                int off = ps[(size_t) (pi++ % (int) ps.size())];
                while (off < -kClamp) off += 12;                        // force low notes up an octave
                while (off >  kClamp) off -= 12;                        // force high notes down an octave
                out.push_back ({ s, off, o.second, 0 });
            }
        return out;
    }
}
