#pragma once
// Removed: the uploaded chords database. Chord generation now draws only on the in-house
// procedurally-generated ChordDb.h corpus. This source is intentionally empty.
#include <vector>
namespace dlchordsdb2 {
struct Ch { int pos; std::vector<int> notes; };
inline const std::vector<std::vector<Ch>>& progs(){ static const std::vector<std::vector<Ch>> s = {}; return s; }
}
