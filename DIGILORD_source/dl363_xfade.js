// dl208_xfade.js — A/B crossfader (jsui), DJ-style: thin track, tick marks
// above and below, a chunky center handle, and A (blue) / B (red) at the ends.
// Drag horizontally to morph. Outlet 0 = value 0..1 (0 = full A, 1 = full B).
//   messages: float / "set <v>"  set position (set does not output)

autowatch = 0;
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;

inlets = 1;
outlets = 1;

var W = 150, H = 30, val = 0.0;
var PADL = 15, PADR = 15;            // room for the A / B letters

function onresize(w, h) { W = w; H = h; mgraphics.redraw(); }
onresize.local = 1;

function t0() { return PADL; }
function t1() { return W - PADR; }

// scene letters laid across the fader at their morph positions
var SCENES = ["A", "B", "C", "D"];
var SPOS = [0, 1 / 3, 2 / 3, 1];

function paint() {
  var midY = H * 0.40, x0 = t0(), x1 = t1(), tw = x1 - x0, i, tx;
  with (mgraphics) {
    // tick marks hugging the track
    set_source_rgba(0.16, 0.15, 0.14, 1); set_line_width(1);
    var ticks = 11;
    for (i = 0; i < ticks; i++) {
      tx = x0 + tw * i / (ticks - 1);
      move_to(tx, midY - 9); line_to(tx, midY - 4); stroke();
      move_to(tx, midY + 4); line_to(tx, midY + 9); stroke();
    }
    // track
    set_source_rgba(0.10, 0.09, 0.08, 1); set_line_width(3);
    move_to(x0, midY); line_to(x1, midY); stroke();
    // scene letters A..D at their positions, kept inside the bottom edge
    select_font_face("Arial Bold"); set_font_size(9);
    for (i = 0; i < SCENES.length; i++) {
      tx = x0 + tw * SPOS[i];
      set_source_rgba(0.5, 0.5, 0.5, 1);
      move_to(tx - 3, H - 3); show_text(SCENES[i]);
    }
    // handle
    var hx = x0 + tw * val;
    set_source_rgba(0.07, 0.06, 0.05, 1);
    rectangle(hx - 9, 1, 18, H - 2); fill();
    set_source_rgba(0.88, 0.88, 0.88, 1); set_line_width(1.5);
    move_to(hx, 2); line_to(hx, H - 2); stroke();
  }
}

function setval(x) { val = (x < 0) ? 0 : (x > 1 ? 1 : x); mgraphics.redraw(); }
function msg_float(f) { setval(f); }          // set position, no output
function set(f) { setval(f); }

function hit(x) {
  var x0 = t0(), x1 = t1();
  setval((x - x0) / (x1 - x0));
  outlet(0, val);
}
function onclick(x, y) { hit(x); }
onclick.local = 1;
function ondrag(x, y) { hit(x); }
ondrag.local = 1;
