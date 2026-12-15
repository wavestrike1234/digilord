// dl208_song.js — DIGILORD SONG MODE grid (jsui)
//
// 16 cream boxes (8x2) with black outlines. Each box has two fields: the
// PATTERN it plays (top) and how many times it plays (bottom). Click the top
// half of a box to raise the pattern (shift-click to lower); click the bottom
// half to raise the count. Two icon buttons sit inside the right edge:
//   RUN  (play -> bar, i.e. play then stop) and  LOOP (repeat).
// RUN steps through the filled boxes in time with the transport, lighting the
// current box orange and recalling its pattern; at the end it loops (LOOP on)
// or stops (LOOP off).
//
//   inlet:  bang (one bar tick), songmode 0/1, songstate <32 ints>
//   outlets: 0 = "recallpat <n>"   1 = run state 0/1 (gates the bar metro)

autowatch = 0;
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;

inlets = 1;
outlets = 2;

var COLS = 8, ROWS = 2, N = 16;
var W = 480, H = 146;
var BW = 50;                 // right strip width for the two buttons

var PAT = [], BARS = [], TIMES = [];
for (var i = 0; i < N; i++) { PAT[i] = 0; BARS[i] = 1; TIMES[i] = 0; }

var SEL = -1, PLAY = -1;
// MODE: 0 = stopped, 1 = play-to-end (stop at end), 2 = loop. The two buttons
// are mutually exclusive — only one can be active at a time.
var MODE = 0, PTR = 0, BARCT = 0, STARTED = 0;
var dragCell = -1, dragField = 0, dragY0 = 0, dragV0 = 0;  // drag-to-edit state

// colors
var C_BG    = [0.20, 0.19, 0.18];
var C_CREAM = [0.90, 0.87, 0.78];
var C_ORNG  = [0.95, 0.50, 0.12];
var C_BLACK = [0.05, 0.05, 0.05];
var C_DIM   = [0.55, 0.53, 0.48];
var C_KEY   = [0.72, 0.70, 0.63];   // gray-tan fallback
// device key-cap images (same art as the device's own buttons)
var KEYIMG = null, KEYON = null;
try { KEYIMG = new Image("digilord_graykey.png"); } catch (e) { KEYIMG = null; }
try { KEYON  = new Image("digilord_orangekey2.png"); } catch (e) { KEYON = null; }

function onresize(w, h) { W = w; H = h; mgraphics.redraw(); }
onresize.local = 1;

function cellW() { return (W - BW) / COLS; }
function cellH() { return H / ROWS; }
function cellXY(i) { var c = i % COLS, r = Math.floor(i / COLS); return [c * cellW(), r * cellH()]; }

function runBtn()  { var s = 36; return [W - BW + (BW - s) / 2, 18, s, s]; }
function loopBtn() { var s = 36; return [W - BW + (BW - s) / 2, 92, s, s]; }

function inRect(x, y, r) { return x >= r[0] && x <= r[0] + r[2] && y >= r[1] && y <= r[1] + r[3]; }

// ---------- drawing ----------
function rgb(c) { mgraphics.set_source_rgba(c[0], c[1], c[2], 1); }

// draw a device key-cap (9-slice of the 256x256 cap art) so these buttons
// match the device's own keys; gray normally, orange when active.
var CAPOFF = 0;
function keycap(r, active, pressed) {
  var img = active ? KEYON : KEYIMG;
  var b = r[0], c = r[1], d = r[2], f = r[3];
  if (img && img.size && img.size[0] > 0) {
    var l = 256, m = 56, n = 44, o = 34, p = 40, q = Math.min(d, f) / l;
    var rr = m * q, s = n * q, t = o * q, u = p * q;
    var v = [0, m, l - n, l], z = [0, o, l - p, l];
    var A = [b, b + rr, b + d - s, b + d], Bb = [c, c + t, c + f - u, c + f];
    for (var C = 0; C < 3; C++) for (var D = 0; D < 3; D++)
      mgraphics.image_surface_draw(img,
        [v[C], z[D], v[C + 1] - v[C], z[D + 1] - z[D]],
        [A[C], Bb[D], A[C + 1] - A[C] + 0.5, Bb[D + 1] - Bb[D] + 0.5]);
  } else {
    rgb(active ? C_ORNG : C_KEY); mgraphics.rectangle(b, c, d, f); mgraphics.fill();
    rgb(C_BLACK); mgraphics.set_line_width(1); mgraphics.rectangle(b, c, d, f); mgraphics.stroke();
  }
}

