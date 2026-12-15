// dl208_tbknob.js - TB-303 style knob (display only): black knurled skirt, brushed aluminium cap
// with a dark pointer groove, black scale ticks printed on the silver panel.
// A transparent live.dial sits on top and feeds its value into this jsui.
// jsarguments: min max exponent
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 0;

var MIN = jsarguments.length > 1 ? jsarguments[1] : 0;
var MAX = jsarguments.length > 2 ? jsarguments[2] : 1;
var EXP = jsarguments.length > 3 ? jsarguments[3] : 1;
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

function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1];
	var cx = w / 2, cy = h / 2, R = Math.min(w, h) / 2;
	var rk = R * 0.7, rt = rk + 1.5, i, ang;

	// printed scale
	mgraphics.set_line_width(1);
	for (i = 0; i <= 10; i++) {
		ang = A0 + SPAN * i / 10;
		var L = (i == 0 || i == 5 || i == 10) ? 3.2 : 2;
		mgraphics.set_source_rgba(0.08, 0.08, 0.09, 0.9);
		mgraphics.move_to(cx + Math.cos(ang) * rt, cy + Math.sin(ang) * rt);
		mgraphics.line_to(cx + Math.cos(ang) * (rt + L), cy + Math.sin(ang) * (rt + L));
		mgraphics.stroke();
	}

	// shadow + polished metal skirt (no black: all aluminium / chrome)
	mgraphics.set_source_rgba(0, 0, 0, 0.28);
	circ(cx + 0.8, cy + 1.3, rk); mgraphics.fill();
	var gs = mgraphics.pattern_create_linear(cx - rk, cy - rk, cx + rk, cy + rk);
	gs.add_color_stop_rgba(0, 0.88, 0.88, 0.9, 1);
	gs.add_color_stop_rgba(0.45, 0.6, 0.6, 0.63, 1);
	gs.add_color_stop_rgba(0.75, 0.78, 0.78, 0.8, 1);
	gs.add_color_stop_rgba(1, 0.46, 0.46, 0.49, 1);
	mgraphics.set_source(gs);
	circ(cx, cy, rk); mgraphics.fill();
	mgraphics.set_line_width(0.6);
	for (i = 0; i < 40; i++) {
		ang = Math.PI * 2 * i / 40;
		mgraphics.set_source_rgba(i % 2 ? 1 : 0.2, i % 2 ? 1 : 0.2, i % 2 ? 1 : 0.22, i % 2 ? 0.25 : 0.22);
		mgraphics.move_to(cx + Math.cos(ang) * (rk - 2.2), cy + Math.sin(ang) * (rk - 2.2));
		mgraphics.line_to(cx + Math.cos(ang) * (rk - 0.4), cy + Math.sin(ang) * (rk - 0.4));
		mgraphics.stroke();
	}
	mgraphics.set_source_rgba(0.35, 0.35, 0.38, 0.9);
	mgraphics.set_line_width(0.8);
	circ(cx, cy, rk - 0.4); mgraphics.stroke();

	// aluminium cap: round with a flat cut on one side (D shape); the flat faces the pointer direction
	var rc = rk * 0.72;
	ang = A0 + SPAN * N;
	var dflat = 0.62, th = Math.acos(dflat);
	// bevel where the cap is cut away
	mgraphics.set_source_rgba(0.52, 0.52, 0.55, 1);
	mgraphics.arc(cx, cy, rc, ang - th, ang + th);
	mgraphics.close_path(); mgraphics.fill();
	// cap face: same silver metallic paint as the panel (cool silver, soft falloff, fine flake)
	var g = mgraphics.pattern_create_linear(cx - rc, cy - rc, cx + rc, cy + rc);
	g.add_color_stop_rgba(0, 0.86, 0.87, 0.9, 1);
	g.add_color_stop_rgba(0.5, 0.76, 0.77, 0.8, 1);
	g.add_color_stop_rgba(1, 0.66, 0.67, 0.7, 1);
	mgraphics.set_source(g);
	mgraphics.arc(cx, cy, rc, ang + th, ang - th + Math.PI * 2);
	mgraphics.close_path(); mgraphics.fill();
	// fine flake, fixed pattern (does not move with the knob)
	var sd = 1234567;
	for (i = 0; i < 70; i++) {
		sd = (sd * 1103515245 + 12345) % 2147483648; var fr = Math.sqrt(sd / 2147483648) * rc * 0.98;
		sd = (sd * 1103515245 + 12345) % 2147483648; var fa = sd / 2147483648 * Math.PI * 2;
		sd = (sd * 1103515245 + 12345) % 2147483648; var fb = sd / 2147483648;
		var px = cx + Math.cos(fa) * fr, py = cy + Math.sin(fa) * fr;
		if ((px - cx) * Math.cos(ang) + (py - cy) * Math.sin(ang) > rc * dflat) continue;   // cut-away part
		mgraphics.set_source_rgba(1, 1, 1, 0.25 + fb * 0.45);
		mgraphics.rectangle(px, py, 0.6, 0.6); mgraphics.fill();
	}
	// outline of the D and the edge of the flat
	mgraphics.set_source_rgba(0.32, 0.32, 0.35, 0.9);
	mgraphics.set_line_width(0.8);
	mgraphics.arc(cx, cy, rc, ang + th, ang - th + Math.PI * 2);
	mgraphics.close_path(); mgraphics.stroke();
	mgraphics.set_source_rgba(1, 1, 1, 0.5);
	mgraphics.set_line_width(0.6);
	var fx1 = cx + Math.cos(ang + th) * rc, fy1 = cy + Math.sin(ang + th) * rc;
	var fx2 = cx + Math.cos(ang - th) * rc, fy2 = cy + Math.sin(ang - th) * rc;
	mgraphics.move_to(fx1 - Math.cos(ang) * 0.7, fy1 - Math.sin(ang) * 0.7);
	mgraphics.line_to(fx2 - Math.cos(ang) * 0.7, fy2 - Math.sin(ang) * 0.7);
	mgraphics.stroke();
	// short groove from the centre out to the flat
	mgraphics.set_line_cap("round");
	mgraphics.set_source_rgba(0.3, 0.3, 0.33, 0.9);
	mgraphics.set_line_width(1.3);
	mgraphics.move_to(cx + Math.cos(ang) * rc * 0.2, cy + Math.sin(ang) * rc * 0.2);
	mgraphics.line_to(cx + Math.cos(ang) * rc * (dflat - 0.06), cy + Math.sin(ang) * rc * (dflat - 0.06));
	mgraphics.stroke();
}

function msg_float(v) { N = norm(v); mgraphics.redraw(); }
function msg_int(v) { msg_float(v); }
function set(v) { msg_float(v); }
