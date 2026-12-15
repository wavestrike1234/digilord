// dl208_shknob.js - SH-101 style black knob with orange pointer (display only).
// A transparent live.dial sits on top and feeds its value into this jsui.
// jsarguments: min max exponent [label label ...]
//   with labels the knob is stepped: value = index, labels are printed around the scale
//   without labels the scale is printed 0 5 10
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 0;

var MIN = jsarguments.length > 1 ? jsarguments[1] : 0;
var MAX = jsarguments.length > 2 ? jsarguments[2] : 1;
var EXP = jsarguments.length > 3 ? jsarguments[3] : 1;
var LABELS = [];
for (var a = 4; a < jsarguments.length; a++) LABELS.push(String(jsarguments[a]));
var N = 0;
var A0 = Math.PI * 0.75, SPAN = Math.PI * 1.5;

function norm(v) {
	var n = (v - MIN) / (MAX - MIN);
	n = Math.max(0, Math.min(1, n));
	if (EXP && EXP != 1) n = Math.pow(n, 1 / EXP);
	return n;
}

function circ(x, y, r) {
	mgraphics.move_to(x + r, y);
	mgraphics.arc(x, y, r, 0, Math.PI * 2);
	mgraphics.close_path();
}

function label(t, x, y) {
	var m = mgraphics.text_measure(t);
	mgraphics.move_to(x - m[0] / 2, y + m[1] / 2 - 1.5);
	mgraphics.show_text(t);
}

function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1];
	var cx = w / 2, cy = h / 2;
	var R = Math.min(w, h) / 2;
	var rk = R * 0.6;           // knob radius
	var rt = rk + 2;            // tick inner radius
	var i, ang, steps, t;

	// scale ticks and labels
	mgraphics.select_font_face("Arial Bold");
	mgraphics.set_font_size(5.5);
	mgraphics.set_line_width(1);
	steps = LABELS.length > 1 ? LABELS.length - 1 : 10;
	for (i = 0; i <= steps; i++) {
		ang = A0 + SPAN * i / steps;
		var major = LABELS.length > 1 || i % 5 == 0;
		mgraphics.set_source_rgba(0.92, 0.92, 0.9, major ? 0.95 : 0.55);
		mgraphics.move_to(cx + Math.cos(ang) * rt, cy + Math.sin(ang) * rt);
		mgraphics.line_to(cx + Math.cos(ang) * (rt + (major ? 3 : 2)), cy + Math.sin(ang) * (rt + (major ? 3 : 2)));
		mgraphics.stroke();
		t = LABELS.length > 1 ? LABELS[i] : (i % 5 == 0 ? String(i) : "");
		if (t) {
			mgraphics.set_source_rgba(0.95, 0.95, 0.93, 1);
			label(t, cx + Math.cos(ang) * (rt + 6), cy + Math.sin(ang) * (rt + 6));
		}
	}

	// solid black knob: soft shadow, ridged skirt, very dark top with a faint sheen
	mgraphics.set_source_rgba(0, 0, 0, 0.35);
	circ(cx + 0.8, cy + 1.4, rk); mgraphics.fill();
	mgraphics.set_source_rgba(0.05, 0.05, 0.055, 1);
	circ(cx, cy, rk); mgraphics.fill();
	mgraphics.set_source_rgba(0.13, 0.13, 0.14, 1);
	mgraphics.set_line_width(0.6);
	for (i = 0; i < 48; i++) {
		ang = Math.PI * 2 * i / 48;
		mgraphics.move_to(cx + Math.cos(ang) * (rk - 2), cy + Math.sin(ang) * (rk - 2));
		mgraphics.line_to(cx + Math.cos(ang) * (rk - 0.4), cy + Math.sin(ang) * (rk - 0.4));
		mgraphics.stroke();
	}
	var rf = rk - 2.2;
	var g = mgraphics.pattern_create_radial(cx - rf * 0.35, cy - rf * 0.45, 0, cx, cy, rf * 1.1);
	g.add_color_stop_rgba(0, 0.17, 0.17, 0.18, 1);
	g.add_color_stop_rgba(1, 0.055, 0.055, 0.06, 1);
	mgraphics.set_source(g);
	circ(cx, cy, rf); mgraphics.fill();
	// thin highlight on the upper-left rim so the knob reads against the panel
	mgraphics.set_source_rgba(1, 1, 1, 0.14);
	mgraphics.set_line_width(0.8);
	mgraphics.arc(cx, cy, rk - 0.4, Math.PI * 1.0, Math.PI * 1.6);
	mgraphics.stroke();

	// orange pointer line
	ang = A0 + SPAN * N;
	mgraphics.set_source_rgba(1.0, 0.6, 0.15, 1);
	mgraphics.set_line_width(1.6);
	mgraphics.set_line_cap("round");
	mgraphics.move_to(cx + Math.cos(ang) * rk * 0.25, cy + Math.sin(ang) * rk * 0.25);
	mgraphics.line_to(cx + Math.cos(ang) * (rk - 0.6), cy + Math.sin(ang) * (rk - 0.6));
	mgraphics.stroke();
}

function msg_float(v) { N = norm(v); mgraphics.redraw(); }
function msg_int(v) { msg_float(v); }
function set(v) { msg_float(v); }
