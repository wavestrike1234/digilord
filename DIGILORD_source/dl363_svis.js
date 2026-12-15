// dl208_svis.js — show/hide the SONG MODE UI via thispatcher scripting.
// Receives 0/1 from the SONG MODE toggle; emits script show/hide for each
// song-mode object by scripting name.
inlets = 1;
outlets = 1;
// shown in song mode, hidden otherwise
var NAMES = ["song_grid"];
function go(on) {
  var s = on ? "show" : "hide", i;
  for (i = 0; i < NAMES.length; i++) outlet(0, "script", s, NAMES[i]);
  // the piano roll is the inverse: hide it in song mode so the grid shows
  outlet(0, "script", on ? "hide" : "show", "pianoroll");
}
function msg_int(a)   { go(a > 0); }
function msg_float(a) { go(a > 0); }
function bang()       { go(0); }
