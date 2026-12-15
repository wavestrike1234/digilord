// dl208_ps.js — DIGILORD pattern store (Live parameter snapshots)
//
// Captures the position of EVERY device control via the Live parameter API and
// writes them back on recall. This is the same thing MIDI-mapping sees, and it
// drives each control directly (not through pattrstorage), so recall actually
// moves the knobs/switches.
//
//   inlet messages:  savepat <n>   recallpat <n>   (n = 1..16)   init
//
// SPEED: the LiveAPI objects are built ONCE and cached (POBJ). Recall reuses
// them instead of constructing ~460 new LiveAPI objects every switch (that
// construction was the "huge lag"). Recall also writes ONLY the controls whose
// value differs from what is currently live (CUR), so switching between two
// similar patterns sets a handful of params instead of all of them. This makes
// it fast enough for SONG MODE / beat-synced pattern switching.
//
// NOTE: sequence/pattern notes are NOT params — they are captured separately by
// the engine. This file owns the sound (all knob/switch positions).

autowatch = 0;
inlets = 1;
outlets = 2;   // 0 = state; 1 = engine messages (forceload / rollload)

var SLOTS = {};      // slot number -> array of values (parallel to PLIST)
var SLOTSEQ = {};    // slot number -> sequence blob (notes/drums)
var PLIST = null;    // cached array of parameter ids, in a fixed order
var POBJ  = null;    // cached LiveAPI objects (parallel to PLIST) — built once
var CUR   = null;    // last value written to each param (what is live now)
var QUANT = null;    // per-param is_quantized flag (toggles/menus = stepped)

// controls that must NOT be captured/restored:
//  - the pattern system's own controls (would recurse / re-fire)
//  - the per-instrument preset selectors (restoring them re-triggers a preset)
//  - the serialized sequencer blob (handled by the engine, not as a value)
var SKIP = {
  "Song Pattern": 1, "Song Save": 1, "Song Mode": 1,
  "Melody Preset": 1, "Melody 2 Preset": 1, "Bass Preset": 1,
  "Chords Preset": 1, "Drums Preset": 1, "Sequencer Edits": 1,
  "Morph A": 1, "Morph B": 1, "Morph": 1,      // crossfader meta-controls
  "Xfade Slot": 1, "Xfade Save": 1,             // crossfader scene selector/save
  "Midi Out": 1                                 // MIDI broadcast switch
};

function buildList() {
  PLIST = [];
  POBJ  = [];
  QUANT = [];
  var dev = new LiveAPI("this_device");
  var ps = dev.get("parameters");            // ["id", id0, "id", id1, ...]
  for (var i = 0; i < ps.length; i++) {
    if (ps[i] != "id") continue;
    var id = ps[i + 1];
    var p = new LiveAPI("id " + id);
    var nm = String(p.get("name"));
    if (SKIP[nm]) continue;
    PLIST.push(id);
    POBJ.push(p);                            // keep the object alive, reuse it
    var q = p.get("is_quantized");           // 1 = stepped (toggle/menu/enum)
    QUANT.push((q && q[0]) ? 1 : 0);
  }
  CUR = new Array(PLIST.length);             // unknown until first write/read
  post("digilord pattern store: " + PLIST.length + " params tracked\n");
}

// optional: prime the cache at device load so the first switch isn't slow
function init() {
  if (PLIST === null) buildList();
}

function savepat(n) {
  if (PLIST === null) buildList();
  var snap = [];
  for (var i = 0; i < POBJ.length; i++) {
    var v = POBJ[i].get("value")[0];
    snap.push(v);
    CUR[i] = v;                              // save reflects current live state
  }
  SLOTS[n] = snap;
  SLOTSEQ[n] = (CURSEQ && CURSEQ.length) ? CURSEQ.slice(0) : null;  // capture the sequence too
}

function recallpat(n) {
  if (PLIST === null) buildList();
  var snap = SLOTS[n];
  if (!snap) return;                          // empty slot -> leave state as-is
  var m = (POBJ.length < snap.length) ? POBJ.length : snap.length;
  // Always write every control: the user may have turned knobs by hand since
  // the last recall (which CUR can't see), so a diff would skip restoring them.
  // Cached LiveAPI objects keep this fast enough for instant switching.
  for (var i = 0; i < m; i++) {
    POBJ[i].set("value", snap[i]);
    CUR[i] = snap[i];
  }
  // restore this pattern's sequence (notes/drums) too
  if (SLOTSEQ[n]) {
    outlet(1, "forceload", 1);
    outlet(1, ["rollload"].concat(SLOTSEQ[n]));
    LASTSEQ = -1;                             // let the next scene morph reload
  }
}

