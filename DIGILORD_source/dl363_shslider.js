// dl208_shslider.js - SH-101 style vertical slider (display only).
// A transparent live.slider sits on top and feeds its value into this jsui.
// jsarguments: min max exponent r g b   (r g b = colored line on the cap)
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 0;

var MIN = jsarguments.length > 1 ? jsarguments[1] : 0;
var MAX = jsarguments.length > 2 ? jsarguments[2] : 1;
var EXP = jsarguments.length > 3 ? jsarguments[3] : 1;
var LR = jsarguments.length > 4 ? jsarguments[4] : 1.0;
var LG = jsarguments.length > 5 ? jsarguments[5] : 0.6;
var LB = jsarguments.length > 6 ? jsarguments[6] : 0.15;
var N = 0;

var CAP_H = 9;
var PAD = 3;

function norm(v) {
	var n = (v - MIN) / (MAX - MIN);
	n = Math.max(0, Math.min(1, n));
	if (EXP && EXP != 1) n = Math.pow(n, 1 / EXP);
	return n;
}

function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1];
	var cx = w / 2;
	var top = PAD + CAP_H / 2, bot = h - PAD - CAP_H / 2;
	var i, y, len;

	// printed scale: 11 ticks either side, 0 / 5 / 10 longer
	mgraphics.set_line_width(1);
	for (i = 0; i <= 10; i++) {
		y = Math.round(bot - (bot - top) * i / 10) + 0.5;
		len = (i % 5 == 0) ? 4 : 2.5;
		mgraphics.set_source_rgba(0.92, 0.92, 0.9, i % 5 == 0 ? 0.95 : 0.6);
		mgraphics.move_to(0.5, y); mgraphics.line_to(0.5 + len, y); mgraphics.stroke();
		mgraphics.move_to(w - 0.5 - len, y); mgraphics.line_to(w - 0.5, y); mgraphics.stroke();
	}

	// slot
	mgraphics.set_source_rgba(0.03, 0.03, 0.035, 1);
	mgraphics.rectangle(cx - 2, PAD + 1, 4, h - 2 * PAD - 2);
	mgraphics.fill();
	mgraphics.set_source_rgba(0.5, 0.5, 0.52, 0.25);
	mgraphics.move_to(cx + 2.5, PAD + 1); mgraphics.line_to(cx + 2.5, h - PAD - 1); mgraphics.stroke();

	// cap: black rectangle with a colored line across the middle
	var cy = bot - (bot - top) * N;
	var cw = Math.min(w - 4, 14);
	var x0 = cx - cw / 2, y0 = cy - CAP_H / 2;
	mgraphics.set_source_rgba(0, 0, 0, 0.45);
	mgraphics.rectangle(x0 + 1, y0 + 1.5, cw, CAP_H);
	mgraphics.fill();
	mgraphics.set_source_rgba(0.07, 0.07, 0.075, 1);
	mgraphics.rectangle(x0, y0, cw, CAP_H);
	mgraphics.fill();
	mgraphics.set_source_rgba(0.24, 0.24, 0.25, 1);
	mgraphics.rectangle(x0 + 1, y0 + 1, cw - 2, 2);
	mgraphics.fill();
	mgraphics.set_source_rgba(LR, LG, LB, 1);
	mgraphics.rectangle(x0 + 1, cy - 0.75, cw - 2, 1.5);
	mgraphics.fill();
	mgraphics.set_source_rgba(0, 0, 0, 1);
	mgraphics.rectangle(x0 + 0.5, y0 + 0.5, cw - 1, CAP_H - 1);
	mgraphics.stroke();
}

function msg_float(v) { N = norm(v); mgraphics.redraw(); }
function msg_int(v) { msg_float(v); }
function set(v) { msg_float(v); }
