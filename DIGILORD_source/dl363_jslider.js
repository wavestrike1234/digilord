// dl208_jslider.js - JUNO style slider (display only): white scale ladder across the slot,
// black slot, black cap with a white line. A transparent live.slider on top feeds its value in.
// jsarguments: min max exponent [steps]   (steps > 0: ladder drawn with that many divisions, e.g. 3 for HPF)
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 0;

var MIN = jsarguments.length > 1 ? jsarguments[1] : 0;
var MAX = jsarguments.length > 2 ? jsarguments[2] : 1;
var EXP = jsarguments.length > 3 ? jsarguments[3] : 1;
var STEPS = jsarguments.length > 4 ? jsarguments[4] : 0;
var N = 0, CAP_H = 8, PAD = 3;

function norm(v) {
	var n = (v - MIN) / (MAX - MIN);
	n = Math.max(0, Math.min(1, n));
	if (EXP && EXP != 1) n = Math.pow(n, 1 / EXP);
	return n;
}

function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1], cx = w / 2;
	var top = PAD + CAP_H / 2, bot = h - PAD - CAP_H / 2, i, y, div = STEPS > 0 ? STEPS : 10;

	// ladder: white rungs across the slider, longer at the ends and the middle
	mgraphics.set_line_width(1);
	for (i = 0; i <= div; i++) {
		y = Math.round(bot - (bot - top) * i / div) + 0.5;
		var major = STEPS > 0 || i == 0 || i == div || i == div / 2;
		mgraphics.set_source_rgba(0.92, 0.92, 0.92, major ? 0.95 : 0.65);
		var m = major ? 1 : 3;
		mgraphics.move_to(m, y); mgraphics.line_to(w - m, y); mgraphics.stroke();
	}
	// slot
	mgraphics.set_source_rgba(0.02, 0.02, 0.025, 1);
	mgraphics.rectangle(cx - 1.8, PAD, 3.6, h - 2 * PAD); mgraphics.fill();

	// cap
	var cy = bot - (bot - top) * N, cw = Math.min(w - 3, 13), x0 = cx - cw / 2, y0 = cy - CAP_H / 2;
	mgraphics.set_source_rgba(0, 0, 0, 0.5);
	mgraphics.rectangle(x0 + 0.8, y0 + 1.2, cw, CAP_H); mgraphics.fill();
	mgraphics.set_source_rgba(0.06, 0.06, 0.065, 1);
	mgraphics.rectangle(x0, y0, cw, CAP_H); mgraphics.fill();
	mgraphics.set_source_rgba(0.26, 0.26, 0.27, 1);
	mgraphics.rectangle(x0 + 1, y0 + 0.8, cw - 2, 1.6); mgraphics.fill();
	mgraphics.set_source_rgba(0.97, 0.97, 0.97, 1);
	mgraphics.rectangle(x0 + 1, cy - 0.6, cw - 2, 1.2); mgraphics.fill();
	mgraphics.set_source_rgba(0, 0, 0, 1);
	mgraphics.rectangle(x0 + 0.5, y0 + 0.5, cw - 1, CAP_H - 1); mgraphics.stroke();
}

function msg_float(v) { N = norm(v); mgraphics.redraw(); }
function msg_int(v) { msg_float(v); }
function set(v) { msg_float(v); }
