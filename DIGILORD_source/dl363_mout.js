// dl208_mout.js — DIGILORD MIDI broadcast normalizer
//
// Taps the engine's per-part note events (tapped off the main route object,
// re-tagged with a 2-letter part id) and emits a uniform [pitch velocity]
// note-ON list on one outlet per part. Each outlet is wired to a named send:
//   out0 -> send dlord_melody   out1 -> send dlord_bass
//   out2 -> send dlord_chords   out3 -> send dlord_drums
// A companion MIDI-Effect device (DIGILORD OUT) does `receive <bus>` on another
// track and plays the stream through that track's instrument.
//
// We broadcast note-ONs only; the receiver regenerates note-offs with makenote
// (adjustable GATE). That is bulletproof against stuck notes and is exactly
// what you want for layering/doubling onto other instruments. Broadcasting is
// gated by EN so it only transmits when the device's MIDI OUT switch is on.

autowatch = 0;
inlets = 1;
outlets = 5;          // 0=melody 1=bass 2=chords 3=drums 4=melody2
var EN = 1;           // broadcast enable (MIDI OUT switch); on by default
var BEAT = 0;         // current beat in bar, 0..3 (from transport)
var ACC = 0;          // drum accent depth 0..1 (Drum Accent dial)
// velocity per beat at full accent: count 1=127, 2=100, 3=75, 4=50
var SCHEME = [127, 100, 75, 50];
var BASEVEL = 100;    // flat velocity when accent = 0

function beat(a) { BEAT = ((a | 0) % 4 + 4) % 4; }
function acc(a)  { a = parseFloat(a); ACC = (a < 0) ? 0 : (a > 1 ? 1 : a); }

// drum voice index (0..6) -> MIDI note. Lands on a standard Drum Rack:
// kick, rim, snare, clap, closed hat, open hat, cowbell
var DRUM = [36, 37, 38, 39, 42, 46, 56];

function enable(a) { EN = (a > 0.5) ? 1 : 0; }

function vclamp(v) { v = Math.round(v); if (v < 1) v = 1; if (v > 127) v = 127; return v; }

// melody:  ml <pitch> <velocity> [flag]
function ml() {
  if (!EN) return;
  var p = arguments[0], v = arguments[1];
  if (v > 0) outlet(0, clampn(p), vclamp(v));
}
// melody 2:  m2 <pitch> <velocity> [flag]
function m2() {
  if (!EN) return;
  var p = arguments[0], v = arguments[1];
  if (v > 0) outlet(4, clampn(p), vclamp(v));
}
// bass:  bs <pitch> <accent01> [..]   (bass carries an accent flag, not velocity)
function bs() {
  if (!EN) return;
  var p = arguments[0], acc = arguments[1];
  outlet(1, clampn(p), (acc > 0.5) ? 120 : 95);
}
// chords:  ch <pitch> <velocity>   (v==0 is the engine's note-off; we skip it)
function ch() {
  if (!EN) return;
  var p = arguments[0], v = arguments[1];
  if (v > 0) outlet(2, clampn(p), vclamp(v));
}
// drums:  dm <voice 0..6> <intensity>
// Velocity follows the beat-accent scheme (not the engine's internal gain,
// which was mis-scaling to tiny values). At accent 0 every hit is BASEVEL;
// at accent 1 the four counts are 127/100/75/50. x just gates the hit.
function dm() {
  if (!EN) return;
  var g = Math.round(arguments[0]), x = arguments[1];
  if (x <= 0 || g < 0 || g >= DRUM.length) return;
  var v = Math.round(BASEVEL + ACC * (SCHEME[BEAT] - BASEVEL));
  outlet(3, DRUM[g], vclamp(v));
}

function clampn(p) { p = Math.round(p); if (p < 0) p = 0; if (p > 127) p = 127; return p; }
