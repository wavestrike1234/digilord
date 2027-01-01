#pragma once
#include <cstring>

// ============================================================================
// STYLE PROFILE  -  a compact, KEY-RELATIVE statistical style model baked into the plugin.
//
// The shipped profile below is a generic MUSIC-THEORY default (scale/chord-tone
// weighted) - it is NOT derived from any songs. It holds a KEY-RELATIVE profile:
//   * deg[12]        - how likely each semitone-from-root is (pitch histogram)
//   * trans[12][12]  - first-order note transitions (which note follows which)
//   * onset[16]      - onset density per 16th position in a bar (rhythm feel)
//   * busyness       - average note density (0..1)
// GENERATE then composes NEW sequences by ranking candidate notes with the Max
// device's formula:  rank = deg[pc] + wT*trans[prev][pc] + wB*downbeat + jitter
// so the output follows the style's statistics but is never a copy of the input.
//
// tools/build_style_profile.py reads a folder of .mid files and regenerates the
// `kCorpus` table below. Until a real corpus is analysed, kCorpus holds a
// musical default (scale/chord-tone weighted, stepwise, downbeat rhythm).
// ============================================================================
namespace dlstyle
{
    struct Profile
    {
        float deg[12];          // weight per semitone-from-root (0..11)
        float trans[12][12];    // from-semi -> to-semi transition weight (each row ~normalised)
        float onset[16];        // onset density per 16th in a bar
        float busyness;         // avg notes per bar / 16
        bool  learned;          // true once a real MIDI corpus has been analysed
    };

    // ---- baked-in corpus profile (default until real MIDI is analysed) --------
    inline const Profile& corpus()
    {
        static Profile p = [] {
            Profile q{};
            q.learned = false;
            // pitch weight by scale-degree importance (root / 5th / 3rd strong), key-relative.
            // index = semitone from the root. Chromatic (non-scale) tones kept low but non-zero.
            const float base[12] = { 1.00f, 0.08f, 0.55f, 0.45f, 0.70f, 0.50f,
                                     0.10f, 0.85f, 0.10f, 0.45f, 0.40f, 0.30f };
            for (int i = 0; i < 12; ++i) q.deg[i] = base[i];
            // transitions: favour small melodic steps (stepwise motion), key-relative.
            for (int a = 0; a < 12; ++a)
            {
                float sum = 0.0f;
                for (int b = 0; b < 12; ++b)
                {
                    int d = b - a; while (d > 6) d -= 12; while (d < -6) d += 12;
                    const float step = 1.0f / (1.0f + 0.6f * (float) (d * d));   // closer = likelier
                    q.trans[a][b] = step * (0.3f + q.deg[b]);                    // and weighted by how common b is
                    sum += q.trans[a][b];
                }
                if (sum > 0.0f) for (int b = 0; b < 12; ++b) q.trans[a][b] /= sum;
            }
            // rhythm: strong on the beats (0,4,8,12), medium on 8ths, light on 16ths.
            const float on[16] = { 1.00f, 0.15f, 0.45f, 0.20f, 0.80f, 0.18f, 0.45f, 0.22f,
                                   0.90f, 0.16f, 0.45f, 0.20f, 0.75f, 0.18f, 0.40f, 0.25f };
            for (int i = 0; i < 16; ++i) q.onset[i] = on[i];
            q.busyness = 0.45f;
            return q;
        }();
        return p;
    }
}