function paint() {
  var cw = cellW(), ch = cellH(), i, xy, x, y;
  rgb(C_BG); mgraphics.rectangle(0, 0, W, H); mgraphics.fill();
  mgraphics.select_font_face("Arial Bold");
  for (i = 0; i < N; i++) {
    xy = cellXY(i); x = xy[0]; y = xy[1];
    var on = PAT[i] >= 1;
    // box fill
    if (i === PLAY) rgb(C_ORNG);
    else rgb(C_CREAM);
    mgraphics.rectangle(x + 2, y + 2, cw - 4, ch - 4); mgraphics.fill();
    // black outline (thicker if selected)
    rgb(C_BLACK); mgraphics.set_line_width(i === SEL ? 2.5 : 1.2);
    mgraphics.rectangle(x + 2, y + 2, cw - 4, ch - 4); mgraphics.stroke();
    // index (tiny, top-left)
    rgb(C_DIM); mgraphics.set_font_size(7);
    mgraphics.move_to(x + 4, y + 10); mgraphics.show_text("" + (i + 1));
    // pattern number (big, top) — dash until a pattern is dialed in
    mgraphics.set_font_size(16);
    if (on) {
      rgb(C_BLACK);
      var ps = "" + PAT[i];
      mgraphics.move_to(x + cw / 2 - (ps.length > 1 ? 8 : 4), y + ch * 0.34);
      mgraphics.show_text(ps);
    } else {
      rgb(C_DIM);
      mgraphics.move_to(x + cw / 2 - 5, y + ch * 0.34);
      mgraphics.show_text("\u2013");
    }
    // BARS / TIMES only appear once the box holds a pattern
    if (on) {
      rgb(C_DIM); mgraphics.set_font_size(6.5);
      mgraphics.move_to(x + 4, y + ch * 0.62); mgraphics.show_text("BARS");
      rgb(C_BLACK); mgraphics.set_font_size(9);
      mgraphics.move_to(x + cw - 12, y + ch * 0.63); mgraphics.show_text("" + BARS[i]);
      rgb(C_DIM); mgraphics.set_font_size(6.5);
      mgraphics.move_to(x + 4, y + ch * 0.9); mgraphics.show_text("TIMES");
      rgb(C_BLACK); mgraphics.set_font_size(9);
      mgraphics.move_to(x + cw - 12, y + ch * 0.91); mgraphics.show_text("" + TIMES[i]);
    }
  }
  drawRun(); drawLoop();
}

function drawRun() {
  var act = (MODE === 1);
  var r = runBtn(), off = act ? 0 : CAPOFF;
  var cx = r[0] + r[2] / 2, cy = r[1] + r[3] / 2 - off;
  keycap(r, act, act);
  rgb(C_BLACK);
  mgraphics.move_to(cx - 8, cy - 7); mgraphics.line_to(cx - 8, cy + 7);
  mgraphics.line_to(cx + 3, cy); mgraphics.close_path(); mgraphics.fill();   // play
  mgraphics.rectangle(cx + 5, cy - 7, 3, 14); mgraphics.fill();              // stop bar
}

function drawLoop() {
  var act = (MODE === 2);
  var r = loopBtn(), off = act ? 0 : CAPOFF;
  var cx = r[0] + r[2] / 2, cy = r[1] + r[3] / 2 - off;
  var rad = r[2] / 2 - 7;
  keycap(r, act, act);
  // smooth circular arrow with a gap at the bottom
  var gap = 0.6, bottom = Math.PI / 2;
  rgb(C_BLACK); mgraphics.set_line_width(2.6);
  mgraphics.set_line_cap("round");
  mgraphics.arc(cx, cy, rad, bottom + gap, bottom + gap + (2 * Math.PI - 2 * gap));
  mgraphics.stroke();
  // arrowhead at the end of the arc, pointing along the loop
  var ae = bottom - gap;
  var ex = cx + rad * Math.cos(ae), ey = cy + rad * Math.sin(ae);
  var tx = -Math.sin(ae), ty = Math.cos(ae);        // clockwise tangent
  var nx = Math.cos(ae), ny = Math.sin(ae);         // outward radial
  var s = 5;
  mgraphics.move_to(ex + tx * s, ey + ty * s);
  mgraphics.line_to(ex + nx * s, ey + ny * s);
  mgraphics.line_to(ex - nx * s, ey - ny * s);
  mgraphics.close_path(); mgraphics.fill();
  mgraphics.set_line_cap("butt");
}

