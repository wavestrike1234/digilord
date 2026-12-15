// dl208_shswitch.js - multi-position chrome slider switch.
// Same chrome cap as dl208_vslider.js, with 2+ positions and labels beside the slot.
// The parameter lives in a hidden live.tab: this jsui sends it the chosen index,
// and the live.tab's output comes back in here to move the cap (no output then).
// jsarguments: label:index label:index ...   (listed top to bottom)
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 1;

var LAB = [], IDX = [], DARK = 0;    // "@dark" argument: dark labels for light panels
for (var a = 1; a < jsarguments.length; a++) {
	var s = String(jsarguments[a]), k = s.lastIndexOf(":");
	if (s == "@dark") { DARK = 1; continue; }
	LAB.push(k >= 0 ? s.substring(0, k) : s);
	IDX.push(k >= 0 ? parseInt(s.substring(k + 1)) : a - 1);
}
if (LAB.length < 2) { LAB = ["", ""]; IDX = [0, 1]; }
var NP = LAB.length;
var POS = 0;                 // position, 0 = top
var SW = 11, KR = 4.5, TWO = 2 * Math.PI;   // smaller than dl208_vslider.js (19 / 7)

function geom() {
	var h = mgraphics.size[1], r = SW / 2;
	var sx = 2 + r;          // slot centre x
	return [sx, 2 + r, h - 2 - r, r];
}
function ypos(g, p) { return g[1] + (g[2] - g[1]) * p / (NP - 1); }

function tri(a, b, c, d, e, f) {
	mgraphics.move_to(a, b); mgraphics.line_to(c, d); mgraphics.line_to(e, f);
	mgraphics.close_path(); mgraphics.fill();
}

// chrome cap, as drawn by dl208_vslider.js
function knob(a, b) {
	var c = KR, d = c * 0.8, e = c * 0.46, f = c * 0.17;
	mgraphics.set_source_rgba(0.5, 0.5, 0.54, 1); mgraphics.arc(a, b, c, 0, TWO); mgraphics.fill();
	mgraphics.set_source_rgba(0.72, 0.73, 0.77, 0.72); tri(a, b, a - d, b - e, a - d, b + e); tri(a, b, a + d, b - e, a + d, b + e);
	mgraphics.set_source_rgba(0.98, 0.99, 1, 0.88); tri(a, b, a - e, b - d, a + e, b - d); tri(a, b, a - e, b + d, a + e, b + d);
	mgraphics.set_source_rgba(1, 1, 1, 0.92);
	mgraphics.arc(a, b - c * 0.52, f, 0, TWO); mgraphics.fill();
	mgraphics.arc(a, b + c * 0.52, f, 0, TWO); mgraphics.fill();
	mgraphics.set_source_rgba(0.9, 0.92, 0.96, 0.82);
	mgraphics.arc(a - c * 0.52, b, f, 0, TWO); mgraphics.fill();
	mgraphics.arc(a + c * 0.52, b, f, 0, TWO); mgraphics.fill();
	mgraphics.set_source_rgba(0.1, 0.1, 0.12, 0.95); mgraphics.set_line_width(1);
	mgraphics.arc(a, b, c - 0.5, 0, TWO); mgraphics.stroke();
}

function paint() {
	var w = mgraphics.size[0];
	var g = geom(), x = g[0], y0 = g[1], y1 = g[2], r = g[3], i, y;

	// labels to the right of the slot, with a small tick at each stop
	mgraphics.select_font_face("Arial Bold");
	mgraphics.set_font_size(6);
	mgraphics.set_line_width(1);
	for (i = 0; i < NP; i++) {
		y = Math.round(ypos(g, i)) + 0.5;
		if (DARK) mgraphics.set_source_rgba(0.08, 0.08, 0.09, 0.9); else mgraphics.set_source_rgba(0.92, 0.92, 0.9, 0.9);
		mgraphics.move_to(x + r + 1, y); mgraphics.line_to(x + r + 3.5, y); mgraphics.stroke();
		if (DARK) mgraphics.set_source_rgba(0.06, 0.06, 0.07, 1); else mgraphics.set_source_rgba(0.96, 0.96, 0.94, 1);
		mgraphics.move_to(x + r + 5, y + 2); mgraphics.show_text(LAB[i]);
	}

	// slot
	mgraphics.set_source_rgba(0.04, 0.04, 0.05, 1);
	mgraphics.rectangle(x - r, y0, SW, y1 - y0); mgraphics.fill();
	mgraphics.arc(x, y0, r, 0, TWO); mgraphics.fill();
	mgraphics.arc(x, y1, r, 0, TWO); mgraphics.fill();
	mgraphics.set_source_rgba(0.5, 0.5, 0.55, 0.22); mgraphics.set_line_width(1);
	mgraphics.arc(x, y0, r - 0.5, Math.PI, TWO); mgraphics.stroke();

	knob(x, ypos(g, POS));
}

function pick(y) {
	var g = geom(), best = 0, bd = 1e9, i, d;
	for (i = 0; i < NP; i++) { d = Math.abs(y - ypos(g, i)); if (d < bd) { bd = d; best = i; } }
	if (best != POS) { POS = best; mgraphics.redraw(); outlet(0, IDX[POS]); }
}
function onclick(x, y) { pick(y); }
function ondrag(x, y) { pick(y); }

// value from the live.tab: move the cap, do not output
function msg_int(v) {
	for (var i = 0; i < NP; i++) if (IDX[i] == v) { POS = i; mgraphics.redraw(); return; }
}
function msg_float(v) { msg_int(Math.round(v)); }
function set(v) { msg_int(Math.round(v)); }
function bang() { outlet(0, IDX[POS]); }
