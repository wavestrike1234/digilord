// dl208_vumeter.js - vertical level meter in the look of dl208_scmeter.js (the sidechain meter):
// dark teal glass, glowing green bar with scan lines, bright top edge, peak marker, glare.
// input: float / list = linear amplitude (0..1+); shown on a dB scale (-60 dB .. +6 dB).
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 0;

var LV = 0, PK = 0;

function todisp(a) {
	if (!(a > 0.000001)) return 0;
	var db = 20 * Math.log(a) / Math.LN10;
	return Math.max(0, Math.min(1, (db + 60) / 66));
}

function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1], c;
	var e = 2, x0 = e, ww = w - 2 * e, span = h - 2 * e;
	var lh = LV * span, top = h - e - lh;

	// glass
	mgraphics.set_source_rgba(0.02, 0.055, 0.05, 1);
	mgraphics.rectangle(0, 0, w, h); mgraphics.fill();
	var g = mgraphics.pattern_create_radial(w / 2, 2, 0, w / 2, 2, w * 1.6);
	g.add_color_stop_rgba(0, 0.95, 0.38, 0.16, 0.22);
	g.add_color_stop_rgba(1, 0.95, 0.38, 0.16, 0);
	mgraphics.set_source(g); mgraphics.rectangle(0, 0, w, h); mgraphics.fill();

	// 0 dB mark
	var z = h - e - span * (60 / 66);
	mgraphics.set_source_rgba(0.95, 0.38, 0.16, 0.35);
	mgraphics.rectangle(0, Math.round(z), w, 1); mgraphics.fill();

	if (lh > 0.5) {
		// glow
		var k = mgraphics.pattern_create_linear(0, 0, w, 0);
		k.add_color_stop_rgba(0, 0.2, 0.9, 0.55, 0);
		k.add_color_stop_rgba(0.5, 0.25, 0.95, 0.62, 0.45);
		k.add_color_stop_rgba(1, 0.2, 0.9, 0.55, 0);
		mgraphics.set_source(k); mgraphics.rectangle(-2, top, w + 4, lh); mgraphics.fill();
		// bar
		var l = mgraphics.pattern_create_linear(x0, 0, x0 + ww, 0);
		l.add_color_stop_rgba(0, 0.22, 0.78, 0.5, 1);
		l.add_color_stop_rgba(0.5, 0.62, 1, 0.82, 1);
		l.add_color_stop_rgba(1, 0.22, 0.78, 0.5, 1);
		mgraphics.set_source(l); mgraphics.rectangle(x0, top, ww, lh); mgraphics.fill();
		// scan lines
		mgraphics.set_source_rgba(0, 0.12, 0.09, 0.4); mgraphics.set_line_width(0.7);
		for (c = h - e - 1.4; c > top; c -= 2.4) {
			mgraphics.move_to(x0, c); mgraphics.line_to(x0 + ww, c); mgraphics.stroke();
		}
		// bright top edge
		mgraphics.set_source_rgba(0.85, 1, 0.92, 0.95); mgraphics.set_line_width(1.4);
		mgraphics.move_to(x0 - 1, top); mgraphics.line_to(x0 + ww + 1, top); mgraphics.stroke();
	}
	// unlit remainder
	mgraphics.set_source_rgba(0.25, 0.7, 0.5, 0.06);
	mgraphics.rectangle(x0, e, ww, top - e); mgraphics.fill();

	// peak marker
	if (PK > 0.001) {
		var m = h - e - PK * span;
		var n = mgraphics.pattern_create_radial(w / 2, m, 0, w / 2, m, w);
		n.add_color_stop_rgba(0, 0.5, 1, 0.8, 0.5);
		n.add_color_stop_rgba(1, 0.5, 1, 0.8, 0);
		mgraphics.set_source(n); mgraphics.rectangle(0, m - w, w, w * 2); mgraphics.fill();
		mgraphics.set_source_rgba(0.9, 1, 0.95, 0.9); mgraphics.set_line_width(1.2);
		mgraphics.move_to(x0 - 1, m); mgraphics.line_to(x0 + ww + 1, m); mgraphics.stroke();
	}

	// glare
	mgraphics.set_source_rgba(0.75, 0.92, 0.92, 0.1);
	mgraphics.move_to(0, h * 0.1); mgraphics.line_to(0, h * 0.22); mgraphics.line_to(w, h * 0.12);
	mgraphics.line_to(w, 0); mgraphics.close_path(); mgraphics.fill();

	// bezel
	mgraphics.set_source_rgba(0, 0, 0, 0.85); mgraphics.set_line_width(2);
	mgraphics.rectangle(1, 1, w - 2, h - 2); mgraphics.stroke();
	mgraphics.set_source_rgba(0.12, 0.3, 0.28, 0.5); mgraphics.set_line_width(0.8);
	mgraphics.rectangle(2.2, 2.2, w - 4.4, h - 4.4); mgraphics.stroke();
}

function msg_float(a) {
	LV = todisp(a);
	if (LV > PK) PK = LV; else PK = Math.max(0, PK - 0.02);
	mgraphics.redraw();
}
function msg_int(a) { msg_float(a); }
function list() {
	var b = arrayfromargs(arguments), m = 0;
	for (var i = 0; i < b.length; i++) m = Math.max(m, Math.abs(b[i]));
	msg_float(m);
}
function bang() { mgraphics.redraw(); }