// ---------- mouse ----------
// Click a box, then drag up/down to change the number: the top half sets the
// pattern, the bottom half the play-count. The right-edge icons toggle RUN/LOOP.
function onclick(x, y) {
  dragCell = -1;
  if (inRect(x, y, runBtn()))  { modeBtn(1); return; }   // play-to-end
  if (inRect(x, y, loopBtn())) { modeBtn(2); return; }   // loop
  if (x > W - BW) return;
  var cw = cellW(), ch = cellH();
  var c = Math.floor(x / cw), r = Math.floor(y / ch);
  if (c < 0 || c >= COLS || r < 0 || r >= ROWS) return;
  var idx = r * COLS + c; SEL = idx;
  var fy = (y - r * ch) / ch;                        // 0 pattern, 1 bars, 2 times
  dragField = (fy < 0.44) ? 0 : (fy < 0.72 ? 1 : 2);
  if (PAT[idx] < 1) dragField = 0;                   // empty box: only the pattern is editable
  dragCell = idx; dragY0 = y;
  dragV0 = (dragField === 0) ? PAT[idx] : (dragField === 1 ? BARS[idx] : TIMES[idx]);
  mgraphics.redraw();
}
onclick.local = 1;

function ondrag(x, y) {
  if (dragCell < 0) return;
  var d = Math.round((dragY0 - y) / 5), w = dragV0 + d;    // ~5 px/step, up = raise
  if (dragField === 0)      { if (w < 0) w = 0; if (w > 16) w = 16; PAT[dragCell] = w;
                              if (w >= 1 && TIMES[dragCell] < 1) TIMES[dragCell] = 1;
                              if (w === 0) TIMES[dragCell] = 0; }
  else if (dragField === 1) { if (w < 1) w = 1; if (w > 8)  w = 8;  BARS[dragCell] = w; }
  else                      { if (w < 0) w = 0; if (w > 8)  w = 8;  TIMES[dragCell] = w; }
  mgraphics.redraw();
}
ondrag.local = 1;

// ---------- transport ----------
function modeBtn(m) {
  if (MODE === m) { stop(); return; }          // click the active mode -> stop
  if (MODE === 0) startMode(m);                // from stop -> start in that mode
  else { MODE = m; mgraphics.redraw(); }       // switch mode mid-play, keep going
}
function startMode(m) { MODE = m; PTR = 0; BARCT = 0; STARTED = 0; outlet(1, 1); mgraphics.redraw(); }
function stop()  { MODE = 0; PLAY = -1; outlet(1, 0); mgraphics.redraw(); }
function songmode(a) { if (!(a > 0)) stop(); mgraphics.redraw(); }

function lastfilled() { var L = -1, i; for (i = 0; i < N; i++) if (PAT[i] >= 1) L = i; return L; }
function firstfilled() { var i; for (i = 0; i < N; i++) if (PAT[i] >= 1) return i; return -1; }
function hold(i) { return Math.max(1, BARS[i]) * Math.max(1, TIMES[i]); }   // bars the block plays before advancing
function enter(i) { PTR = i; BARCT = 0; PLAY = i; outlet(0, "recallpat", PAT[i]); mgraphics.redraw(); }

function bang() {
  if (!MODE) return;
  var last = lastfilled();
  if (last < 0) { stop(); return; }
  if (!STARTED) { STARTED = 1; enter(firstfilled()); return; }
  BARCT++;
  if (BARCT < hold(PTR)) return;        // hold BARS x TIMES bars
  var nx = PTR + 1;
  while (nx <= last && PAT[nx] < 1) nx++;
  if (nx > last) { if (MODE === 2) enter(firstfilled()); else stop(); }  // loop or stop
  else enter(nx);
}

// ---------- persistence ----------
function getstate() { var a = [], i; for (i = 0; i < N; i++) { a.push(PAT[i], BARS[i], TIMES[i]); } outlet(0, "songstate", a); }
function songstate() {
  var a = arrayfromargs(arguments), i;
  for (i = 0; i < N && i * 3 + 2 < a.length; i++) { PAT[i] = a[i * 3] | 0; BARS[i] = a[i * 3 + 1] | 0; TIMES[i] = a[i * 3 + 2] | 0; }
  mgraphics.redraw();
}