// --- crossfader scene morph (independent of the 16 patterns) ---
// Up to 4 scene snapshots (A,B,C,D) captured from the current controls, laid
// across the fader at positions 0, 1/3, 2/3, 1. morphx <t> sweeps the fader:
// it blends between the two *saved* scenes bracketing t. Empty slots are
// skipped. These stores are SEPARATE from the pattern SLOTS, so morphing never
// touches or drifts a pattern — it only morphs between states you captured.
var XS = [null, null, null, null];   // scene snapshots (control positions)
var XP = [0, 1 / 3, 2 / 3, 1];       // each scene's fader position
var XSEQ = [null, null, null, null]; // scene sequence blobs (drums+notes)
var CURSEQ = null;                   // latest engine sequence (tapped live)
var LASTSEQ = -1;                    // scene whose sequence is currently loaded

// the engine emits its serialized sequence on every edit; we keep the latest
function curseq() { CURSEQ = arrayfromargs(arguments); }

function snapcur() {
  var s = [], i;
  for (i = 0; i < POBJ.length; i++) { var v = POBJ[i].get("value")[0]; s.push(v); CUR[i] = v; }
  return s;
}
function savescene(n) {
  if (PLIST === null) buildList();
  n = n | 0;
  if (n < 0 || n >= XS.length) return;
  XS[n] = snapcur();
  XSEQ[n] = (CURSEQ && CURSEQ.length) ? CURSEQ.slice(0) : null;  // capture the sequence too
  if (n === LASTSEQ) LASTSEQ = -1;   // force reload on next morph
  post("digilord: saved crossfader scene " + "ABCD".charAt(n) +
       (XSEQ[n] ? " (with sequence)" : "") + "\n");
}
function morphx(t) {
  if (PLIST === null) buildList();
  if (t < 0) t = 0; else if (t > 1) t = 1;
  var lo = -1, hi = -1, i;
  for (i = 0; i < XS.length; i++) {
    if (XS[i] == null) continue;
    if (XP[i] <= t) lo = i;
    if (XP[i] >= t && hi < 0) hi = i;
  }
  if (lo < 0 && hi < 0) return;        // nothing saved yet
  if (lo < 0) lo = hi;
  if (hi < 0) hi = lo;
  var A = XS[lo], B = XS[hi];
  var frac = (hi === lo) ? 0 : (t - XP[lo]) / (XP[hi] - XP[lo]);
  var m = POBJ.length;
  if (A.length < m) m = A.length;
  if (B.length < m) m = B.length;
  for (i = 0; i < m; i++) {
    var v;
    if (QUANT[i]) v = (frac < 0.5) ? A[i] : B[i];
    else          v = A[i] + (B[i] - A[i]) * frac;
    if (CUR[i] === v) continue;
    POBJ[i].set("value", v);
    CUR[i] = v;
  }
  // the sequence (notes/drums) can't be blended — snap it to the nearest
  // saved scene, and only reload when that scene changes.
  var sScene = (frac < 0.5) ? lo : hi;
  if (XSEQ[sScene] && sScene !== LASTSEQ) {
    outlet(1, "forceload", 1);                       // bypass the xfade guard
    outlet(1, ["rollload"].concat(XSEQ[sScene]));    // restore that scene's sequence
    LASTSEQ = sScene;
  }
}

// --- persistence across Live-set save/reload ---
// Serialize all slots to a single string the device stores via a pattr.
function getstate() {
  var parts = [];
  for (var k in SLOTS) if (SLOTS.hasOwnProperty(k)) parts.push(k + ":" + SLOTS[k].join(","));
  outlet(0, "state", parts.join(";"));
}
function state() {
  var s = arrayfromargs(arguments).join(" ");
  if (!s || s === "state") return;
  SLOTS = {};
  var groups = s.split(";");
  for (var g = 0; g < groups.length; g++) {
    var kv = groups[g].split(":");
    if (kv.length != 2) continue;
    var vals = kv[1].split(",");
    for (var i = 0; i < vals.length; i++) vals[i] = parseFloat(vals[i]);
    SLOTS[kv[0]] = vals;
  }
}
