// dl208_vfader.js - SH-101 style volume fader that drives a hidden parameter object
// (a live.gain~ or live.slider in dB). Drag to change, shift-drag for fine, double-click for the default.
// Values coming back from the parameter move the cap without being sent out again.
// jsarguments: min max default r g b    (dB range, default dB, colour of the line on the cap)
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 1;

var MIN = jsarguments.length > 1 ? jsarguments[1] : -70;
var MAX = jsarguments.length > 2 ? jsarguments[2] : 6;
var DEF = jsarguments.length > 3 ? jsarguments[3] : 0;
var LR = jsarguments.length > 4 ? jsarguments[4] : 0.95;
var LG = jsarguments.length > 5 ? jsarguments[5] : 0.94;
var LB = jsarguments.length > 6 ? jsarguments[6] : 0.9;
var V = DEF, LY = 0, LV = 0;
var CAP_H = 9, PAD = 3;

function npos(v) { return Math.max(0, Math.min(1, (v - MIN) / (MAX - MIN))); }

function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1];
	var cx = w / 2, top = PAD + CAP_H / 2, bot = h - PAD - CAP_H / 2;
	var i, y, len;

	mgraphics.set_line_width(1);
	for (i = 0; i <= 10; i++) {
		y = Math.round(bot - (bot - top) * i / 10) + 0.5;
		len = (i % 5 == 0) ? 4 : 2.5;
		mgraphics.set_source_rgba(0.92, 0.92, 0.9, i % 5 == 0 ? 0.95 : 0.6);
		mgraphics.move_to(0.5, y); mgraphics.line_to(0.5 + len, y); mgraphics.stroke();
		mgraphics.move_to(w - 0.5 - len, y); mgraphics.line_to(w - 0.5, y); mgraphics.stroke();
	}
	// 0 dB mark
	y = Math.round(bot - (bot - top) * npos(0)) + 0.5;
	mgraphics.set_source_rgba(1, 0.6, 0.15, 0.9);
	mgraphics.move_to(0.5, y); mgraphics.line_to(4.5, y); mgraphics.stroke();
	mgraphics.move_to(w - 4.5, y); mgraphics.line_to(w - 0.5, y); mgraphics.stroke();

	mgraphics.set_source_rgba(0.03, 0.03, 0.035, 1);
	mgraphics.rectangle(cx - 2, PAD + 1, 4, h - 2 * PAD - 2); mgraphics.fill();

	var cy = bot - (bot - top) * npos(V);
	var cw = Math.min(w - 4, 14), x0 = cx - cw / 2, y0 = cy - CAP_H / 2;
	mgraphics.set_source_rgba(0, 0, 0, 0.45);
	mgraphics.rectangle(x0 + 1, y0 + 1.5, cw, CAP_H); mgraphics.fill();
	mgraphics.set_source_rgba(0.07, 0.07, 0.075, 1);
	mgraphics.rectangle(x0, y0, cw, CAP_H); mgraphics.fill();
	mgraphics.set_source_rgba(0.24, 0.24, 0.25, 1);
	mgraphics.rectangle(x0 + 1, y0 + 1, cw - 2, 2); mgraphics.fill();
	mgraphics.set_source_rgba(LR, LG, LB, 1);
	mgraphics.rectangle(x0 + 1, cy - 0.75, cw - 2, 1.5); mgraphics.fill();
	mgraphics.set_source_rgba(0, 0, 0, 1);
	mgraphics.rectangle(x0 + 0.5, y0 + 0.5, cw - 1, CAP_H - 1); mgraphics.stroke();
}

function sendv(v) {
	v = Math.max(MIN, Math.min(MAX, v));
	if (v != V) { V = v; mgraphics.redraw(); outlet(0, V); }
}
function onclick(x, y, but, cmd, shift) { LY = y; LV = V; }
function ondrag(x, y, but, cmd, shift) {
	if (!but) return;
	var h = mgraphics.size[1] - 2 * PAD - CAP_H;
	var d = (LY - y) / h * (MAX - MIN) * (shift ? 0.15 : 1);
	sendv(LV + d);
}
function ondblclick() { V = DEF + 1e-9; sendv(DEF); }

// from the parameter: move the cap only
function msg_float(v) { V = Math.max(MIN, Math.min(MAX, v)); mgraphics.redraw(); }
function msg_int(v) { msg_float(v); }
function set(v) { msg_float(v); }
function bang() { outlet(0, V); }
